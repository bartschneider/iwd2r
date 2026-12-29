#define NOMINMAX
#include <catch2/catch_test_macros.hpp>

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CGameArea.h"
#include "CGameJournal.h"
#include "CGameSprite.h"
#include "CInfGame.h"
#include "CScreenOptions.h"
#include "CScreenWorld.h"
#include "engine_world.h"
#include "platform/companion.h"
#include "platform/companion_net.h"
#include "platform/png.h"
#include "render_surfaces.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

using namespace platform::companion;

namespace {

struct CompanionGuard {
    ~CompanionGuard() { Shutdown(); }
};

// One HTTP request over loopback, returning the raw response (Connection: close).
std::string HttpExchange(int port, const std::string& method, const std::string& target, const std::string& tokenHeader = std::string())
{
    std::string request = method + " " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    if (!tokenHeader.empty())
        request += "X-Companion-Token: " + tokenHeader + "\r\n";
    request += "\r\n";
    std::string response;
    if (!net::LoopbackExchange(port, request, &response))
        return std::string();
    return response;
}

std::string HttpGet(int port, const std::string& target, const std::string& tokenHeader = std::string())
{
    return HttpExchange(port, "GET", target, tokenHeader);
}

std::string UniqueTempDir(const char* tag)
{
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    return (std::filesystem::temp_directory_path() / (std::string("iwd2r_companion_") + tag + "_" + std::to_string(stamp))).string();
}

std::vector<BYTE> NamedCharacter(const std::string& name)
{
    namespace fs = std::filesystem;
    const fs::path file = engine_world::Child(engine_world::Child(engine_world::ViewPath(), "Characters"), name + ".chr");
    std::ifstream in(file, std::ios::binary);
    const std::string chr((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (chr.size() > 0x224 && chr.compare(0, 8, "CHR V2.2") == 0) {
        auto le32 = [&](size_t at) {
            return uint32_t(static_cast<unsigned char>(chr[at])) | (uint32_t(static_cast<unsigned char>(chr[at + 1])) << 8)
                | (uint32_t(static_cast<unsigned char>(chr[at + 2])) << 16) | (uint32_t(static_cast<unsigned char>(chr[at + 3])) << 24);
        };
        const uint32_t offset = le32(0x28);
        const uint32_t size = le32(0x2C);
        if (offset + size <= chr.size() && chr.compare(offset, 8, "CRE V2.2") == 0)
            return std::vector<BYTE>(chr.begin() + offset, chr.begin() + offset + size);
    }
    return std::vector<BYTE>();
}

void NewGameWithOneCharacter(const std::vector<BYTE>& bytes, const char* name)
{
    CInfGame* pGame = g_pBaldurChitin->GetObjectGame();
    engine_world::NewGame();
    CGameSprite* pSprite = new CGameSprite(const_cast<BYTE*>(bytes.data()),
        static_cast<LONG>(bytes.size()),
        0,
        0,
        static_cast<DWORD>(-1),
        0,
        0,
        INT_MAX,
        CPoint(-1, -1),
        0);
    pSprite->m_sName = name;
    pSprite->m_bGlobal = TRUE;
    pGame->SetCharacterSlot(0, pSprite->GetId());
    pGame->UpdateCharacterSlots();
    pGame->SetupCharacters(FALSE);
    for (int n = 0; n < CINFGAME_MAX_AREAS; n++) {
        if (pGame->m_gameAreas[n] != NULL)
            pGame->m_gameAreas[n]->SortLists();
    }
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
    Item item;
    item.slot = 14;
    item.resref = "AX1H01";
    item.name = "Battle \"Axe\"";
    item.icon = "IAX1H01";
    m.inventory.push_back(item);
    Spell spell;
    spell.list = 1;
    spell.level = 0;
    spell.id = 42;
    spell.flags = 0;
    spell.resref = "SPPR101";
    spell.name = "Cure Light Wounds";
    spell.icon = "SPPR101C";
    spell.memorized = 3;
    spell.castable = 2;
    m.spells.push_back(spell);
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
    JournalEntry entry;
    entry.chapter = 1;
    entry.strref = 61530;
    entry.time = 1234;
    entry.type = 2;
    entry.character = 0xFF;
    entry.text = "A\\B\nC";
    s.journal.push_back(entry);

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
    CHECK(json.find("\"inventory\": [{\"slot\": 14, \"resref\": \"AX1H01\", \"name\": \"Battle \\\"Axe\\\"\", \"icon\": \"IAX1H01\"}]") != std::string::npos);
    CHECK(json.find("\"spells\": [{\"list\": 1, \"level\": 0, \"id\": 42, \"flags\": 0, \"resref\": \"SPPR101\", \"name\": \"Cure Light Wounds\", \"icon\": \"SPPR101C\", \"memorized\": 3, \"castable\": 2}]") != std::string::npos);
    CHECK(json.find("\"journal\": [{\"chapter\": 1, \"strref\": 61530, \"time\": 1234, \"type\": 2, \"character\": 255, \"text\": \"A\\\\B\\u000aC\"}]") != std::string::npos);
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

    // Asset names: 1..8 letters/digits/underscore, upper-cased.
    std::string normalized;
    CHECK(NormalizeAssetName("spwi101c", &normalized));
    CHECK(normalized == "SPWI101C");
    CHECK(NormalizeAssetName("A_1", &normalized));
    CHECK(normalized == "A_1");
    CHECK_FALSE(NormalizeAssetName("", &normalized));
    CHECK_FALSE(NormalizeAssetName("TOOLONG99", &normalized));
    CHECK_FALSE(NormalizeAssetName("../x", &normalized));
    CHECK_FALSE(NormalizeAssetName("a b", &normalized));

    // /api/asset: token checked, GET/HEAD only, replay 503, bad name 400.
    HttpRequest asset;
    asset.method = "GET";
    asset.path = "/api/asset";
    asset.query = "name=spwi101c";
    asset.token = "secret";
    const std::string pngBytes = std::string("\x89PNG\r\n\x1a\n", 8) + "body";
    const AssetLookup lookup = [&](const std::string& name) -> AssetResponse {
        if (name == "SPWI101C")
            return { 200, pngBytes, "" };
        if (name == "MISSING")
            return { 404, "", "asset not found" };
        return { 503, "", "asset not ready" };
    };
    response = HandleHttpRequest(asset, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("Content-Type: image/png") != std::string::npos);
    CHECK(response.find(pngBytes) != std::string::npos);

    asset.token = "wrong";
    response = HandleHttpRequest(asset, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));
    CHECK(response.find(pngBytes) == std::string::npos);
    asset.token = "secret";

    asset.query = "name=../x";
    response = HandleHttpRequest(asset, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 400 Bad Request\r\n"));
    asset.query = "name=missing";
    response = HandleHttpRequest(asset, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 404 Not Found\r\n"));
    asset.query = "name=waiting";
    response = HandleHttpRequest(asset, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    asset.query = "name=SPWI101C";
    response = HandleHttpRequest(asset, "secret", body, true, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    CHECK(response.find(pngBytes) == std::string::npos);

    HttpRequest assetPost = asset;
    assetPost.method = "POST";
    response = HandleHttpRequest(assetPost, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 405 Method Not Allowed\r\n"));

    assetPost.method = "HEAD";
    response = HandleHttpRequest(assetPost, "secret", body, false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find(pngBytes) == std::string::npos);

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

TEST_CASE("companion: /api/asset serves cached PNGs with the token", "[companion]")
{
    CompanionGuard guard;
    const std::string dir = UniqueTempDir("cache");
    std::filesystem::create_directories(dir);
    const uint32_t pixels[4] = { 0x00FF0000, 0x0000FF00, 0x000000FF, 0x00FFFFFF };
    const std::string file = (std::filesystem::path(dir) / "CACHEME.png").string();
    REQUIRE(platform::WritePng(file.c_str(), pixels, 2, 2, 8));
    {
        std::ifstream in(file, std::ios::binary);
        REQUIRE(in);
    }
    SetCacheDir(dir);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    REQUIRE(token.size() == 32);
    Pump();

    std::string response = HttpGet(port, "/api/asset?t=" + token + "&name=cacheme");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("Content-Type: image/png") != std::string::npos);
    CHECK(response.find("\x89PNG\r\n\x1a\n") != std::string::npos);

    response = HttpGet(port, "/api/asset?name=cacheme");
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));

    response = HttpGet(port, "/api/asset?t=" + token + "&name=../x");
    CHECK(StartsWith(response, "HTTP/1.1 400 Bad Request\r\n"));

    response = HttpExchange(port, "POST", "/api/asset?t=" + token + "&name=cacheme");
    CHECK(StartsWith(response, "HTTP/1.1 405 Method Not Allowed\r\n"));

    response = HttpExchange(port, "HEAD", "/api/asset?t=" + token + "&name=cacheme");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("\x89PNG") == std::string::npos);

    SetEnabled(false);
    SetCacheDir("");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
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
    // Every carried item is reported with its engine slot, resref and icon.
    CHECK_FALSE(member.inventory.empty());
    for (const Item& item : member.inventory) {
        CHECK(item.slot >= 0);
        CHECK(item.slot < 51);
        CHECK_FALSE(item.resref.empty());
        CHECK(item.resref.size() <= 8);
    }
    CHECK(snapshot.exploredCount > 0);
    CHECK(snapshot.enemies.size() <= 64);

    // Journal entries resolve through the TLK, including entries added now.
    REQUIRE(game->GetJournal() != NULL);
    REQUIRE(game->GetJournal()->AddEntry(11973, 0, 123, 1));
    Snapshot withJournal;
    REQUIRE(ReadSnapshotTest(&withJournal));
    bool foundJournal = false;
    for (const JournalEntry& entry : withJournal.journal) {
        CHECK(entry.chapter >= 0);
        CHECK(entry.chapter < CGameJournal::NUM_CHAPTERS);
        if (entry.strref == 11973 && entry.chapter == 0) {
            foundJournal = true;
            CHECK(entry.time == 123);
            CHECK(entry.type == 1);
            CHECK_FALSE(entry.text.empty());
        }
    }
    CHECK(foundJournal);

    // A carried item's icon decodes from the player's data through the
    // engine's renderer into a PNG, and /api/asset serves (and caches) it.
    std::string assetName;
    for (const Item& item : member.inventory) {
        if (!item.icon.empty()) {
            assetName = item.icon;
            break;
        }
    }
    REQUIRE_FALSE(assetName.empty());
    render_surfaces::RenderScope renderScope;
    REQUIRE(renderScope.Ok());
    std::vector<unsigned char> png;
    REQUIRE(DecodeAssetTest(assetName, &png));
    const unsigned char pngSignature[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    REQUIRE(png.size() > 8);
    CHECK(std::equal(pngSignature, pngSignature + 8, png.begin()));
    std::vector<uint32_t> decoded;
    int pngWidth = 0;
    int pngHeight = 0;
    REQUIRE(platform::ReadPng(png, &decoded, &pngWidth, &pngHeight));
    CHECK(pngWidth > 0);
    CHECK(pngHeight > 0);
    CHECK(decoded.size() == static_cast<size_t>(pngWidth) * static_cast<size_t>(pngHeight));
    CHECK(std::any_of(decoded.begin(), decoded.end(), [](uint32_t pixel) { return (pixel & 0xFFFFFFu) != 0; }));

    const std::string cacheDir = UniqueTempDir("engine_cache");
    SetCacheDir(cacheDir);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    Pump();
    const int assetPort = Port();
    const std::string assetToken = Token();
    std::string assetResponse;
    std::atomic<bool> assetDone { false };
    std::thread assetClient([&] {
        assetResponse = HttpGet(assetPort, "/api/asset?t=" + assetToken + "&name=" + assetName);
        assetDone.store(true);
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!assetDone.load() && std::chrono::steady_clock::now() < deadline) {
        Pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    assetClient.join();
    REQUIRE(assetDone.load());
    CHECK(StartsWith(assetResponse, "HTTP/1.1 200 OK\r\n"));
    CHECK(assetResponse.find("Content-Type: image/png") != std::string::npos);
    CHECK(assetResponse.find(std::string("\x89PNG\r\n\x1a\n", 8)) != std::string::npos);
    CHECK(std::filesystem::exists(std::filesystem::path(cacheDir) / (assetName + ".png")));
    SetEnabled(false);
    SetCacheDir("");
    {
        std::error_code ec;
        std::filesystem::remove_all(cacheDir, ec);
    }

    // The JSON built from it is the same shape the server serves.
    const std::string json = ToJson(snapshot);
    CHECK(json.find("\"screen\": \"world\"") != std::string::npos);
    CHECK(json.find("\"present\": true") != std::string::npos);
    CHECK(json.find("\"inventory\": [") != std::string::npos);
    CHECK(json.find("\"journal\": [") != std::string::npos);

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

TEST_CASE("companion: the read side reports spellbook spells and icon cells", "[companion][data]")
{
    if (engine_world::DataDir() == nullptr) {
        SKIP("[iwd2r-skip] IWD2_DATA unset");
    }
    std::string error;
    REQUIRE(engine_world::StartEngine(error));
    INFO(error);
    engine_world::FramePump pump;
    const std::vector<BYTE> cre = NamedCharacter("llchar4");
    if (cre.empty()) {
        SKIP("[iwd2r-skip] no llchar4.chr in the Characters folder");
    }
    NewGameWithOneCharacter(cre, "Laeris");

    Snapshot snapshot;
    REQUIRE(ReadSnapshotTest(&snapshot));
    REQUIRE(snapshot.party.size() == 1);
    const Member& member = snapshot.party[0];
    REQUIRE(member.present);
    REQUIRE_FALSE(member.spells.empty());
    bool hasNamedSpell = false;
    std::string iconName;
    for (const Spell& spell : member.spells) {
        CHECK(spell.list >= 0);
        CHECK(spell.list <= 7);
        CHECK(spell.level >= 0);
        CHECK(spell.level < 9);
        CHECK_FALSE(spell.resref.empty());
        CHECK(spell.resref.size() <= 8);
        if (!spell.name.empty())
            hasNamedSpell = true;
        if (iconName.empty() && !spell.icon.empty())
            iconName = spell.icon;
    }
    CHECK(hasNamedSpell);
    REQUIRE_FALSE(iconName.empty());
    render_surfaces::RenderScope renderScope;
    REQUIRE(renderScope.Ok());
    std::vector<unsigned char> png;
    REQUIRE(DecodeAssetTest(iconName, &png));
    std::vector<uint32_t> decoded;
    int width = 0;
    int height = 0;
    REQUIRE(platform::ReadPng(png, &decoded, &width, &height));
    CHECK(width > 0);
    CHECK(height > 0);
    CHECK(decoded.size() == static_cast<size_t>(width) * static_cast<size_t>(height));
    CHECK(ToJson(snapshot).find("\"spells\": [{") != std::string::npos);
}
