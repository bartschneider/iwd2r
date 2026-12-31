// Internal: the read-only companion server (issue #384 P3).
//
// Off by default: [Program Options] Companion=on in icewind2.ini turns it on
// (src/main.cpp). A hand-written HTTP/1.1 server on 127.0.0.1 (port
// Companion Port, default 48620) serves a small embedded Web App and its
// snapshot JSON; there is no new dependency and no build option.
//
// Everything is read-only: only GET (and HEAD) are served, nothing writes to
// the game. The server runs on its own thread and only ever sees the last
// JSON snapshot the main thread published. The engine's objects are read on
// the AI thread by platform::companion::SampleWorld (called from
// CBaldurChitin::AsynchronousUpdate), through src/CompanionSources.cpp, under
// THREAD_ASYNCH shares like the gamepad's read side; the main thread's
// platform::companion::Pump (called from platform::window::PumpEvents) only
// copies that sample and publishes its JSON. /api/asset?name=<resource>
// decodes one BAM cell from the player's own data through the engine's own
// CVidCell FX path (src/CompanionAssets.cpp), still on the main thread in
// Pump, and caches the PNG locally. Nothing is read, decoded or published
// while the replay mode is active (platform/replay.h).
//
// Pairing: a random 32-hex-character token is generated when the companion
// starts and printed on stderr as
//   iwd2r: companion: http://127.0.0.1:<port>/?t=<token>
// Every request must carry it as the query parameter t (the Web App keeps it
// from its own URL and forwards it to /api/snapshot and /api/asset) or as the
// X-Companion-Token header. A missing or wrong token gets 401.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace platform::companion {

constexpr int kDefaultPort = 48620;

// Where the HTTP server (and the companion UDP pad) bind. Loopback is the
// default (127.0.0.1 only) and keeps the server off the LAN; Lan binds all
// interfaces (0.0.0.0) and still requires the per-run token on every HTTP
// request.
enum class BindAddress {
    Loopback,
    Lan,
};

// [Program Options] Companion Bind: loopback or lan (case-insensitive,
// trimmed). Empty or null means the default (loopback). False (and *bind =
// Loopback) for anything else.
bool ParseBind(const char* text, BindAddress* bind);

// [Program Options] Companion: on, 1, true, yes; off, 0, false, no
// (case-insensitive). False (and *enabled = false) for anything else.
bool ParseEnabled(const char* text, bool* enabled);

// [Program Options] Companion Port: a decimal port 1..65535. Empty or null
// means the default (kDefaultPort). False (and *port = kDefaultPort) for
// anything invalid.
bool ParsePort(const char* text, int* port);

// A random 32-hex-character pairing token.
std::string GenerateToken();

// One item a party member carries: the engine's equipment slot (0..50; 0..14
// worn and quick slots, 18..41 the 24 personal inventory slots, 43..50 the
// weapon sets), its resref, display name and icon BAM resref.
struct Item {
    int slot = -1;
    std::string resref;
    std::string name;
    std::string icon;
    int weight = 0;
    int value = 0;
    int charges = 0; // remaining charges/uses of ability 0 when it is charged (0 otherwise)
    std::string itemType; // weapon, armor, shield, potion, scroll, accessory or other
    int itemTypeId = 0; // raw CItem::GetItemType()
    bool equipped = false; // worn/quick slot (0..14) or weapon set slot (43..50)
};

// One trained skill row: the SKILLS.2DA name and the sprite's derived value.
struct Skill {
    std::string name;
    int value = 0;
};

// One spell in a party member's spellbook (a known spell, with its memorized
// and castable counts; list is the class list's name or "domain").
struct Spell {
    int list = 0;
    int level = 0;
    uint32_t id = 0;
    uint32_t flags = 0;
    std::string resref;
    std::string name;
    std::string icon;
    std::string desc; // TLK generic description when available
    int memorized = 0;
    int castable = 0;
    bool targeted = false; // ability action type is 1, 3 or 4 (target_arm can arm it)
};

// One journal entry (all chapters together).
struct JournalEntry {
    int chapter = 0;
    uint32_t strref = 0;
    int time = 0;
    int type = 0;
    int character = 0xFF;
    std::string text;
    std::string typeLabel; // Entry, Quest, Quest Complete or User
    std::string timeLabel; // readable in-game day/hour, e.g. "Day 2 · 14:00"
};

// One active portrait state icon (STATES2 frame, with its display name).
struct Effect {
    std::string icon = "STATES2";
    std::string name;
    int frame = 0; // absolute BAM frame index (equals the portrait icon number)
};

// One party member as the snapshot reports it. present is false while the
// member's id does not resolve to a sprite; the numeric fields are then 0
// and name is empty.
struct Member {
    int32_t id = 0;
    bool present = false;
    std::string name;
    int x = 0;
    int y = 0;
    int hp = 0;
    int maxHp = 0;
    int action = 0;
    int modal = 0;
    int facing = 0;
    int morale = 0;
    uint32_t xp = 0;
    uint32_t gold = 0;
    int level = 0;
    // P4a-UI additions: the party portrait resref (m_portraitLarge, else
    // m_portraitSmall), readable class/race labels, combat stats, abilities,
    // encumbrance and active portrait state icons.
    std::string portrait;
    std::string className;
    std::string raceName;
    int ac = 0;
    int bab = 0;
    int saveFort = 0;
    int saveRef = 0;
    int saveWill = 0;
    int abilities[6] = {}; // str, dex, con, int, wis, cha
    int weight = 0;
    int maxWeight = 0;
    std::vector<Effect> effects;
    int skills[64] = {};
    std::vector<Skill> skillsNamed;
    std::vector<Item> inventory;
    std::vector<Spell> spells;
};

// One non-party sprite visible on the world screen's area lists.
struct Enemy {
    int32_t id = 0;
    std::string name;
    int x = 0;
    int y = 0;
    int hp = 0;
    int maxHp = 0;
};

struct Door {
    int32_t id = 0;
    std::string name; // script name
    bool open = false;
    bool locked = false;
};

// One explored container or ground pile on the visible area (the same list
// the gamepad's drive mode walks, with the same explored-tile filter).
struct Container {
    int32_t id = 0;
    std::string name; // script name
    std::string kind; // "container" or "pile"
};

// The companion targeting handoff state (P4a, design 5.3): what is armed on
// the TV, for the Web App's banner. idle is reported as JSON null.
struct Targeting {
    bool armed = false;
    int member = 0;
    std::string name;
    std::string icon;
    int targetType = 0; // 1, 3 or 4
    int state = 0; // CInfGame::m_nState: 0 normal, 1 point, 2 object
};

// What the engine's read side (src/CompanionSources.cpp) fills. The platform
// layer does not know the engine's classes.
struct Snapshot {
    // True while the replay mode is active: the server then answers the
    // snapshot endpoint with 503 and never reads the engine.
    bool replay = false;
    // True while no fresh sample is available (start-up, loading screen, or
    // right after ForgetWorld): Pump publishes this safe empty state.
    bool loading = false;
    // True once the reader found the engine (CBaldurChitin).
    bool ready = false;
    bool hasGame = false;
    // The active engine's name (world, inventory, journal, spellbook, map,
    // options, ...), "none" on none.
    std::string screen = "none";
    bool worldActive = false;
    std::string area;
    std::string areaName;
    int64_t exploredCount = 0;
    uint32_t partyGold = 0;
    bool paused = false;
    bool partyAi = false;
    int chapter = 0;
    int gameHour = 0;
    int gameDay = 0;
    std::string gamePhase; // dawn, day, dusk or night
    std::string weather; // clear, rain or snow
    int mapWidth = 0;
    int mapHeight = 0;
    std::vector<std::string> combatLog; // last <= 16 lines of the world text display
    std::vector<Member> party;
    std::vector<Enemy> enemies;
    std::vector<Door> doors;
    std::vector<Container> containers;
    std::vector<JournalEntry> journal;
    int32_t container = -1;
    int dialogActive = 0;
    Targeting targeting;
};

// The snapshot as JSON, in platform/state_dump.cpp's style.
std::string ToJson(const Snapshot& snapshot);

// Human labels for CGameJournalEntry::m_wType (0 entry, 1 quest, 2 done, 4 user)
// and its m_nTime game clock (milliseconds since the start of the game).
std::string JournalTypeLabel(int type);
std::string JournalTimeLabel(int time);

// One parsed HTTP request. Only the request line, the two headers the
// server cares about and Content-Length are kept; body is filled from the
// socket by the server (and directly by tests).
struct HttpRequest {
    std::string method;
    std::string target;
    std::string path;
    std::string query;
    std::string token; // ?t=... or X-Companion-Token
    bool keepAlive = false;
    size_t contentLength = 0;
    std::string body;
};

// Parses the request head (up to and including the blank line). False while
// the head is incomplete or malformed. Pure.
bool ParseHttpRequest(const std::string& head, HttpRequest* out);

// Constant-time comparison of two tokens; false when expected is empty.
bool TokenMatches(const std::string& expected, const std::string& provided);

// A full HTTP/1.1 response with Content-Length, Connection: close and
// Cache-Control: no-store by default (static /api/asset responses may pass
// "public, max-age=3600"). A HEAD request gets the headers with no body.
// allow is the Allow header a 405 carries.
std::string BuildHttpResponse(int status, const char* contentType, const std::string& body, bool headOnly,
    const char* allow = "GET, HEAD", const char* cacheControl = nullptr);

// A resource name from /api/asset?name=: 1..8 letters, digits or underscores,
// upper-cased (the engine's RESREF_SIZE). False for anything else.
bool NormalizeAssetName(const std::string& raw, std::string* name);

// One parsed GET /api/asset query (P4a-UI):
//   type=bam (default) &frame=<n>         one BAM frame (HD .HDB preferred)
//   type=mos &crop=x,y,w,h &mask=oval|circle  one MOS crop (1x coordinates;
//                                              multiplied by 4 with the HD .HDM)
//   type=bmp                              a portrait (HD 420x660 preferred)
//   type=map &v=<explored>                the current area map + real fog of war
// name is normalized upper-case except for type=map where it is optional (the
// active area is used; the Web App passes the area code so cached maps stay
// per-area). version is the optional &v=<explored> cache-buster the Web App
// sends on map requests. Pure.
struct AssetRequest {
    std::string name;
    std::string type = "bam";
    int frame = 0;
    bool hasCrop = false;
    int cropX = 0;
    int cropY = 0;
    int cropW = 0;
    int cropH = 0;
    std::string mask; // "", "oval" or "circle"
    int version = 0; // optional &v=<explored> map cache-buster
};
bool ParseAssetRequest(const std::string& query, AssetRequest* request, std::string* error);

// The local cache key of an asset request, including type, frame, crop, mask
// and the HD-pack flag so 1x and 4x caches never collide. The plain default
// (type=bam, frame=0, no crop/mask, no HD) keeps the original <NAME> key.
std::string AssetCacheKey(const AssetRequest& request, bool hd);

// What the asset lookup answered. status is 200 with png set, or 404/503 with
// error set (a JSON error message).
struct AssetResponse {
    int status = 404;
    std::string png;
    std::string error;
};
using AssetLookup = std::function<AssetResponse(const AssetRequest& request)>;

// The router: token check, GET/HEAD only, / (the Web App), /api/snapshot and
// /api/asset (GET/HEAD, token-checked, 503 during replay; assetLookup may be
// empty, which answers 404). Pure.
std::string HandleHttpRequest(const HttpRequest& request, const std::string& expectedToken,
    const std::string& snapshotJson, bool replayActive, const AssetLookup& assetLookup = AssetLookup());

// ---- Commands (P4a: the targeting handoff) --------------------------------

// One parsed POST /api/command body. P4a accepts target_arm and
// target_cancel; the other commands of the P4 design come later.
struct Command {
    int64_t seq = 0;
    bool hasSeq = false;
    // Optional per-page boot id (POST body "boot", default "" for old
    // clients): part of the sequence cache key, so a reloaded Web App's
    // seq=1 never gets a previous page session's cached reply.
    std::string boot;
    std::string cmd;
    // target_arm args.
    int member = 0;
    std::string kind; // "spell" or "item"
    int list = -1;
    int level = -1;
    std::string resref;
    int slot = -1;
};

// Parses a command JSON body. False (and *error set) for malformed JSON, a
// missing/non-integer seq, an unknown cmd or missing/invalid args. Pure.
bool ParseCommand(const std::string& body, Command* command, std::string* error);

// {"ok":true,"seq":42} or
// {"ok":false,"seq":42,"code":"...","message":"..."}. Pure.
std::string CommandReplyJson(bool ok, int64_t seq, const std::string& code = std::string(),
    const std::string& message = std::string());

// The result of one submitted command: the HTTP status and the JSON body.
struct CommandReply {
    int status = 200;
    std::string body;
};
// Runs one command on the main thread (registered from
// src/CompanionTargeting.cpp). The server thread only enqueues; Pump calls
// this on the main thread.
using CommandSubmit = std::function<CommandReply(const HttpRequest& request, const Command& command)>;

// The command endpoint envelope: POST only (405 otherwise), token checked
// (401), replay 503, body parsed (400), then submit runs the command and its
// reply is the response body. Pure apart from submit.
std::string HandleCommandHttpRequest(const HttpRequest& request, const std::string& expectedToken,
    bool replayActive, const CommandSubmit& submit);

// The canonical argument fingerprint of a command (FNV-1a of kind, resref,
// member, list, level, slot), part of the sequence cache key. Pure.
std::string CommandArgsHash(const Command& command);

// The sequence cache key: boot id + seq + cmd + args fingerprint. Pure.
struct SequenceKey {
    std::string boot;
    int64_t seq = 0;
    std::string cmd;
    std::string argsHash;
    bool operator==(const SequenceKey& other) const;
    bool operator!=(const SequenceKey& other) const { return !(*this == other); }
};

// Caches the reply of the last command key, so a retry after a dropped reply
// does not run the command twice while a different boot, seq, cmd or args
// always runs. Entries expire after 60 s. Pure.
struct SequenceCache {
    static constexpr int kExpireMs = 60000;
    bool have = false;
    SequenceKey key;
    int status = 200;
    std::string reply;
    std::chrono::steady_clock::time_point recordedAt {};
    bool Lookup(const SequenceKey& key, int* statusOut, std::string* replyOut,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now()) const;
    void Record(const SequenceKey& key, int statusCode, const std::string& replyBody,
        std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now());
    void Clear();
};

// The engine's command handler (src/CompanionTargeting.cpp).
using CommandHandler = CommandReply (*)(const Command& command);
// Returns the handler set before.
CommandHandler SetCommandHandler(CommandHandler handler);

// Tests only: overrides the 5 s command reply timeout (1..60000 ms; any
// other value restores the default 5000 ms).
void SetCommandTimeoutMsForTest(int timeoutMs);

// Called on the main thread once per Pump with whether the replay mode is
// active: observes the engine's targeting state (clears the armed record on
// a cast, cancel, screen change or caster death; always clears it while
// replay is active).
using StateTicker = void (*)(bool replay);
void SetStateTicker(StateTicker ticker);

// The embedded Web App: one HTML page, plain JS, no external dependency.
const std::string& WebAppHtml();

// The engine's read side (src/CompanionSources.cpp). Called on the AI thread
// by SampleWorld at the end of an AI update, never from the window thread.
using SnapshotReader = void (*)(Snapshot* snapshot);
// Returns the reader set before (like platform::gamepad::SetWorldReader).
SnapshotReader SetSnapshotReader(SnapshotReader reader);

// The engine's asset renderer (src/CompanionAssets.cpp): decodes one asset
// request (BAM frame, MOS crop, BMP portrait or the area map with fog of war)
// from the player's own data and returns PNG bytes. *hdUsed reports whether
// the decoded picture actually came from the HD pack (BAM/MOS CRC match,
// HD portrait), so the cache key reflects the outcome rather than a guess.
// Called on the main thread by Pump, never on the server thread.
using AssetDecoder = bool (*)(const AssetRequest& request, std::vector<unsigned char>* png, bool* hdUsed);
// Returns the decoder set before.
AssetDecoder SetAssetDecoder(AssetDecoder decoder);

// Tests only: fills snapshot from the engine's reader (when registered).
// False when no reader is registered.
bool ReadSnapshotTest(Snapshot* snapshot);

// Tests only: runs the registered asset decoder on the calling thread.
// False when no decoder is registered or it cannot decode name (a default BAM
// name frame 0, as P4a's DecodeAssetTest always did).
bool DecodeAssetTest(const std::string& name, std::vector<unsigned char>* png);
bool DecodeAssetRequestTest(const AssetRequest& request, std::vector<unsigned char>* png);

// Where decoded assets are cached (one PNG per resource, never inside the
// repo or the game's data folder): $IWD2R_HOME/companion-cache when
// IWD2R_HOME is set, else %LOCALAPPDATA%\iwd2r\companion-cache on Windows and
// $TMPDIR/companion-cache (or the system temp folder) elsewhere. SetCacheDir
// overrides it (tests use a temporary folder).
void SetCacheDir(const std::string& dir);
std::string CacheDir();

// The cache cap (P2-8): after each new cache file is written, least-recently
// used *.png files (oldest mtime first) are evicted until the directory holds
// at most maxFiles files and maxBytes bytes. Returns the number removed. Pure
// filesystem helper.
constexpr size_t kAssetCacheMaxBytes = 64u * 1024u * 1024u;
constexpr size_t kAssetCacheMaxFiles = 2000;
int EvictAssetCache(const std::string& dir, size_t maxBytes = kAssetCacheMaxBytes,
    size_t maxFiles = kAssetCacheMaxFiles);

// The server. SetPort, SetBind and SetEnabled are called once from
// src/main.cpp before the engine starts; tests may flip them between cases.
// SetEnabled generates a token (if none) and starts the listening thread on
// 127.0.0.1 (Companion Bind=lan: all interfaces, same port).
void SetPort(int port);
int Port();
void SetBind(BindAddress bind);
BindAddress GetBind();
void SetEnabled(bool enabled);
bool Enabled();
const std::string& Token();
// True while the server socket is listening.
bool Listening();

// Called on the AI thread at the end of each AI update (CBaldurChitin::
// AsynchronousUpdate), the one place where the party, the area's objects and
// the dialog's lines cannot be changed or freed meanwhile: reads the snapshot
// through the registered reader (at most every 250 ms) and keeps a copy for
// the main thread's Pump. A no-op while the server is not running or in
// replay.
void SampleWorld();
// The engine shows a loading screen (or the server stops): the sample is no
// longer valid. Pump publishes a loading snapshot until the next SampleWorld.
void ForgetWorld();

// Called on the main thread from platform::window::PumpEvents, after the
// replay and script checks. A no-op unless enabled and listening; ticks the
// targeting state, runs at most one queued command, and (not in the replay
// mode) publishes the SampleWorld copy as JSON at most every 250 ms. Never
// calls the engine's reader itself.
void Pump();

// Stops the server thread and closes the socket.
void Shutdown();

}
