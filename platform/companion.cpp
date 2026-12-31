#include "platform/companion.h"

#include "platform/companion_net.h"
#include "platform/companion_pad.h"
#include "platform/companion_ui.h"
#include "platform/portraits.h"
#include "platform/replay.h"
#include "platform/ui_pack.h"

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
        AssetRequest request;
        bool done = false;
        bool ok = false;
        std::vector<unsigned char> png;
    };

    struct CommandJob {
        Command command;
        bool done = false;
        bool expired = false;
        bool started = false;
        CommandReply reply;
    };

    struct Runtime {
        std::mutex mutex;
        // Guarded by mutex: what the server thread serves.
        std::string snapshotJson;
        bool replay = true;
        bool listening = false;
        // Guarded by mutex: whether snapshotJson carries a real SampleWorld
        // copy (so a transition to/from the loading state publishes at once).
        bool publishedHaveSample = false;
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
        int commandTimeoutMs = 5000;
        std::string cacheDir;
        // Guarded by mutex for reads, written by the main thread.
        bool enabled = false;

        std::thread thread;
        std::atomic<bool> stop { false };
        // Guarded by sampleMutex: the Snapshot the AI thread last read
        // (SampleWorld); haveSample is false from ForgetWorld to the next one.
        // sampleEpoch changes on every ForgetWorld, so a SampleWorld (or a
        // Pump) that started before it cannot store its stale copy afterwards.
        std::mutex sampleMutex;
        Snapshot sample;
        bool haveSample = false;
        uint64_t sampleEpoch = 0;
        std::chrono::steady_clock::time_point lastSample {};

        // Main thread only.
        std::chrono::steady_clock::time_point lastPump {};
        bool havePump = false;
        // Map re-encode throttle (P1-7): the HTTP map path reuses the last
        // PNG for the same area for at most 2 s while walking.
        bool haveLastMap = false;
        std::string lastMapName;
        std::vector<unsigned char> lastMapPng;
        std::chrono::steady_clock::time_point lastMapTime {};
        // Damage pulse diff (P1-8): the combat log lines last seen.
        std::vector<std::string> lastCombatLog;
        bool haveCombatLog = false;
    };

    Runtime& R()
    {
        static Runtime runtime;
        return runtime;
    }

    bool Running(Runtime& r)
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        return r.enabled && r.listening;
    }

    // Drops the sampled Snapshot and invalidates any CopyInFlight SampleWorld
    // or Pump publish (the N1 race: a load or shutdown ForgetWorld must not be
    // undone by a SampleWorld that passed the Running/replay check earlier).
    void ClearSample(Runtime& r)
    {
        std::lock_guard<std::mutex> lock(r.sampleMutex);
        r.haveSample = false;
        ++r.sampleEpoch;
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
                + ", \"icon\": " + JsonString(item.icon)
                + ", \"weight\": " + Number(item.weight)
                + ", \"value\": " + Number(item.value)
                + ", \"charges\": " + Number(item.charges)
                + ", \"item_type\": " + JsonString(item.itemType)
                + ", \"item_type_id\": " + Number(item.itemTypeId)
                + ", \"equipped\": " + (item.equipped ? "true" : "false") + "}";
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
                + ", \"targeted\": " + (spell.targeted ? "true" : "false")
                + ", \"desc\": " + JsonString(spell.desc) + "}";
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
                + ", \"text\": " + JsonString(entry.text)
                + ", \"type_label\": " + JsonString(entry.typeLabel.empty() ? JournalTypeLabel(entry.type) : entry.typeLabel)
                + ", \"time_label\": " + JsonString(entry.timeLabel.empty() ? JournalTimeLabel(entry.time) : entry.timeLabel) + "}";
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

    bool LooksLikeDamage(const std::string& line)
    {
        std::string lower;
        lower.reserve(line.size());
        for (const char ch : line)
            lower += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return lower.find("damage") != std::string::npos
            || lower.find("took") != std::string::npos
            || lower.find("crit") != std::string::npos;
    }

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
            const std::string& key = jobEntry.first;
            const std::shared_ptr<AssetJob>& job = jobEntry.second;
            std::vector<unsigned char> png;
            bool hdUsed = false;
            bool ok = false;
            const auto now = std::chrono::steady_clock::now();
            bool decoded = false;
            const bool map = job->request.type == "map";
            if (map && r.haveLastMap && !r.lastMapPng.empty()
                && now - r.lastMapTime < std::chrono::milliseconds(2000)
                && (job->request.name.empty() || job->request.name == r.lastMapName)) {
                // Walking changes the explored hash every step: do not burn
                // the main thread re-encoding the whole map at 4x more often
                // than every 2 s for the same area.
                png = r.lastMapPng;
                ok = true;
            } else {
                decoded = true;
                ok = decoder(job->request, &png, &hdUsed) && !png.empty();
            }
            // The area map carries live fog of war: never write it to the
            // disk cache, which is keyed only by resource name. The decoder
            // keeps its own black-mask/final-PNG cache.
            if (ok && map && decoded) {
                r.haveLastMap = true;
                r.lastMapName = job->request.name;
                r.lastMapPng = png;
                r.lastMapTime = std::chrono::steady_clock::now();
            } else if (ok && !map) {
                // Key on the actual HD outcome (P2-9): a 1x CRC fallback must
                // not be stamped _hd.
                const std::string actualKey = AssetCacheKey(job->request, hdUsed);
                if (WriteFileBytes(CachePath(dir, actualKey), png))
                    EvictAssetCache(dir, kAssetCacheMaxBytes, kAssetCacheMaxFiles);
            }
            {
                std::lock_guard<std::mutex> lock(r.mutex);
                job->ok = ok;
                job->png = ok ? std::move(png) : std::vector<unsigned char>();
                job->done = true;
                const auto it = r.pendingAssets.find(key);
                if (it != r.pendingAssets.end() && it->second == job)
                    r.pendingAssets.erase(it);
            }
            r.assetCv.notify_all();
        }
    }

    // Runs at most one queued command on the main thread. The server thread
    // is waiting on commandCv until this fills in the reply. Jobs whose reply
    // timed out (P2-6) are marked expired and dropped without executing.
    void ProcessPendingCommands(Runtime& r)
    {
        std::shared_ptr<CommandJob> job;
        CommandHandler handler = nullptr;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            handler = r.commandHandler;
            while (!r.pendingCommands.empty()) {
                std::shared_ptr<CommandJob> candidate = r.pendingCommands.front();
                r.pendingCommands.pop_front();
                if (candidate->expired) {
                    if (!candidate->done) {
                        candidate->done = true;
                        candidate->reply.status = 503;
                        candidate->reply.body = CommandReplyJson(false, candidate->command.seq, "not_ready", "command not answered");
                    }
                    r.commandCv.notify_all();
                    continue;
                }
                candidate->started = true;
                job = candidate;
                break;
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

    // Whether the HD pack would supply finer art for this request (the same
    // test the decoder makes): part of the cache key so 1x and 4x never mix.
    bool AssetIsHd(const AssetRequest& request)
    {
        if (request.type == "mos" || request.type == "map") {
            return platform::ui_pack::Available()
                && platform::ui_pack::Has(platform::ui_pack::Kind::Mosaic, request.name);
        }
        if (request.type == "bam")
            return platform::ui_pack::Available() && platform::ui_pack::Has(platform::ui_pack::Kind::Cell, request.name);
        if (request.type == "bmp") {
            if (!platform::portraits::Available())
                return false;
            return platform::portraits::Has(request.name)
                || platform::portraits::Has(request.name.size() + 2 <= 8 ? request.name + "_L" : request.name)
                || platform::portraits::Has(request.name.size() + 2 <= 8 ? request.name + "_S" : request.name);
        }
        return false;
    }

    AssetResponse ResolveAsset(Runtime& r, const AssetRequest& request)
    {
        std::string dir;
        AssetDecoder decoder = nullptr;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            dir = CacheDirOf(r);
            decoder = r.assetDecoder;
        }
        const bool predictedHd = AssetIsHd(request);
        const std::string key = AssetCacheKey(request, predictedHd);
        std::string cached;
        // Map PNGs are live (fog of war changes while the party walks): never
        // read a stale per-area file from disk; the decoder answers from its
        // live mask and in-memory latest result cache.
        if (request.type != "map") {
            if (ReadFileBytes(CachePath(dir, key), &cached))
                return { 200, cached, "" };
            // A decoder can fall back to 1x even when the HD pack has the
            // resource (CRC mismatch): that outcome was cached without _hd.
            if (predictedHd) {
                const std::string plainKey = AssetCacheKey(request, false);
                if (plainKey != key && ReadFileBytes(CachePath(dir, plainKey), &cached))
                    return { 200, cached, "" };
            }
        }
        if (!decoder)
            return { 503, "", "asset decoder unavailable" };

        std::shared_ptr<AssetJob> job;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            // Loading (no fresh SampleWorld yet, or after ForgetWorld): never
            // queue a decode the main thread will not run; answer cleanly at
            // once instead of holding the client for 5 s.
            if (!r.publishedHaveSample)
                return { 503, "", "asset not ready" };
            const auto it = r.pendingAssets.find(key);
            if (it == r.pendingAssets.end()) {
                job = std::make_shared<AssetJob>();
                job->request = request;
                r.pendingAssets.emplace(key, job);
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

    // ---- Server thread ----------------------------------------------------

    // Sends one parsed command to the main thread and waits for its reply.
    CommandReply SubmitCommand(Runtime& r, const Command& command)
    {
        SequenceKey key;
        key.boot = command.boot;
        key.seq = command.seq;
        key.cmd = command.cmd;
        key.argsHash = CommandArgsHash(command);
        if (command.hasSeq) {
            std::lock_guard<std::mutex> lock(r.mutex);
            int status = 200;
            std::string cached;
            if (r.sequenceCache.Lookup(key, &status, &cached)) {
                CommandReply reply;
                reply.status = status;
                reply.body = cached;
                return reply;
            }
        }
        std::shared_ptr<CommandJob> job = std::make_shared<CommandJob>();
        job->command = command;
        int timeoutMs = 5000;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            timeoutMs = r.commandTimeoutMs;
            r.pendingCommands.push_back(job);
        }
        if (timeoutMs < 1)
            timeoutMs = 1;
        {
            std::unique_lock<std::mutex> lock(r.mutex);
            r.commandCv.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
                return job->done || r.stop.load() || !r.enabled;
            });
            bool timedOut = false;
            if (!job->done) {
                // P2-6: cancel a job the main thread has not started so it is
                // dropped in ProcessPendingCommands instead of executing
                // silently after the caller was told 503.
                timedOut = true;
                if (!job->started)
                    job->expired = true;
                job->done = true;
                job->reply.status = 503;
                job->reply.body = CommandReplyJson(false, command.seq, "not_ready", "command not answered");
            }
            if (command.hasSeq && !timedOut)
                r.sequenceCache.Record(key, job->reply.status, job->reply.body);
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
            std::string token;
            {
                std::lock_guard<std::mutex> lock(r.mutex);
                token = r.token;
            }
            // Token first: an unauthenticated request never has its body read
            // and never learns the method rules (405 before 401 is gone).
            if (!TokenMatches(token, request.token)) {
                response = BuildHttpResponse(401, "application/json", "{\"error\": \"unauthorized\"}",
                    request.method == "HEAD");
            } else if (request.contentLength > 0
                && body.size() < request.contentLength
                && !net::ReadMore(client, request.contentLength - body.size(), &body)) {
                net::SendAll(client, BuildHttpResponse(400, "application/json", "{\"error\":\"bad request\"}", false));
                net::CloseClient(client);
                return;
            } else {
                if (body.size() > request.contentLength)
                    body.resize(request.contentLength);
                request.body = body;
                std::string snapshot;
                bool replay = true;
                {
                    std::lock_guard<std::mutex> lock(r.mutex);
                    snapshot = r.snapshotJson;
                    replay = r.replay;
                }
                if (request.path == "/api/command") {
                    const CommandSubmit submit = [&r](const HttpRequest&, const Command& command) {
                        return SubmitCommand(r, command);
                    };
                    response = HandleCommandHttpRequest(request, token, replay, submit);
                } else {
                    const AssetLookup assets = [&r](const AssetRequest& asset) { return ResolveAsset(r, asset); };
                    response = HandleHttpRequest(request, token, snapshot, replay, assets);
                }
            }
        }
        net::SendAll(client, response);
        net::CloseClient(client);
    }

    void ServerMain(Runtime& r, net::Listener listener)
    {
        // Small bounded worker pool (P1-6): a stalled connection occupies at
        // most one worker for its 1 s read deadline and cannot stall
        // /api/snapshot, the accept loop or SetEnabled(false)'s join.
        constexpr size_t kWorkers = 4;
        struct WorkerPool {
            std::mutex mutex;
            std::condition_variable cv;
            std::deque<net::Handle> clients;
            bool stopping = false;
        } pool;
        std::vector<std::thread> workers;
        workers.reserve(kWorkers);
        for (size_t i = 0; i < kWorkers; ++i) {
            workers.emplace_back([&r, &pool] {
                for (;;) {
                    net::Handle client = net::kInvalid;
                    {
                        std::unique_lock<std::mutex> lock(pool.mutex);
                        pool.cv.wait(lock, [&pool] { return pool.stopping || !pool.clients.empty(); });
                        if (pool.clients.empty()) {
                            if (pool.stopping)
                                return;
                            continue;
                        }
                        client = pool.clients.front();
                        pool.clients.pop_front();
                    }
                    ServeConnection(r, client);
                }
            });
        }
        while (!r.stop.load()) {
            const net::Handle client = listener.accept(100);
            if (client != net::kInvalid) {
                {
                    std::lock_guard<std::mutex> lock(pool.mutex);
                    pool.clients.push_back(client);
                }
                pool.cv.notify_one();
            }
        }
        listener.Close();
        {
            std::lock_guard<std::mutex> lock(pool.mutex);
            pool.stopping = true;
            for (const net::Handle pending : pool.clients)
                net::CloseClient(pending);
            pool.clients.clear();
        }
        pool.cv.notify_all();
        for (std::thread& worker : workers) {
            if (worker.joinable())
                worker.join();
        }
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
    const JsonValue* boot = FindField(root, "boot");
    if (boot) {
        if (boot->type != JsonValue::Type::String)
            return fail("invalid boot");
        command->boot = boot->string;
    }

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

bool SequenceKey::operator==(const SequenceKey& other) const
{
    return boot == other.boot && seq == other.seq && cmd == other.cmd && argsHash == other.argsHash;
}

std::string CommandArgsHash(const Command& command)
{
    // FNV-1a 64-bit over the canonical argument tuple.
    uint64_t hash = 1469598103934665603ull;
    auto mixByte = [&hash](unsigned char value) {
        hash ^= value;
        hash *= 1099511628211ull;
    };
    auto mixString = [&](const std::string& text) {
        for (const char ch : text)
            mixByte(static_cast<unsigned char>(ch));
        mixByte(0xFFu);
    };
    auto mixInt = [&](long long value) {
        const std::string text = std::to_string(value);
        mixString(text);
    };
    mixString(command.kind);
    mixString(command.resref);
    mixInt(command.member);
    mixInt(command.list);
    mixInt(command.level);
    mixInt(command.slot);
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(16);
    for (int shift = 60; shift >= 0; shift -= 4)
        out += kHex[(hash >> shift) & 0xF];
    return out;
}

bool SequenceCache::Lookup(const SequenceKey& lookupKey, int* statusOut, std::string* replyOut,
    std::chrono::steady_clock::time_point now) const
{
    if (!have || !(key == lookupKey))
        return false;
    if (now - recordedAt > std::chrono::milliseconds(kExpireMs))
        return false;
    if (statusOut)
        *statusOut = status;
    if (replyOut)
        *replyOut = reply;
    return true;
}

void SequenceCache::Record(const SequenceKey& recordKey, int statusCode, const std::string& replyBody,
    std::chrono::steady_clock::time_point now)
{
    have = true;
    key = recordKey;
    status = statusCode;
    reply = replyBody;
    recordedAt = now;
}

void SequenceCache::Clear()
{
    have = false;
    key = SequenceKey();
    status = 200;
    reply.clear();
    recordedAt = std::chrono::steady_clock::time_point();
}

int EvictAssetCache(const std::string& dir, size_t maxBytes, size_t maxFiles)
{
    namespace fs = std::filesystem;
    if (dir.empty())
        return 0;
    struct Entry {
        fs::path path;
        uintmax_t size = 0;
        fs::file_time_type mtime {};
    };
    std::vector<Entry> entries;
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    if (ec)
        return 0;
    const fs::directory_iterator end;
    for (; it != end; it.increment(ec)) {
        if (ec)
            break;
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc) || entryEc)
            continue;
        if (it->path().extension() != ".png")
            continue;
        Entry entry;
        entry.path = it->path();
        entry.size = it->file_size(entryEc);
        if (entryEc)
            continue;
        entry.mtime = it->last_write_time(entryEc);
        if (entryEc)
            continue;
        entries.push_back(std::move(entry));
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        if (a.mtime != b.mtime)
            return a.mtime < b.mtime;
        return a.path < b.path;
    });
    size_t total = 0;
    for (const Entry& entry : entries)
        total += static_cast<size_t>(entry.size);
    size_t removed = 0;
    for (const Entry& entry : entries) {
        if (entries.size() - removed <= maxFiles && total <= maxBytes)
            break;
        std::error_code removeEc;
        fs::remove(entry.path, removeEc);
        if (!removeEc) {
            ++removed;
            total = total >= static_cast<size_t>(entry.size) ? total - static_cast<size_t>(entry.size) : 0;
        }
    }
    return static_cast<int>(removed);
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

std::string EffectsJson(const std::vector<Effect>& effects)
{
    std::string out = "[";
    for (size_t i = 0; i < effects.size(); ++i) {
        const Effect& e = effects[i];
        out += std::string(i ? ", " : "") + "{\"icon\": " + JsonString(e.icon)
            + ", \"name\": " + JsonString(e.name)
            + ", \"frame\": " + Number(e.frame) + "}";
    }
    return out + "]";
}

std::string SkillsJson(const std::vector<Skill>& skills)
{
    std::string out = "[";
    for (size_t i = 0; i < skills.size(); ++i) {
        const Skill& skill = skills[i];
        out += std::string(i ? ", " : "") + "{\"name\": " + JsonString(skill.name)
            + ", \"value\": " + Number(skill.value) + "}";
    }
    return out + "]";
}

std::string StringListJson(const std::vector<std::string>& values)
{
    std::string out = "[";
    for (size_t i = 0; i < values.size(); ++i)
        out += std::string(i ? ", " : "") + JsonString(values[i]);
    return out + "]";
}

std::string JournalTypeLabel(int type)
{
    switch (type) {
    case 0:
        return "Entry";
    case 1:
        return "Quest";
    case 2:
        return "Quest Complete";
    case 4:
        return "User";
    default:
        return "Entry";
    }
}

std::string JournalTimeLabel(int time)
{
    // Same clock the snapshot's game_time uses (CTimerWorld::TIMESCALE_*).
    if (time <= 0)
        return "Day 1, 00:00";
    const int msecPerDay = 108000;
    const int msecPerHour = 4500;
    const int day = time / msecPerDay + 1;
    const int hour = (time % msecPerDay) / msecPerHour;
    std::string hourText = hour < 10 ? "0" + std::to_string(hour) : std::to_string(hour);
    return "Day " + std::to_string(day) + ", " + hourText + ":00";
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
            + ", \"portrait\": " + JsonString(m.portrait)
            + ", \"class_name\": " + JsonString(m.className)
            + ", \"race_name\": " + JsonString(m.raceName)
            + ", \"ac\": " + Number(m.ac) + ", \"bab\": " + Number(m.bab)
            + ", \"saves\": {\"fort\": " + Number(m.saveFort) + ", \"ref\": " + Number(m.saveRef)
            + ", \"will\": " + Number(m.saveWill) + "}"
            + ", \"abilities\": {\"str\": " + Number(m.abilities[0]) + ", \"dex\": " + Number(m.abilities[1])
            + ", \"con\": " + Number(m.abilities[2]) + ", \"int\": " + Number(m.abilities[3])
            + ", \"wis\": " + Number(m.abilities[4]) + ", \"cha\": " + Number(m.abilities[5]) + "}"
            + ", \"encumbrance\": {\"weight\": " + Number(m.weight) + ", \"max\": " + Number(m.maxWeight) + "}"
            + ", \"effects\": " + EffectsJson(m.effects)
            + ", \"skills\": " + List(m.skills)
            + ", \"skills_named\": " + SkillsJson(m.skillsNamed)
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
    const bool assetsHd = platform::ui_pack::Available();
    return "{\"replay\": " + std::string(snapshot.replay ? "true" : "false")
        + ", \"loading\": " + (snapshot.loading ? "true" : "false")
        + ", \"ready\": " + (snapshot.ready ? "true" : "false")
        + ", \"has_game\": " + (snapshot.hasGame ? "true" : "false")
        + ", \"screen\": " + JsonString(snapshot.screen)
        + ", \"world_active\": " + (Bool(snapshot.worldActive) ? std::string("true") : std::string("false"))
        + ", \"area\": " + JsonString(snapshot.area)
        + ", \"area_name\": " + JsonString(snapshot.areaName)
        + ", \"explored\": " + Number(snapshot.exploredCount)
        + ", \"gold\": " + Number(snapshot.partyGold)
        + ", \"container\": " + Number(snapshot.container)
        + ", \"dialog_active\": " + Number(snapshot.dialogActive)
        + ", \"paused\": " + (snapshot.paused ? "true" : "false")
        + ", \"party_ai\": " + (snapshot.partyAi ? "true" : "false")
        + ", \"chapter\": " + Number(snapshot.chapter)
        + ", \"game_time\": {\"hour\": " + Number(snapshot.gameHour) + ", \"day\": " + Number(snapshot.gameDay)
        + ", \"phase\": " + JsonString(snapshot.gamePhase)
        + ", \"weather\": " + JsonString(snapshot.weather) + "}"
        + ", \"map_size\": {\"w\": " + Number(snapshot.mapWidth) + ", \"h\": " + Number(snapshot.mapHeight) + "}"
        + ", \"combat_log\": " + StringListJson(snapshot.combatLog)
        + ", \"targeting\": " + (liveWorld ? TargetingJson(snapshot.targeting) : std::string("null"))
        + ", \"capabilities\": {\"targeting\": true, \"pad_udp\": true, \"writes\": []"
        + ", \"assets_mos\": true, \"assets_map\": true, \"assets_hd\": " + (assetsHd ? "true" : "false") + "}"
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

namespace {

    bool ParseNonNegativeInt(const std::string& text, int* value)
    {
        if (text.empty() || text.size() > 9)
            return false;
        int parsed = 0;
        for (const char c : text) {
            if (c < '0' || c > '9')
                return false;
            parsed = parsed * 10 + (c - '0');
        }
        if (value)
            *value = parsed;
        return true;
    }

}

bool ParseAssetRequest(const std::string& query, AssetRequest* request, std::string* error)
{
    const auto fail = [&](const char* message) {
        if (error)
            *error = message;
        return false;
    };
    if (!request)
        return false;
    *request = AssetRequest();
    if (error)
        error->clear();
    request->type = Lower(Trim(QueryParam(query, "type")));
    if (request->type.empty())
        request->type = "bam";
    if (request->type != "bam" && request->type != "mos" && request->type != "bmp" && request->type != "map")
        return fail("unknown asset type");
    const std::string rawName = QueryParam(query, "name");
    if (request->type == "map" && rawName.empty()) {
        request->name.clear();
    } else {
        if (!NormalizeAssetName(rawName, &request->name))
            return fail("bad asset name");
    }
    const std::string frame = Trim(QueryParam(query, "frame"));
    if (!frame.empty()) {
        if (!ParseNonNegativeInt(frame, &request->frame) || request->frame > 100000)
            return fail("bad frame");
    }
    const std::string crop = QueryParam(query, "crop");
    if (!crop.empty()) {
        int parts[4] = {};
        size_t pos = 0;
        for (int i = 0; i < 4; ++i) {
            const size_t comma = crop.find(',', pos);
            if ((i < 3) != (comma != std::string::npos))
                return fail("bad crop");
            const std::string part = i < 3 ? crop.substr(pos, comma - pos) : crop.substr(pos);
            if (!ParseNonNegativeInt(part, &parts[i]))
                return fail("bad crop");
            pos = comma == std::string::npos ? crop.size() : comma + 1;
        }
        if (parts[2] <= 0 || parts[3] <= 0)
            return fail("bad crop");
        if (static_cast<long long>(parts[0]) + parts[2] > 8192
            || static_cast<long long>(parts[1]) + parts[3] > 8192)
            return fail("bad crop");
        request->hasCrop = true;
        request->cropX = parts[0];
        request->cropY = parts[1];
        request->cropW = parts[2];
        request->cropH = parts[3];
    }
    request->mask = Lower(Trim(QueryParam(query, "mask")));
    if (!request->mask.empty() && request->mask != "oval" && request->mask != "circle")
        return fail("bad mask");
    const std::string version = Trim(QueryParam(query, "v"));
    if (!version.empty()) {
        if (!ParseNonNegativeInt(version, &request->version))
            return fail("bad version");
    }
    return true;
}

std::string AssetCacheKey(const AssetRequest& request, bool hd)
{
    // Encoder version prefix: bump whenever the encoded PNG bytes for the same
    // request change, so stale companion-cache files on disk are never served.
    // v2: RGBA scanlines written in R, G, B, A order (v1 wrote A, R, G, B).
    const std::string version = "v3_";
    const std::string type = request.type.empty() ? std::string("bam") : request.type;
    if (type == "bam" && request.frame == 0 && !request.hasCrop && request.mask.empty() && !hd)
        return version + request.name;
    std::string key = version + (request.name.empty() ? std::string("MAP") : request.name);
    key += "_" + type;
    if (type == "bam" && request.frame != 0)
        key += "_f" + std::to_string(request.frame);
    if (request.hasCrop)
        key += "_c" + std::to_string(request.cropX) + "-" + std::to_string(request.cropY) + "-"
            + std::to_string(request.cropW) + "-" + std::to_string(request.cropH);
    if (!request.mask.empty())
        key += "_m" + request.mask;
    if (type == "map")
        key += "_v" + std::to_string(request.version);
    if (hd)
        key += "_hd";
    return key;
}

std::string BuildHttpResponse(int status, const char* contentType, const std::string& body, bool headOnly,
    const char* allow, const char* cacheControl)
{
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + StatusText(status) + "\r\n";
    out += std::string("Content-Type: ") + (contentType ? contentType : "text/plain") + "\r\n";
    out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    out += std::string("Cache-Control: ") + (cacheControl && *cacheControl ? cacheControl : "no-store") + "\r\n";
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
    // Token first: a missing/wrong token always answers 401, never 405.
    if (!TokenMatches(expectedToken, request.token))
        return BuildHttpResponse(401, "application/json", "{\"error\": \"unauthorized\"}", false);
    if (request.method != "POST")
        return BuildHttpResponse(405, "application/json", "{\"error\": \"method not allowed\"}", false, "POST");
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
    // Token first: a missing/wrong token always answers 401, never 405.
    if (!TokenMatches(expectedToken, request.token))
        return BuildHttpResponse(401, "application/json", "{\"error\": \"unauthorized\"}", head);
    if (request.method != "GET" && !head)
        return BuildHttpResponse(405, "application/json", "{\"error\": \"method not allowed\"}", false);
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
        AssetRequest assetRequest;
        std::string parseError;
        if (!ParseAssetRequest(request.query, &assetRequest, &parseError))
            return BuildHttpResponse(400, "application/json",
                "{\"error\": " + JsonString(parseError.empty() ? "bad asset request" : parseError) + "}", head);
        const AssetResponse asset = assetLookup ? assetLookup(assetRequest) : AssetResponse();
        if (asset.status == 200) {
            // Static chrome/icons can be cached hard by the WebView; the map
            // carries live Fog-of-War and must always be revalidated/fetched.
            const char* cacheControl = assetRequest.type == "map" ? "no-store" : "public, max-age=3600";
            return BuildHttpResponse(200, "image/png", asset.png, head, "GET, HEAD", cacheControl);
        }
        const std::string error = asset.error.empty() ? "asset not found" : asset.error;
        return BuildHttpResponse(asset.status == 200 ? 404 : asset.status, "application/json",
            "{\"error\": " + JsonString(error) + "}", head);
    }
    return BuildHttpResponse(404, "application/json", "{\"error\": \"not found\"}", head);
}

// ---- Server lifecycle ------------------------------------------------------

SnapshotReader SetSnapshotReader(SnapshotReader reader)
{
    Runtime& r = R();
    std::lock_guard<std::mutex> lock(r.mutex);
    SnapshotReader previous = r.reader;
    r.reader = reader;
    return previous;
}

CommandHandler SetCommandHandler(CommandHandler handler)
{
    Runtime& r = R();
    std::lock_guard<std::mutex> lock(r.mutex);
    CommandHandler previous = r.commandHandler;
    r.commandHandler = handler;
    return previous;
}

void SetCommandTimeoutMsForTest(int timeoutMs)
{
    Runtime& r = R();
    std::lock_guard<std::mutex> lock(r.mutex);
    r.commandTimeoutMs = (timeoutMs >= 1 && timeoutMs <= 60000) ? timeoutMs : 5000;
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

AssetDecoder SetAssetDecoder(AssetDecoder decoder)
{
    Runtime& r = R();
    std::lock_guard<std::mutex> lock(r.mutex);
    AssetDecoder previous = r.assetDecoder;
    r.assetDecoder = decoder;
    return previous;
}

bool DecodeAssetRequestTest(const AssetRequest& request, std::vector<unsigned char>* png)
{
    if (!png)
        return false;
    AssetDecoder decoder = nullptr;
    {
        std::lock_guard<std::mutex> lock(R().mutex);
        decoder = R().assetDecoder;
    }
    if (!decoder)
        return false;
    png->clear();
    bool hdUsed = false;
    return decoder(request, png, &hdUsed) && !png->empty();
}

bool DecodeAssetTest(const std::string& raw, std::vector<unsigned char>* png)
{
    std::string name;
    if (!png || !NormalizeAssetName(raw, &name))
        return false;
    AssetRequest request;
    request.name = name;
    return DecodeAssetRequestTest(request, png);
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
            r.publishedHaveSample = false;
            CancelPendingAssetsLocked(r);
            CancelPendingCommandsLocked(r, 503, "not_ready", "companion stopped");
            r.sequenceCache.Clear();
        }
        r.haveLastMap = false;
        r.lastMapName.clear();
        r.lastMapPng.clear();
        r.haveCombatLog = false;
        r.lastCombatLog.clear();
        // Unconditional: a SampleWorld already past its Running check must not
        // leave a sample behind for the next enable (N1).
        ClearSample(r);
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
    ClearSample(r);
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
    r.haveLastMap = false;
    r.lastMapName.clear();
    r.lastMapPng.clear();
    r.haveCombatLog = false;
    r.lastCombatLog.clear();
    std::lock_guard<std::mutex> lock(r.mutex);
    r.enabled = true;
    r.replay = true;
    r.havePump = false;
    r.publishedHaveSample = false;
    std::fprintf(stderr, "iwd2r: companion: http://%s:%d/?t=%s\n", host.c_str(), r.port, r.token.c_str());
}

void SampleWorld()
{
    Runtime& r = R();
    if (!Running(r) || platform::replay::Active())
        return;
    SnapshotReader reader = nullptr;
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        reader = r.reader;
    }
    if (!reader)
        return;
    const auto now = std::chrono::steady_clock::now();
    uint64_t epoch = 0;
    {
        std::lock_guard<std::mutex> lock(r.sampleMutex);
        if (r.haveSample && now - r.lastSample < std::chrono::milliseconds(250))
            return;
        epoch = r.sampleEpoch;
    }
    // The AI thread's own read: no sampleMutex is held here.
    Snapshot snapshot;
    reader(&snapshot);
    // Re-check before storing (N1): ForgetWorld or SetEnabled(false) may have
    // run during the read; their sampleEpoch bump makes this copy stale.
    if (!Running(r) || platform::replay::Active())
        return;
    std::lock_guard<std::mutex> lock(r.sampleMutex);
    if (r.sampleEpoch != epoch)
        return;
    snapshot.replay = false;
    snapshot.loading = false;
    r.sample = std::move(snapshot);
    r.haveSample = true;
    r.lastSample = std::chrono::steady_clock::now();
}

void ForgetWorld()
{
    Runtime& r = R();
    ClearSample(r);
    // Stop serving the pre-load snapshot at once; the next Pump publishes the
    // loading state. Asset requests also see the loading state immediately.
    std::lock_guard<std::mutex> lock(r.mutex);
    r.publishedHaveSample = false;
    r.snapshotJson.clear();
}

void Pump()
{
    Runtime& r = R();
    CommandHandler handler = nullptr;
    StateTicker ticker = nullptr;
    int port = kDefaultPort;
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        if (!r.enabled || !r.listening)
            return;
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
        ForgetWorld();
        std::lock_guard<std::mutex> lock(r.mutex);
        r.replay = true;
        r.snapshotJson.clear();
        r.publishedHaveSample = false;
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
    Snapshot snapshot;
    bool haveSample = false;
    uint64_t epoch = 0;
    {
        std::lock_guard<std::mutex> lock(r.sampleMutex);
        haveSample = r.haveSample;
        epoch = r.sampleEpoch;
        if (haveSample)
            snapshot = r.sample;
    }
    // P1-7: asset decode runs on the main thread only after a fresh sample
    // exists (not while loading, replay or before the first SampleWorld).
    // During loading pending requests fail fast instead of waiting 5 s. At
    // most one queued command runs per pump.
    if (haveSample) {
        ProcessPendingAssets(r);
    } else {
        std::lock_guard<std::mutex> lock(r.mutex);
        CancelPendingAssetsLocked(r);
    }
    ProcessPendingCommands(r);
    if (haveSample) {
        const std::vector<std::string>& log = snapshot.combatLog;
        if (r.haveCombatLog) {
            bool hurt = false;
            for (const std::string& line : log) {
                bool seen = false;
                for (const std::string& previous : r.lastCombatLog) {
                    if (previous == line) {
                        seen = true;
                        break;
                    }
                }
                if (!seen && LooksLikeDamage(line))
                    hurt = true;
            }
            if (hurt)
                platform::companion_pad::EmitPulse(200, 0, 20);
        }
        r.lastCombatLog = log;
        r.haveCombatLog = true;
    } else {
        r.lastCombatLog.clear();
        r.haveCombatLog = false;
    }
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        // Steady state publishes on the 250 ms cadence; a transition to or
        // from the loading state (ForgetWorld, first sample) publishes now.
        if (r.havePump && now - r.lastPump < std::chrono::milliseconds(250)
            && r.publishedHaveSample == haveSample && !r.snapshotJson.empty())
            return;
        r.lastPump = now;
        r.havePump = true;
    }
    if (haveSample) {
        snapshot.loading = false;
    } else {
        snapshot = Snapshot();
        snapshot.loading = true;
    }
    snapshot.replay = false;
    const std::string json = ToJson(snapshot);
    {
        std::lock_guard<std::mutex> lock(r.mutex);
        // A ForgetWorld while ToJson ran already dropped this copy's epoch;
        // publishing it would resurrect the pre-load snapshot.
        bool stillFresh = false;
        {
            std::lock_guard<std::mutex> sampleLock(r.sampleMutex);
            stillFresh = r.sampleEpoch == epoch;
        }
        if (!stillFresh)
            return;
        r.replay = false;
        r.snapshotJson = json;
        r.publishedHaveSample = haveSample;
    }
}

void Shutdown()
{
    SetEnabled(false);
}

} // namespace platform::companion
