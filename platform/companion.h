// Internal: the read-only companion server (issue #384 P3).
//
// Off by default: [Program Options] Companion=on in icewind2.ini turns it on
// (src/main.cpp). A hand-written HTTP/1.1 server on 127.0.0.1 (port
// Companion Port, default 48620) serves a small embedded Web App and its
// snapshot JSON; there is no new dependency and no build option.
//
// Everything is read-only: only GET (and HEAD) are served, nothing writes to
// the game. The server runs on its own thread and only ever sees the last
// JSON snapshot the main thread published; the engine's objects are read on
// the main thread from platform::companion::Pump (called from
// platform::window::PumpEvents), through src/CompanionSources.cpp, under
// THREAD_1 shares like the gamepad's read side. Nothing is read or
// published while the replay mode is active (platform/replay.h).
//
// Pairing: a random 32-hex-character token is generated when the companion
// starts and printed on stderr as
//   iwd2r: companion: http://127.0.0.1:<port>/?t=<token>
// Every request must carry it as the query parameter t (the Web App keeps it
// from its own URL and forwards it to /api/snapshot) or as the
// X-Companion-Token header. A missing or wrong token gets 401.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace platform::companion {

constexpr int kDefaultPort = 48620;

// [Program Options] Companion: on, 1, true, yes; off, 0, false, no
// (case-insensitive). False (and *enabled = false) for anything else.
bool ParseEnabled(const char* text, bool* enabled);

// [Program Options] Companion Port: a decimal port 1..65535. Empty or null
// means the default (kDefaultPort). False (and *port = kDefaultPort) for
// anything invalid.
bool ParsePort(const char* text, int* port);

// A random 32-hex-character pairing token.
std::string GenerateToken();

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
    int skills[64] = {};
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
    std::string name;
    bool open = false;
    bool locked = false;
};

// What the engine's read side (src/CompanionSources.cpp) fills. The platform
// layer does not know the engine's classes.
struct Snapshot {
    // True while the replay mode is active: the server then answers the
    // snapshot endpoint with 503 and never reads the engine.
    bool replay = false;
    // True once the reader found the engine (CBaldurChitin).
    bool ready = false;
    bool hasGame = false;
    // The active engine's name (world, inventory, journal, spellbook, map,
    // options, ...), "none" on none.
    std::string screen = "none";
    bool worldActive = false;
    std::string area;
    int64_t exploredCount = 0;
    uint32_t partyGold = 0;
    std::vector<Member> party;
    std::vector<Enemy> enemies;
    std::vector<Door> doors;
    int32_t container = -1;
    int dialogActive = 0;
};

// The snapshot as JSON, in platform/state_dump.cpp's style.
std::string ToJson(const Snapshot& snapshot);

// One parsed HTTP request. Only the request line and the two headers the
// server cares about are kept.
struct HttpRequest {
    std::string method;
    std::string target;
    std::string path;
    std::string query;
    std::string token; // ?t=... or X-Companion-Token
    bool keepAlive = false;
};

// Parses the request head (up to and including the blank line). False while
// the head is incomplete or malformed. Pure.
bool ParseHttpRequest(const std::string& head, HttpRequest* out);

// Constant-time comparison of two tokens; false when expected is empty.
bool TokenMatches(const std::string& expected, const std::string& provided);

// A full HTTP/1.1 response with Content-Length, Connection: close and
// Cache-Control: no-store. A HEAD request gets the headers with no body.
std::string BuildHttpResponse(int status, const char* contentType, const std::string& body, bool headOnly);

// The router: token check, GET/HEAD only, / (the Web App), /api/snapshot.
// Pure.
std::string HandleHttpRequest(const HttpRequest& request, const std::string& expectedToken,
    const std::string& snapshotJson, bool replayActive);

// The embedded Web App: one HTML page, plain JS, no external dependency.
const std::string& WebAppHtml();

// The engine's read side (src/CompanionSources.cpp). Called on the main
// thread while pumping the window.
using SnapshotReader = void (*)(Snapshot* snapshot);
void SetSnapshotReader(SnapshotReader reader);

// Tests only: fills snapshot from the engine's reader (when registered).
// False when no reader is registered.
bool ReadSnapshotTest(Snapshot* snapshot);

// The server. SetPort and SetEnabled are called once from src/main.cpp
// before the engine starts; tests may flip them between cases. SetEnabled
// generates a token (if none) and starts the listening thread on 127.0.0.1.
void SetPort(int port);
int Port();
void SetEnabled(bool enabled);
bool Enabled();
const std::string& Token();
// True while the server socket is listening on 127.0.0.1.
bool Listening();

// Called on the main thread from platform::window::PumpEvents, after the
// replay and script checks. A no-op unless enabled, listening and not in the
// replay mode; refreshes and publishes the snapshot at most every 250 ms.
void Pump();

// Stops the server thread and closes the socket.
void Shutdown();

}
