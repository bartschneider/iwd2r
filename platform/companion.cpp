#include "platform/companion.h"

#include "platform/companion_net.h"
#include "platform/replay.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <thread>

namespace platform::companion {

namespace {

    // ---- Shared state -----------------------------------------------------

    struct AssetJob {
        bool done = false;
        bool ok = false;
        std::vector<unsigned char> png;
    };

    struct CommandJob {
        Command command;
        bool done = false;
        CommandReply reply;
    };

    struct Runtime {
        std::mutex mutex;
        // Guarded by mutex: what the server thread serves.
        std::string snapshotJson;
        bool replay = true;
        bool listening = false;
        int port = kDefaultPort;
        BindAddress bind = BindAddress::Loopback;
        std::string token;
        SnapshotReader reader = nullptr;
        AssetDecoder assetDecoder = nullptr;
        CommandHandler commandHandler = nullptr;
        StateTicker stateTicker = nullptr;
        // The asset requests the server thread is waiting on; the main thread
        // decodes them in Pump and notifies assetCv.
        std::map<std::string, std::shared_ptr<AssetJob>> pendingAssets;
        std::condition_variable assetCv;
        // The commands the server thread is waiting on; the main thread runs
        // at most one per Pump and notifies commandCv.
        std::deque<std::shared_ptr<CommandJob>> pendingCommands;
        std::condition_variable commandCv;
        SequenceCache sequenceCache;
        std::string cacheDir;
        // Guarded by mutex for reads, written by the main thread.
        bool enabled = false;

        std::thread thread;
        std::atomic<bool> stop { false };
        // Main thread only.
        std::chrono::steady_clock::time_point lastPump {};
        bool havePump = false;
    };

    Runtime& R()
    {
        static Runtime runtime;
        return runtime;
    }

    // ---- JSON helpers (platform/state_dump.cpp's JsonString) ---------------

    std::string JsonString(const std::string& text)
    {
        std::string out = "\"";
        for (const char ch : text) {
            const unsigned char c = static_cast<unsigned char>(ch);
            if (c == '"' || c == '\\') {
                out += '\\';
                out += static_cast<char>(c);
            } else if (c < 0x20 || c >= 0x7F) {
                char escaped[8];
                std::snprintf(escaped, sizeof(escaped), "\\u%04x", c);
                out += escaped;
            } else {
                out += static_cast<char>(c);
            }
        }
        return out + "\"";
    }

    std::string Number(long long value)
    {
        return std::to_string(value);
    }

    bool Bool(bool value)
    {
        return value;
    }

    template <typename T, size_t N>
    std::string List(const T (&values)[N])
    {
        std::string out = "[";
        for (size_t i = 0; i < N; ++i)
            out += (i ? ", " : "") + Number(static_cast<long long>(values[i]));
        return out + "]";
    }

    std::string ItemsJson(const std::vector<Item>& items)
    {
        std::string out = "[";
        for (size_t i = 0; i < items.size(); ++i) {
            const Item& item = items[i];
            out += std::string(i ? ", " : "") + "{\"slot\": " + Number(item.slot)
                + ", \"resref\": " + JsonString(item.resref)
                + ", \"name\": " + JsonString(item.name)
                + ", \"icon\": " + JsonString(item.icon) + "}";
        }
        return out + "]";
    }

    std::string SpellsJson(const std::vector<Spell>& spells)
    {
        std::string out = "[";
        for (size_t i = 0; i < spells.size(); ++i) {
            const Spell& spell = spells[i];
            out += std::string(i ? ", " : "") + "{\"list\": " + Number(spell.list)
                + ", \"level\": " + Number(spell.level)
                + ", \"id\": " + Number(spell.id)
                + ", \"flags\": " + Number(spell.flags)
                + ", \"resref\": " + JsonString(spell.resref)
                + ", \"name\": " + JsonString(spell.name)
                + ", \"icon\": " + JsonString(spell.icon)
                + ", \"memorized\": " + Number(spell.memorized)
                + ", \"castable\": " + Number(spell.castable)
                + ", \"targeted\": " + (spell.targeted ? "true" : "false") + "}";
        }
        return out + "]";
    }

    std::string JournalJson(const std::vector<JournalEntry>& journal)
    {
        std::string out = "[";
        for (size_t i = 0; i < journal.size(); ++i) {
            const JournalEntry& entry = journal[i];
            out += std::string(i ? ", " : "") + "{\"chapter\": " + Number(entry.chapter)
                + ", \"strref\": " + Number(entry.strref)
                + ", \"time\": " + Number(entry.time)
                + ", \"type\": " + Number(entry.type)
                + ", \"character\": " + Number(entry.character)
                + ", \"text\": " + JsonString(entry.text) + "}";
        }
        return out + "]";
    }

    std::string DoorsJson(const std::vector<Door>& doors)
    {
        std::string out = "[";
        for (size_t i = 0; i < doors.size(); ++i) {
            const Door& d = doors[i];
            out += std::string(i ? ", " : "") + "{\"id\": " + Number(d.id)
                + ", \"name\": " + JsonString(d.name)
                + ", \"open\": " + (d.open ? "true" : "false")
                + ", \"locked\": " + (d.locked ? "true" : "false") + "}";
        }
        return out + "]";
    }

    std::string ContainersJson(const std::vector<Container>& containers)
    {
        std::string out = "[";
        for (size_t i = 0; i < containers.size(); ++i) {
            const Container& c = containers[i];
            out += std::string(i ? ", " : "") + "{\"id\": " + Number(c.id)
                + ", \"name\": " + JsonString(c.name)
                + ", \"kind\": " + JsonString(c.kind) + "}";
        }
        return out + "]";
    }

    std::string TargetingJson(const Targeting& targeting)
    {
        if (!targeting.armed)
            return "null";
        return "{\"armed\": true, \"member\": " + Number(targeting.member)
            + ", \"name\": " + JsonString(targeting.name)
            + ", \"icon\": " + JsonString(targeting.icon)
            + ", \"target_type\": " + Number(targeting.targetType)
            + ", \"state\": " + Number(targeting.state) + "}";
    }

    // ---- Asset decode cache (platform thread side) -------------------------

    std::string DefaultCacheDir()
    {
        namespace fs = std::filesystem;
        const char* home = std::getenv("IWD2R_HOME");
        if (home && *home)
            return (fs::path(home) / "companion-cache").string();
#ifdef _WIN32
        const char* local = std::getenv("LOCALAPPDATA");
        if (local && *local)
            return (fs::path(local) / "iwd2r" / "companion-cache").string();
#endif
        const char* temp = std::getenv("TMPDIR");
        if (!temp || !*temp)
            temp = std::getenv("TEMP");
        if (temp && *temp)
            return (fs::path(temp) / "companion-cache").string();
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path(ec);
        if (!ec && !dir.empty())
            return (dir / "companion-cache").string();
        return (fs::path(".") / "companion-cache").string();
    }

    std::string CacheDirOf(const Runtime& r)
    {
        return r.cacheDir.empty() ? DefaultCacheDir() : r.cacheDir;
    }

    std::string CachePath(const std::string& dir, const std::string& name)
    {
        return (std::filesystem::path(dir) / (name + ".png")).string();
    }

    bool ReadFileBytes(const std::string& path, std::string* bytes)
    {
        std::FILE* f = std::fopen(path.c_str(), "rb");
        if (!f)
            return false;
        bytes->clear();
        char part[16384];
        for (size_t n = 0; (n = std::fread(part, 1, sizeof(part), f)) > 0;)
            bytes->append(part, n);
        std::fclose(f);
        return !bytes->empty();
    }

    bool WriteFileBytes(const std::string& path, const std::vector<unsigned char>& bytes)
    {
        std::error_code ec;
        const std::filesystem::path target(path);
        if (target.has_parent_path())
            std::filesystem::create_directories(target.parent_path(), ec);
        const std::string temp = path + ".tmp";
        std::FILE* f = std::fopen(temp.c_str(), "wb");
        if (!f)
            return false;
        const bool written = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
        const bool closed = std::fclose(f) == 0;
        if (!written || !closed) {
            std::filesystem::remove(temp, ec);
            return false;
        }
        std::filesystem::rename(temp, target, ec);
        if (ec) {
            std::error_code ignored;
            std::filesystem::remove(target, ignored);
            ec.clear();
            std::filesystem::rename(temp, target, ec);
        }
        if (ec) {
            std::filesystem::remove(temp, ec);
            return false;
        }
        return true;
    }

    void CancelPendingAssetsLocked(Runtime& r)
    {
        for (auto& entry : r.pendingAssets) {
            entry.second->done = true;
            entry.second->ok = false;
        }
        r.pendingAssets.clear();
        r.assetCv.notify_all();
    }

    void CancelPendingCommandsLocked(Runtime& r, int status, const char* code, const char* message)
    {
        while (!r.pendingCommands.empty()) {
            std::shared_ptr<CommandJob> job = r.pendingCommands.front();
            r.pendingCommands.pop_front();
            job->done = true;
            job->reply.status = status;
            job->reply.body = CommandReplyJson(false, job->command.seq, code ? code : "", message ? message : "");
        }
        r.commandCv.notify_all();
    }

    void ProcessPendingAssets(Runtime& r)
    {
        AssetDecoder decoder = nullptr;
        std::string dir;
        std::vector<std::pair<std::string, std::shared_ptr<AssetJob>>> jobs;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            decoder = r.assetDecoder;
            if (!decoder || r.pendingAssets.empty())
                return;
            dir = CacheDirOf(r);
            for (const auto& entry : r.pendingAssets) {
                if (!entry.second->done)
                    jobs.emplace_back(entry.first, entry.second);
            }
        }
        for (const auto& jobEntry : jobs) {
            const std::string& name = jobEntry.first;
            const std::shared_ptr<AssetJob>& job = jobEntry.second;
            std::vector<unsigned char> png;
            const bool ok = decoder(name, &png) && !png.empty();
            if (ok)
                WriteFileBytes(CachePath(dir, name), png);
            {
                std::lock_guard<std::mutex> lock(r.mutex);
                job->ok = ok;
                job->png = ok ? std::move(png) : std::vector<unsigned char>();
                job->done = true;
                const auto it = r.pendingAssets.find(name);
                if (it != r.pendingAssets.end() && it->second == job)
                    r.pendingAssets.erase(it);
            }
            r.assetCv.notify_all();
        }
    }

    // Runs at most one queued command on the main thread. The server thread
    // is waiting on commandCv until this fills in the reply.
    void ProcessPendingCommands(Runtime& r)
    {
        std::shared_ptr<CommandJob> job;
        CommandHandler handler = nullptr;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            handler = r.commandHandler;
            if (!r.pendingCommands.empty()) {
                job = r.pendingCommands.front();
                r.pendingCommands.pop_front();
            }
        }
        if (!job)
            return;
        if (!handler) {
            CommandReply reply;
            reply.status = 503;
            reply.body = CommandReplyJson(false, job->command.seq, "not_ready", "command handler unavailable");
            std::lock_guard<std::mutex> lock(r.mutex);
            job->reply = reply;
            job->done = true;
            r.commandCv.notify_all();
            return;
        }
        const CommandReply reply = handler(job->command);
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            job->reply = reply;
            job->done = true;
        }
        r.commandCv.notify_all();
    }

    AssetResponse ResolveAsset(Runtime& r, const std::string& name)
    {
        std::string dir;
        AssetDecoder decoder = nullptr;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            dir = CacheDirOf(r);
            decoder = r.assetDecoder;
        }
        std::string cached;
        if (ReadFileBytes(CachePath(dir, name), &cached))
            return { 200, cached, "" };
        if (!decoder)
            return { 503, "", "asset decoder unavailable" };

        std::shared_ptr<AssetJob> job;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            const auto it = r.pendingAssets.find(name);
            if (it == r.pendingAssets.end()) {
                job = std::make_shared<AssetJob>();
                r.pendingAssets.emplace(name, job);
            } else {
                job = it->second;
            }
        }
        std::unique_lock<std::mutex> lock(r.mutex);
        r.assetCv.wait_for(lock, std::chrono::milliseconds(5000), [&] {
            return job->done || r.stop.load() || !r.enabled;
        });
        if (!job->done)
            return { 503, "", "asset not ready" };
        if (!job->ok)
            return { 404, "", "asset not found" };
        return { 200, std::string(job->png.begin(), job->png.end()), "" };
    }

    // ---- HTTP parsing -----------------------------------------------------

    std::string Trim(const std::string& text)
    {
        size_t start = 0;
        size_t end = text.size();
        while (start < end && std::isspace(static_cast<unsigned char>(text[start])))
            ++start;
        while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])))
            --end;
        return text.substr(start, end - start);
    }

    std::string Lower(std::string text)
    {
        for (char& c : text)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return text;
    }

    // The value of parameter name in an application/x-www-form-urlencoded
    // query string, or "" when absent.
    std::string QueryParam(const std::string& query, const std::string& name)
    {
        size_t pos = 0;
        while (pos <= query.size()) {
            size_t amp = query.find('&', pos);
            if (amp == std::string::npos)
                amp = query.size();
            const std::string part = query.substr(pos, amp - pos);
            const size_t eq = part.find('=');
            const std::string key = eq == std::string::npos ? part : part.substr(0, eq);
            if (key == name)
                return eq == std::string::npos ? std::string() : part.substr(eq + 1);
            if (amp == query.size())
                break;
            pos = amp + 1;
        }
        return std::string();
    }

    const char* StatusText(int status)
    {
        switch (status) {
        case 200:
            return "OK";
        case 400:
            return "Bad Request";
        case 401:
            return "Unauthorized";
        case 404:
            return "Not Found";
        case 405:
            return "Method Not Allowed";
        case 409:
            return "Conflict";
        case 503:
            return "Service Unavailable";
        default:
            return "Error";
        }
    }

    // ---- The embedded Web App ---------------------------------------------

    const std::string kWebApp = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>iwd2r companion</title>
<style>
  :root { color-scheme: dark; }
  body { margin: 0; background: #17130f; color: #e8dcc4; font: 15px/1.4 system-ui, sans-serif; }
  header { display: flex; flex-wrap: wrap; gap: 0.5rem 1.5rem; align-items: baseline; padding: 0.75rem 1rem; background: #241d16; border-bottom: 1px solid #4a3a28; }
  header h1 { margin: 0; font-size: 1.05rem; letter-spacing: 0.04em; color: #e0b45c; }
  #status { margin-left: auto; font-size: 0.8rem; color: #9b8a6e; }
  main { padding: 1rem; display: grid; gap: 1rem; grid-template-columns: repeat(auto-fill, minmax(260px, 1fr)); }
  .card { background: #211a13; border: 1px solid #4a3a28; border-radius: 6px; padding: 0.75rem; min-width: 0; }
  .card h2 { margin: 0 0 0.4rem; font-size: 1rem; color: #f0e6d2; overflow-wrap: anywhere; }
  .bar { height: 8px; background: #3a2d20; border-radius: 4px; overflow: hidden; margin: 0.3rem 0 0.45rem; }
  .bar > span { display: block; height: 100%; background: #7db05a; }
  .bar.hurt > span { background: #c8553d; }
  .meta { display: grid; grid-template-columns: auto 1fr; gap: 0.1rem 0.6rem; font-size: 0.82rem; color: #bfae91; }
  .meta dt { color: #8d7b60; }
  .meta dd { margin: 0; font-variant-numeric: tabular-nums; overflow-wrap: anywhere; }
  .wide { grid-column: 1 / -1; }
  table { border-collapse: collapse; width: 100%; font-size: 0.85rem; }
  th, td { text-align: left; padding: 0.2rem 0.4rem; border-bottom: 1px solid #33281c; }
  th { color: #8d7b60; font-weight: 500; }
  #error, #cmdmsg { color: #e07a5f; padding: 0 1rem; min-height: 1.2rem; }
  [hidden] { display: none !important; }
  .banner { position: sticky; top: 0; z-index: 50; display: flex; align-items: center; gap: 0.75rem; padding: 0.55rem 1rem; background: #3a2a14; border-bottom: 1px solid #8a6a2c; color: #ffe9b8; font-size: 0.9rem; }
  .banner span { flex: 1; min-width: 0; overflow-wrap: anywhere; }
  .banner button { min-height: 44px; min-width: 44px; background: #5a4220; color: #ffe9b8; border: 1px solid #b98b3a; border-radius: 4px; padding: 0.5rem 1rem; font: inherit; cursor: pointer; flex: none; }
  .tap { cursor: pointer; }
  .tap:hover { background: #2c2218; border-radius: 4px; }
  .tap-off { opacity: 0.55; }
  .badge { flex: none; margin-left: auto; padding: 0.05rem 0.35rem; border-radius: 3px; font-size: 0.68rem; text-transform: uppercase; letter-spacing: 0.04em; background: #2b241c; color: #9b8a6e; border: 1px solid #4a3a28; }
  .muted { color: #8d7b60; }
  .subhead { margin: 0.7rem 0 0.25rem; font-size: 0.78rem; text-transform: uppercase; letter-spacing: 0.06em; color: #8d7b60; }
  ul.list { list-style: none; margin: 0; padding: 0; display: grid; gap: 0.2rem; }
  ul.list li { display: flex; align-items: center; gap: 0.4rem; font-size: 0.82rem; min-width: 0; }
  ul.list li span { overflow-wrap: anywhere; }
  img.icon { width: 28px; height: 28px; flex: none; object-fit: contain; image-rendering: pixelated; }
  .slot { color: #8d7b60; font-size: 0.72rem; margin-left: auto; flex: none; }
  .journal-entry { padding: 0.35rem 0; border-bottom: 1px solid #33281c; }
  .journal-entry:last-child { border-bottom: 0; }
  .journal-meta { font-size: 0.72rem; color: #8d7b60; }
  .journal-text { white-space: pre-wrap; font-size: 0.85rem; overflow-wrap: anywhere; }
</style>
</head>
<body>
<header>
  <h1>IWD2 COMPANION</h1>
  <span id="where" class="muted">connecting...</span>
  <span id="status">not connected</span>
</header>
<div id="error"></div>
<div id="cmdmsg"></div>
<div id="banner" class="banner" hidden>
  <span id="banner-text"></span>
  <button id="banner-cancel" type="button">Cancel</button>
</div>
<main id="app"></main>
<script>
(function () {
  "use strict";
  var token = new URLSearchParams(location.search).get("t") || "";
  var app = document.getElementById("app");
  var where = document.getElementById("where");
  var status = document.getElementById("status");
  var errorEl = document.getElementById("error");
  var cmdEl = document.getElementById("cmdmsg");
  var banner = document.getElementById("banner");
  var bannerText = document.getElementById("banner-text");
  var lastGood = 0;
  var seq = 0;
  var pollTimer = null;
  var assets = {};
  var fetching = {};
  var lists = ["bard", "cleric", "druid", "paladin", "ranger", "sorcerer", "wizard", "domain"];

  function sendCommand(cmd, args) {
    if (!token) return;
    seq += 1;
    var body = JSON.stringify({ seq: seq, cmd: cmd, args: args || {} });
    fetch("/api/command", {
      method: "POST",
      cache: "no-store",
      headers: { "Content-Type": "application/json", "X-Companion-Token": token },
      body: body
    })
      .then(function (r) {
        return r.json().then(function (b) { return { status: r.status, body: b }; });
      })
      .then(function (res) {
        if (!res.body || !res.body.ok) {
          cmdEl.textContent = "command: " + ((res.body && (res.body.message || res.body.code)) || ("HTTP " + res.status));
          return;
        }
        cmdEl.textContent = "";
        if (pollTimer) clearTimeout(pollTimer);
        pollTimer = setTimeout(poll, 60);
      })
      .catch(function (e) {
        cmdEl.textContent = "command: " + e.message;
      });
  }

  document.getElementById("banner-cancel").addEventListener("click", function () {
    sendCommand("target_cancel", {});
  });

  function refreshBanner(t) {
    if (t && t.armed) {
      banner.hidden = false;
      var mode = t.state === 1 ? "ground point" : (t.state === 2 ? "target" : "aim");
      bannerText.textContent = "Aim on TV: A casts, B cancels  -  " + (t.name || "ability") + " (" + mode + ")";
    } else {
      banner.hidden = true;
      bannerText.textContent = "";
    }
  }

  function makeTappable(li, enabled, args) {
    if (!enabled) {
      li.classList.add("tap-off");
      li.title = "Targeting is not available";
      return;
    }
    li.classList.add("tap");
    li.title = "Aim on TV";
    li.addEventListener("click", function () { sendCommand("target_arm", args); });
  }

  function el(tag, cls, text) {
    var node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  function addMeta(dl, label, value) {
    dl.appendChild(el("dt", null, label));
    dl.appendChild(el("dd", null, value));
  }

  // Decoded PNGs come from the game's own data through /api/asset; keep each
  // blob for the page so a 500 ms snapshot poll never fetches it again.
  function ensureAsset(name) {
    if (!name || assets[name] !== undefined || fetching[name]) return;
    fetching[name] = true;
    fetch("/api/asset?t=" + encodeURIComponent(token) + "&name=" + encodeURIComponent(name), { cache: "no-store" })
      .then(function (r) {
        if (r.status === 404) {
          assets[name] = null;
          delete fetching[name];
          return null;
        }
        if (!r.ok) throw new Error("HTTP " + r.status);
        return r.blob().then(function (b) {
          assets[name] = URL.createObjectURL(b);
          delete fetching[name];
        });
      })
      .catch(function () { delete fetching[name]; });
  }

  function assetIcon(name) {
    ensureAsset(name);
    var img = el("img", "icon");
    img.alt = "";
    if (assets[name]) img.src = assets[name];
    return img;
  }

  function listSection(title, entries, renderEntry) {
    var wrap = document.createElement("div");
    wrap.appendChild(el("div", "subhead", title + " (" + entries.length + ")"));
    var ul = el("ul", "list");
    entries.forEach(function (entry) {
      var li = el("li");
      renderEntry(li, entry);
      ul.appendChild(li);
    });
    wrap.appendChild(ul);
    return wrap;
  }

  function render(s) {
    where.textContent = (s.area || "no area") + "  " + s.screen + (s.world_active ? "" : " (menu)");
    app.textContent = "";
    var caps = s.capabilities || {};
    var canTarget = !!(caps.targeting && s.world_active);
    refreshBanner(s.targeting);

    var party = el("section", "card wide");
    party.appendChild(el("h2", null, "Party  -  gold " + s.gold));
    var pt = el("table");
    var head = el("tr");
    ["Name", "HP", "Level", "XP", "Pos", "Facing"].forEach(function (h) {
      head.appendChild(el("th", null, h));
    });
    pt.appendChild(head);
    (s.party || []).forEach(function (m) {
      var tr = el("tr");
      var name = m.present ? (m.name || ("#" + m.id)) : ("#" + m.id + " (missing)");
      tr.appendChild(el("td", null, name));
      tr.appendChild(el("td", null, m.hp + " / " + m.max_hp));
      tr.appendChild(el("td", null, String(m.level)));
      tr.appendChild(el("td", null, String(m.xp)));
      tr.appendChild(el("td", null, m.x + "," + m.y));
      tr.appendChild(el("td", null, String(m.facing)));
      pt.appendChild(tr);
    });
    party.appendChild(pt);
    app.appendChild(party);

    (s.party || []).forEach(function (m, memberIndex) {
      var card = el("section", "card");
      card.appendChild(el("h2", null, m.present ? (m.name || ("#" + m.id)) : ("#" + m.id)));
      var pct = m.max_hp > 0 ? Math.max(0, Math.min(100, Math.round(100 * m.hp / m.max_hp))) : 0;
      var bar = el("div", "bar" + (pct < 35 ? " hurt" : ""));
      var fill = el("span");
      fill.style.width = pct + "%";
      bar.appendChild(fill);
      card.appendChild(bar);
      var dl = el("dl", "meta");
      addMeta(dl, "HP", m.hp + " / " + m.max_hp);
      addMeta(dl, "Position", m.x + ", " + m.y);
      addMeta(dl, "Action", String(m.action));
      addMeta(dl, "Modal", String(m.modal));
      addMeta(dl, "Morale", String(m.morale));
      addMeta(dl, "Gold", String(m.gold));
      addMeta(dl, "XP / level", m.xp + " / " + m.level);
      card.appendChild(dl);
      if (m.inventory && m.inventory.length) {
        card.appendChild(listSection("Inventory", m.inventory, function (li, item) {
          if (item.icon) li.appendChild(assetIcon(item.icon));
          li.appendChild(el("span", null, item.name || item.resref));
          li.appendChild(el("span", "slot", "#" + item.slot));
          makeTappable(li, canTarget, { member: memberIndex, kind: "item", slot: item.slot, resref: item.resref });
        }));
      }
      if (m.spells && m.spells.length) {
        card.appendChild(listSection("Spells", m.spells, function (li, spell) {
          if (spell.icon) li.appendChild(assetIcon(spell.icon));
          var label = (spell.name || spell.resref) + "  L" + (spell.level + 1) + " " + (lists[spell.list] || "spell");
          if (spell.memorized || spell.castable) label += " " + spell.castable + "/" + spell.memorized;
          li.appendChild(el("span", null, label));
          if (spell.targeted === false) {
            li.appendChild(el("span", "badge", "passive"));
            li.classList.add("tap-off");
            li.title = "Passive spell";
          } else {
            makeTappable(li, canTarget, { member: memberIndex, kind: "spell", list: spell.list, level: spell.level, resref: spell.resref });
          }
        }));
      }
      app.appendChild(card);
    });

    var journal = el("section", "card wide");
    journal.appendChild(el("h2", null, "Journal (" + (s.journal || []).length + ")"));
    if (!s.journal || !s.journal.length) {
      journal.appendChild(el("div", "muted", "No journal entries."));
    } else {
      s.journal.forEach(function (entry) {
        var row = el("div", "journal-entry");
        row.appendChild(el("div", "journal-meta", "Chapter " + entry.chapter + "  -  type " + entry.type));
        row.appendChild(el("div", "journal-text", entry.text || "(empty)"));
        journal.appendChild(row);
      });
    }
    app.appendChild(journal);

    var enemies = el("section", "card wide");
    enemies.appendChild(el("h2", null, "Enemies (" + (s.enemies || []).length + ")"));
    var et = el("table");
    var eh = el("tr");
    ["Name", "HP", "Pos"].forEach(function (h) {
      eh.appendChild(el("th", null, h));
    });
    et.appendChild(eh);
    (s.enemies || []).forEach(function (e) {
      var tr = el("tr");
      tr.appendChild(el("td", null, e.name || ("#" + e.id)));
      tr.appendChild(el("td", null, e.hp + " / " + e.max_hp));
      tr.appendChild(el("td", null, e.x + "," + e.y));
      et.appendChild(tr);
    });
    enemies.appendChild(et);
    app.appendChild(enemies);
  }

  function poll() {
    fetch("/api/snapshot?t=" + encodeURIComponent(token), { cache: "no-store" })
      .then(function (r) {
        if (!r.ok) return r.json().then(function (b) { throw new Error((b && b.error) || ("HTTP " + r.status)); });
        return r.json();
      })
      .then(function (s) {
        lastGood = Date.now();
        errorEl.textContent = "";
        status.textContent = "live";
        render(s);
      })
      .catch(function (e) {
        errorEl.textContent = "snapshot: " + e.message + (token ? "" : " (open this page with ?t=<token>)");
        status.textContent = lastGood ? ("stale " + Math.round((Date.now() - lastGood) / 1000) + "s") : "not connected";
      })
      .then(function () {
        if (pollTimer) clearTimeout(pollTimer);
        pollTimer = setTimeout(poll, 500);
      });
  }
  poll();
})();
</script>
</body>
</html>
)HTML";

    // ---- Server thread ----------------------------------------------------

    // Sends one parsed command to the main thread and waits for its reply.
    CommandReply SubmitCommand(Runtime& r, const Command& command)
    {
        if (command.hasSeq) {
            std::lock_guard<std::mutex> lock(r.mutex);
            int status = 200;
            std::string cached;
            if (r.sequenceCache.Lookup(command.seq, &status, &cached)) {
                CommandReply reply;
                reply.status = status;
                reply.body = cached;
                return reply;
            }
        }
        std::shared_ptr<CommandJob> job = std::make_shared<CommandJob>();
        job->command = command;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            r.pendingCommands.push_back(job);
        }
        {
            std::unique_lock<std::mutex> lock(r.mutex);
            r.commandCv.wait_for(lock, std::chrono::milliseconds(5000), [&] {
                return job->done || r.stop.load() || !r.enabled;
            });
            if (!job->done) {
                job->done = true;
                job->reply.status = 503;
                job->reply.body = CommandReplyJson(false, command.seq, "not_ready", "command not answered");
            }
            if (command.hasSeq) {
                r.sequenceCache.Record(command.seq, job->reply.status, job->reply.body);
            }
            return job->reply;
        }
    }

    void ServeConnection(Runtime& r, net::Handle client)
    {
        std::string head;
        if (!net::ReadRequestHead(client, &head)) {
            net::CloseClient(client);
            return;
        }
        const size_t headEnd = head.find("\r\n\r\n");
        std::string headOnly = headEnd == std::string::npos ? head : head.substr(0, headEnd + 4);
        std::string body = headEnd == std::string::npos ? std::string() : head.substr(headEnd + 4);
        HttpRequest request;
        std::string response;
        if (!ParseHttpRequest(headOnly, &request)) {
            response = BuildHttpResponse(400, "application/json", "{\"error\":\"bad request\"}", false);
        } else {
            if (request.contentLength > 0) {
                if (body.size() < request.contentLength && !net::ReadMore(client, request.contentLength - body.size(), &body)) {
                    net::SendAll(client, BuildHttpResponse(400, "application/json", "{\"error\":\"bad request\"}", false));
                    net::CloseClient(client);
                    return;
                }
                if (body.size() > request.contentLength)
                    body.resize(request.contentLength);
            } else {
                body.clear();
            }
            request.body = body;
            std::string snapshot;
            bool replay = true;
            std::string token;
            {
                std::lock_guard<std::mutex> lock(r.mutex);
                snapshot = r.snapshotJson;
                replay = r.replay;
                token = r.token;
            }
            if (request.path == "/api/command") {
                const CommandSubmit submit = [&r](const HttpRequest&, const Command& command) {
                    return SubmitCommand(r, command);
                };
                response = HandleCommandHttpRequest(request, token, replay, submit);
            } else {
                const AssetLookup assets = [&r](const std::string& name) { return ResolveAsset(r, name); };
                response = HandleHttpRequest(request, token, snapshot, replay, assets);
            }
        }
        net::SendAll(client, response);
        net::CloseClient(client);
    }

    void ServerMain(Runtime& r, net::Listener listener)
    {
        while (!r.stop.load()) {
            const net::Handle client = listener.accept(100);
            if (client != net::kInvalid)
                ServeConnection(r, client);
        }
        listener.Close();
    }

    bool StartServer(Runtime& r)
    {
        net::Listener listener;
        int boundPort = 0;
        const bool ok = r.bind == BindAddress::Lan
            ? net::ListenAny(r.port, &listener, &boundPort)
            : net::ListenLoopback(r.port, &listener, &boundPort);
        if (!ok)
            return false;
        r.port = boundPort;
        r.stop.store(false);
        r.listening = true;
        r.thread = std::thread(ServerMain, std::ref(r), listener);
        return true;
    }

} // namespace

// ---- Pure functions --------------------------------------------------------

bool ParseEnabled(const char* text, bool* enabled)
{
    if (enabled)
        *enabled = false;
    if (!text)
        return false;
    std::string value = Lower(Trim(text));
    if (value.empty())
        return false;
    if (value == "on" || value == "1" || value == "true" || value == "yes") {
        if (enabled)
            *enabled = true;
        return true;
    }
    if (value == "off" || value == "0" || value == "false" || value == "no")
        return true;
    return false;
}

bool ParsePort(const char* text, int* port)
{
    if (port)
        *port = kDefaultPort;
    if (!text)
        return true;
    const std::string value = Trim(text);
    if (value.empty())
        return true;
    if (value.size() > 5)
        return false;
    int parsed = 0;
    for (const char c : value) {
        if (c < '0' || c > '9')
            return false;
        parsed = parsed * 10 + (c - '0');
    }
    if (parsed < 1 || parsed > 65535)
        return false;
    if (port)
        *port = parsed;
    return true;
}

bool ParseBind(const char* text, BindAddress* bind)
{
    if (bind)
        *bind = BindAddress::Loopback;
    if (!text)
        return true;
    const std::string value = Lower(Trim(text));
    if (value.empty() || value == "loopback") {
        if (bind)
            *bind = BindAddress::Loopback;
        return true;
    }
    if (value == "lan") {
        if (bind)
            *bind = BindAddress::Lan;
        return true;
    }
    return false;
}

namespace {

    // A tiny JSON reader for POST /api/command (objects, arrays and scalars;
    // no dependency). Numbers keep an integer view when they are integral.
    struct JsonValue {
        enum class Type { Null,
            Bool,
            Number,
            String,
            Object,
            Array };
        Type type = Type::Null;
        bool boolean = false;
        int64_t integer = 0;
        bool isInteger = false;
        std::string string;
        std::map<std::string, JsonValue> object;
        std::vector<JsonValue> array;
    };

    class JsonReader {
    public:
        explicit JsonReader(const std::string& text)
            : text_(text)
        {
        }

        bool Parse(JsonValue* out)
        {
            SkipSpace();
            if (!ReadValue(out, 0))
                return false;
            SkipSpace();
            return pos_ == text_.size();
        }

    private:
        void SkipSpace()
        {
            while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\r' || text_[pos_] == '\n'))
                ++pos_;
        }

        bool Literal(const char* word)
        {
            const size_t n = std::strlen(word);
            if (text_.compare(pos_, n, word) != 0)
                return false;
            pos_ += n;
            return true;
        }

        bool ReadString(std::string* out)
        {
            if (pos_ >= text_.size() || text_[pos_] != '"')
                return false;
            ++pos_;
            out->clear();
            while (pos_ < text_.size()) {
                const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
                if (c == '"')
                    return true;
                if (c < 0x20)
                    return false;
                if (c != '\\') {
                    out->push_back(static_cast<char>(c));
                    continue;
                }
                if (pos_ >= text_.size())
                    return false;
                const char esc = text_[pos_++];
                switch (esc) {
                case '"':
                case '\\':
                case '/':
                    out->push_back(esc);
                    break;
                case 'b':
                    out->push_back('\b');
                    break;
                case 'f':
                    out->push_back('\f');
                    break;
                case 'n':
                    out->push_back('\n');
                    break;
                case 'r':
                    out->push_back('\r');
                    break;
                case 't':
                    out->push_back('\t');
                    break;
                case 'u': {
                    if (pos_ + 4 > text_.size())
                        return false;
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = text_[pos_++];
                        code <<= 4;
                        if (h >= '0' && h <= '9')
                            code |= static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f')
                            code |= static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F')
                            code |= static_cast<unsigned>(h - 'A' + 10);
                        else
                            return false;
                    }
                    if (code < 0x80) {
                        out->push_back(static_cast<char>(code));
                    } else if (code < 0x800) {
                        out->push_back(static_cast<char>(0xC0 | (code >> 6)));
                        out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
                    } else {
                        out->push_back(static_cast<char>(0xE0 | (code >> 12)));
                        out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                        out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
                    }
                    break;
                }
                default:
                    return false;
                }
            }
            return false;
        }

        bool ReadNumber(JsonValue* out)
        {
            const size_t start = pos_;
            if (pos_ < text_.size() && text_[pos_] == '-')
                ++pos_;
            const size_t digits = pos_;
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9')
                ++pos_;
            if (pos_ == digits)
                return false;
            bool integral = true;
            if (pos_ < text_.size() && text_[pos_] == '.') {
                integral = false;
                ++pos_;
                const size_t frac = pos_;
                while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9')
                    ++pos_;
                if (pos_ == frac)
                    return false;
            }
            if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
                integral = false;
                ++pos_;
                if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-'))
                    ++pos_;
                const size_t exp = pos_;
                while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9')
                    ++pos_;
                if (pos_ == exp)
                    return false;
            }
            out->type = JsonValue::Type::Number;
            out->isInteger = false;
            if (integral) {
                const std::string digitsText = text_.substr(start, pos_ - start);
                errno = 0;
                char* end = nullptr;
                const long long value = std::strtoll(digitsText.c_str(), &end, 10);
                if (errno == 0 && end && *end == '\0') {
                    out->integer = static_cast<int64_t>(value);
                    out->isInteger = true;
                }
            }
            return true;
        }

        bool ReadValue(JsonValue* out, int depth)
        {
            if (depth > 32 || pos_ >= text_.size())
                return false;
            SkipSpace();
            if (pos_ >= text_.size())
                return false;
            const char c = text_[pos_];
            if (c == '{') {
                ++pos_;
                out->type = JsonValue::Type::Object;
                SkipSpace();
                if (pos_ < text_.size() && text_[pos_] == '}') {
                    ++pos_;
                    return true;
                }
                for (;;) {
                    SkipSpace();
                    std::string key;
                    if (!ReadString(&key))
                        return false;
                    SkipSpace();
                    if (pos_ >= text_.size() || text_[pos_] != ':')
                        return false;
                    ++pos_;
                    JsonValue value;
                    if (!ReadValue(&value, depth + 1))
                        return false;
                    out->object[key] = std::move(value);
                    SkipSpace();
                    if (pos_ >= text_.size())
                        return false;
                    if (text_[pos_] == ',') {
                        ++pos_;
                        continue;
                    }
                    if (text_[pos_] == '}') {
                        ++pos_;
                        return true;
                    }
                    return false;
                }
            }
            if (c == '[') {
                ++pos_;
                out->type = JsonValue::Type::Array;
                SkipSpace();
                if (pos_ < text_.size() && text_[pos_] == ']') {
                    ++pos_;
                    return true;
                }
                for (;;) {
                    JsonValue value;
                    if (!ReadValue(&value, depth + 1))
                        return false;
                    out->array.push_back(std::move(value));
                    SkipSpace();
                    if (pos_ >= text_.size())
                        return false;
                    if (text_[pos_] == ',') {
                        ++pos_;
                        continue;
                    }
                    if (text_[pos_] == ']') {
                        ++pos_;
                        return true;
                    }
                    return false;
                }
            }
            if (c == '"') {
                out->type = JsonValue::Type::String;
                return ReadString(&out->string);
            }
            if (c == '-' || (c >= '0' && c <= '9')) {
                return ReadNumber(out);
            }
            if (c == 't') {
                if (!Literal("true"))
                    return false;
                out->type = JsonValue::Type::Bool;
                out->boolean = true;
                return true;
            }
            if (c == 'f') {
                if (!Literal("false"))
                    return false;
                out->type = JsonValue::Type::Bool;
                out->boolean = false;
                return true;
            }
            if (c == 'n') {
                if (!Literal("null"))
                    return false;
                out->type = JsonValue::Type::Null;
                return true;
            }
            return false;
        }

        const std::string& text_;
        size_t pos_ = 0;
    };

    const JsonValue* FindField(const JsonValue& object, const char* key)
    {
        if (object.type != JsonValue::Type::Object)
            return nullptr;
        const auto it = object.object.find(key);
        return it == object.object.end() ? nullptr : &it->second;
    }

    bool ReadIntField(const JsonValue& object, const char* key, bool required, int64_t* value, bool* present)
    {
        const JsonValue* field = FindField(object, key);
        if (!field) {
            if (required)
                return false;
            if (present)
                *present = false;
            return true;
        }
        if (field->type != JsonValue::Type::Number || !field->isInteger)
            return false;
        *value = field->integer;
        if (present)
            *present = true;
        return true;
    }

} // namespace

bool ParseCommand(const std::string& body, Command* command, std::string* error)
{
    const auto fail = [&](const char* message) {
        if (error)
            *error = message;
        return false;
    };
    if (!command)
        return false;
    *command = Command();
    if (error)
        error->clear();
    if (body.size() > 65536)
        return fail("command too large");
    JsonValue root;
    JsonReader reader(body);
    if (!reader.Parse(&root) || root.type != JsonValue::Type::Object)
        return fail("malformed JSON");

    int64_t seq = 0;
    if (!ReadIntField(root, "seq", true, &seq, nullptr))
        return fail("missing or invalid seq");
    command->seq = seq;
    command->hasSeq = true;
    const JsonValue* cmd = FindField(root, "cmd");
    if (!cmd || cmd->type != JsonValue::Type::String || cmd->string.empty())
        return fail("missing cmd");
    command->cmd = cmd->string;

    if (command->cmd == "target_cancel")
        return true;
    if (command->cmd != "target_arm")
        return fail("unknown command");

    const JsonValue* args = FindField(root, "args");
    if (!args || args->type != JsonValue::Type::Object)
        return fail("missing args");
    const JsonValue* kind = FindField(*args, "kind");
    if (!kind || kind->type != JsonValue::Type::String || (kind->string != "spell" && kind->string != "item"))
        return fail("kind must be spell or item");
    command->kind = kind->string;
    if (!ReadIntField(*args, "member", true, &seq, nullptr))
        return fail("missing or invalid member");
    command->member = static_cast<int>(seq);

    int64_t number = 0;
    bool present = false;
    if (!ReadIntField(*args, "list", false, &number, &present))
        return fail("invalid list");
    command->list = present ? static_cast<int>(number) : -1;
    present = false;
    if (!ReadIntField(*args, "level", false, &number, &present))
        return fail("invalid level");
    command->level = present ? static_cast<int>(number) : -1;

    const JsonValue* resref = FindField(*args, "resref");
    if (resref) {
        if (resref->type != JsonValue::Type::String)
            return fail("invalid resref");
        command->resref = resref->string;
    }
    present = false;
    if (!ReadIntField(*args, "slot", false, &number, &present))
        return fail("invalid slot");
    command->slot = present ? static_cast<int>(number) : -1;
    if (command->kind == "spell" && command->resref.empty())
        return fail("missing resref");
    if (command->kind == "item" && command->slot < 0)
        return fail("missing slot");
    return true;
}

std::string CommandReplyJson(bool ok, int64_t seq, const std::string& code, const std::string& message)
{
    if (ok)
        return "{\"ok\":true,\"seq\":" + std::to_string(seq) + "}";
    std::string out = "{\"ok\":false,\"seq\":" + std::to_string(seq) + ",\"code\":" + JsonString(code);
    if (!message.empty())
        out += ",\"message\":" + JsonString(message);
    return out + "}";
}

bool SequenceCache::Lookup(int64_t seq, int* statusOut, std::string* replyOut) const
{
    if (!have || seq != lastSeq)
        return false;
    if (statusOut)
        *statusOut = status;
    if (replyOut)
        *replyOut = reply;
    return true;
}

void SequenceCache::Record(int64_t seq, int statusCode, const std::string& replyBody)
{
    have = true;
    lastSeq = seq;
    status = statusCode;
    reply = replyBody;
}

void SequenceCache::Clear()
{
    have = false;
    lastSeq = 0;
    status = 200;
    reply.clear();
}

std::string GenerateToken()
{
    std::random_device device;
    static const char kHex[] = "0123456789abcdef";
    std::string token;
    token.reserve(32);
    // 16 bytes from two 32-bit draws each; random_device is seeded by the OS.
    for (int i = 0; i < 4; ++i) {
        const uint32_t value = device();
        for (int shift = 28; shift >= 0; shift -= 4)
            token += kHex[(value >> shift) & 0xF];
    }
    return token;
}

std::string ToJson(const Snapshot& snapshot)
{
    std::string party = "[";
    for (size_t i = 0; i < snapshot.party.size(); ++i) {
        const Member& m = snapshot.party[i];
        party += std::string(i ? ", " : "") + "{\"id\": " + Number(m.id)
            + ", \"present\": " + (m.present ? "true" : "false")
            + ", \"name\": " + JsonString(m.present ? m.name : std::string())
            + ", \"x\": " + Number(m.x) + ", \"y\": " + Number(m.y)
            + ", \"hp\": " + Number(m.hp) + ", \"max_hp\": " + Number(m.maxHp)
            + ", \"action\": " + Number(m.action) + ", \"modal\": " + Number(m.modal)
            + ", \"facing\": " + Number(m.facing) + ", \"morale\": " + Number(m.morale)
            + ", \"xp\": " + Number(m.xp) + ", \"gold\": " + Number(m.gold)
            + ", \"level\": " + Number(m.level)
            + ", \"skills\": " + List(m.skills)
            + ", \"inventory\": " + ItemsJson(m.inventory)
            + ", \"spells\": " + SpellsJson(m.spells) + "}";
    }
    party += "]";
    std::string enemies = "[";
    for (size_t i = 0; i < snapshot.enemies.size(); ++i) {
        const Enemy& e = snapshot.enemies[i];
        enemies += std::string(i ? ", " : "") + "{\"id\": " + Number(e.id)
            + ", \"name\": " + JsonString(e.name)
            + ", \"x\": " + Number(e.x) + ", \"y\": " + Number(e.y)
            + ", \"hp\": " + Number(e.hp) + ", \"max_hp\": " + Number(e.maxHp) + "}";
    }
    enemies += "]";
    const std::string doors = DoorsJson(snapshot.doors);
    const bool liveWorld = !snapshot.replay && snapshot.worldActive;
    return "{\"replay\": " + std::string(snapshot.replay ? "true" : "false")
        + ", \"ready\": " + (snapshot.ready ? "true" : "false")
        + ", \"has_game\": " + (snapshot.hasGame ? "true" : "false")
        + ", \"screen\": " + JsonString(snapshot.screen)
        + ", \"world_active\": " + (Bool(snapshot.worldActive) ? std::string("true") : std::string("false"))
        + ", \"area\": " + JsonString(snapshot.area)
        + ", \"explored\": " + Number(snapshot.exploredCount)
        + ", \"gold\": " + Number(snapshot.partyGold)
        + ", \"container\": " + Number(snapshot.container)
        + ", \"dialog_active\": " + Number(snapshot.dialogActive)
        + ", \"targeting\": " + (liveWorld ? TargetingJson(snapshot.targeting) : std::string("null"))
        + ", \"capabilities\": {\"targeting\": true, \"pad_udp\": true, \"writes\": []}"
        + ", \"party\": " + party
        + ", \"enemies\": " + enemies
        + ", \"doors\": " + doors
        + ", \"containers\": " + (liveWorld ? ContainersJson(snapshot.containers) : std::string("[]"))
        + ", \"journal\": " + JournalJson(snapshot.journal) + "}";
}

bool ParseHttpRequest(const std::string& head, HttpRequest* out)
{
    if (!out || head.find("\r\n\r\n") == std::string::npos)
        return false;
    *out = HttpRequest();
    const size_t lineEnd = head.find("\r\n");
    const std::string requestLine = lineEnd == std::string::npos ? head : head.substr(0, lineEnd);
    // METHOD SP TARGET SP VERSION
    const size_t sp1 = requestLine.find(' ');
    if (sp1 == std::string::npos || sp1 == 0)
        return false;
    const size_t sp2 = requestLine.find(' ', sp1 + 1);
    if (sp2 == std::string::npos || sp2 == sp1 + 1)
        return false;
    out->method = requestLine.substr(0, sp1);
    out->target = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);
    const std::string version = requestLine.substr(sp2 + 1);
    if (version.compare(0, 5, "HTTP/") != 0)
        return false;
    if (out->target.empty() || out->target[0] != '/')
        return false;
    const size_t question = out->target.find('?');
    if (question == std::string::npos) {
        out->path = out->target;
        out->query.clear();
    } else {
        out->path = out->target.substr(0, question);
        out->query = out->target.substr(question + 1);
    }
    out->token = QueryParam(out->query, "t");
    bool http11 = version == "HTTP/1.1";
    out->keepAlive = http11;
    // Headers.
    size_t pos = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
    while (pos < head.size()) {
        size_t next = head.find("\r\n", pos);
        if (next == std::string::npos)
            next = head.size();
        const std::string line = head.substr(pos, next - pos);
        pos = next + 2;
        if (line.empty())
            break;
        const size_t colon = line.find(':');
        if (colon == std::string::npos)
            continue;
        const std::string key = Lower(Trim(line.substr(0, colon)));
        const std::string value = Trim(line.substr(colon + 1));
        if (key == "x-companion-token" && !value.empty())
            out->token = value;
        else if (key == "content-length") {
            if (value.empty() || value.size() > 6)
                return false;
            size_t length = 0;
            for (const char c : value) {
                if (c < '0' || c > '9')
                    return false;
                length = length * 10 + static_cast<size_t>(c - '0');
            }
            if (length > 65536)
                return false;
            out->contentLength = length;
        } else if (key == "connection") {
            const std::string lower = Lower(value);
            if (lower == "close")
                out->keepAlive = false;
            else if (lower == "keep-alive")
                out->keepAlive = true;
        }
    }
    return true;
}

bool TokenMatches(const std::string& expected, const std::string& provided)
{
    if (expected.empty() || expected.size() != provided.size())
        return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < expected.size(); ++i)
        diff |= static_cast<unsigned char>(expected[i] ^ provided[i]);
    return diff == 0;
}

bool NormalizeAssetName(const std::string& raw, std::string* name)
{
    if (raw.empty() || raw.size() > 8)
        return false;
    std::string normalized;
    normalized.reserve(raw.size());
    for (const char ch : raw) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (!std::isalnum(c) && c != '_')
            return false;
        normalized += static_cast<char>(std::toupper(c));
    }
    if (name)
        *name = normalized;
    return true;
}

std::string BuildHttpResponse(int status, const char* contentType, const std::string& body, bool headOnly,
    const char* allow)
{
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + StatusText(status) + "\r\n";
    out += std::string("Content-Type: ") + (contentType ? contentType : "text/plain") + "\r\n";
    out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\n";
    out += "X-Content-Type-Options: nosniff\r\n";
    out += "Connection: close\r\n";
    if (status == 405)
        out += std::string("Allow: ") + (allow ? allow : "GET, HEAD") + "\r\n";
    out += "\r\n";
    if (!headOnly)
        out += body;
    return out;
}

std::string HandleCommandHttpRequest(const HttpRequest& request, const std::string& expectedToken,
    bool replayActive, const CommandSubmit& submit)
{
    if (request.method != "POST")
        return BuildHttpResponse(405, "application/json", "{\"error\": \"method not allowed\"}", false, "POST");
    if (!TokenMatches(expectedToken, request.token))
        return BuildHttpResponse(401, "application/json", "{\"error\": \"unauthorized\"}", false);
    if (replayActive)
        return BuildHttpResponse(503, "application/json", "{\"error\": \"replay active\"}", false);
    Command command;
    std::string error;
    if (!ParseCommand(request.body, &command, &error)) {
        const int64_t seq = command.hasSeq ? command.seq : 0;
        return BuildHttpResponse(400, "application/json", CommandReplyJson(false, seq, "bad_command", error), false);
    }
    if (!submit)
        return BuildHttpResponse(503, "application/json",
            CommandReplyJson(false, command.seq, "not_ready", "command handler unavailable"), false);
    const CommandReply reply = submit(request, command);
    return BuildHttpResponse(reply.status, "application/json", reply.body, false);
}

std::string HandleHttpRequest(const HttpRequest& request, const std::string& expectedToken,
    const std::string& snapshotJson, bool replayActive, const AssetLookup& assetLookup)
{
    const bool head = request.method == "HEAD";
    if (request.method != "GET" && !head)
        return BuildHttpResponse(405, "application/json", "{\"error\": \"method not allowed\"}", false);
    if (!TokenMatches(expectedToken, request.token))
        return BuildHttpResponse(401, "application/json", "{\"error\": \"unauthorized\"}", head);
    if (request.path == "/")
        return BuildHttpResponse(200, "text/html; charset=utf-8", WebAppHtml(), head);
    if (request.path == "/api/snapshot") {
        if (replayActive)
            return BuildHttpResponse(503, "application/json", "{\"error\": \"replay active\"}", head);
        return BuildHttpResponse(200, "application/json", snapshotJson.empty() ? std::string("{}") : snapshotJson, head);
    }
    if (request.path == "/api/asset") {
        if (replayActive)
            return BuildHttpResponse(503, "application/json", "{\"error\": \"replay active\"}", head);
        std::string name;
        if (!NormalizeAssetName(QueryParam(request.query, "name"), &name))
            return BuildHttpResponse(400, "application/json", "{\"error\": \"bad asset name\"}", head);
        const AssetResponse asset = assetLookup ? assetLookup(name) : AssetResponse();
        if (asset.status == 200)
            return BuildHttpResponse(200, "image/png", asset.png, head);
        const std::string error = asset.error.empty() ? "asset not found" : asset.error;
        return BuildHttpResponse(asset.status == 200 ? 404 : asset.status, "application/json",
            "{\"error\": " + JsonString(error) + "}", head);
    }
    return BuildHttpResponse(404, "application/json", "{\"error\": \"not found\"}", head);
}

const std::string& WebAppHtml() { return kWebApp; }

// ---- Server lifecycle ------------------------------------------------------

void SetSnapshotReader(SnapshotReader reader)
{
    std::lock_guard<std::mutex> lock(R().mutex);
    R().reader = reader;
}

void SetCommandHandler(CommandHandler handler)
{
    std::lock_guard<std::mutex> lock(R().mutex);
    R().commandHandler = handler;
}

void SetStateTicker(StateTicker ticker)
{
    std::lock_guard<std::mutex> lock(R().mutex);
    R().stateTicker = ticker;
}

bool ReadSnapshotTest(Snapshot* snapshot)
{
    SnapshotReader reader = nullptr;
    {
        std::lock_guard<std::mutex> lock(R().mutex);
        reader = R().reader;
    }
    if (!snapshot || !reader)
        return false;
    *snapshot = Snapshot();
    reader(snapshot);
    return true;
}

void SetAssetDecoder(AssetDecoder decoder)
{
    std::lock_guard<std::mutex> lock(R().mutex);
    R().assetDecoder = decoder;
}

bool DecodeAssetTest(const std::string& raw, std::vector<unsigned char>* png)
{
    std::string name;
    if (!png || !NormalizeAssetName(raw, &name))
        return false;
    AssetDecoder decoder = nullptr;
    {
        std::lock_guard<std::mutex> lock(R().mutex);
        decoder = R().assetDecoder;
    }
    if (!decoder)
        return false;
    png->clear();
    return decoder(name, png) && !png->empty();
}

void SetCacheDir(const std::string& dir)
{
    std::lock_guard<std::mutex> lock(R().mutex);
    R().cacheDir = dir;
}

std::string CacheDir()
{
    std::lock_guard<std::mutex> lock(R().mutex);
    return CacheDirOf(R());
}

void SetPort(int port)
{
    // 0 asks the OS for a free port (tests).
    if (port < 0 || port > 65535)
        return;
    Runtime& r = R();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.listening)
        r.port = port;
}

int Port()
{
    std::lock_guard<std::mutex> lock(R().mutex);
    return R().port;
}

void SetBind(BindAddress bind)
{
    Runtime& r = R();
    std::lock_guard<std::mutex> lock(r.mutex);
    if (!r.listening)
        r.bind = bind;
}

BindAddress GetBind()
{
    std::lock_guard<std::mutex> lock(R().mutex);
    return R().bind;
}

const std::string& Token()
{
    return R().token;
}

bool Enabled()
{
    std::lock_guard<std::mutex> lock(R().mutex);
    return R().enabled;
}

bool Listening()
{
    std::lock_guard<std::mutex> lock(R().mutex);
    return R().listening;
}

void SetEnabled(bool enabled)
{
    Runtime& r = R();
    if (!enabled) {
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            r.enabled = false;
            r.replay = true;
            r.snapshotJson.clear();
            CancelPendingAssetsLocked(r);
            CancelPendingCommandsLocked(r, 503, "not_ready", "companion stopped");
            r.sequenceCache.Clear();
        }
        r.stop.store(true);
        if (r.thread.joinable())
            r.thread.join();
        std::lock_guard<std::mutex> lock(r.mutex);
        r.listening = false;
        r.token.clear();
        r.havePump = false;
        return;
    }
    BindAddress bind = BindAddress::Loopback;
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        if (r.enabled)
            return;
        if (r.token.empty())
            r.token = GenerateToken();
        bind = r.bind;
        r.sequenceCache.Clear();
    }
    if (!StartServer(r)) {
        std::lock_guard<std::mutex> lock(r.mutex);
        std::fprintf(stderr, "iwd2r: companion: could not listen on %s:%d\n", bind == BindAddress::Lan ? "0.0.0.0" : "127.0.0.1", r.port);
        r.token.clear();
        return;
    }
    std::string host = "127.0.0.1";
    if (bind == BindAddress::Lan) {
        const std::string lan = net::LocalIpv4();
        host = lan.empty() ? std::string("0.0.0.0") : lan;
    }
    std::lock_guard<std::mutex> lock(r.mutex);
    r.enabled = true;
    r.replay = true;
    r.havePump = false;
    std::fprintf(stderr, "iwd2r: companion: http://%s:%d/?t=%s\n", host.c_str(), r.port, r.token.c_str());
}

void Pump()
{
    Runtime& r = R();
    SnapshotReader reader = nullptr;
    CommandHandler handler = nullptr;
    StateTicker ticker = nullptr;
    int port = kDefaultPort;
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        if (!r.enabled || !r.listening)
            return;
        reader = r.reader;
        handler = r.commandHandler;
        ticker = r.stateTicker;
        port = r.port;
    }
    (void)port;
    (void)handler;
    const bool replay = platform::replay::Active();
    if (ticker)
        ticker(replay);
    if (replay) {
        std::lock_guard<std::mutex> lock(r.mutex);
        r.replay = true;
        r.snapshotJson.clear();
        CancelPendingAssetsLocked(r);
        CancelPendingCommandsLocked(r, 503, "replay_active", "replay active");
        r.lastPump = std::chrono::steady_clock::now();
        r.havePump = true;
        return;
    }
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        r.replay = false;
    }
    // Asset requests wait for the main thread: decode them every pump, not
    // only on the snapshot's 250 ms cadence. At most one queued command
    // runs per pump, on the main thread.
    ProcessPendingAssets(r);
    ProcessPendingCommands(r);
    const auto now = std::chrono::steady_clock::now();
    if (r.havePump && now - r.lastPump < std::chrono::milliseconds(250))
        return;
    r.lastPump = now;
    r.havePump = true;
    Snapshot snapshot;
    snapshot.replay = false;
    if (reader)
        reader(&snapshot);
    const std::string json = ToJson(snapshot);
    std::lock_guard<std::mutex> lock(r.mutex);
    r.replay = false;
    r.snapshotJson = json;
}

void Shutdown()
{
    SetEnabled(false);
}

} // namespace platform::companion
