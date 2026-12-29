#define NOMINMAX
#include <catch2/catch_test_macros.hpp>

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CGameArea.h"
#include "CGameSprite.h"
#include "CInfGame.h"
#include "CScreenOptions.h"
#include "engine_world.h"
#include "platform/companion.h"
#include "platform/companion_net.h"

#include <cstring>
#include <string>

using namespace platform::companion;

namespace {

struct CompanionGuard {
    ~CompanionGuard() { Shutdown(); }
};

// One HTTP GET over loopback, returning the raw response (Connection: close).
std::string HttpGet(int port, const std::string& target, const std::string& tokenHeader = std::string())
{
    std::string request = "GET " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    if (!tokenHeader.empty())
        request += "X-Companion-Token: " + tokenHeader + "\r\n";
    request += "\r\n";
    std::string response;
    if (!net::LoopbackExchange(port, request, &response))
        return std::string();
    return response;
}

}

TEST_CASE("companion: the INI keys parse on/off and a port", "[companion]")
{
    bool enabled = true;
    CHECK(ParseEnabled("on", &enabled));
    CHECK(enabled);
    CHECK(ParseEnabled(" TRUE ", &enabled));
    CHECK(enabled);
    CHECK(ParseEnabled("1", &enabled));
    CHECK(enabled);
    CHECK(ParseEnabled("off", &enabled));
    CHECK_FALSE(enabled);
    CHECK(ParseEnabled("0", &enabled));
    CHECK_FALSE(enabled);
    CHECK_FALSE(ParseEnabled("maybe", &enabled));
    CHECK_FALSE(enabled);
    CHECK_FALSE(ParseEnabled(nullptr, &enabled));
    CHECK_FALSE(enabled);

    int port = 1234;
    CHECK(ParsePort("", &port));
    CHECK(port == kDefaultPort);
    CHECK(ParsePort(nullptr, &port));
    CHECK(port == kDefaultPort);
    CHECK(ParsePort(" 50000 ", &port));
    CHECK(port == 50000);
    CHECK_FALSE(ParsePort("0", &port));
    CHECK(port == kDefaultPort);
    CHECK_FALSE(ParsePort("65536", &port));
    CHECK_FALSE(ParsePort("abc", &port));
    CHECK_FALSE(ParsePort("-1", &port));
    CHECK(port == kDefaultPort);
}

TEST_CASE("companion: the snapshot JSON carries the party, gold, enemies and doors", "[companion]")
{
    Snapshot s;
    s.ready = true;
    s.hasGame = true;
    s.screen = "world";
    s.worldActive = true;
    s.area = "AR1000";
    s.exploredCount = 4242;
    s.partyGold = 777;
    s.container = -1;
    s.dialogActive = 1;
    Member m;
    m.id = 12345;
    m.present = true;
    m.name = "A\"B\\C";
    m.x = 100;
    m.y = 220;
    m.hp = 17;
    m.maxHp = 30;
    m.action = 3;
    m.modal = 0;
    m.facing = 12;
    m.morale = 60;
    m.xp = 2000;
    m.gold = 5;
    m.level = 4;
    m.skills[0] = 3;
    m.skills[63] = 9;
    s.party.push_back(m);
    Member missing;
    missing.id = 999;
    s.party.push_back(missing);
    Enemy e;
    e.id = 54321;
    e.name = std::string("Goblin") + static_cast<char>(0xE9);
    e.x = 10;
    e.y = 20;
    e.hp = 8;
    e.maxHp = 12;
    s.enemies.push_back(e);
    Door d;
    d.name = "DOOR01";
    d.open = true;
    d.locked = false;
    s.doors.push_back(d);

    const std::string json = ToJson(s);
    CHECK(json.find("\"ready\": true") != std::string::npos);
    CHECK(json.find("\"has_game\": true") != std::string::npos);
    CHECK(json.find("\"screen\": \"world\"") != std::string::npos);
    CHECK(json.find("\"world_active\": true") != std::string::npos);
    CHECK(json.find("\"area\": \"AR1000\"") != std::string::npos);
    CHECK(json.find("\"gold\": 777") != std::string::npos);
    CHECK(json.find("\"explored\": 4242") != std::string::npos);
    CHECK(json.find("\"dialog_active\": 1") != std::string::npos);
    // Quotes and backslashes escaped, name only for a present member.
    CHECK(json.find("\"name\": \"A\\\"B\\\\C\"") != std::string::npos);
    CHECK(json.find("\"hp\": 17, \"max_hp\": 30") != std::string::npos);
    CHECK(json.find("\"xp\": 2000, \"gold\": 5, \"level\": 4") != std::string::npos);
    CHECK(json.find("\"skills\": [3, 0,") != std::string::npos);
    // The second member does not resolve to a sprite: empty name and zeros.
    CHECK(json.find("{\"id\": 999, \"present\": false, \"name\": \"\", \"x\": 0") != std::string::npos);
    CHECK(json.find("\"enemies\": [{\"id\": 54321, \"name\": \"Goblin\\u00e9\"") != std::string::npos);
    CHECK(json.find("\"doors\": [{\"name\": \"DOOR01\", \"open\": true, \"locked\": false}]") != std::string::npos);

    // The replay flag rides along in the JSON.
    s.replay = true;
    CHECK(ToJson(s).find("\"replay\": true") != std::string::npos);
}

namespace {
bool StartsWith(const std::string& text, const char* prefix)
{
    const size_t n = std::strlen(prefix);
    return text.size() >= n && text.compare(0, n, prefix) == 0;
}
}

TEST_CASE("companion: HTTP requests parse, tokens compare and routes answer", "[companion]")
{
    HttpRequest request;
    REQUIRE(ParseHttpRequest("GET /api/snapshot?x=1&t=abc123 HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", &request));
    CHECK(request.method == "GET");
    CHECK(request.path == "/api/snapshot");
    CHECK(request.query == "x=1&t=abc123");
    CHECK(request.token == "abc123");
    CHECK_FALSE(request.keepAlive);

    REQUIRE(ParseHttpRequest("HEAD /?t=zzz HTTP/1.0\r\n\r\n", &request));
    CHECK(request.method == "HEAD");
    CHECK(request.path == "/");
    CHECK(request.token == "zzz");

    CHECK_FALSE(ParseHttpRequest("GET / HTTP/1.0", &request));
    CHECK_FALSE(ParseHttpRequest("NONSENSE\r\n\r\n", &request));
    CHECK_FALSE(ParseHttpRequest("GET relative HTTP/1.1\r\n\r\n", &request));

    CHECK(TokenMatches("secret", "secret"));
    CHECK_FALSE(TokenMatches("secret", "secreT"));
    CHECK_FALSE(TokenMatches("secret", "secre"));
    CHECK_FALSE(TokenMatches("", ""));
    CHECK_FALSE(TokenMatches("secret", ""));

    const std::string body = "{\"party\": []}";
    HttpRequest get;
    get.method = "GET";
    get.path = "/api/snapshot";
    get.token = "secret";
    std::string response = HandleHttpRequest(get, "secret", body, false);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("Content-Type: application/json") != std::string::npos);
    CHECK(response.find("Cache-Control: no-store") != std::string::npos);
    CHECK(response.find(body) != std::string::npos);

    get.token = "wrong";
    response = HandleHttpRequest(get, "secret", body, false);
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));
    CHECK(response.find(body) == std::string::npos);

    HttpRequest post;
    post.method = "POST";
    post.path = "/api/snapshot";
    post.token = "secret";
    response = HandleHttpRequest(post, "secret", body, false);
    CHECK(StartsWith(response, "HTTP/1.1 405 Method Not Allowed\r\n"));
    CHECK(response.find("Allow: GET, HEAD") != std::string::npos);

    HttpRequest root;
    root.method = "GET";
    root.path = "/";
    root.token = "secret";
    response = HandleHttpRequest(root, "secret", body, false);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("Content-Type: text/html; charset=utf-8") != std::string::npos);
    CHECK(response.find("<!doctype html>") != std::string::npos);
    CHECK(response.find("/api/snapshot") != std::string::npos);

    HttpRequest head = root;
    head.method = "HEAD";
    response = HandleHttpRequest(head, "secret", body, false);
    CHECK(response.find("<!doctype html>") == std::string::npos);
    CHECK(response.find("Content-Length: ") != std::string::npos);

    get.path = "/missing";
    get.token = "secret";
    response = HandleHttpRequest(get, "secret", body, false);
    CHECK(StartsWith(response, "HTTP/1.1 404 Not Found\r\n"));

    get.path = "/api/snapshot";
    response = HandleHttpRequest(get, "secret", body, true);
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    CHECK(response.find(body) == std::string::npos);
}

TEST_CASE("companion: the server serves the app and snapshot with the token", "[companion]")
{
    CompanionGuard guard;
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    REQUIRE(port > 0);
    const std::string token = Token();
    REQUIRE(token.size() == 32);
    // Publish one snapshot from the main thread, as the window pump does.
    Pump();

    std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("Content-Type: application/json") != std::string::npos);
    CHECK(response.find("\"error\"") == std::string::npos);

    response = HttpGet(port, "/api/snapshot");
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));

    response = HttpGet(port, "/api/snapshot?t=nope");
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));

    // The token also works as a header.
    response = HttpGet(port, "/api/snapshot", token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));

    response = HttpGet(port, "/?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("<!doctype html>") != std::string::npos);

    SetEnabled(false);
    CHECK_FALSE(Listening());
}

TEST_CASE("companion: the engine's read side fills the snapshot in AR1000", "[companion][data]")
{
    if (engine_world::DataDir() == nullptr) {
        SKIP("[iwd2r-skip] IWD2_DATA unset");
    }
    std::string error;
    REQUIRE(engine_world::StartEngine(error));
    INFO(error);
    engine_world::FramePump pump;
    std::vector<BYTE> cre = engine_world::FinishedCharacter();
    if (cre.empty()) {
        SKIP("[iwd2r-skip] no CHR V2.2 file in the Characters folder");
    }
    CGameSprite* sprite = engine_world::NewGameInStartArea(cre);
    REQUIRE(sprite != NULL);
    CInfGame* game = g_pBaldurChitin->GetObjectGame();
    REQUIRE(game != NULL);
    CGameArea* area = game->GetVisibleArea();
    REQUIRE(area != NULL);

    Snapshot snapshot;
    REQUIRE(ReadSnapshotTest(&snapshot));
    CHECK(snapshot.ready);
    CHECK(snapshot.hasGame);
    CHECK_FALSE(snapshot.replay);
    CHECK(snapshot.screen == "world");
    CHECK(snapshot.worldActive);
    CHECK_FALSE(snapshot.area.empty());
    CHECK(snapshot.partyGold == game->m_gameSave.m_nPartyGold);
    REQUIRE(snapshot.party.size() == 1);
    const Member& member = snapshot.party[0];
    CHECK(member.present);
    CHECK(member.id == game->m_characterPortraits[0]);
    CHECK(member.hp == sprite->m_baseStats.m_hitPoints);
    CHECK(member.maxHp == sprite->m_derivedStats.m_nMaxHitPoints);
    CHECK(member.x == sprite->m_pos.x);
    CHECK(member.y == sprite->m_pos.y);
    CHECK(member.facing == sprite->m_nDirection);
    CHECK(member.action == sprite->m_curAction.m_actionID);
    CHECK(member.morale == sprite->m_baseStats.m_morale);
    CHECK(member.level == sprite->m_baseStats.m_characterLevel);
    CHECK(member.xp == sprite->m_baseStats.m_xp);
    CHECK(member.skills[0] == sprite->m_derivedStats.m_nSkills[0]);
    CHECK(snapshot.exploredCount > 0);
    CHECK(snapshot.enemies.size() <= 64);
    // The JSON built from it is the same shape the server serves.
    const std::string json = ToJson(snapshot);
    CHECK(json.find("\"screen\": \"world\"") != std::string::npos);
    CHECK(json.find("\"present\": true") != std::string::npos);

    // On a menu screen the world is not active: no enemies or doors, but
    // the party and gold are still reported.
    CBaldurEngine* previous = g_pBaldurChitin->GetActiveEngine();
    CBaldurEngine* options = g_pBaldurChitin->m_pEngineOptions;
    REQUIRE(options != NULL);
    g_pBaldurChitin->pActiveEngine = options;
    Snapshot menu;
    REQUIRE(ReadSnapshotTest(&menu));
    CHECK(menu.screen == "options");
    CHECK_FALSE(menu.worldActive);
    CHECK(menu.enemies.empty());
    CHECK(menu.doors.empty());
    CHECK(menu.party.size() == 1);
    CHECK(menu.party[0].present);
    g_pBaldurChitin->pActiveEngine = previous;
}
