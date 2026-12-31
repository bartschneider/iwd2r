#define NOMINMAX
#include <catch2/catch_test_macros.hpp>

#include "CAIAction.h"
#include "CAIGroup.h"
#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CButtonData.h"
#include "CGameAIBase.h"
#include "CGameArea.h"
#include "CGameJournal.h"
#include "CGameSprite.h"
#include "CInfGame.h"
#include "CInfinity.h"
#include "CScreenOptions.h"
#include "CScreenWorld.h"
#include "CResMosaic.h"
#include "CVisibility.h"
#include "CVidMosaic.h"
#include "CompanionTargeting.h"
#include "engine_world.h"
#include "platform/companion.h"
#include "platform/companion_net.h"
#include "platform/png.h"
#include "platform/replay.h"
#include "platform/ui_pack.h"

#include <zlib.h>
#include "render_surfaces.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <cstdlib>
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

// Restores the registered snapshot reader (the engine's ReadSnapshot from
// CompanionSources.cpp) after a test installs a fake one.
struct SnapshotReaderGuard {
    explicit SnapshotReaderGuard(SnapshotReader reader)
        : previous(SetSnapshotReader(reader))
    {
    }
    ~SnapshotReaderGuard() { SetSnapshotReader(previous); }
    SnapshotReader previous;
};

struct ReplayGuard {
    ~ReplayGuard() { platform::replay::SetActiveForTest(0); }
};

std::atomic<int> g_fakeReaderCalls { 0 };

// A deterministic snapshot source for the SampleWorld/Pump unit tests: it
// never touches the engine and fills a recognisable, internally consistent
// snapshot every time it is called.
void FakeSnapshotReader(Snapshot* snapshot)
{
    g_fakeReaderCalls.fetch_add(1);
    snapshot->ready = true;
    snapshot->hasGame = true;
    snapshot->screen = "sampled";
    snapshot->area = "TESTSAMPLE";
    snapshot->areaName = "Test Sample Area";
    snapshot->partyGold = 123;
    Member member;
    member.id = 7;
    member.present = true;
    member.name = "CONCURRENT";
    member.hp = 42;
    member.maxHp = 42;
    snapshot->party.push_back(member);
}

// One HTTP request over loopback, returning the raw response (Connection: close).
std::string HttpExchange(int port, const std::string& method, const std::string& target, const std::string& tokenHeader = std::string(), const std::string& body = std::string())
{
    std::string request = method + " " + target + " HTTP/1.1\r\nHost: 127.0.0.1\r\n";
    if (!tokenHeader.empty())
        request += "X-Companion-Token: " + tokenHeader + "\r\n";
    if (!body.empty()) {
        request += "Content-Type: application/json\r\nContent-Length: " + std::to_string(body.size()) + "\r\n";
    }
    request += "\r\n";
    request += body;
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

// Builds a valid 4x HD mosaic override (ui/<name>.HDM) from the game's own
// tiles: every tile is 4x nearest-neighbour with the same check CRC, so the
// decoder's HD path accepts it exactly as the pack pipeline's output.
bool WriteHdm(const std::string& name, const std::filesystem::path& file)
{
    CVidMosaic mosaic;
    mosaic.SetResRef(CResRef(name.c_str()), FALSE, TRUE);
    CResMosaic* res = mosaic.pRes;
    if (!res || !res->Demand() || !res->m_pHeader)
        return false;
    const int across = res->m_pHeader->nXTiles;
    const int down = res->m_pHeader->nYTiles;
    const int tileSize = res->m_pHeader->nTileSize;
    const int width = res->m_pHeader->nWidth;
    const int height = res->m_pHeader->nHeight;
    struct Piece {
        int w = 0;
        int h = 0;
        uint32_t check = 0;
        std::vector<unsigned char> packed;
    };
    std::vector<Piece> pieces;
    for (int tile = 0; tile < across * down; ++tile) {
        const int tx = tile % across;
        const int ty = tile / across;
        const int tw = std::min(tileSize, width - tx * tileSize);
        const int th = std::min(tileSize, height - ty * tileSize);
        std::vector<uint32_t> pixels(static_cast<size_t>(tw) * th);
        RGBQUAD* palette = res->GetTilePalette(static_cast<UINT>(tile));
        BYTE* data = res->GetTileData(static_cast<UINT>(tile), FALSE);
        if (!palette || !data)
            continue;
        for (int i = 0; i < tw * th; ++i) {
            const RGBQUAD& c = palette[data[i]];
            const uint32_t rgb = static_cast<uint32_t>(c.rgbRed) << 16 | static_cast<uint32_t>(c.rgbGreen) << 8 | c.rgbBlue;
            pixels[static_cast<size_t>(i)] = rgb == 0x00FF00u ? 0u : 0xFF000000u | rgb;
        }
        Piece piece;
        piece.w = tw;
        piece.h = th;
        piece.check = platform::ui_pack::Check(pixels);
        const int k = platform::ui_pack::kScale;
        const int W = tw * k;
        const int H = th * k;
        std::vector<unsigned char> raw(1 + static_cast<size_t>(W) * H * 4);
        raw[0] = 4;
        unsigned char* bytes = raw.data() + 1;
        const size_t row = static_cast<size_t>(W) * 4;
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                const uint32_t p = pixels[static_cast<size_t>(y / k) * tw + static_cast<size_t>(x / k)];
                unsigned char* at = bytes + static_cast<size_t>(y) * row + static_cast<size_t>(x) * 4;
                at[0] = static_cast<unsigned char>(p & 0xFF);
                at[1] = static_cast<unsigned char>(p >> 8 & 0xFF);
                at[2] = static_cast<unsigned char>(p >> 16 & 0xFF);
                at[3] = static_cast<unsigned char>(p >> 24 & 0xFF);
            }
            if (y != 0) {
                unsigned char* rowAt = bytes + static_cast<size_t>(y) * row;
                const unsigned char* prev = rowAt - row;
                for (size_t i = 0; i < row; ++i)
                    rowAt[i] = static_cast<unsigned char>(rowAt[i] + prev[i]);
            }
        }
        uLongf packedSize = compressBound(static_cast<uLong>(raw.size()));
        piece.packed.resize(packedSize);
        if (compress2(piece.packed.data(), &packedSize, raw.data(), static_cast<uLong>(raw.size()), Z_BEST_SPEED) != Z_OK) {
            res->Release();
            return false;
        }
        piece.packed.resize(packedSize);
        pieces.push_back(std::move(piece));
    }
    res->Release();
    if (static_cast<int>(pieces.size()) != across * down)
        return false;
    const size_t header = 12 + static_cast<size_t>(pieces.size()) * 16;
    uint32_t offset = static_cast<uint32_t>(header);
    std::vector<unsigned char> out(header);
    const auto u16 = [&](size_t at, uint32_t v) {
        out[at] = static_cast<unsigned char>(v & 0xFF);
        out[at + 1] = static_cast<unsigned char>(v >> 8 & 0xFF);
    };
    const auto u32 = [&](size_t at, uint32_t v) {
        u16(at, v & 0xFFFF);
        u16(at + 2, v >> 16);
    };
    out[0] = 'H';
    out[1] = 'D';
    out[2] = 'U';
    out[3] = '1';
    u16(4, static_cast<uint32_t>(pieces.size()));
    u16(6, platform::ui_pack::kScale);
    u32(8, 0);
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Piece& p = pieces[i];
        const size_t at = 12 + i * 16;
        u16(at, static_cast<uint32_t>(p.w));
        u16(at + 2, static_cast<uint32_t>(p.h));
        u32(at + 4, p.check);
        u32(at + 8, offset);
        u32(at + 12, static_cast<uint32_t>(p.packed.size()));
        out.insert(out.end(), p.packed.begin(), p.packed.end());
        offset += static_cast<uint32_t>(p.packed.size());
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream stream(file, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(stream);
}

struct CommandHandlerGuard {
    explicit CommandHandlerGuard(CommandHandler handler)
        : previous(SetCommandHandler(handler))
    {
    }
    ~CommandHandlerGuard() { SetCommandHandler(previous); }
    CommandHandler previous;
};

struct AssetDecoderGuard {
    explicit AssetDecoderGuard(AssetDecoder decoder)
        : previous(SetAssetDecoder(decoder))
    {
    }
    ~AssetDecoderGuard() { SetAssetDecoder(previous); }
    AssetDecoder previous;
};

std::atomic<int> g_countingCommandCalls { 0 };

CommandReply CountingCommandHandler(const Command& command)
{
    g_countingCommandCalls.fetch_add(1);
    CommandReply reply;
    reply.status = 200;
    reply.body = CommandReplyJson(true, command.seq);
    return reply;
}

std::atomic<int> g_fakeAssetCalls { 0 };

bool FakeAssetDecoder(const AssetRequest&, std::vector<unsigned char>* png, bool* hdUsed)
{
    g_fakeAssetCalls.fetch_add(1);
    if (hdUsed)
        *hdUsed = false;
    if (png) {
        static const unsigned char header[] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
        png->assign(header, header + sizeof(header));
    }
    return true;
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
    Skill skill;
    skill.name = "Alchemy";
    skill.value = 3;
    m.skillsNamed.push_back(skill);
    Item item;
    item.slot = 14;
    item.resref = "AX1H01";
    item.name = "Battle \"Axe\"";
    item.icon = "IAX1H01";
    item.weight = 7;
    item.value = 120;
    item.charges = 2;
    item.itemType = "weapon";
    item.itemTypeId = 25;
    item.equipped = true;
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
    spell.targeted = true;
    m.spells.push_back(spell);
    Spell passive;
    passive.list = 1;
    passive.level = 1;
    passive.id = 43;
    passive.resref = "SPPR201";
    passive.name = "Passive";
    passive.targeted = false;
    m.spells.push_back(passive);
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
    d.id = 777;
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
    CHECK(json.find("\"skills_named\": [{\"name\": \"Alchemy\", \"value\": 3}]") != std::string::npos);
    CHECK(json.find("\"inventory\": [{\"slot\": 14, \"resref\": \"AX1H01\", \"name\": \"Battle \\\"Axe\\\"\", \"icon\": \"IAX1H01\", \"weight\": 7, \"value\": 120, \"charges\": 2, \"item_type\": \"weapon\", \"item_type_id\": 25, \"equipped\": true}]") != std::string::npos);
    CHECK(json.find("\"spells\": [{\"list\": 1, \"level\": 0, \"id\": 42, \"flags\": 0, \"resref\": \"SPPR101\", \"name\": \"Cure Light Wounds\", \"icon\": \"SPPR101C\", \"memorized\": 3, \"castable\": 2, \"targeted\": true, \"desc\": \"\"}, {\"list\": 1, \"level\": 1, \"id\": 43, \"flags\": 0, \"resref\": \"SPPR201\", \"name\": \"Passive\", \"icon\": \"\", \"memorized\": 0, \"castable\": 0, \"targeted\": false, \"desc\": \"\"}]") != std::string::npos);
    CHECK(json.find("\"journal\": [{\"chapter\": 1, \"strref\": 61530, \"time\": 1234, \"type\": 2, \"character\": 255, \"text\": \"A\\\\B\\u000aC\", \"type_label\": \"Quest Complete\", \"time_label\": \"Day 1, 00:00\"}]") != std::string::npos);
    // The second member does not resolve to a sprite: empty name and zeros.
    CHECK(json.find("{\"id\": 999, \"present\": false, \"name\": \"\", \"x\": 0") != std::string::npos);
    CHECK(json.find("\"enemies\": [{\"id\": 54321, \"name\": \"Goblin\\u00e9\"") != std::string::npos);
    CHECK(json.find("\"doors\": [{\"id\": 777, \"name\": \"DOOR01\", \"open\": true, \"locked\": false}]") != std::string::npos);
    CHECK(json.find("\"containers\": []") != std::string::npos);
    CHECK(json.find("\"targeting\": null") != std::string::npos);
    CHECK(json.find("\"capabilities\": {\"targeting\": true, \"pad_udp\": true, \"writes\": [], \"assets_mos\": true, \"assets_map\": true, \"assets_hd\": ") != std::string::npos);

    // The replay flag rides along in the JSON.
    s.replay = true;
    CHECK(ToJson(s).find("\"replay\": true") != std::string::npos);
}

TEST_CASE("companion: the snapshot JSON carries targeting and explored containers", "[companion]")
{
    Snapshot s;
    s.ready = true;
    s.hasGame = true;
    s.screen = "world";
    s.worldActive = true;
    s.targeting.armed = true;
    s.targeting.member = 2;
    s.targeting.name = "Magic \"Missile\"";
    s.targeting.icon = "SPWI110C";
    s.targeting.targetType = 4;
    s.targeting.state = 1;
    Container c;
    c.id = 4321;
    c.name = "CONT01";
    c.kind = "pile";
    s.containers.push_back(c);
    Container box;
    box.id = 4322;
    box.name = "BOX01";
    box.kind = "container";
    s.containers.push_back(box);
    const std::string json = ToJson(s);
    CHECK(json.find("\"targeting\": {\"armed\": true, \"member\": 2, \"name\": \"Magic \\\"Missile\\\"\", \"icon\": \"SPWI110C\", \"target_type\": 4, \"state\": 1}") != std::string::npos);
    CHECK(json.find("\"containers\": [{\"id\": 4321, \"name\": \"CONT01\", \"kind\": \"pile\"}, {\"id\": 4322, \"name\": \"BOX01\", \"kind\": \"container\"}]") != std::string::npos);
    s.targeting = Targeting();
    CHECK(ToJson(s).find("\"targeting\": null") != std::string::npos);
}

TEST_CASE("companion: Companion Bind parses loopback and lan", "[companion]")
{
    BindAddress bind = BindAddress::Lan;
    CHECK(ParseBind("loopback", &bind));
    CHECK(bind == BindAddress::Loopback);
    CHECK(ParseBind(" LAN ", &bind));
    CHECK(bind == BindAddress::Lan);
    CHECK(ParseBind("", &bind));
    CHECK(bind == BindAddress::Loopback);
    CHECK(ParseBind(nullptr, &bind));
    CHECK(bind == BindAddress::Loopback);
    CHECK_FALSE(ParseBind("anywhere", &bind));
    CHECK(bind == BindAddress::Loopback);
}

TEST_CASE("companion: the targeting state machine arms, aims and exits on every condition", "[companion]")
{
    using namespace companion_targeting;
    Machine machine;
    CHECK(machine.phase() == Phase::Idle);
    CHECK_FALSE(machine.armed());
    CHECK(machine.Apply(Event::Aim) == Phase::Idle);
    CHECK(machine.Apply(Event::Arm) == Phase::Armed);
    CHECK(machine.armed());
    CHECK(machine.Apply(Event::Aim) == Phase::Aiming);
    CHECK(machine.aiming());
    CHECK(machine.Apply(Event::Cast) == Phase::Idle);
    CHECK_FALSE(machine.armed());

    // Cancel, screen change and caster death each end an armed request.
    CHECK(machine.Apply(Event::Arm) == Phase::Armed);
    CHECK(machine.Apply(Event::Cancel) == Phase::Idle);
    CHECK(machine.Apply(Event::Arm) == Phase::Armed);
    CHECK(machine.Apply(Event::Aim) == Phase::Aiming);
    CHECK(machine.Apply(Event::ScreenChanged) == Phase::Idle);
    CHECK(machine.Apply(Event::Arm) == Phase::Armed);
    CHECK(machine.Apply(Event::CasterDied) == Phase::Idle);
    // A new target_arm replaces an aiming request.
    CHECK(machine.Apply(Event::Arm) == Phase::Armed);
    CHECK(machine.Apply(Event::Aim) == Phase::Aiming);
    CHECK(machine.Apply(Event::NewArm) == Phase::Armed);
    CHECK(machine.armed());
    machine.Reset();
    CHECK(machine.phase() == Phase::Idle);

    // Refusals and their HTTP status: non-world and busy are 409, the
    // engine-level refusals are 200 with ok:false.
    ArmCheck ok;
    ok.worldActive = true;
    ok.casterPresent = true;
    ok.casterAlive = true;
    ok.abilityKnown = true;
    ok.abilityTargeted = true;
    int status = 0;
    CHECK(CheckArm(ok, &status).empty());
    CHECK(status == 200);
    ArmCheck bad = ok;
    bad.worldActive = false;
    CHECK(CheckArm(bad, &status) == "not_world");
    CHECK(status == 409);
    bad = ok;
    bad.engineState = 2;
    CHECK(CheckArm(bad, &status) == "not_ready");
    CHECK(status == 409);
    bad = ok;
    bad.casterPresent = false;
    CHECK(CheckArm(bad, &status) == "no_member");
    CHECK(status == 200);
    bad = ok;
    bad.casterAlive = false;
    CHECK(CheckArm(bad, &status) == "member_dead");
    CHECK(status == 200);
    bad = ok;
    bad.abilityKnown = false;
    CHECK(CheckArm(bad, &status) == "unknown_ability");
    CHECK(status == 200);
    bad = ok;
    bad.abilityTargeted = false;
    CHECK(CheckArm(bad, &status) == "not_targeted");
    CHECK(status == 200);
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
    const AssetLookup lookup = [&](const AssetRequest& request) -> AssetResponse {
        if (request.name == "SPWI101C" && request.type == "bam" && request.frame == 0)
            return { 200, pngBytes, "" };
        if (request.name == "MISSING")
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

TEST_CASE("companion: command JSON parses, replies encode and the sequence cache dedupes", "[companion]")
{
    Command command;
    std::string error;
    REQUIRE(ParseCommand("{\"seq\":42,\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2,\"resref\":\"SPWI110\",\"slot\":24}}", &command, &error));
    CHECK(command.seq == 42);
    CHECK(command.cmd == "target_arm");
    CHECK(command.member == 0);
    CHECK(command.kind == "spell");
    CHECK(command.list == 5);
    CHECK(command.level == 2);
    CHECK(command.resref == "SPWI110");
    CHECK(command.slot == 24);

    REQUIRE(ParseCommand("{\"seq\": 7, \"cmd\": \"target_arm\", \"args\": {\"member\": 1, \"kind\": \"item\", \"slot\": 24, \"resref\": \"AX1H01\"}}", &command, &error));
    CHECK(command.kind == "item");
    CHECK(command.member == 1);
    CHECK(command.slot == 24);
    CHECK(command.resref == "AX1H01");
    CHECK(command.list == -1);
    CHECK(command.level == -1);

    REQUIRE(ParseCommand("{\"seq\":8,\"cmd\":\"target_cancel\",\"args\":{}}", &command, &error));
    CHECK(command.cmd == "target_cancel");
    REQUIRE(ParseCommand("{\"seq\":9,\"cmd\":\"target_cancel\"}", &command, &error));

    // Malformed or incomplete bodies are rejected.
    CHECK_FALSE(ParseCommand("", &command, &error));
    CHECK_FALSE(ParseCommand("{", &command, &error));
    CHECK_FALSE(ParseCommand("[]", &command, &error));
    CHECK_FALSE(ParseCommand("{\"cmd\":\"target_cancel\"}", &command, &error)); // no seq
    CHECK_FALSE(ParseCommand("{\"seq\":\"1\",\"cmd\":\"target_cancel\"}", &command, &error)); // seq not a number
    CHECK_FALSE(ParseCommand("{\"seq\":1.5,\"cmd\":\"target_cancel\"}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1,\"cmd\":\"equip\",\"args\":{}}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1,\"cmd\":\"target_arm\"}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1,\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"potion\",\"slot\":1}}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1,\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2}}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1,\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"item\"}}", &command, &error));
    CHECK_FALSE(ParseCommand("{\"seq\":1,\"cmd\":\"target_arm\",\"args\":{\"member\":\"x\",\"kind\":\"item\",\"slot\":1}}", &command, &error));
    // Escapes in a string arg still parse.
    REQUIRE(ParseCommand("{\"seq\":2,\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"resref\":\"SPWI\\u0031\\u0031\\u0030\"}}", &command, &error));
    CHECK(command.resref == "SPWI110");
    // Optional boot id (default empty for old clients).
    REQUIRE(ParseCommand("{\"seq\":3,\"cmd\":\"target_cancel\"}", &command, &error));
    CHECK(command.boot.empty());
    REQUIRE(ParseCommand("{\"seq\":4,\"boot\":\"page-boot-1\",\"cmd\":\"target_cancel\"}", &command, &error));
    CHECK(command.boot == "page-boot-1");
    CHECK_FALSE(ParseCommand("{\"seq\":5,\"boot\":7,\"cmd\":\"target_cancel\"}", &command, &error));

    CHECK(CommandReplyJson(true, 42) == "{\"ok\":true,\"seq\":42}");
    CHECK(CommandReplyJson(false, 43, "not_world", "no \"world\"") == "{\"ok\":false,\"seq\":43,\"code\":\"not_world\",\"message\":\"no \\\"world\\\"\"}");

    SequenceCache cache;
    SequenceKey cacheKey;
    cacheKey.boot = "boot-1";
    cacheKey.seq = 42;
    cacheKey.cmd = "target_cancel";
    cacheKey.argsHash = CommandArgsHash(Command());
    int status = 0;
    std::string reply;
    const auto t0 = std::chrono::steady_clock::now();
    CHECK_FALSE(cache.Lookup(cacheKey, &status, &reply, t0));
    cache.Record(cacheKey, 200, "{\"ok\":true,\"seq\":42}", t0);
    CHECK(cache.Lookup(cacheKey, &status, &reply, t0 + std::chrono::seconds(59)));
    CHECK(status == 200);
    CHECK(reply == "{\"ok\":true,\"seq\":42}");
    // Entries expire after 60 s.
    CHECK_FALSE(cache.Lookup(cacheKey, &status, &reply, t0 + std::chrono::seconds(61)));
    // Any key component change is a different command (P0-2 collisions).
    SequenceKey otherSeq = cacheKey;
    otherSeq.seq = 41;
    CHECK_FALSE(cache.Lookup(otherSeq, &status, &reply, t0));
    SequenceKey otherCmd = cacheKey;
    otherCmd.cmd = "target_arm";
    CHECK_FALSE(cache.Lookup(otherCmd, &status, &reply, t0));
    SequenceKey otherBoot = cacheKey;
    otherBoot.boot = "boot-2";
    CHECK_FALSE(cache.Lookup(otherBoot, &status, &reply, t0));
    SequenceKey otherArgs = cacheKey;
    otherArgs.argsHash = "different";
    CHECK_FALSE(cache.Lookup(otherArgs, &status, &reply, t0));
    SequenceKey nextKey = cacheKey;
    nextKey.seq = 43;
    cache.Record(nextKey, 409, "{\"ok\":false,\"seq\":43}", t0);
    CHECK_FALSE(cache.Lookup(cacheKey, &status, &reply, t0));
    CHECK(cache.Lookup(nextKey, &status, &reply, t0));
    CHECK(status == 409);
    cache.Clear();
    CHECK_FALSE(cache.Lookup(nextKey, &status, &reply, t0));

    // Content-Length is parsed from the request head; the token header still wins.
    HttpRequest request;
    REQUIRE(ParseHttpRequest("POST /api/command HTTP/1.1\r\nX-Companion-Token: secret\r\nContent-Length: 35\r\n\r\n", &request));
    CHECK(request.method == "POST");
    CHECK(request.path == "/api/command");
    CHECK(request.token == "secret");
    CHECK(request.contentLength == 35);
    CHECK_FALSE(ParseHttpRequest("POST /api/command HTTP/1.1\r\nContent-Length: 999999\r\n\r\n", &request));

    // The command endpoint envelope: 405, 401, 503, 400 and the submit path.
    const std::string body = "{\"seq\":42,\"cmd\":\"target_cancel\",\"args\":{}}";
    CommandSubmit submit = [&](const HttpRequest&, const Command& command) {
        CommandReply r;
        r.status = 200;
        r.body = CommandReplyJson(true, command.seq);
        return r;
    };
    HttpRequest post;
    post.method = "GET";
    post.path = "/api/command";
    post.token = "secret";
    std::string response = HandleCommandHttpRequest(post, "secret", false, submit);
    CHECK(StartsWith(response, "HTTP/1.1 405 Method Not Allowed\r\n"));
    CHECK(response.find("Allow: POST") != std::string::npos);

    post.method = "POST";
    post.token = "wrong";
    post.body = body;
    response = HandleCommandHttpRequest(post, "secret", false, submit);
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));
    // Token is checked before the method rule: a GET with a wrong token is
    // 401, not 405.
    HttpRequest wrongTokenGet = post;
    wrongTokenGet.method = "GET";
    response = HandleCommandHttpRequest(wrongTokenGet, "secret", false, submit);
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));

    post.token = "secret";
    response = HandleCommandHttpRequest(post, "secret", true, submit);
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));

    post.body = "{bad";
    response = HandleCommandHttpRequest(post, "secret", false, submit);
    CHECK(StartsWith(response, "HTTP/1.1 400 Bad Request\r\n"));
    CHECK(response.find("\"code\":\"bad_command\"") != std::string::npos);

    post.body = body;
    response = HandleCommandHttpRequest(post, "secret", false, submit);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("{\"ok\":true,\"seq\":42}") != std::string::npos);

    CommandReply refused;
    refused.status = 409;
    refused.body = CommandReplyJson(false, 42, "not_world", "world not active");
    const CommandSubmit refuse = [&](const HttpRequest&, const Command&) { return refused; };
    response = HandleCommandHttpRequest(post, "secret", false, refuse);
    CHECK(StartsWith(response, "HTTP/1.1 409 Conflict\r\n"));
    CHECK(response.find("\"code\":\"not_world\"") != std::string::npos);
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

TEST_CASE("companion: a stalled client does not delay /api/snapshot or shutdown", "[companion]")
{
    CompanionGuard guard;
    ForgetWorld();
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    Pump();
    // Open a connection that sends nothing: it occupies at most one worker
    // for its 1 s read deadline.
    net::Handle stalled = net::kInvalid;
    REQUIRE(net::LoopbackOpen(port, &stalled));
    const auto start = std::chrono::steady_clock::now();
    std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(elapsedMs < 800);
    net::CloseClient(stalled);
    // Shutdown stays bounded even with the stalled connection still open.
    net::Handle stalledTwo = net::kInvalid;
    REQUIRE(net::LoopbackOpen(port, &stalledTwo));
    const auto stopStart = std::chrono::steady_clock::now();
    SetEnabled(false);
    const auto stopMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - stopStart).count();
    CHECK(stopMs < 2500);
    net::CloseClient(stalledTwo);
    CHECK_FALSE(Listening());
}

TEST_CASE("companion: POST /api/command answers through the main thread pump", "[companion]")
{
    CompanionGuard guard;
    companion_targeting::ResetForTest();
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    REQUIRE(token.size() == 32);
    Pump();

    auto post = [&](const std::string& target, const std::string& tokenHeader, const std::string& body) {
        std::string response;
        std::atomic<bool> done { false };
        std::thread client([&] {
            response = HttpExchange(port, "POST", target, tokenHeader, body);
            done.store(true);
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!done.load() && std::chrono::steady_clock::now() < deadline) {
            Pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        client.join();
        REQUIRE(done.load());
        return response;
    };

    // Non-POST and bad tokens are refused before the queue.
    std::string response = HttpGet(port, "/api/command?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 405 Method Not Allowed\r\n"));
    CHECK(response.find("Allow: POST") != std::string::npos);
    response = post("/api/command", "wrong", "{\"seq\":1,\"cmd\":\"target_cancel\"}");
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));

    // Bad JSON is 400, no pump needed.
    std::string badBody;
    std::atomic<bool> badDone { false };
    std::thread badClient([&] {
        badBody = HttpExchange(port, "POST", "/api/command", token, "{nope");
        badDone.store(true);
    });
    badClient.join();
    CHECK(StartsWith(badBody, "HTTP/1.1 400 Bad Request\r\n"));

    // target_cancel works with the token in the header, through the engine
    // command handler (idle cancel is ok).
    response = post("/api/command", token, "{\"seq\":42,\"cmd\":\"target_cancel\",\"args\":{}}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("{\"ok\":true,\"seq\":42}") != std::string::npos);

    // A duplicate seq returns the cached reply; the token also works in ?t=.
    response = post("/api/command?t=" + token, "", "{\"seq\":42,\"cmd\":\"target_cancel\",\"args\":{}}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("{\"ok\":true,\"seq\":42}") != std::string::npos);

    // Without a world screen target_arm is refused with 409 not_world (or
    // 503 when no engine is started, depending on test order).
    response = post("/api/command", token, "{\"seq\":43,\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2,\"resref\":\"SPWI110\"}}");
    CHECK((StartsWith(response, "HTTP/1.1 409 Conflict\r\n") || StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n")));
    CHECK(response.find("\"ok\":false") != std::string::npos);

    // In replay the command endpoint answers 503 and never drains the queue.
    platform::replay::SetActiveForTest(1);
    Pump();
    response = post("/api/command", token, "{\"seq\":44,\"cmd\":\"target_cancel\",\"args\":{}}");
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    platform::replay::SetActiveForTest(0);
    Pump();
    SetEnabled(false);
    companion_targeting::ResetForTest();
}

TEST_CASE("companion: Companion Bind=lan listens on all interfaces with the same token", "[companion]")
{
    CompanionGuard guard;
    SetPort(0);
    SetBind(BindAddress::Lan);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    Pump();
    std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    response = HttpGet(port, "/api/snapshot");
    CHECK(StartsWith(response, "HTTP/1.1 401 Unauthorized\r\n"));
    SetEnabled(false);
    SetBind(BindAddress::Loopback);
    CHECK(GetBind() == BindAddress::Loopback);
}

TEST_CASE("companion: /api/asset serves cached PNGs with the token", "[companion]")
{
    CompanionGuard guard;
    const std::string dir = UniqueTempDir("cache");
    std::filesystem::create_directories(dir);
    const uint32_t pixels[4] = { 0x00FF0000, 0x0000FF00, 0x000000FF, 0x00FFFFFF };
    const std::string file = (std::filesystem::path(dir) / "v3_CACHEME.png").string();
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

TEST_CASE("companion: PNG encoder writes ARGB pixels in R, G, B, A scanline order", "[companion]")
{
    // 0xAARRGGBB: cyan spell icon pixel and cool IWD2 stone pixel.
    const uint32_t pixels[2] = { 0xFF14B4FFu, 0xFF5A5F69u };
    std::vector<unsigned char> png;
    REQUIRE(platform::EncodePngRgba(pixels, 2, 1, 8, &png));
    REQUIRE(png.size() > 33);
    CHECK(png[24] == 8); // bit depth
    CHECK(png[25] == 6); // RGBA colour type
    auto u32 = [&png](size_t at) {
        return (uint32_t(png[at]) << 24) | (uint32_t(png[at + 1]) << 16) | (uint32_t(png[at + 2]) << 8) | uint32_t(png[at + 3]);
    };
    std::vector<unsigned char> idat;
    for (size_t at = 8; at + 12 <= png.size();) {
        const size_t size = u32(at);
        REQUIRE(at + 12 + size <= png.size());
        if (std::memcmp(&png[at + 4], "IDAT", 4) == 0)
            idat.insert(idat.end(), png.begin() + static_cast<std::ptrdiff_t>(at + 8),
                png.begin() + static_cast<std::ptrdiff_t>(at + 8 + size));
        at += size + 12;
    }
    REQUIRE_FALSE(idat.empty());
    std::vector<unsigned char> raw(1 + 2 * 4 + 16);
    uLongf rawSize = static_cast<uLongf>(raw.size());
    REQUIRE(uncompress(raw.data(), &rawSize, idat.data(), static_cast<uLong>(idat.size())) == Z_OK);
    raw.resize(rawSize);
    const std::vector<unsigned char> expected = {
        0, // filter None
        20, 180, 255, 255, // cyan: R, G, B, A
        90, 95, 105, 255 // stone: R, G, B, A
    };
    CHECK(raw == expected);
}

TEST_CASE("companion: Pump publishes only what SampleWorld read, never the reader itself", "[companion]")
{
    CompanionGuard guard;
    ForgetWorld();
    g_fakeReaderCalls.store(0);
    SnapshotReaderGuard reader(&FakeSnapshotReader);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    REQUIRE(token.size() == 32);

    // No SampleWorld yet: Pump must not touch the reader and serves a valid
    // loading snapshot instead of a stale or half-built one.
    Pump();
    std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_fakeReaderCalls.load() == 0);
    CHECK(response.find("\"loading\": true") != std::string::npos);
    CHECK(response.find("\"ready\": false") != std::string::npos);
    CHECK(response.find("TESTSAMPLE") == std::string::npos);

    // SampleWorld reads the engine on the AI thread; Pump only publishes the
    // copy and never calls the reader again.
    SampleWorld();
    CHECK(g_fakeReaderCalls.load() == 1);
    Pump();
    response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(g_fakeReaderCalls.load() == 1);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("\"loading\": false") != std::string::npos);
    CHECK(response.find("\"screen\": \"sampled\"") != std::string::npos);
    CHECK(response.find("\"area\": \"TESTSAMPLE\"") != std::string::npos);
    CHECK(response.find("\"name\": \"CONCURRENT\"") != std::string::npos);
    CHECK(response.find("\"gold\": 123") != std::string::npos);

    // The AI-thread sample is throttled to ~250 ms; a second call right away
    // does not read the engine again.
    SampleWorld();
    CHECK(g_fakeReaderCalls.load() == 1);
    SetEnabled(false);
}

TEST_CASE("companion: ForgetWorld stops serving the pre-load snapshot until the next SampleWorld", "[companion]")
{
    CompanionGuard guard;
    ForgetWorld();
    g_fakeReaderCalls.store(0);
    SnapshotReaderGuard reader(&FakeSnapshotReader);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();

    SampleWorld();
    REQUIRE(g_fakeReaderCalls.load() == 1);
    Pump();
    std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(response.find("TESTSAMPLE") != std::string::npos);
    CHECK(response.find("\"loading\": false") != std::string::npos);

    // A loading screen: the pre-load sample is gone at once, even before Pump.
    ForgetWorld();
    response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("TESTSAMPLE") == std::string::npos);
    CHECK(response.find("\"screen\": \"sampled\"") == std::string::npos);

    // The next Pump publishes the explicit loading state, not the old sample,
    // and never calls the reader on its own.
    Pump();
    response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(g_fakeReaderCalls.load() == 1);
    CHECK(response.find("\"loading\": true") != std::string::npos);
    CHECK(response.find("\"ready\": false") != std::string::npos);
    CHECK(response.find("TESTSAMPLE") == std::string::npos);

    // The first SampleWorld after ForgetWorld is on demand (not throttled),
    // and the next Pump publishes the fresh sample straight away.
    SampleWorld();
    CHECK(g_fakeReaderCalls.load() == 2);
    Pump();
    response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(response.find("\"loading\": false") != std::string::npos);
    CHECK(response.find("TESTSAMPLE") != std::string::npos);
    SetEnabled(false);
}

TEST_CASE("companion: SampleWorld and ForgetWorld are clean no-ops with the server off or replay active", "[companion]")
{
    CompanionGuard guard;
    ReplayGuard replayGuard;
    ForgetWorld();
    g_fakeReaderCalls.store(0);
    SnapshotReaderGuard reader(&FakeSnapshotReader);

    // Server stopped: no reader call, ForgetWorld is harmless.
    SetEnabled(false);
    SampleWorld();
    CHECK(g_fakeReaderCalls.load() == 0);
    ForgetWorld();
    CHECK(g_fakeReaderCalls.load() == 0);

    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();

    // Replay: no reader call, ForgetWorld is harmless, the route answers 503.
    platform::replay::SetActiveForTest(1);
    SampleWorld();
    CHECK(g_fakeReaderCalls.load() == 0);
    ForgetWorld();
    CHECK(g_fakeReaderCalls.load() == 0);
    Pump();
    std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));

    // Leaving replay samples again on demand.
    platform::replay::SetActiveForTest(0);
    SampleWorld();
    CHECK(g_fakeReaderCalls.load() == 1);
    Pump();
    response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("\"loading\": false") != std::string::npos);
    CHECK(response.find("TESTSAMPLE") != std::string::npos);
    SetEnabled(false);
}

TEST_CASE("companion: concurrent SampleWorld, ForgetWorld and Pump stay consistent", "[companion]")
{
    CompanionGuard guard;
    ForgetWorld();
    g_fakeReaderCalls.store(0);
    SnapshotReaderGuard reader(&FakeSnapshotReader);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();

    std::atomic<bool> stop { false };
    std::thread sampler([&] {
        for (int i = 0; i < 400 && !stop.load(); ++i) {
            SampleWorld();
            std::this_thread::yield();
        }
    });
    std::thread forgetter([&] {
        for (int i = 0; i < 400 && !stop.load(); ++i) {
            ForgetWorld();
            std::this_thread::yield();
        }
    });
    for (int i = 0; i < 400; ++i) {
        Pump();
        std::this_thread::yield();
    }
    stop.store(true);
    sampler.join();
    forgetter.join();

    // After the storm, a pump publishes either the loading state or a
    // complete, uncorrupted sample (never a torn snapshot).
    Pump();
    const std::string response = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    const bool loading = response.find("\"loading\": true") != std::string::npos;
    const bool sampled = response.find("\"loading\": false") != std::string::npos;
    CHECK((loading || sampled));
    CHECK(response.find("\"replay\": false") != std::string::npos);
    if (sampled) {
        CHECK(response.find("\"screen\": \"sampled\"") != std::string::npos);
        CHECK(response.find("\"area\": \"TESTSAMPLE\"") != std::string::npos);
        CHECK(response.find("\"name\": \"CONCURRENT\"") != std::string::npos);
        CHECK(response.find("\"hp\": 42, \"max_hp\": 42") != std::string::npos);
        CHECK(response.find("\"gold\": 123") != std::string::npos);
    }
    SampleWorld();
    Pump();
    const std::string fresh = HttpGet(port, "/api/snapshot?t=" + token);
    CHECK(fresh.find("\"loading\": false") != std::string::npos);
    CHECK(fresh.find("TESTSAMPLE") != std::string::npos);
    CHECK(fresh.find("\"name\": \"CONCURRENT\"") != std::string::npos);
    SetEnabled(false);
}

TEST_CASE("companion: concurrent targeting Read vs arm/cancel stays intact", "[companion]")
{
    using namespace companion_targeting;
    ResetForTest();
    const std::string nameA(256, 'A');
    const std::string nameB(256, 'B');
    const std::string iconA(64, 'X');
    const std::string iconB(64, 'Y');
    std::atomic<bool> bad { false };
    std::thread writer([&] {
        for (int i = 0; i < 20000; ++i) {
            if (i % 3 == 0) {
                ResetForTest();
                continue;
            }
            Targeting t;
            t.armed = true;
            t.member = i % 6;
            t.name = (i & 1) ? nameA : nameB;
            t.icon = (i & 1) ? iconA : iconB;
            t.targetType = 3;
            SetArmedForTest(t);
        }
        ResetForTest();
    });
    auto readerLoop = [&] {
        for (int i = 0; i < 30000; ++i) {
            Targeting out;
            Read(&out);
            if (!out.armed) {
                if (!out.name.empty() || !out.icon.empty() || out.member != 0)
                    bad.store(true);
                continue;
            }
            if (out.member < 0 || out.member >= 6 || out.targetType != 3) {
                bad.store(true);
                continue;
            }
            const bool a = out.name == nameA && out.icon == iconA;
            const bool b = out.name == nameB && out.icon == iconB;
            if (!a && !b)
                bad.store(true);
        }
    };
    std::thread reader1(readerLoop);
    std::thread reader2(readerLoop);
    writer.join();
    reader1.join();
    reader2.join();
    ResetForTest();
    CHECK_FALSE(bad.load());
}

TEST_CASE("companion: command sequence cache keys boot, seq, cmd and args", "[companion]")
{
    CompanionGuard guard;
    g_countingCommandCalls.store(0);
    CommandHandlerGuard handlerGuard(&CountingCommandHandler);
    ForgetWorld();
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    int port = Port();
    std::string token = Token();
    REQUIRE(token.size() == 32);
    Pump();
    auto post = [&](const std::string& body) {
        std::string response;
        std::atomic<bool> done { false };
        std::thread client([&] {
            response = HttpExchange(port, "POST", "/api/command", token, body);
            done.store(true);
        });
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!done.load() && std::chrono::steady_clock::now() < deadline) {
            Pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        client.join();
        REQUIRE(done.load());
        return response;
    };
    // First execution.
    std::string response = post("{\"seq\":1,\"boot\":\"a\",\"cmd\":\"target_cancel\"}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 1);
    // Exact retry is answered from the cache.
    response = post("{\"seq\":1,\"boot\":\"a\",\"cmd\":\"target_cancel\"}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 1);
    // Same seq and boot but a different cmd MUST execute.
    response = post("{\"seq\":1,\"boot\":\"a\",\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2,\"resref\":\"SPWI110\"}}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 2);
    // Same seq with a new boot (page reload) MUST execute.
    response = post("{\"seq\":1,\"boot\":\"b\",\"cmd\":\"target_cancel\"}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 3);
    // Same seq, boot and cmd but different args MUST execute.
    response = post("{\"seq\":2,\"boot\":\"c\",\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2,\"resref\":\"SPWI110\"}}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 4);
    response = post("{\"seq\":2,\"boot\":\"c\",\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2,\"resref\":\"SPWI111\"}}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 5);
    // SetEnabled clears the cache: the same last key executes again.
    SetEnabled(false);
    SetEnabled(true);
    REQUIRE(Listening());
    port = Port();
    token = Token();
    REQUIRE(token.size() == 32);
    Pump();
    response = post("{\"seq\":2,\"boot\":\"c\",\"cmd\":\"target_arm\",\"args\":{\"member\":0,\"kind\":\"spell\",\"list\":5,\"level\":2,\"resref\":\"SPWI111\"}}");
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_countingCommandCalls.load() == 6);
    SetEnabled(false);
}

TEST_CASE("companion: a timed-out command reply is dropped and never executed later", "[companion]")
{
    CompanionGuard guard;
    g_countingCommandCalls.store(0);
    CommandHandlerGuard handlerGuard(&CountingCommandHandler);
    ForgetWorld();
    SetCommandTimeoutMsForTest(60);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    Pump();
    std::string response;
    std::thread client([&] {
        response = HttpExchange(port, "POST", "/api/command", token, "{\"seq\":90,\"cmd\":\"target_cancel\"}");
    });
    client.join();
    SetCommandTimeoutMsForTest(0);
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    CHECK(response.find("command not answered") != std::string::npos);
    for (int i = 0; i < 4; ++i) {
        Pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    // The expired job was dropped by ProcessPendingCommands: the handler
    // never ran after the caller was told 503.
    CHECK(g_countingCommandCalls.load() == 0);
    SetEnabled(false);
}

TEST_CASE("companion: asset requests are refused while loading and never decoded", "[companion]")
{
    CompanionGuard guard;
    ForgetWorld();
    g_fakeReaderCalls.store(0);
    g_fakeAssetCalls.store(0);
    SnapshotReaderGuard reader(&FakeSnapshotReader);
    AssetDecoderGuard decoder(&FakeAssetDecoder);
    const std::string dir = UniqueTempDir("loading_assets");
    SetCacheDir(dir);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    const int port = Port();
    const std::string token = Token();
    Pump();
    const auto start = std::chrono::steady_clock::now();
    std::string response = HttpGet(port, "/api/asset?t=" + token + "&name=LOADING1");
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - start).count();
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    CHECK(g_fakeAssetCalls.load() == 0);
    CHECK(elapsedMs < 1500);

    // After a real sample and pump the asset decodes normally.
    SampleWorld();
    Pump();
    std::string okResponse;
    std::atomic<bool> done { false };
    std::thread client([&] {
        okResponse = HttpGet(port, "/api/asset?t=" + token + "&name=LOADING2");
        done.store(true);
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!done.load() && std::chrono::steady_clock::now() < deadline) {
        Pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    client.join();
    REQUIRE(done.load());
    CHECK(StartsWith(okResponse, "HTTP/1.1 200 OK\r\n"));
    CHECK(g_fakeAssetCalls.load() == 1);

    // ForgetWorld: the next fresh asset request is refused, never decoded.
    ForgetWorld();
    response = HttpGet(port, "/api/asset?t=" + token + "&name=LOADING3");
    CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    CHECK(g_fakeAssetCalls.load() == 1);
    SetEnabled(false);
    SetCacheDir("");
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST_CASE("companion: asset cache eviction removes the oldest files to the caps", "[companion]")
{
    namespace fs = std::filesystem;
    const std::string dir = UniqueTempDir("evict");
    fs::create_directories(dir);
    auto writeFile = [&](const std::string& name, size_t bytes, int ageSeconds) {
        const fs::path path = fs::path(dir) / name;
        std::ofstream out(path, std::ios::binary);
        out << std::string(bytes, 'x');
        out.close();
        fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::seconds(ageSeconds));
        return path;
    };
    const fs::path a = writeFile("v3_A.png", 10, 400);
    const fs::path b = writeFile("v3_B.png", 10, 300);
    const fs::path c = writeFile("v3_C.png", 10, 200);
    const fs::path d = writeFile("v3_D.png", 10, 100);
    // File cap: oldest two go, newest two stay.
    CHECK(EvictAssetCache(dir, 1000000, 2) == 2);
    CHECK_FALSE(fs::exists(a));
    CHECK_FALSE(fs::exists(b));
    CHECK(fs::exists(c));
    CHECK(fs::exists(d));
    // Byte cap: c (10) + d (10) + e (50) + f (50) = 120 > 100; drop oldest.
    const fs::path e = writeFile("v3_E.png", 50, 50);
    const fs::path f = writeFile("v3_F.png", 50, 10);
    CHECK(EvictAssetCache(dir, 100, 10) == 2);
    CHECK_FALSE(fs::exists(c));
    CHECK_FALSE(fs::exists(d));
    CHECK(fs::exists(e));
    CHECK(fs::exists(f));
    std::error_code ec;
    fs::remove_all(dir, ec);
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
    // SKILLS.2DA names ride beside the legacy 64-entry skills array.
    CHECK_FALSE(member.skillsNamed.empty());
    for (size_t k = 0; k < member.skillsNamed.size(); ++k) {
        CHECK_FALSE(member.skillsNamed[k].name.empty());
        CHECK(member.skillsNamed[k].value == member.skills[k]);
    }
    // Every carried item is reported with its engine slot, resref and icon,
    // plus the read-only CItem metadata (weight/value/charges/type/equipped).
    CHECK_FALSE(member.inventory.empty());
    for (const Item& item : member.inventory) {
        CHECK(item.slot >= 0);
        CHECK(item.slot < 51);
        CHECK_FALSE(item.resref.empty());
        CHECK(item.resref.size() <= 8);
        CHECK_FALSE(item.itemType.empty());
        CHECK((item.itemType == "weapon" || item.itemType == "armor" || item.itemType == "shield"
            || item.itemType == "potion" || item.itemType == "scroll" || item.itemType == "accessory"
            || item.itemType == "other"));
        CHECK(item.weight >= 0);
        CHECK(item.value >= 0);
        CHECK(item.charges >= 0);
        CHECK(item.equipped == ((item.slot >= 0 && item.slot <= 14) || (item.slot >= 43 && item.slot <= 50)));
    }
    CHECK(snapshot.exploredCount > 0);
    // P4a-UI snapshot fields: area name, map size, game clock, member sheet.
    CHECK_FALSE(snapshot.areaName.empty());
    CHECK(snapshot.mapWidth > 0);
    CHECK(snapshot.mapHeight > 0);
    CHECK(snapshot.chapter >= 0);
    CHECK_FALSE(snapshot.gamePhase.empty());
    CHECK_FALSE(snapshot.weather.empty());
    CHECK_FALSE(member.portrait.empty());
    CHECK_FALSE(member.className.empty());
    CHECK_FALSE(member.raceName.empty());
    CHECK(member.maxWeight >= 0);
    CHECK(member.abilities[0] >= 1);
    CHECK(member.abilities[1] >= 1);
    CHECK(member.abilities[2] >= 1);
    CHECK(member.abilities[3] >= 1);
    CHECK(member.abilities[4] >= 1);
    CHECK(member.abilities[5] >= 1);
    {
        const std::string json = ToJson(snapshot);
        CHECK(json.find("\"area_name\": ") != std::string::npos);
        CHECK(json.find("\"map_size\": {\"w\": ") != std::string::npos);
        CHECK(json.find("\"combat_log\": [") != std::string::npos);
        CHECK(json.find("\"portrait\": \"") != std::string::npos);
        CHECK(json.find("\"abilities\": {\"str\": ") != std::string::npos);
        CHECK(json.find("\"encumbrance\": {\"weight\": ") != std::string::npos);
        CHECK(json.find("\"skills_named\": [{\"name\": \"") != std::string::npos);
        CHECK(json.find("\"item_type\": \"") != std::string::npos);
    }
    CHECK(snapshot.enemies.size() <= 64);
    for (const Door& door : snapshot.doors) {
        CHECK(door.id >= 0);
        CHECK_FALSE(door.name.empty());
    }
    for (const Container& container : snapshot.containers) {
        CHECK(container.id >= 0);
        CHECK((container.kind == "container" || container.kind == "pile"));
    }
    CHECK(ToJson(snapshot).find("\"capabilities\": {\"targeting\": true, \"pad_udp\": true, \"writes\": [], \"assets_mos\": true, \"assets_map\": true, \"assets_hd\": ") != std::string::npos);
    CHECK(ToJson(snapshot).find("\"targeting\": null") != std::string::npos);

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
            CHECK(entry.typeLabel == "Quest");
            CHECK_FALSE(entry.timeLabel.empty());
            CHECK_FALSE(entry.text.empty());
        }
    }
    CHECK(foundJournal);
    {
        const std::string journalJson = ToJson(withJournal);
        CHECK(journalJson.find("\"type_label\": \"Quest\"") != std::string::npos);
        CHECK(journalJson.find("\"time_label\": \"Day 1, 00:00\"") != std::string::npos);
    }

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
    // P1-7: asset decode is gated on a fresh AI-thread sample, so publish
    // one before requesting the asset over HTTP.
    SampleWorld();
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
    CHECK(std::filesystem::exists(std::filesystem::path(cacheDir) / ("v3_" + assetName + ".png")));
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

TEST_CASE("companion: the Web App is the live seven-view real-asset app", "[companion]")
{
    const std::string html = WebAppHtml();
    // Seven views + persistent party strip + bottom dock + targeting banner.
    for (const char* view : { "map", "party", "gear", "spells", "tactics", "journal", "menu" }) {
        CHECK(html.find(view) != std::string::npos);
    }
    CHECK(html.find("/api/snapshot") != std::string::npos);
    CHECK(html.find("type=mos") != std::string::npos);
    CHECK(html.find("type=bam") != std::string::npos);
    CHECK(html.find("type=bmp") != std::string::npos);
    CHECK(html.find("type=map") != std::string::npos);
    CHECK(html.find("target_arm") != std::string::npos);
    CHECK(html.find("target_cancel") != std::string::npos);
    CHECK(html.find("Iwd2Shell") != std::string::npos);
    CHECK(html.find("m.max_hp") != std::string::npos);
    CHECK(html.find("e.max_hp") != std::string::npos);
    CHECK(html.find("maxHp") == std::string::npos);
    CHECK(html.find("spell.targeted === false") != std::string::npos);
    CHECK(html.find("\"passive\"") != std::string::npos);
    CHECK(html.find("<!doctype html>") != std::string::npos);
    // Handheld typography floor: no CSS font-size below 15px anywhere.
    size_t pos = 0;
    int minFont = 999;
    while ((pos = html.find("font-size:", pos)) != std::string::npos) {
        const int value = std::atoi(html.c_str() + pos + 10);
        if (value > 0 && value < minFont)
            minFont = value;
        ++pos;
    }
    CHECK(minFont >= 15);
    // Handheld polish contracts.
    CHECK(html.find("CAMP &amp; HEAL (TV)") != std::string::npos);
    CHECK(html.find("TV-side · P4c") == std::string::npos);
    CHECK(html.find("clip-path:ellipse(46% 45% at 50% 50%)") != std::string::npos);
    CHECK(html.find("<span class=\"pk\">X</span>") != std::string::npos);
    // Live Fog-of-War + zero-blink movement contract: offscreen map preload,
    // in-place map markers/strip patches and movement-independent fingerprints.
    CHECK(html.find("new Image()") != std::string::npos);
    CHECK(html.find("pre.onload") != std::string::npos);
    CHECK(html.find("&v=") != std::string::npos);
    CHECK(html.find("function syncMapView") != std::string::npos);
    CHECK(html.find("function syncStrip") != std::string::npos);
    CHECK(html.find("function syncTacticsLive") != std::string::npos);
    CHECK(html.find("function viewFingerprint") != std::string::npos);
    CHECK(html.find("data-f=\"hpfill\"") != std::string::npos);
    CHECK(html.find("map-token") != std::string::npos);
    // Responsive tall/narrow second-monitor layout stays layered over the
    // landscape handheld layout and switches at narrow aspect or <= 900px.
    CHECK(html.find("max-aspect-ratio: 11/10") != std::string::npos);
    CHECK(html.find("max-width: 900px") != std::string::npos);
    CHECK(html.find("max-width:499px") != std::string::npos);
    CHECK(html.find("aspect-ratio:4/3") != std::string::npos);
    CHECK(html.find("aspect-ratio:98/64") != std::string::npos);
    CHECK(html.find("function narrowLayout()") != std::string::npos);
    // W5 snapshot enrichment + w116a cosmetic contracts: named skills, item
    // metadata in the gear detail sheet, journal type/time labels, and the
    // wide-layout quick-items margin / scrollable journal tabs.
    CHECK(html.find("skills_named") != std::string::npos);
    CHECK(html.find("function journalTypeLabel") != std::string::npos);
    CHECK(html.find("function journalTimeLabel") != std::string::npos);
    CHECK(html.find("function itemTypeLabel") != std::string::npos);
    CHECK(html.find(".map-quick .mq-slots + .mq-head{margin-top:8px}") != std::string::npos);
    CHECK(html.find(".jtabs{flex:0 1 auto;min-width:0;overflow-x:auto;overflow-y:hidden;flex-wrap:nowrap}") != std::string::npos);
    // MSVC C2026: every raw HTML literal chunk stays under the 16,000-byte limit.
    {
        std::ifstream src(std::string(IWD2R_SOURCE_DIR) + "/platform/companion_ui.cpp", std::ios::binary);
        REQUIRE(src.good());
        const std::string code((std::istreambuf_iterator<char>(src)), std::istreambuf_iterator<char>());
        const std::string open = "R\"HTML(";
        const std::string close = ")HTML\"";
        size_t cursor = 0;
        size_t maxLit = 0;
        int chunks = 0;
        while (true) {
            const size_t a = code.find(open, cursor);
            if (a == std::string::npos) break;
            const size_t b = code.find(close, a + open.size());
            REQUIRE(b != std::string::npos);
            maxLit = std::max(maxLit, b - (a + open.size()));
            ++chunks;
            cursor = b + close.size();
        }
        CHECK(chunks >= 20);
        CHECK(maxLit < 16000);
    }
}

TEST_CASE("companion: the snapshot JSON carries P4a-UI world and member fields", "[companion]")
{
    Snapshot s;
    s.ready = true;
    s.hasGame = true;
    s.screen = "world";
    s.worldActive = true;
    s.area = "AR1000";
    s.areaName = "Targos Docks";
    s.paused = true;
    s.partyAi = true;
    s.chapter = 2;
    s.gameHour = 19;
    s.gameDay = 4;
    s.gamePhase = "dusk";
    s.weather = "snow";
    s.mapWidth = 3200;
    s.mapHeight = 2304;
    s.combatLog.push_back("Line one");
    s.combatLog.push_back("Line \"two\"");
    Member m;
    m.id = 7;
    m.present = true;
    m.name = "Gareth";
    m.portrait = "2MHUM2_L";
    m.className = "Fighter";
    m.raceName = "Human";
    m.ac = 21;
    m.bab = 4;
    m.saveFort = 7;
    m.saveRef = 2;
    m.saveWill = 1;
    m.abilities[0] = 17;
    m.abilities[1] = 13;
    m.abilities[2] = 16;
    m.abilities[3] = 10;
    m.abilities[4] = 11;
    m.abilities[5] = 12;
    m.weight = 68;
    m.maxWeight = 110;
    Effect effect;
    effect.name = "Bless";
    effect.frame = 17;
    m.effects.push_back(effect);
    s.party.push_back(m);
    const std::string json = ToJson(s);
    CHECK(json.find("\"area_name\": \"Targos Docks\"") != std::string::npos);
    CHECK(json.find("\"paused\": true, \"party_ai\": true, \"chapter\": 2") != std::string::npos);
    CHECK(json.find("\"game_time\": {\"hour\": 19, \"day\": 4, \"phase\": \"dusk\", \"weather\": \"snow\"}") != std::string::npos);
    CHECK(json.find("\"map_size\": {\"w\": 3200, \"h\": 2304}") != std::string::npos);
    CHECK(json.find("\"combat_log\": [\"Line one\", \"Line \\\"two\\\"\"]") != std::string::npos);
    CHECK(json.find("\"portrait\": \"2MHUM2_L\", \"class_name\": \"Fighter\", \"race_name\": \"Human\", \"ac\": 21, \"bab\": 4") != std::string::npos);
    CHECK(json.find("\"saves\": {\"fort\": 7, \"ref\": 2, \"will\": 1}") != std::string::npos);
    CHECK(json.find("\"abilities\": {\"str\": 17, \"dex\": 13, \"con\": 16, \"int\": 10, \"wis\": 11, \"cha\": 12}") != std::string::npos);
    CHECK(json.find("\"encumbrance\": {\"weight\": 68, \"max\": 110}") != std::string::npos);
    CHECK(json.find("\"effects\": [{\"icon\": \"STATES2\", \"name\": \"Bless\", \"frame\": 17}]") != std::string::npos);
}

TEST_CASE("companion: /api/asset requests parse, cache keys separate types and HD, replay is 503", "[companion]")
{
    AssetRequest request;
    std::string error;
    REQUIRE(ParseAssetRequest("t=abc&name=spwi101c", &request, &error));
    CHECK(request.name == "SPWI101C");
    CHECK(request.type == "bam");
    CHECK(request.frame == 0);
    CHECK_FALSE(request.hasCrop);
    CHECK(request.mask.empty());
    REQUIRE(ParseAssetRequest("name=guiRec08&type=mos&crop=1,2,3,4&mask=oval", &request, &error));
    CHECK(request.type == "mos");
    CHECK(request.hasCrop);
    CHECK(request.cropX == 1);
    CHECK(request.cropY == 2);
    CHECK(request.cropW == 3);
    CHECK(request.cropH == 4);
    CHECK(request.mask == "oval");
    REQUIRE(ParseAssetRequest("name=MAPICONS&type=bam&frame=22", &request, &error));
    CHECK(request.frame == 22);
    REQUIRE(ParseAssetRequest("name=2MHUM2_L&type=bmp", &request, &error));
    CHECK(request.type == "bmp");
    REQUIRE(ParseAssetRequest("type=map&name=AR1000&v=42", &request, &error));
    CHECK(request.type == "map");
    CHECK(request.name == "AR1000");
    CHECK(request.version == 42);
    REQUIRE(ParseAssetRequest("type=map", &request, &error));
    CHECK(request.name.empty());
    CHECK_FALSE(ParseAssetRequest("type=map&name=AR1000&v=-1", &request, &error));
    CHECK_FALSE(ParseAssetRequest("", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=../x", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=png", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&crop=1,2,3", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&crop=1,2,0,4", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&crop=-1,2,3,4", &request, &error));
    // Absurd crops are refused (P2-8): x+w > 8192 or y+h > 8192.
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&crop=0,0,8193,10", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&crop=8000,0,200,10", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&crop=0,8190,10,4", &request, &error));
    REQUIRE(ParseAssetRequest("name=GUIREC08&type=mos&crop=0,0,8192,8192", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=GUIREC08&type=mos&mask=diamond", &request, &error));
    CHECK_FALSE(ParseAssetRequest("name=MAPICONS&frame=-1", &request, &error));

    // Cache keys include the encoder version (v3: RGBA byte order + inset
    // oval mask), type, frame, crop, mask and the HD flag; old caches are
    // never served.
    AssetRequest plain;
    plain.name = "SPWI101C";
    CHECK(AssetCacheKey(plain, false) == "v3_SPWI101C");
    CHECK(AssetCacheKey(plain, true) != "v3_SPWI101C");
    CHECK(AssetCacheKey(plain, true).find("hd") != std::string::npos);
    AssetRequest frame;
    frame.name = "MAPICONS";
    frame.frame = 22;
    CHECK(AssetCacheKey(frame, false) != AssetCacheKey(plain, false));
    CHECK(AssetCacheKey(frame, false).find("f22") != std::string::npos);
    AssetRequest mos;
    mos.name = "GUIREC08";
    mos.type = "mos";
    mos.hasCrop = true;
    mos.cropX = 1;
    mos.cropY = 2;
    mos.cropW = 3;
    mos.cropH = 4;
    mos.mask = "oval";
    const std::string baseKey = AssetCacheKey(mos, false);
    CHECK(baseKey.find("mos") != std::string::npos);
    CHECK(baseKey.find("c1-2-3-4") != std::string::npos);
    CHECK(baseKey.find("oval") != std::string::npos);
    CHECK(AssetCacheKey(mos, true) != baseKey);
    CHECK(AssetCacheKey(mos, true).find("hd") != std::string::npos);
    mos.mask = "circle";
    CHECK(AssetCacheKey(mos, false) != baseKey);
    mos.hasCrop = false;
    mos.cropX = mos.cropY = mos.cropW = mos.cropH = 0;
    CHECK(AssetCacheKey(mos, false) != baseKey);
    AssetRequest mapOne;
    mapOne.type = "map";
    mapOne.name = "AR1000";
    mapOne.version = 1;
    AssetRequest mapTwo = mapOne;
    mapTwo.version = 2;
    CHECK(AssetCacheKey(mapOne, false).find("_map_v1") != std::string::npos);
    CHECK(AssetCacheKey(mapOne, false) != AssetCacheKey(mapTwo, false));

    // Replay is 503 for every asset type, before any lookup runs.
    HttpRequest asset;
    asset.method = "GET";
    asset.path = "/api/asset";
    asset.token = "secret";
    bool called = false;
    const AssetLookup lookup = [&](const AssetRequest&) -> AssetResponse {
        called = true;
        return { 200, "x", "" };
    };
    for (const char* query : { "name=GUIREC08&type=mos&crop=0,0,2,2", "name=2MHUM2_L&type=bmp", "type=map&name=AR1000" }) {
        asset.query = query;
        const std::string response = HandleHttpRequest(asset, "secret", "{}", true, lookup);
        CHECK(StartsWith(response, "HTTP/1.1 503 Service Unavailable\r\n"));
    }
    CHECK_FALSE(called);
    asset.query = "name=GUIREC08&type=mos&crop=bad";
    const std::string bad = HandleHttpRequest(asset, "secret", "{}", false, lookup);
    CHECK(StartsWith(bad, "HTTP/1.1 400 Bad Request\r\n"));
    CHECK_FALSE(called);
}

TEST_CASE("companion: map assets are no-store while static assets cache for an hour", "[companion]")
{
    const std::string png = std::string("\x89PNG\r\n\x1a\n", 8) + "body";
    const AssetLookup lookup = [&](const AssetRequest&) -> AssetResponse { return { 200, png, "" }; };
    HttpRequest asset;
    asset.method = "GET";
    asset.path = "/api/asset";
    asset.token = "secret";
    for (const char* query : { "type=mos&name=GUIREC08&crop=0,0,2,2", "type=bam&name=GUIBTACT&frame=12", "type=bmp&name=2MHUM2_L" }) {
        asset.query = query;
        const std::string response = HandleHttpRequest(asset, "secret", "{}", false, lookup);
        CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
        CHECK(response.find("Cache-Control: public, max-age=3600") != std::string::npos);
    }
    asset.query = "type=map&name=AR1000&v=42";
    const std::string response = HandleHttpRequest(asset, "secret", "{}", false, lookup);
    CHECK(StartsWith(response, "HTTP/1.1 200 OK\r\n"));
    CHECK(response.find("Cache-Control: no-store") != std::string::npos);
    CHECK(response.find("max-age") == std::string::npos);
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

TEST_CASE("companion: target_arm arms the TV cursor and synthetic A casts on a ground point", "[companion][data]")
{
    if (engine_world::DataDir() == nullptr) {
        SKIP("[iwd2r-skip] IWD2_DATA unset");
    }
    std::string error;
    REQUIRE(engine_world::StartEngine(error));
    INFO(error);
    engine_world::FramePump pump;
    std::vector<BYTE> cre = NamedCharacter("llchar4");
    if (cre.empty()) {
        SKIP("[iwd2r-skip] no llchar4.chr in the Characters folder");
    }
    CGameSprite* sprite = engine_world::NewGameInStartArea(cre);
    REQUIRE(sprite != NULL);
    CInfGame* game = g_pBaldurChitin->GetObjectGame();
    REQUIRE(game != NULL);
    CGameArea* area = game->GetVisibleArea();
    REQUIRE(area != NULL);
    CInfinity* infinity = area->GetInfinity();
    REQUIRE(infinity != NULL);
    CScreenWorld* world = g_pBaldurChitin->m_pEngineWorld;
    REQUIRE(world != NULL);
    CBaldurEngine* previous = g_pBaldurChitin->GetActiveEngine();
    g_pBaldurChitin->pActiveEngine = world;
    if (game->GetGroup()->GetCount() == 0)
        game->SelectCharacter(sprite->GetId(), FALSE);
    REQUIRE(game->GetGroup()->GetCount() > 0);
    const DWORD savedMode = game->GetGameSave()->m_mode;
    game->GetGameSave()->m_mode = 0x1;
    world->m_bCtrlKeyDown = FALSE;
    world->m_bShiftKeyDown = FALSE;

    REQUIRE(sprite->AddKnownSpell(CAIOBJECTTYPE_C_CLERIC, 0, CResRef("SPWI110"), 1, 1, 0));
    REQUIRE(sprite->AddKnownSpell(CAIOBJECTTYPE_C_CLERIC, 0, CResRef("SPPR101"), 1, 1, 0));
    REQUIRE(sprite->AddKnownSpell(CAIOBJECTTYPE_C_CLERIC, 0, CResRef("SPPR106"), 1, 1, 0));

    companion_targeting::ResetForTest();
    game->SetState(0);

    // Idle snapshot: null targeting, capabilities advertised.
    Snapshot idle;
    REQUIRE(ReadSnapshotTest(&idle));
    CHECK(idle.worldActive);
    CHECK_FALSE(idle.targeting.armed);
    CHECK(ToJson(idle).find("\"targeting\": null") != std::string::npos);
    CHECK(ToJson(idle).find("\"capabilities\": {\"targeting\": true, \"pad_udp\": true, \"writes\": [], \"assets_mos\": true, \"assets_map\": true, \"assets_hd\": ") != std::string::npos);

    Command arm;
    arm.seq = 1;
    arm.cmd = "target_arm";
    arm.member = 0;
    arm.kind = "spell";
    arm.list = 1; // cleric list (llchar4 is a cleric)
    arm.level = 0;
    arm.resref = "SPWI110";
    std::string code;
    std::string message;
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 200);
    CHECK(code.empty());
    // SPWI110 targets an object (action type 3): state 2, cast cursor 20.
    CHECK(game->m_nState == 2);
    CHECK(game->GetIconIndex() == 20);
    Snapshot armed;
    REQUIRE(ReadSnapshotTest(&armed));
    REQUIRE(armed.targeting.armed);
    CHECK(armed.targeting.member == 0);
    CHECK(armed.targeting.targetType == 3);
    CHECK(armed.targeting.state == 2);
    CHECK(armed.targeting.icon == "SPWI110C");
    CHECK_FALSE(armed.targeting.name.empty());
    const std::string armedJson = ToJson(armed);
    CHECK(armedJson.find("\"targeting\": {\"armed\": true, \"member\": 0,") != std::string::npos);
    CHECK(armedJson.find("\"icon\": \"SPWI110C\"") != std::string::npos);
    CHECK(armedJson.find("\"target_type\": 3, \"state\": 2}") != std::string::npos);

    // A new target_arm replaces the armed request.
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 200);
    CHECK(code.empty());
    CHECK(game->m_nState == 2);

    // Rejections: external targeting state, non-world screen and a passive
    // ability (which must not be cast by the readiness path).
    CHECK(companion_targeting::CancelFromCommand(Command(), &code, &message) == 200);
    CHECK(game->m_nState == 0);
    CHECK(companion_targeting::CancelFromCommand(Command(), &code, &message) == 200);
    game->m_nState = 1;
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 409);
    CHECK(code == "not_ready");
    game->m_nState = 0;

    g_pBaldurChitin->pActiveEngine = g_pBaldurChitin->m_pEngineOptions;
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 409);
    CHECK(code == "not_world");
    g_pBaldurChitin->pActiveEngine = world;

    Command passive = arm;
    passive.resref = "SPPR106";
    CHECK(companion_targeting::ArmFromCommand(passive, &code, &message) == 200);
    CHECK(code == "not_targeted");
    CHECK(game->m_nState == 0);
    CHECK(sprite->m_queuedActions.IsEmpty());

    // A dead caster is refused.
    const SHORT savedHp = sprite->m_baseStats.m_hitPoints;
    sprite->m_baseStats.m_hitPoints = 0;
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 200);
    CHECK(code == "member_dead");
    sprite->m_baseStats.m_hitPoints = savedHp;

    // Ground-point spell (SPPR101, action type 4): state 1, cast cursor 20.
    Command ground = arm;
    ground.resref = "SPPR101";
    CHECK(companion_targeting::ArmFromCommand(ground, &code, &message) == 200);
    CHECK(code.empty());
    REQUIRE(game->m_nState == 1);
    CHECK(game->GetIconIndex() == 20);
    Snapshot aiming;
    REQUIRE(ReadSnapshotTest(&aiming));
    REQUIRE(aiming.targeting.armed);
    CHECK(aiming.targeting.state == 1);
    CHECK(aiming.targeting.targetType == 4);

    // Synthetic A: the world screen's left click at a ground point runs
    // OnActionButtonClickGround -> UseMagicOnGround and returns state to 0.
    const LONG tile = area->m_visibility.PointToTile(sprite->m_pos);
    area->m_visibility.SetTileExplored(tile);
    const CPoint screenPt = infinity->GetScreenCoordinates(sprite->m_pos);
    world->OnLButtonDown(screenPt);
    world->OnLButtonUp(screenPt);
    CHECK(game->m_nState == 0);
    REQUIRE_FALSE(sprite->m_queuedActions.IsEmpty());
    CAIAction* cast = sprite->m_queuedActions.GetHead();
    REQUIRE(cast != NULL);
    CHECK(cast->m_actionID == CAIAction::SPELLPOINT);
    CHECK(cast->m_string1 == CString("SPPR101"));
    const CPoint castDest = cast->m_dest;
    const CPoint worldPt = castDest;

    companion_targeting::Tick(false);
    Snapshot afterCast;
    REQUIRE(ReadSnapshotTest(&afterCast));
    CHECK_FALSE(afterCast.targeting.armed);

    // The same click through the engine's own UseMagicOnGround path gives
    // the same prepared action (compare with the click above).
    CHECK(companion_targeting::ArmFromCommand(ground, &code, &message) == 200);
    REQUIRE(game->m_nState == 1);
    game->UseMagicOnGround(worldPt);
    CHECK(game->m_nState == 1); // UseMagicOnGround itself does not reset
    REQUIRE_FALSE(sprite->m_queuedActions.IsEmpty());
    CAIAction* direct = sprite->m_queuedActions.GetHead();
    REQUIRE(direct != NULL);
    CHECK(direct->m_actionID == CAIAction::SPELLPOINT);
    CHECK(direct->m_string1 == CString("SPPR101"));
    CHECK(direct->m_dest.x == castDest.x);
    CHECK(direct->m_dest.y == castDest.y);

    // B/right click cancels an armed ground spell through the engine, and
    // the next tick drops the armed record.
    companion_targeting::CancelFromCommand(Command(), &code, &message);
    CHECK(companion_targeting::ArmFromCommand(ground, &code, &message) == 200);
    REQUIRE(game->m_nState == 1);
    world->OnRButtonDown(screenPt);
    world->OnRButtonUp(screenPt);
    CHECK(game->m_nState == 0);
    companion_targeting::Tick(false);
    Snapshot afterCancel;
    REQUIRE(ReadSnapshotTest(&afterCancel));
    CHECK_FALSE(afterCancel.targeting.armed);

    // Screen change exits an armed request.
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 200);
    REQUIRE(game->m_nState == 2);
    g_pBaldurChitin->pActiveEngine = g_pBaldurChitin->m_pEngineOptions;
    companion_targeting::Tick(false);
    CHECK(game->m_nState == 0);
    Snapshot afterScreen;
    REQUIRE(ReadSnapshotTest(&afterScreen));
    CHECK_FALSE(afterScreen.targeting.armed);
    g_pBaldurChitin->pActiveEngine = world;

    // Caster death exits an armed request.
    CHECK(companion_targeting::ArmFromCommand(arm, &code, &message) == 200);
    REQUIRE(game->m_nState == 2);
    sprite->m_baseStats.m_hitPoints = 0;
    companion_targeting::Tick(false);
    CHECK(game->m_nState == 0);
    sprite->m_baseStats.m_hitPoints = savedHp;

    // Replay clears the record and refuses to arm.
    companion_targeting::Tick(true);
    Snapshot afterReplay;
    REQUIRE(ReadSnapshotTest(&afterReplay));
    CHECK_FALSE(afterReplay.targeting.armed);

    companion_targeting::ResetForTest();
    game->SetState(0);
    game->GetGameSave()->m_mode = savedMode;
    g_pBaldurChitin->pActiveEngine = previous;
}


TEST_CASE("companion: MOS crops scale 4x with the HD pack and 1x without", "[companion][data]")
{
    if (engine_world::DataDir() == nullptr) {
        SKIP("[iwd2r-skip] IWD2_DATA unset");
    }
    std::string error;
    REQUIRE(engine_world::StartEngine(error));
    INFO(error);
    platform::ui_pack::SetFolder("");

    AssetRequest request;
    request.type = "mos";
    request.name = "GCOMM008";
    request.hasCrop = true;
    request.cropX = 1;
    request.cropY = 1;
    request.cropW = 4;
    request.cropH = 3;
    std::vector<unsigned char> png;
    REQUIRE(DecodeAssetRequestTest(request, &png));
    std::vector<uint32_t> pixels;
    int width = 0;
    int height = 0;
    REQUIRE(platform::ReadPng(png, &pixels, &width, &height));
    CHECK(width == 4);
    CHECK(height == 3);

    const std::filesystem::path root = std::filesystem::temp_directory_path()
        / ("iwd2r_hd_mos_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    REQUIRE(WriteHdm("GCOMM008", root / "ui" / "GCOMM008.HDM"));
    REQUIRE(platform::ui_pack::SetFolder(root.string()));
    REQUIRE(DecodeAssetRequestTest(request, &png));
    pixels.clear();
    REQUIRE(platform::ReadPng(png, &pixels, &width, &height));
    CHECK(width == 16);
    CHECK(height == 12);

    // The HD circle mask zeroes the corners of the crop.
    request.mask = "circle";
    REQUIRE(DecodeAssetRequestTest(request, &png));
    pixels.clear();
    REQUIRE(platform::ReadPng(png, &pixels, &width, &height));
    CHECK(width == 16);
    CHECK(height == 12);

    platform::ui_pack::SetFolder("");
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

TEST_CASE("companion: BMP portraits and the area map decode, the map needs the world screen", "[companion][data]")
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
    REQUIRE(engine_world::NewGameInStartArea(cre) != NULL);
    Snapshot snapshot;
    REQUIRE(ReadSnapshotTest(&snapshot));
    REQUIRE_FALSE(snapshot.party.empty());
    REQUIRE_FALSE(snapshot.area.empty());

    // A real portrait BMP decodes to its 210x330 game size (or 420x660 HD).
    if (!snapshot.party[0].portrait.empty()) {
        AssetRequest portrait;
        portrait.type = "bmp";
        portrait.name = snapshot.party[0].portrait;
        std::vector<unsigned char> png;
        REQUIRE(DecodeAssetRequestTest(portrait, &png));
        std::vector<uint32_t> pixels;
        int width = 0;
        int height = 0;
        REQUIRE(platform::ReadPng(png, &pixels, &width, &height));
        CHECK(width >= 210);
        CHECK(height >= 330);
    }

    // The active area map decodes with fog of war.
    AssetRequest map;
    map.type = "map";
    map.name = snapshot.area;
    std::vector<unsigned char> png;
    REQUIRE(DecodeAssetRequestTest(map, &png));
    std::vector<uint32_t> pixels;
    int width = 0;
    int height = 0;
    REQUIRE(platform::ReadPng(png, &pixels, &width, &height));
    CHECK(width >= 200);
    CHECK(height >= 100);

    // Off the world screen the map is refused (404 through the endpoint).
    CBaldurEngine* previous = g_pBaldurChitin->GetActiveEngine();
    g_pBaldurChitin->pActiveEngine = g_pBaldurChitin->m_pEngineOptions;
    CHECK_FALSE(DecodeAssetRequestTest(map, &png));
    g_pBaldurChitin->pActiveEngine = previous;
}

TEST_CASE("companion: the map follows live explored tiles and ignores a stale disk cache", "[companion][data]")
{
    if (engine_world::DataDir() == nullptr) {
        SKIP("[iwd2r-skip] IWD2_DATA unset");
    }
    platform::ui_pack::SetFolder("");
    CompanionGuard guard;
    std::string error;
    REQUIRE(engine_world::StartEngine(error));
    INFO(error);
    engine_world::FramePump pump;
    std::vector<BYTE> cre = engine_world::FinishedCharacter();
    if (cre.empty()) {
        SKIP("[iwd2r-skip] no CHR V2.2 file in the Characters folder");
    }
    REQUIRE(engine_world::NewGameInStartArea(cre) != NULL);
    Snapshot snapshot;
    REQUIRE(ReadSnapshotTest(&snapshot));
    CInfGame* game = g_pBaldurChitin->GetObjectGame();
    REQUIRE(game != NULL);
    REQUIRE(game->m_visibleArea < CINFGAME_MAX_AREAS);
    CGameArea* area = game->m_gameAreas[game->m_visibleArea];
    REQUIRE(area != NULL);
    CVisibilityMap& visibility = area->m_visibility;
    REQUIRE(visibility.m_pMap != NULL);
    REQUIRE(visibility.m_nWidth > 0);
    REQUIRE(visibility.m_nMapSize > visibility.m_nWidth + 2);
    LONG tile = -1;
    for (LONG i = 0; i + visibility.m_nWidth + 2 < visibility.m_nMapSize; ++i) {
        if ((visibility.m_pMap[i] & CVisibilityMap::EXPLORED_FLAG) == 0
            && (visibility.GetSubTileCode(i) & 0xF) == 15) {
            tile = i;
            break;
        }
    }
    REQUIRE(tile >= 0);
    const BYTE saved = visibility.m_pMap[tile];
    AssetRequest map;
    map.type = "map";
    map.name = snapshot.area;
    std::vector<unsigned char> before;
    REQUIRE(DecodeAssetRequestTest(map, &before));
    // Reveal one unexplored tile: the snapshot's explored count increments
    // and the cached map PNG must be recomputed from the live mask.
    visibility.m_pMap[tile] |= CVisibilityMap::EXPLORED_FLAG;
    Snapshot explored;
    REQUIRE(ReadSnapshotTest(&explored));
    CHECK(explored.exploredCount == snapshot.exploredCount + 1);
    std::vector<unsigned char> after;
    REQUIRE(DecodeAssetRequestTest(map, &after));
    CHECK(after != before);
    std::vector<uint32_t> pxBefore;
    std::vector<uint32_t> pxAfter;
    int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
    REQUIRE(platform::ReadPng(before, &pxBefore, &w1, &h1));
    REQUIRE(platform::ReadPng(after, &pxAfter, &w2, &h2));
    REQUIRE(w1 == w2);
    REQUIRE(h1 == h2);
    REQUIRE(pxBefore.size() == pxAfter.size());
    size_t darkBefore = 0;
    size_t darkAfter = 0;
    for (size_t i = 0; i < pxBefore.size(); ++i) {
        if ((pxBefore[i] & 0xFFFFFFu) == 0x030103u) ++darkBefore;
        if ((pxAfter[i] & 0xFFFFFFu) == 0x030103u) ++darkAfter;
    }
    CHECK(darkAfter < darkBefore);
    visibility.m_pMap[tile] = saved;

    // A stale v3_<AREA>_map.png on disk must never be served, and a map
    // request must not write another map PNG into the disk cache.
    const std::string cacheDir = UniqueTempDir("map_cache");
    std::filesystem::create_directories(cacheDir);
    const std::string stalePath = (std::filesystem::path(cacheDir) / ("v3_" + snapshot.area + "_map.png")).string();
    {
        std::ofstream out(stalePath, std::ios::binary);
        REQUIRE(out);
        out << "STALE-MAP-PNG";
    }
    SetCacheDir(cacheDir);
    SetPort(0);
    SetEnabled(true);
    REQUIRE(Listening());
    // P1-7: publish a fresh sample so the map asset path is active.
    SampleWorld();
    Pump();
    const int assetPort = Port();
    const std::string assetToken = Token();
    std::string assetResponse;
    std::atomic<bool> assetDone { false };
    std::thread assetClient([&] {
        assetResponse = HttpGet(assetPort, "/api/asset?t=" + assetToken + "&type=map&name=" + snapshot.area + "&v=" + std::to_string(snapshot.exploredCount));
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
    CHECK(assetResponse.find("Cache-Control: no-store") != std::string::npos);
    CHECK(assetResponse.find("max-age") == std::string::npos);
    CHECK(assetResponse.find(std::string("\x89PNG\r\n\x1a\n", 8)) != std::string::npos);
    CHECK(assetResponse.find("STALE-MAP-PNG") == std::string::npos);
    int files = 0;
    for (const auto& entry : std::filesystem::directory_iterator(cacheDir)) {
        if (entry.is_regular_file()) {
            const std::string name = entry.path().filename().string();
            if (name.find("_map") != std::string::npos) ++files;
        }
    }
    CHECK(files == 1); // only the stale file we planted remains
    SetEnabled(false);
    SetCacheDir("");
    std::error_code ec;
    std::filesystem::remove_all(cacheDir, ec);
}
