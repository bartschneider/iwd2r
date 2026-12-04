// IcewindCGameEffectRemoveEffectOfResource::ApplyEffect (0x563A20), the
// original's against ours.
//
// This file includes engine headers and so must not include <windows.h>: it
// reaches the original only through CallOriginal and fixed addresses.
//
// The original reads the effect's m_res (+0x2C) and m_dwFlags (+0x1C), then
// for list 0 (sprite +0x54FA) when the type is 0 or 1 and list 1 (sprite
// +0x5526) when it is 0 or 2, walks the MFC list comparing the lowercased
// resrefs and removes + deletes every effect whose lowercased m_sourceRes
// (+0x90) equals it; then writes m_done (+0x110) and returns 1. The list's
// nodes are the original's own CPtrList::AddTail (0x7FBE4E) on a zeroed
// 28-byte CObList header (m_nBlockSize at +0x18); the delete goes through a
// fake vtable's slot 0, a stub that only records the call, so the original's
// effect blocks are leaked rather than freed.
//
// Ours is the same port over a zeroed CGameSprite block whose two
// CGameEffectList members are placement-newed, with recording CGameEffect
// subclasses as the list entries. Compared: the return, m_done, the
// surviving ids per list, the counts and the dtor call order.
//
// The sibling batch row 0x4C08E0 CGameEffectList::RemoveAllOfType is cased
// separately: its probe pins the reported +0x1C (m_dwFlags) filter divergence
// against src/CGameEffectList.cpp, so its evidence row stays read-only until
// that port fix lands.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4121 4201)
#endif
#include "CChitin.h"
#include "CGameEffect.h"
#include "CGameEffectList.h"
#include "CGameSprite.h"
#include "IcewindCGameEffects.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "oracle/runner/compare.h"
#include "oracle/runner/generators.h"
#include "oracle/runner/registry.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <string>
#include <vector>

namespace {

using OriginalNewFn = void*(__cdecl*)(size_t);
constexpr uintptr_t kOriginalNew = 0x7FC95B;

// MFC CPtrList::AddTail (0x7FBE4E): __thiscall, the value at [esp+4], `ret 4`.
using AddTailFn = void*(__fastcall*)(void* list, void* edx, void* value);
constexpr uintptr_t kCPtrListAddTail = 0x7FBE4E;

// IcewindCGameEffectRemoveEffectOfResource::ApplyEffect (0x563A20):
// __thiscall, the sprite at [esp+4], `ret 4`, 1 in eax.
using ApplyRemoveEffectOfResourceFn = uint32_t(__fastcall*)(void* self, void* edx, void* sprite);
constexpr uintptr_t kApplyRemoveEffectOfResource = 0x563A20;

// The MFC CPtrList header the original's AddTail builds and walks:
// m_pNodeHead +0x04, m_nCount +0x0C, m_nBlockSize +0x18; a node is
// {pNext +0, pPrev +4, data +8}.
constexpr size_t kMfcBlockSizeOffset = 0x18;
constexpr size_t kMfcHeadOffset = 0x04;
constexpr size_t kMfcCountOffset = 0x0C;
constexpr size_t kMfcNodeDataOffset = 0x08;
constexpr int kMfcBlockSize = 10;

// The fixture: the two effect lists in the exe's sprite block and the fields
// it reads on the effect under test and the list entries.
constexpr size_t kOriginalSpriteSize = 0x5600;
constexpr size_t kEquipedListOffset = 0x54FA;
constexpr size_t kTimedListOffset = 0x5526;
constexpr size_t kEffectIDOffset = 0x0C;
constexpr size_t kEffectMResOffset = 0x2C;
constexpr size_t kEffectDwFlagsOffset = 0x1C;
constexpr size_t kEffectSourceResOffset = 0x90;
constexpr size_t kEffectDoneOffset = 0x110;
constexpr size_t kOriginalEffectSize = 0x18C;

// g_pChitin (0x8CF6D8) is read by the CSound member our CGameEffect
// constructor builds (it stores &g_pChitin->cSoundMixer), and by the dtor of
// every effect the port deletes. A zeroed CChitin block is enough.
constexpr uintptr_t kChitinGlobal = 0x8CF6D8;

// The sibling 0x4C08E0 row's list-entry tuple; kept so both halves of the
// batch's fixture vocabulary stay in step.
struct EffectSpec {
    int id;
    int amount;
    int flags;
};

void* OriginalNew(size_t size)
{
    return reinterpret_cast<OriginalNewFn>(kOriginalNew)(size);
}

uint8_t* OriginalBlock(size_t size)
{
    auto* at = static_cast<uint8_t*>(OriginalNew(size));
    std::memset(at, 0, size);
    return at;
}

uint32_t Address(const void* pointer)
{
    return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pointer));
}

uint8_t* Pointer(uint32_t value)
{
    return reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(value));
}

template <typename T>
void Put(uint8_t* at, T value)
{
    std::memcpy(at, &value, sizeof(T));
}

template <typename T>
T Get(const uint8_t* at)
{
    T value;
    std::memcpy(&value, at, sizeof(T));
    return value;
}

// Puts our g_pChitin back when the case ends, however it ends.
struct OurChitinReset {
    CChitin* saved = g_pChitin;

    ~OurChitinReset()
    {
        g_pChitin = saved;
    }
};

void InstallOurChitin()
{
    auto* chitin = static_cast<uint8_t*>(::operator new(sizeof(CChitin)));
    std::memset(chitin, 0, sizeof(CChitin));
    g_pChitin = reinterpret_cast<CChitin*>(chitin);
}

// The id an original effect block was built with, for the survivors walk and
// the recording stub: a deleted effect's block is never freed by the stub,
// but its node may be, so the map - not the block - is what the walk reads.
std::map<uint32_t, int> g_originalIds;

int OriginalIdOf(uint32_t block)
{
    const auto it = g_originalIds.find(block);
    return it == g_originalIds.end() ? -1 : it->second;
}

// A real CGameEffect whose dtor records the delete; the row deletes through
// the virtual dtor.
struct RecordingEffect : CGameEffect {
    explicit RecordingEffect(DWORD effectID)
        : CGameEffect()
    {
        m_effectID = effectID;
    }

    ~RecordingEffect() override
    {
        g_oursDeleted.push_back(static_cast<int>(m_effectID));
    }

    static std::vector<int> g_oursDeleted;
};

std::vector<int> RecordingEffect::g_oursDeleted;

std::vector<int> g_originalDeleted;

uintptr_t __fastcall NeutralStub(const void*, void*)
{
    return 0;
}

void __fastcall OriginalDtorStub(void* self, void* edx, int flags)
{
    (void)edx;
    (void)flags;
    g_originalDeleted.push_back(OriginalIdOf(Address(self)));
}

// The list-removal dtor stub only (no OnRemove): 0x563A20's walk deletes
// through vtable[0] alone.
void* OriginalDtorOnlyVtable()
{
    static void* vtable[2];
    static bool filled = false;
    if (!filled) {
        vtable[0] = reinterpret_cast<void*>(&OriginalDtorStub);
        vtable[1] = reinterpret_cast<void*>(&NeutralStub);
        filled = true;
    }
    return vtable;
}

std::string Join(const std::vector<int>& values)
{
    std::string text;
    for (int value : values) {
        text += (text.empty() ? "" : ",") + std::to_string(value);
    }
    return "[" + text + "]";
}

void PutResRef(uint8_t* at, const std::string& text)
{
    std::memset(at, 0, 8);
    const size_t length = text.size() < 8 ? text.size() : 8;
    std::memcpy(at, text.data(), length);
}

// The ids of the effects still linked in an original list. A deleted
// effect's block is leaked by the dtor stub, so a node's data pointer is
// mapped through g_originalIds, never dereferenced.
std::vector<int> OriginalSurvivors(uint8_t* list)
{
    std::vector<int> ids;
    uint32_t node = Get<uint32_t>(list + kMfcHeadOffset);
    while (node != 0) {
        ids.push_back(OriginalIdOf(Get<uint32_t>(Pointer(node) + kMfcNodeDataOffset)));
        node = Get<uint32_t>(Pointer(node));
    }
    return ids;
}

std::vector<int> OursSurvivors(CGameEffectList& list)
{
    std::vector<int> ids;
    POSITION pos = list.GetHeadPosition();
    while (pos != nullptr) {
        ids.push_back(static_cast<int>(list.GetNext(pos)->m_effectID));
    }
    return ids;
}

void CompareAt(CaseContext& ctx, const std::string& inputs, const char* what, const std::string& original,
    const std::string& ours)
{
    ctx.SetInputs(inputs + ", " + what);
    oracle::Compare(ctx, original, ours);
    ctx.SetInputs(inputs);
}

void CompareAt(CaseContext& ctx, const std::string& inputs, const char* what, int original, int ours)
{
    ctx.SetInputs(inputs + ", " + what);
    oracle::Compare(ctx, original, ours);
    ctx.SetInputs(inputs);
}

// ---------------------------------------------------------------------------
// 0x563A20 IcewindCGameEffectRemoveEffectOfResource::ApplyEffect

struct ListEntry {
    int id;
    std::string sourceRes;
};

struct RemoveEffectInput {
    std::string res;
    uint32_t type;
    std::vector<ListEntry> equiped;
    std::vector<ListEntry> timed;
};

std::string Describe(const RemoveEffectInput& in)
{
    auto describe = [](const std::vector<ListEntry>& entries) {
        std::string text = "[";
        for (size_t i = 0; i < entries.size(); ++i) {
            text += (i ? ", " : "") + std::string("id ") + std::to_string(entries[i].id) + " src \""
                + entries[i].sourceRes + "\"";
        }
        return text + "]";
    };
    return "res \"" + in.res + "\", type " + std::to_string(in.type) + ", equipped " + describe(in.equiped)
        + ", timed " + describe(in.timed);
}

void FillOriginalList(uint8_t* list, const std::vector<ListEntry>& entries)
{
    Put<uint32_t>(list + kMfcBlockSizeOffset, kMfcBlockSize);
    for (const ListEntry& entry : entries) {
        uint8_t* effect = OriginalBlock(kOriginalEffectSize);
        Put<uint32_t>(effect, Address(OriginalDtorOnlyVtable()));
        Put<uint32_t>(effect + kEffectIDOffset, static_cast<uint32_t>(entry.id));
        PutResRef(effect + kEffectSourceResOffset, entry.sourceRes);
        g_originalIds[Address(effect)] = entry.id;
        reinterpret_cast<AddTailFn>(kCPtrListAddTail)(list, nullptr, effect);
    }
}

void FillOursList(CGameEffectList& list, const std::vector<ListEntry>& entries)
{
    for (const ListEntry& entry : entries) {
        auto* effect = new RecordingEffect(static_cast<DWORD>(entry.id));
        PutResRef(const_cast<BYTE*>(effect->m_sourceRes.GetResRef()), entry.sourceRes);
        list.AddTail(effect);
    }
}

void CheckRemoveEffect(CaseContext& ctx, const RemoveEffectInput& in)
{
    const std::string inputs = Describe(in);

    uint32_t originalReturn = 0;
    uint32_t originalDone = 0xFFFFFFFFu;
    std::string originalEquiped;
    std::string originalTimed;
    int originalEquipedCount = 0;
    int originalTimedCount = 0;
    std::string originalDeleted;

    ctx.SetInputs(inputs + ": building the original's sprite and lists");
    ctx.CallOriginal([&] {
        g_originalIds.clear();
        g_originalDeleted.clear();

        uint8_t* sprite = OriginalBlock(kOriginalSpriteSize);
        FillOriginalList(sprite + kEquipedListOffset, in.equiped);
        FillOriginalList(sprite + kTimedListOffset, in.timed);

        uint8_t* effect = OriginalBlock(kOriginalEffectSize);
        Put<uint32_t>(effect + kEffectDwFlagsOffset, in.type);
        PutResRef(effect + kEffectMResOffset, in.res);
        Put<uint32_t>(effect + kEffectDoneOffset, 0xFFFFFFFFu);

        originalReturn = reinterpret_cast<ApplyRemoveEffectOfResourceFn>(kApplyRemoveEffectOfResource)(effect,
            nullptr, sprite);
        originalDone = Get<uint32_t>(effect + kEffectDoneOffset);
        originalEquiped = Join(OriginalSurvivors(sprite + kEquipedListOffset));
        originalTimed = Join(OriginalSurvivors(sprite + kTimedListOffset));
        originalEquipedCount = static_cast<int>(Get<uint32_t>(sprite + kEquipedListOffset + kMfcCountOffset));
        originalTimedCount = static_cast<int>(Get<uint32_t>(sprite + kTimedListOffset + kMfcCountOffset));
        originalDeleted = Join(g_originalDeleted);
    });

    RecordingEffect::g_oursDeleted.clear();
    auto* storage = static_cast<uint8_t*>(::operator new(sizeof(CGameSprite)));
    std::memset(storage, 0, sizeof(CGameSprite));
    auto* sprite = reinterpret_cast<CGameSprite*>(storage);
    new (&sprite->m_equipedEffectList) CGameEffectList();
    new (&sprite->m_timedEffectList) CGameEffectList();
    FillOursList(sprite->m_equipedEffectList, in.equiped);
    FillOursList(sprite->m_timedEffectList, in.timed);

    ITEM_EFFECT itemEffect;
    std::memset(&itemEffect, 0, sizeof(itemEffect));
    IcewindCGameEffectRemoveEffectOfResource effect(&itemEffect, CPoint(-1, -1), -1, CPoint(-1, -1));
    PutResRef(const_cast<BYTE*>(effect.m_res.GetResRef()), in.res);
    effect.m_dwFlags = in.type;
    effect.m_done = FALSE;

    const uint32_t oursReturn = effect.ApplyEffect(sprite) ? 1 : 0;
    const uint32_t oursDone = static_cast<uint32_t>(effect.m_done);
    const std::string oursEquiped = Join(OursSurvivors(sprite->m_equipedEffectList));
    const std::string oursTimed = Join(OursSurvivors(sprite->m_timedEffectList));
    const int oursEquipedCount = sprite->m_equipedEffectList.GetCount();
    const int oursTimedCount = sprite->m_timedEffectList.GetCount();
    const std::string oursDeleted = Join(RecordingEffect::g_oursDeleted);

    ctx.CountInputs(1);
    CompareAt(ctx, inputs, "return", static_cast<int>(originalReturn), static_cast<int>(oursReturn));
    CompareAt(ctx, inputs, "m_done", static_cast<int>(originalDone), static_cast<int>(oursDone));
    CompareAt(ctx, inputs, "equipped survivors", originalEquiped, oursEquiped);
    CompareAt(ctx, inputs, "timed survivors", originalTimed, oursTimed);
    CompareAt(ctx, inputs, "equipped count", originalEquipedCount, oursEquipedCount);
    CompareAt(ctx, inputs, "timed count", originalTimedCount, oursTimedCount);
    CompareAt(ctx, inputs, "dtor order", originalDeleted, oursDeleted);
}

RemoveEffectInput MakeInput(std::string res, uint32_t type, std::vector<ListEntry> equiped,
    std::vector<ListEntry> timed)
{
    RemoveEffectInput in;
    in.res = std::move(res);
    in.type = type;
    in.equiped = std::move(equiped);
    in.timed = std::move(timed);
    return in;
}

void RemoveEffectOfResource(CaseContext& ctx)
{
    OurChitinReset reset;
    InstallOurChitin();

    const std::vector<ListEntry> equiped = {
        { 3, "SPWI112" },
        { 4, "SPWI113" },
        { 5, "" },
        { 3, "spwi114" },
    };
    const std::vector<ListEntry> timed = {
        { 6, "spwi112" },
        { 7, "OTHER001" },
        { 8, "SPWI112" },
        { 9, "" },
    };
    const std::vector<ListEntry> singleHead = { { 3, "SPWI112" } };
    const std::vector<ListEntry> singleTail = { { 3, "OTHER001" } };

    const RemoveEffectInput inputs[] = {
        // Empty lists, every type.
        MakeInput("SPWI112", 0, {}, {}),
        MakeInput("SPWI112", 1, {}, {}),
        MakeInput("SPWI112", 2, {}, {}),
        MakeInput("SPWI112", 3, {}, {}),
        // Type 0 scans both lists; type 1 only the equipped, 2 only the
        // timed, 3 neither.
        MakeInput("SPWI112", 0, equiped, timed),
        MakeInput("SPWI112", 1, equiped, timed),
        MakeInput("SPWI112", 2, equiped, timed),
        MakeInput("SPWI112", 3, equiped, timed),
        // Case folding: the effect's own resref and the stored source
        // resrefs are both lowercased before the compare.
        MakeInput("spwi112", 0, equiped, timed),
        MakeInput("SpWi112", 0, equiped, timed),
        MakeInput("SPWI113", 0, equiped, timed),
        MakeInput("spwi114", 0, equiped, timed),
        MakeInput("spwi114", 1, equiped, timed),
        // The empty resref matches the empty stored entries.
        MakeInput("", 0, equiped, timed),
        MakeInput("", 1, equiped, timed),
        MakeInput("", 2, equiped, timed),
        // No match anywhere.
        MakeInput("SPWI999", 0, equiped, timed),
        MakeInput("SPWI999", 1, equiped, timed),
        MakeInput("SPWI999", 2, equiped, timed),
        // Head, middle and tail of a list.
        MakeInput("SPWI112", 1, singleHead, {}),
        MakeInput("SPWI112", 2, {}, singleHead),
        MakeInput("OTHER001", 1, singleTail, {}),
        MakeInput("OTHER001", 2, {}, singleTail),
        // The same resref on an equipped and a timed effect: both go.
        MakeInput("SPWI112", 0, { { 3, "SPWI112" }, { 4, "OTHER001" } },
            { { 5, "spwi112" }, { 6, "SPWI999" } }),
        // Eight characters, including a full 8-byte resref with no NUL.
        MakeInput("ABCDEFGH", 0, { { 3, "ABCDEFGH" }, { 4, "ABCDEFG" } },
            { { 5, "abcdefgh" } }),
        MakeInput("ABCDEFG", 0, { { 3, "ABCDEFGH" }, { 4, "ABCDEFG" } }, {}),
    };
    for (const RemoveEffectInput& in : inputs) {
        CheckRemoveEffect(ctx, in);
    }

    // A seeded sweep: 0..3 entries per list, source resrefs from a small
    // pool (which includes lowercase and empty), effect type 0..3.
    const char* const pool[] = { "SPWI112", "spwi112", "SpWi112", "OTHER001", "", "ABCDEFGH", "spwi113" };
    uint64_t state = ctx.seed ^ 0x563A20ull;
    const int rounds = ctx.iterations < 40 ? 40 : (ctx.iterations > 200 ? 200 : ctx.iterations);
    for (int round = 0; round < rounds; ++round) {
        auto next = [&]() { return static_cast<uint32_t>(oracle::SplitMix64(&state)); };
        auto pick = [&](std::vector<ListEntry>& entries) {
            const uint32_t count = next() % 4;
            for (uint32_t i = 0; i < count; ++i) {
                entries.push_back(ListEntry { static_cast<int>(next() % 10), pool[next() % 7] });
            }
        };
        std::vector<ListEntry> equipedEntries;
        std::vector<ListEntry> timedEntries;
        pick(equipedEntries);
        pick(timedEntries);
        CheckRemoveEffect(ctx, MakeInput(pool[next() % 7], next() % 4, std::move(equipedEntries),
                                  std::move(timedEntries)));
    }
}

} // namespace

ORACLE_CASE("effect_lists/remove_effect_of_resource", RemoveEffectOfResource);
