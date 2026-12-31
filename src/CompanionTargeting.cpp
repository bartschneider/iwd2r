// The companion's touch-to-TV targeting handoff (issue #384 P4a, design
// section 5). New code only: nothing here is a recovered function and no
// engine class gains a member. Arming calls CGameSprite's public ready path
// (ReadyOffInternalList -> ReadyCursor) on the main thread under EnginePause;
// the click consumers (CGameArea/Door/Container/Sprite -> UseMagicOnGround /
// UseMagicOnObject) are the engine's own and are started by the pad's
// synthetic A. Exit is observed on every pump: a cast or cancel returns
// CInfGame::m_nState to 0, a screen change off the world screen, a dead or
// removed caster, or a new target_arm. The snapshot's Read runs on the AI
// thread (CBaldurChitin::AsynchronousUpdate through companion::SampleWorld);
// the read-side SharedObject uses the AI thread's THREAD_ASYNCH share.
#include "CompanionTargeting.h"

#include "mfc.h"

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CButtonData.h"
#include "CGameObject.h"
#include "CGameObjectArray.h"
#include "CGameSprite.h"
#include "CInfButtonArray.h"
#include "CInfGame.h"
#include "CItem.h"
#include "CScreenWorld.h"
#include "CSpell.h"
#include "platform/companion_pad.h"
#include "platform/replay.h"

#include <mutex>
#include <string>

namespace companion_targeting {

namespace {

    using platform::companion::Command;
    using platform::companion::CommandReply;
    using platform::companion::CommandReplyJson;
    using platform::companion::Targeting;

    // Keeps CBaldurChitin::MainAIThread (0x422970) out of AsynchronousUpdate
    // (src/StateDumpSources.cpp's AIThreadPause): the public cursor fields
    // are written while no AI update is mid-flight.
    class EnginePause {
    public:
        explicit EnginePause(CChitin* chitin)
            : m_stale(chitin->m_bAIStale)
            , m_wasStale(m_stale)
        {
            m_stale = FALSE;
            SleepEx(2, FALSE);
            volatile BOOL& inUpdate = chitin->m_bInAsynchronousUpdate;
            while (inUpdate) {
                SleepEx(1, FALSE);
            }
        }
        ~EnginePause() { m_stale = m_wasStale; }

        EnginePause(const EnginePause&) = delete;
        EnginePause& operator=(const EnginePause&) = delete;

    private:
        volatile BOOL& m_stale;
        const BOOL m_wasStale;
    };

    // A CGameObject held under the AI thread's THREAD_ASYNCH share (the
    // read-side pattern from src/CompanionSources.cpp): GetShare in a loop
    // while it says DENIED, ReleaseShare when done.
    class SharedObject {
    public:
        SharedObject(CGameObjectArray* objects, LONG id)
            : objects_(objects)
            , id_(id)
        {
            if (!objects_ || id_ == CGameObjectArray::INVALID_INDEX || !objects_->m_pArray)
                return;
            BYTE rc;
            do {
                rc = objects_->GetShare(id_, CGameObjectArray::THREAD_ASYNCH, &object_, INFINITE);
            } while (rc == CGameObjectArray::DENIED);
            shared_ = rc == CGameObjectArray::SUCCESS;
            if (!shared_)
                object_ = nullptr;
        }

        ~SharedObject()
        {
            if (shared_)
                objects_->ReleaseShare(id_, CGameObjectArray::THREAD_ASYNCH, INFINITE);
        }

        SharedObject(const SharedObject&) = delete;
        SharedObject& operator=(const SharedObject&) = delete;

        CGameObject* get() const { return object_; }

    private:
        CGameObjectArray* objects_;
        LONG id_;
        CGameObject* object_ = nullptr;
        bool shared_ = false;
    };

    // A CGameObject held under a THREAD_ASYNCH deny for the write path.
    class DeniedObject {
    public:
        DeniedObject(CGameObjectArray* objects, LONG id)
            : objects_(objects)
            , id_(id)
        {
            if (!objects_ || id_ == CGameObjectArray::INVALID_INDEX || !objects_->m_pArray)
                return;
            BYTE rc;
            do {
                rc = objects_->GetDeny(id_, CGameObjectArray::THREAD_ASYNCH, &object_, INFINITE);
            } while (rc == CGameObjectArray::SHARED || rc == CGameObjectArray::DENIED);
            held_ = rc == CGameObjectArray::SUCCESS;
            if (!held_)
                object_ = nullptr;
        }

        ~DeniedObject()
        {
            if (held_)
                objects_->ReleaseDeny(id_, CGameObjectArray::THREAD_ASYNCH, INFINITE);
        }

        DeniedObject(const DeniedObject&) = delete;
        DeniedObject& operator=(const DeniedObject&) = delete;

        CGameObject* get() const { return object_; }

    private:
        CGameObjectArray* objects_;
        LONG id_;
        CGameObject* object_ = nullptr;
        bool held_ = false;
    };

    struct ArmedRecord {
        bool valid = false;
        int member = 0;
        LONG casterId = CGameObjectArray::INVALID_INDEX;
        std::string kind;
        std::string resref;
        int list = -1;
        int level = -1;
        int slot = -1;
        int targetType = 0;
        std::string name;
        std::string icon;
    };

    // Read() runs on the AI thread (CompanionSources.cpp -> SampleWorld)
    // while the main thread mutates the record and machine in ArmFromCommand,
    // CancelFromCommand, ClearRecord and Tick. The mutex guards both; it is
    // never held while calling engine methods or sending haptics.
    std::mutex g_mutex;
    Machine g_machine;
    ArmedRecord g_record;

    std::string ResRefString(const CResRef& resRef)
    {
        const CString text = resRef.GetResRefStr();
        return std::string(static_cast<const char*>(text));
    }

    std::string FetchText(STRREF strRef)
    {
        if (!g_pBaldurChitin || strRef == 0 || strRef == static_cast<STRREF>(-1))
            return std::string();
        STR_RES strRes;
        if (!g_pBaldurChitin->GetTlkTable().Fetch(strRef, strRes))
            return std::string();
        return std::string(static_cast<const char*>(strRes.szText));
    }

    bool IsTargetedType(int targetType)
    {
        return targetType == 1 || targetType == 3 || targetType == 4;
    }

    void ClearEngineAim(CInfGame* game)
    {
        if (!game)
            return;
        game->SetState(0);
        CInfButtonArray* buttons = game->GetButtonArray();
        if (buttons) {
            buttons->SetSelectedButton(100);
            buttons->UpdateState();
        }
        game->SetTempCursor(4);
    }

    bool WorldActive(CBaldurChitin* chitin)
    {
        return chitin && chitin->m_pEngineWorld && chitin->GetActiveEngine() == chitin->m_pEngineWorld;
    }

    // Finds a known spell of the sprite's spellbook lists; when wantList and
    // wantLevel are >= 0 they restrict the search, else all lists/levels are
    // searched. Returns the list (0..6 class lists, 7 domain) and level.
    bool FindKnownSpell(CGameSprite* sprite, CInfGame* game, const std::string& resref, int wantList, int wantLevel,
        int* foundList, int* foundLevel)
    {
        if (!game->m_spells.m_pList || resref.empty())
            return false;
        const auto listHas = [&](int list, int level, const CGameSpriteSpellList& spells) {
            if (wantList >= 0 && list != wantList)
                return false;
            if (wantLevel >= 0 && level != wantLevel)
                return false;
            for (const CGameSpriteSpellListEntry& entry : spells.m_List) {
                if (entry.m_nID >= game->m_spells.m_nCount)
                    continue;
                if (ResRefString(game->m_spells.m_pList[entry.m_nID]) == resref) {
                    if (foundList)
                        *foundList = list;
                    if (foundLevel)
                        *foundLevel = level;
                    return true;
                }
            }
            return false;
        };
        for (UINT list = 0; list < CSPELLLIST_NUM_CLASSES; ++list) {
            const CGameSpriteGroupedSpellList& grouped = sprite->m_spells.m_spellsByClass[list];
            for (UINT level = 0; level < CSPELLLIST_MAX_LEVELS; ++level) {
                if (listHas(static_cast<int>(list), static_cast<int>(level), grouped.m_lists[level]))
                    return true;
            }
        }
        for (UINT level = 0; level < CSPELLLIST_MAX_LEVELS; ++level) {
            if (listHas(static_cast<int>(CSPELLLIST_NUM_CLASSES), static_cast<int>(level), sprite->m_domainSpells.m_lists[level]))
                return true;
        }
        return false;
    }

    // Picks the same SPELL_ABILITY ReadySpell(CString) does: the last ability
    // whose minCasterLevel is at most the caster's level in the spell's class.
    SPELL_ABILITY* BestSpellAbility(CGameSprite* sprite, CSpell* spell, BYTE nClass, DWORD nSpecialization)
    {
        SHORT casterLevel = sprite->GetCasterLevel(spell, nClass, nSpecialization);
        if (casterLevel <= 1)
            casterLevel = 1;
        SPELL_ABILITY* best = nullptr;
        for (INT ability = 0; ability < spell->GetAbilityCount(); ++ability) {
            SPELL_ABILITY* candidate = spell->GetAbility(ability);
            if (!candidate)
                break;
            if (candidate->minCasterLevel > casterLevel)
                break;
            best = candidate;
        }
        return best;
    }

    void Refuse(std::string* code, std::string* message, const char* c, const std::string& m)
    {
        if (code)
            *code = c;
        if (message)
            *message = m;
    }

    void ClearRecord()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_machine.Reset();
        g_record = ArmedRecord();
    }

    bool MachineArmed()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_machine.armed();
    }

} // namespace

// ---- Pure state machine ----------------------------------------------------

Phase Machine::Apply(Event event)
{
    switch (event) {
    case Event::Arm:
        if (phase_ == Phase::Idle)
            phase_ = Phase::Armed;
        break;
    case Event::NewArm:
        phase_ = Phase::Armed;
        break;
    case Event::Aim:
        if (phase_ == Phase::Armed || phase_ == Phase::Aiming)
            phase_ = Phase::Aiming;
        break;
    case Event::Cast:
        if (phase_ == Phase::Armed || phase_ == Phase::Aiming)
            phase_ = Phase::Idle;
        break;
    case Event::Cancel:
    case Event::ScreenChanged:
    case Event::CasterDied:
        phase_ = Phase::Idle;
        break;
    }
    return phase_;
}

std::string CheckArm(const ArmCheck& check, int* httpStatus)
{
    const auto status = [&](int value) {
        if (httpStatus)
            *httpStatus = value;
    };
    if (!check.worldActive) {
        status(409);
        return "not_world";
    }
    if (check.engineState != 0) {
        status(409);
        return "not_ready";
    }
    if (!check.casterPresent) {
        status(200);
        return "no_member";
    }
    if (!check.casterAlive) {
        status(200);
        return "member_dead";
    }
    if (!check.abilityKnown) {
        status(200);
        return "unknown_ability";
    }
    if (!check.abilityTargeted) {
        status(200);
        return "not_targeted";
    }
    status(200);
    return std::string();
}

// ---- Engine side -----------------------------------------------------------

int ArmFromCommand(const Command& command, std::string* code, std::string* message)
{
    if (code)
        code->clear();
    if (message)
        message->clear();
    if (platform::replay::Active()) {
        Refuse(code, message, "replay_active", "replay active");
        return 503;
    }
    CBaldurChitin* chitin = g_pBaldurChitin;
    CInfGame* game = chitin ? chitin->m_pObjectGame : nullptr;
    if (!chitin || !game) {
        Refuse(code, message, "not_ready", "no game is loaded");
        return 409;
    }
    EnginePause pause(chitin);
    if (!WorldActive(chitin)) {
        Refuse(code, message, "not_world", "the world screen is not active");
        return 409;
    }
    // A new target_arm replaces an armed request (design 5.2: exit on a new
    // target_arm). Otherwise an engine aiming state we did not arm is busy.
    if (MachineArmed()) {
        ClearEngineAim(game);
        ClearRecord();
    }
    if (game->m_nState != 0) {
        Refuse(code, message, "not_ready", "another targeting action is in progress");
        return 409;
    }
    if (command.member < 0 || command.member >= 6 || command.member >= game->m_nCharacters) {
        Refuse(code, message, "no_member", "member " + std::to_string(command.member) + " is not in the party");
        return 200;
    }
    const LONG casterId = game->m_characterPortraits[command.member];
    if (casterId == CGameObjectArray::INVALID_INDEX) {
        Refuse(code, message, "no_member", "member " + std::to_string(command.member) + " is not in the party");
        return 200;
    }
    DeniedObject denied(&game->m_cObjectArray, casterId);
    CGameObject* object = denied.get();
    if (!object || object->m_objectType != CGameObject::TYPE_SPRITE) {
        Refuse(code, message, "no_member", "member " + std::to_string(command.member) + " has no sprite");
        return 200;
    }
    CGameSprite* sprite = static_cast<CGameSprite*>(object);
    const char* spriteName = sprite->m_sName.GetString();
    const std::string casterName = spriteName ? spriteName : "";
    if (sprite->m_baseStats.m_hitPoints <= 0) {
        Refuse(code, message, "member_dead", casterName + " is dead");
        return 200;
    }

    ArmedRecord record;
    record.member = command.member;
    record.casterId = casterId;
    record.kind = command.kind;
    record.resref = command.resref;
    record.list = command.list;
    record.level = command.level;
    record.slot = command.slot;

    CButtonData buttonData;
    int targetType = 0;
    SHORT readyButton = -1; // quick slot for ReadySpell/ReadyItem, else -1
    bool readySpell = false;
    if (command.kind == "spell") {
        int foundList = -1;
        int foundLevel = -1;
        if (!FindKnownSpell(sprite, game, command.resref, command.list, command.level, &foundList, &foundLevel)) {
            Refuse(code, message, "unknown_ability", casterName + " does not know " + command.resref);
            return 200;
        }
        const bool domain = foundList == static_cast<int>(CSPELLLIST_NUM_CLASSES);
        BYTE nClass = CAIOBJECTTYPE_C_CLERIC;
        DWORD nSpecialization = 0;
        if (domain) {
            nSpecialization = game->GetRuleTables().GetSpecializationIndex(CAIOBJECTTYPE_C_CLERIC,
                sprite->m_baseStats.m_specialization);
        } else if (foundList >= 0 && static_cast<UINT>(foundList) < CSPELLLIST_NUM_CLASSES) {
            nClass = game->GetSpellcasterClass(static_cast<UINT>(foundList));
        } else {
            Refuse(code, message, "unknown_ability", "spell list " + std::to_string(foundList) + " is invalid");
            return 200;
        }
        CSpell cSpell;
        cSpell.SetResRef(CResRef(command.resref.c_str()), TRUE, TRUE);
        if (!cSpell.Demand() || cSpell.pRes == NULL) {
            cSpell.Release();
            Refuse(code, message, "unknown_ability", "spell " + command.resref + " cannot be loaded");
            return 200;
        }
        SPELL_ABILITY* ability = BestSpellAbility(sprite, &cSpell, nClass, nSpecialization);
        if (!ability) {
            cSpell.Release();
            Refuse(code, message, "unknown_ability", "spell " + command.resref + " has no usable ability");
            return 200;
        }
        targetType = ability->actionType;
        const STRREF genericName = cSpell.GetGenericName();
        const std::string spellName = FetchText(genericName);
        if (!IsTargetedType(targetType)) {
            cSpell.Release();
            Refuse(code, message, "not_targeted", (spellName.empty() ? command.resref : spellName) + " has no target");
            return 200;
        }
        // Presentation and input state only: filled like the spellbook's own
        // CButtonData (itemType 1, class, level, domain kit) and passed to
        // ReadyOffInternalList, which runs ReadyCursor().
        buttonData.m_icon = CString(ability->quickSlotIcon);
        buttonData.m_name = genericName;
        buttonData.m_abilityId.m_itemType = 1;
        buttonData.m_abilityId.m_res = CResRef(command.resref.c_str());
        buttonData.m_abilityId.m_targetType = targetType;
        buttonData.m_abilityId.m_nClass = nClass;
        buttonData.m_abilityId.field_10 = genericName;
        buttonData.m_abilityId.field_1D = static_cast<unsigned char>(foundLevel + 1);
        buttonData.m_abilityId.field_1E = static_cast<short>(nSpecialization);
        record.list = foundList;
        record.level = foundLevel;
        record.name = spellName.empty() ? command.resref : spellName;
        // A spell on the action bar arms through ReadySpell(SHORT, INT,
        // BOOLEAN) with the quick data the bar built; any other spell uses
        // the CButtonData above through ReadyOffInternalList.
        const CResRef resRef(command.resref.c_str());
        for (SHORT i = 0; i < 9; ++i) {
            if (sprite->m_quickSpells[i].m_abilityId.m_res == resRef
                && IsTargetedType(sprite->m_quickSpells[i].m_abilityId.m_targetType)) {
                readyButton = i;
                readySpell = true;
                break;
            }
        }
        BYTE iconBytes[RESREF_SIZE] = {};
        if (cSpell.GetIcon(iconBytes)) {
            std::string icon = ResRefString(CResRef(iconBytes));
            if (!icon.empty()) {
                icon.back() = 'C';
                record.icon = icon;
            }
        }
        cSpell.Release();
    } else if (command.kind == "item") {
        if (command.slot < 0 || command.slot >= CGameSpriteEquipment::NUM_SLOT) {
            Refuse(code, message, "unknown_ability", "item slot " + std::to_string(command.slot) + " is invalid");
            return 200;
        }
        CItem* item = sprite->m_equipment.m_items[command.slot];
        if (!item) {
            Refuse(code, message, "unknown_ability", "item slot " + std::to_string(command.slot) + " is empty");
            return 200;
        }
        if (!item->Demand()) {
            Refuse(code, message, "unknown_ability", "item slot " + std::to_string(command.slot) + " cannot be loaded");
            return 200;
        }
        const std::string itemName = FetchText(item->GetGenericName());
        const std::string itemIcon = ResRefString(item->GetItemIcon());
        const std::string itemResRef = ResRefString(item->GetResRef());
        const INT abilityCount = item->GetAbilityCount();
        SHORT chosen = -1;
        for (INT i = 0; i < abilityCount; ++i) {
            ITEM_ABILITY* ability = item->GetAbility(i);
            if (!ability)
                continue;
            if ((ability->type & 0xFF) == 4)
                continue;
            if (IsTargetedType(ability->actionType)) {
                chosen = static_cast<SHORT>(i);
                break;
            }
        }
        item->Release();
        if (chosen < 0) {
            Refuse(code, message, "not_targeted", (itemName.empty() ? command.resref : itemName) + " has no targeted ability");
            return 200;
        }
        sprite->InitQuickItemData(static_cast<SHORT>(command.slot), chosen, 0, buttonData);
        targetType = buttonData.m_abilityId.m_targetType;
        if (!IsTargetedType(targetType)) {
            Refuse(code, message, "not_targeted", (itemName.empty() ? command.resref : itemName) + " has no targeted ability");
            return 200;
        }
        record.name = itemName.empty() ? itemResRef : itemName;
        record.icon = itemIcon;
        // The item equivalent: a quick item pointing at this slot and
        // ability arms through ReadyItem(SHORT, BOOLEAN), else the built
        // CButtonData goes through ReadyOffInternalList.
        for (SHORT i = 0; i < 3; ++i) {
            if (sprite->m_quickItems[i].m_abilityId.m_itemNum == command.slot
                && sprite->m_quickItems[i].m_abilityId.m_abilityNum == chosen
                && IsTargetedType(sprite->m_quickItems[i].m_abilityId.m_targetType)) {
                readyButton = i;
                break;
            }
        }
    } else {
        Refuse(code, message, "bad_command", "kind must be spell or item");
        return 200;
    }

    if (readyButton >= 0 && readySpell)
        sprite->ReadySpell(readyButton, 2, TRUE);
    else if (readyButton >= 0)
        sprite->ReadyItem(readyButton, TRUE);
    else
        sprite->ReadyOffInternalList(buttonData, TRUE);
    const int state = game->m_nState;
    if (state != 1 && state != 2) {
        ClearEngineAim(game);
        Refuse(code, message, "not_targeted", "the ability did not enter a targeting state");
        return 200;
    }
    record.valid = true;
    record.targetType = targetType;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_record = record;
        g_machine.Reset();
        g_machine.Apply(Event::Arm);
        g_machine.Apply(Event::Aim);
    }
    // Confirm pulse: light, 25 ms, only when a UDP pad is connected.
    platform::companion_pad::EmitPulse(160, 160, 25);
    return 200;
}

int CancelFromCommand(const Command&, std::string* code, std::string* message)
{
    if (code)
        code->clear();
    if (message)
        message->clear();
    CBaldurChitin* chitin = g_pBaldurChitin;
    if (chitin && chitin->m_pObjectGame && !platform::replay::Active()) {
        EnginePause pause(chitin);
        if (MachineArmed())
            ClearEngineAim(chitin->m_pObjectGame);
    }
    ClearRecord();
    platform::companion_pad::EmitPulse(120, 120, 15);
    return 200;
}

void ResetForTest()
{
    ClearRecord();
}

void SetArmedForTest(const Targeting& targeting)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!targeting.armed) {
        g_machine.Reset();
        g_record = ArmedRecord();
        return;
    }
    g_record = ArmedRecord();
    g_record.valid = true;
    g_record.member = targeting.member;
    g_record.name = targeting.name;
    g_record.icon = targeting.icon;
    g_record.targetType = targeting.targetType;
    g_machine.Reset();
    g_machine.Apply(Event::Arm);
    g_machine.Apply(Event::Aim);
}

void Tick(bool replay)
{
    if (replay) {
        ClearRecord();
        return;
    }
    int member = 0;
    LONG casterId = CGameObjectArray::INVALID_INDEX;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_machine.armed())
            return;
        member = g_record.member;
        casterId = g_record.casterId;
    }
    CBaldurChitin* chitin = g_pBaldurChitin;
    CInfGame* game = chitin ? chitin->m_pObjectGame : nullptr;
    if (!game) {
        ClearRecord();
        return;
    }
    if (!WorldActive(chitin)) {
        {
            EnginePause pause(chitin);
            ClearEngineAim(game);
        }
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_machine.Apply(Event::ScreenChanged);
        }
        ClearRecord();
        return;
    }
    bool alive = false;
    if (member >= 0 && member < 6 && member < game->m_nCharacters
        && game->m_characterPortraits[member] == casterId) {
        SharedObject shared(&game->m_cObjectArray, casterId);
        CGameObject* object = shared.get();
        if (object && object->m_objectType == CGameObject::TYPE_SPRITE) {
            const CGameSprite* sprite = static_cast<const CGameSprite*>(object);
            alive = sprite->m_baseStats.m_hitPoints > 0;
        }
    }
    if (!alive) {
        {
            EnginePause pause(chitin);
            ClearEngineAim(game);
        }
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_machine.Apply(Event::CasterDied);
        }
        ClearRecord();
        return;
    }
    const int state = game->m_nState;
    if (state == 0) {
        // A left click consumed the ability (cast) or B/Escape cancelled it:
        // either way the engine is back to normal and the record is done.
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_machine.Apply(Event::Cast);
        }
        ClearRecord();
        platform::companion_pad::EmitPulse(255, 255, 45);
        return;
    }
    if (state != 1 && state != 2) {
        {
            EnginePause pause(chitin);
            ClearEngineAim(game);
        }
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_machine.Apply(Event::Cancel);
        }
        ClearRecord();
        platform::companion_pad::EmitPulse(120, 120, 15);
        return;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_machine.Apply(Event::Aim);
}

void Read(Targeting* out)
{
    if (!out)
        return;
    *out = Targeting();
    bool armed = false;
    ArmedRecord snapshot;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_machine.armed() && g_record.valid) {
            armed = true;
            snapshot = g_record;
        }
    }
    if (!armed)
        return;
    out->armed = true;
    out->member = snapshot.member;
    out->name = snapshot.name;
    out->icon = snapshot.icon;
    out->targetType = snapshot.targetType;
    out->state = 0;
    if (g_pBaldurChitin && g_pBaldurChitin->m_pObjectGame)
        out->state = g_pBaldurChitin->m_pObjectGame->m_nState;
}

CommandReply HandleCommand(const Command& command)
{
    CommandReply reply;
    std::string code;
    std::string message;
    int status = 200;
    if (command.cmd == "target_arm")
        status = ArmFromCommand(command, &code, &message);
    else if (command.cmd == "target_cancel")
        status = CancelFromCommand(command, &code, &message);
    else {
        status = 400;
        code = "bad_command";
        message = "unknown command";
    }
    const bool ok = code.empty();
    reply.status = ok ? 200 : status;
    reply.body = CommandReplyJson(ok, command.seq, code, message);
    return reply;
}

const bool g_companionTargetingRegistered = (platform::companion::SetCommandHandler(&HandleCommand),
    platform::companion::SetStateTicker(&Tick), true);

} // namespace companion_targeting
