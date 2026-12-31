// The engine's read side for the optional companion server
// (platform/companion.h, issue #384 P3). Nothing here is a recovered function
// and nothing is written to the game: it reads the party, party gold, the
// visible area's explored count, doors and non-party sprites into the
// platform's Snapshot, the same way src/StateDumpSources.cpp reads the replay
// dump and src/ControllerSources.cpp reads the gamepad's world.
//
// Called on the AI thread at the end of an update (CBaldurChitin::
// AsynchronousUpdate, through platform::companion::SampleWorld). That thread
// is the one that empties the party's group, deletes objects and areas,
// takes panels down and rewrites the dialog's lines, some of it without a
// lock, so none of it can happen during the read. Every object is read under
// a CGameObjectArray::THREAD_ASYNCH share (the AI thread's share; GetShare
// still loops while DENIED and ReleaseShare when done), the area lists under
// CInfGame::BeginListManipulation, and hidden things are left out as the
// gamepad's target collection leaves them out: unfound secret doors, unseen
// or dead sprites and anything on an unexplored tile. Only while the world
// screen is the active engine are the area's lists and the dialog read; the
// party itself comes from CInfGame's portrait list.

#include "mfc.h"

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CGameArea.h"
#include "CGameContainer.h"
#include "CGameDialog.h"
#include "CGameDoor.h"
#include "CGameObjectArray.h"
#include "CGameSprite.h"
#include "CInfGame.h"
#include "CItem.h"
#include "CScreenWorld.h"
#include "CSpell.h"
#include "CRuleTables.h"
#include "CTimerWorld.h"
#include "CUIControlTextDisplay.h"
#include "CUIPanel.h"
#include "CWorldMap.h"
#include "CompanionTargeting.h"
#include "msvc_atol.h"
#include "platform/companion.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_set>

namespace {

using platform::companion::Container;
using platform::companion::Door;
using platform::companion::Effect;
using platform::companion::Enemy;
using platform::companion::Item;
using platform::companion::JournalEntry;
using platform::companion::Member;
using platform::companion::Skill;
using platform::companion::Snapshot;
using platform::companion::Spell;

// A CGameObject held under the AI thread's share: GetShare in a loop while it
// says DENIED, ReleaseShare when done (src/ControllerSources.cpp's pattern).
// THREAD_ASYNCH is the lock-free id check the AI thread owns.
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

bool IsExplored(CGameArea* area, const CPoint& pos)
{
    // Same lock the explored count (ReadArea) and the asset decoder take:
    // the AI thread reads the live visibility mask while the main thread can
    // update it.
    CVisibilityMap& visibility = area->m_visibility;
    CSingleLock mapLock(&visibility.m_critSect, TRUE);
    if (!visibility.m_pMap)
        return false;
    return visibility.IsTileExplored(visibility.PointToTile(pos)) != FALSE;
}

bool IsPartyMember(CInfGame* game, LONG id)
{
    SHORT count = game->m_nCharacters;
    if (count < 0)
        count = 0;
    if (count > 6)
        count = 6;
    for (SHORT i = 0; i < count; ++i) {
        if (game->m_characterPortraits[i] == id)
            return true;
    }
    return false;
}

// A hostile sprite: EA at or past EA_EVILCUTOFF, the same test the engine's
// visibility/group code uses (CGameSprite::AIUpdate, CAIObjectType::IsEnemyOf).
// Neutral commoners and friendly NPCs are not enemies.
bool IsHostileSprite(const CGameSprite* sprite)
{
    return sprite && sprite->m_typeAI.m_nEnemyAlly >= CAIObjectType::EA_EVILCUTOFF;
}

// The active engine named by the m_pEngine* member it equals, in the state
// dump's names (src/StateDumpSources.cpp).
const char* ScreenName(CBaldurChitin* chitin)
{
    const void* active = chitin->pActiveEngine;
    if (!active)
        return "none";
    const struct {
        const char* name;
        const void* engine;
    } screens[] = {
        { "dm", chitin->m_pEngineDM },
        { "projector", chitin->m_pEngineProjector },
        { "character", chitin->m_pEngineCharacter },
        { "create_char", chitin->m_pEngineCreateChar },
        { "inventory", chitin->m_pEngineInventory },
        { "journal", chitin->m_pEngineJournal },
        { "load", chitin->m_pEngineLoad },
        { "map", chitin->m_pEngineMap },
        { "options", chitin->m_pEngineOptions },
        { "save", chitin->m_pEngineSave },
        { "spellbook", chitin->m_pEngineSpellbook },
        { "start", chitin->m_pEngineStart },
        { "world", chitin->m_pEngineWorld },
        { "store", chitin->m_pEngineStore },
        { "single_player", chitin->m_pEngineSinglePlayer },
        { "connection", chitin->m_pEngineConnection },
        { "world_map", chitin->m_pEngineWorldMap },
        { "chapter", chitin->m_pEngineChapter },
        { "movies", chitin->m_pEngineMovies },
        { "keymaps", chitin->m_pEngineKeymaps },
    };
    const char* name = "unknown";
    for (const auto& screen : screens) {
        if (screen.engine == active)
            name = screen.name;
    }
    return name;
}

std::string ResRefString(const CResRef& resRef)
{
    const CString text = resRef.GetResRefStr();
    return std::string(static_cast<const char*>(text));
}

std::string CStringText(const CString& text)
{
    const char* value = static_cast<const char*>(text);
    return value ? std::string(value) : std::string();
}

std::string ResRefBytes(const BYTE* bytes, size_t size)
{
    size_t length = 0;
    while (length < size && bytes[length] != 0)
        ++length;
    return std::string(reinterpret_cast<const char*>(bytes), length);
}

std::string FetchText(STRREF strRef);

// The human-readable name of an area from WORLDMAP.2DA's area label, else
// the area resref itself.
std::string AreaDisplayName(CInfGame* game, const std::string& area)
{
    if (area.empty())
        return area;
    CWorldMap* map = game->GetWorldMap(CString(area.c_str()));
    if (!map || map->m_cHeader.m_nMapCount == 0 || !map->m_pData || !map->m_ppAreas)
        return area;
    DWORD index = 0;
    if (map->m_pData[0].m_nAreas == 0 || !map->GetAreaIndex(0, CResRef(area.c_str()), index))
        return area;
    CWorldMapArea* worldArea = map->GetArea(0, index);
    if (!worldArea || worldArea->m_strLabel == static_cast<STRREF>(-1) || worldArea->m_strLabel == 0)
        return area;
    const std::string label = FetchText(worldArea->m_strLabel);
    return label.empty() ? area : label;
}

// The world text display (the bottom message/combat log, or the dialog
// display while a conversation runs), read under the display's own lock as
// CollectDialogOptions does (src/ControllerSources.cpp).
void ReadCombatLog(CScreenWorld* world, Snapshot* out)
{
    if (!world)
        return;
    CUIControlTextDisplay* display = world->m_pActiveDialogDisplay;
    if (!display || !display->m_pPanel || !display->m_plstStrings)
        return;
    if (!display->m_pPanel->m_bActive || !display->m_bActive)
        return;
    std::vector<std::string> lines;
    {
        CSingleLock lock(&display->field_A8E, TRUE);
        POSITION pos = display->m_plstStrings->GetHeadPosition();
        while (pos != NULL) {
            CDisplayString* line = display->m_plstStrings->GetNext(pos);
            if (!line)
                continue;
            std::string text = CStringText(line->GetString());
            if (text.empty())
                continue;
            const std::string label = CStringText(line->GetLabel());
            if (!label.empty())
                text = label + ": " + text;
            lines.push_back(std::move(text));
        }
    }
    if (lines.size() > 16)
        lines.erase(lines.begin(), lines.end() - 16);
    out->combatLog = std::move(lines);
}

// A TLK string through the same table the screens use (journal entries and
// item/spell names; user journal entries live in its override table too).
std::string FetchText(STRREF strRef)
{
    if (!g_pBaldurChitin || strRef == 0 || strRef == static_cast<STRREF>(-1))
        return std::string();
    STR_RES strRes;
    if (!g_pBaldurChitin->GetTlkTable().Fetch(strRef, strRes))
        return std::string();
    return std::string(static_cast<const char*>(strRes.szText));
}

// CItem::GetItemType() raw type to the companion item categories. The type
// numbers are the engine's own (CScreenInventory's swap/sound/use switches:
// 9/71 potions, 11 scroll, 41/47/49/53 shields, 1/3/4/6/7/10/32/70/72/73
// worn accessories, 15..31/44/57/69 weapons and ammunition).
const char* ItemCategory(WORD type)
{
    switch (type) {
    case 9:
    case 71:
        return "potion";
    case 11:
        return "scroll";
    case 41:
    case 47:
    case 49:
    case 53:
        return "shield";
    case 2:
    case 36:
        return "armor";
    case 1:
    case 3:
    case 4:
    case 6:
    case 7:
    case 10:
    case 32:
    case 70:
    case 72:
    case 73:
        return "accessory";
    case 5:
    case 14:
    case 15:
    case 16:
    case 17:
    case 18:
    case 19:
    case 20:
    case 21:
    case 22:
    case 23:
    case 24:
    case 25:
    case 26:
    case 27:
    case 28:
    case 29:
    case 30:
    case 31:
    case 44:
    case 57:
    case 69:
        return "weapon";
    default:
        return "other";
    }
}

// The personal inventory and equipment slots the sprite carries: all 51
// non-null CItem pointers of CGameSpriteEquipment::m_items, read under the
// same THREAD_ASYNCH share as the rest of the sprite. CItem's own accessors
// demand and release the item resource.
void ReadInventory(CGameSprite* sprite, Member* member)
{
    for (int slot = 0; slot < CGameSpriteEquipment::NUM_SLOT; ++slot) {
        CItem* item = sprite->m_equipment.m_items[slot];
        if (!item)
            continue;
        Item out;
        out.slot = slot;
        out.resref = ResRefString(item->GetResRef());
        if (out.resref.empty())
            continue;
        out.name = FetchText(item->GetGenericName());
        out.icon = ResRefString(item->GetItemIcon());
        out.weight = static_cast<int>(item->GetWeight());
        out.value = static_cast<int>(item->GetBaseValue());
        out.itemTypeId = static_cast<int>(item->GetItemType());
        out.itemType = ItemCategory(static_cast<WORD>(out.itemTypeId));
        out.equipped = (slot >= 0 && slot <= 14) || (slot >= 43 && slot <= 50);
        if (item->GetAbilityCount() > 0 && item->GetMaxUsageCount(0) > 0)
            out.charges = static_cast<int>(item->GetUsageCount(0));
        member->inventory.push_back(out);
    }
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

// The spell's action type 1, 3 or 4 is what target_arm accepts.
bool IsTargetedType(int targetType)
{
    return targetType == 1 || targetType == 3 || targetType == 4;
}

void AppendSpell(CInfGame* game, CGameSprite* sprite, const CGameSpriteSpellListEntry& entry, int list, int level,
    Member* member)
{
    if (!game->m_spells.m_pList || entry.m_nID >= game->m_spells.m_nCount)
        return;
    const CResRef& resRef = game->m_spells.m_pList[entry.m_nID];
    Spell spell;
    spell.list = list;
    spell.level = level;
    spell.id = entry.m_nID;
    spell.flags = entry.field_C;
    spell.memorized = static_cast<int>(entry.field_4);
    spell.castable = static_cast<int>(entry.field_8);
    spell.resref = ResRefString(resRef);
    if (!spell.resref.empty()) {
        CSpell cSpell;
        cSpell.SetResRef(resRef, TRUE, TRUE);
        if (cSpell.Demand() && cSpell.pRes != NULL) {
            spell.name = FetchText(cSpell.GetGenericName());
            if (spell.name.empty())
                spell.name = spell.resref;
            spell.desc = FetchText(cSpell.GetDescription());
            BYTE iconResRef[RESREF_SIZE] = {};
            if (cSpell.GetIcon(iconResRef)) {
                std::string icon = ResRefString(CResRef(iconResRef));
                // CUIControlButtonSpellbookSpell::SetSpell swaps the icon
                // resref's last character for 'C' before loading the cell.
                if (!icon.empty()) {
                    icon.back() = 'C';
                    spell.icon = icon;
                }
            }
            // Same class/specialization choice ArmFromCommand makes, so the
            // Web App can tell passive spells apart from armable ones.
            BYTE nClass = CAIOBJECTTYPE_C_CLERIC;
            DWORD nSpecialization = 0;
            const bool domain = list == static_cast<int>(CSPELLLIST_NUM_CLASSES);
            if (domain) {
                nSpecialization = game->GetRuleTables().GetSpecializationIndex(CAIOBJECTTYPE_C_CLERIC,
                    sprite->m_baseStats.m_specialization);
            } else if (list >= 0 && static_cast<UINT>(list) < CSPELLLIST_NUM_CLASSES) {
                nClass = game->GetSpellcasterClass(static_cast<UINT>(list));
            }
            SPELL_ABILITY* ability = BestSpellAbility(sprite, &cSpell, nClass, nSpecialization);
            if (ability)
                spell.targeted = IsTargetedType(ability->actionType);
        }
        cSpell.Release();
    }
    member->spells.push_back(spell);
}

// Every known spell per spellbook class list (index 0..6: bard, cleric,
// druid, paladin, ranger, sorcerer, wizard) and the domain list (7), at each
// of the nine spell levels; the list entries carry the memorized and castable
// counts the spellbook shows.
void ReadSpells(CInfGame* game, CGameSprite* sprite, Member* member)
{
    for (UINT list = 0; list < CSPELLLIST_NUM_CLASSES; ++list) {
        const CGameSpriteGroupedSpellList& grouped = sprite->m_spells.m_spellsByClass[list];
        for (UINT level = 0; level < CSPELLLIST_MAX_LEVELS; ++level) {
            for (const CGameSpriteSpellListEntry& entry : grouped.m_lists[level].m_List)
                AppendSpell(game, sprite, entry, static_cast<int>(list), static_cast<int>(level), member);
        }
    }
    for (UINT level = 0; level < CSPELLLIST_MAX_LEVELS; ++level) {
        for (const CGameSpriteSpellListEntry& entry : sprite->m_domainSpells.m_lists[level].m_List)
            AppendSpell(game, sprite, entry, static_cast<int>(CSPELLLIST_NUM_CLASSES), static_cast<int>(level), member);
    }
}

void ReadParty(CInfGame* game, Snapshot* out)
{
    SHORT count = game->m_nCharacters;
    if (count < 0)
        count = 0;
    if (count > 6)
        count = 6;
    for (SHORT i = 0; i < count; ++i) {
        Member member;
        member.id = game->m_characterPortraits[i];
        SharedObject shared(&game->m_cObjectArray, member.id);
        CGameObject* object = shared.get();
        CGameSprite* sprite = object && object->m_objectType == CGameObject::TYPE_SPRITE
            ? static_cast<CGameSprite*>(object)
            : nullptr;
        if (sprite) {
            member.present = true;
            const char* name = sprite->m_sName.GetString();
            member.name = name ? name : "";
            member.x = sprite->m_pos.x;
            member.y = sprite->m_pos.y;
            member.hp = sprite->m_baseStats.m_hitPoints;
            member.maxHp = sprite->m_derivedStats.m_nMaxHitPoints;
            member.action = sprite->m_curAction.m_actionID;
            member.modal = sprite->m_nModalState;
            member.facing = sprite->m_nDirection;
            member.morale = sprite->m_baseStats.m_morale;
            member.xp = sprite->m_baseStats.m_xp;
            member.gold = sprite->m_baseStats.m_gold;
            member.level = sprite->m_baseStats.m_characterLevel;
            member.portrait = ResRefBytes(sprite->m_baseStats.m_portraitLarge, sizeof(sprite->m_baseStats.m_portraitLarge));
            if (member.portrait.empty())
                member.portrait = ResRefBytes(sprite->m_baseStats.m_portraitSmall, sizeof(sprite->m_baseStats.m_portraitSmall));
            const CRuleTables& rule = game->GetRuleTables();
            member.className = CStringText(rule.GetClassString(sprite->m_derivedStats.GetBestClass(), sprite->m_baseStats.m_specialization));
            member.raceName = CStringText(rule.GetRaceString(sprite->m_startTypeAI.m_nRace, sprite->m_startTypeAI.m_nSubRace));
            member.ac = sprite->GetAC();
            int baseAttack = 0;
            int attacks = 0;
            int step = 0;
            rule.sub_546B60(sprite, baseAttack, attacks, step, TRUE);
            member.bab = baseAttack;
            // The character sheet (CScreenCharacter::UpdateSavingThrows) shows
            // the derived totals: base save plus ability modifier (and any
            // effect/feat adjustments), not the class-table base alone.
            member.saveFort = sprite->m_derivedStats.m_nSaveVSFortitude;
            member.saveRef = sprite->m_derivedStats.m_nSaveVSReflex;
            member.saveWill = sprite->m_derivedStats.m_nSaveVSWill;
            member.abilities[0] = sprite->m_derivedStats.m_nSTR;
            member.abilities[1] = sprite->m_derivedStats.m_nDEX;
            member.abilities[2] = sprite->m_derivedStats.m_nCON;
            member.abilities[3] = sprite->m_derivedStats.m_nINT;
            member.abilities[4] = sprite->m_derivedStats.m_nWIS;
            member.abilities[5] = sprite->m_derivedStats.m_nCHR;
            member.weight = static_cast<int>(sprite->GetCarriedWeight());
            const INT strengthWeight = iwd2r_atol(rule.m_tStrengthMod.GetAt(CPoint(3, sprite->m_derivedStats.m_nSTR)));
            member.maxWeight = static_cast<int>(static_cast<double>(static_cast<float>(rule.GetEncumbranceMod(sprite))) / 100.0
                * static_cast<double>(static_cast<float>(strengthWeight)));
            {
                CTypedPtrList<CPtrList, int*> icons;
                sprite->m_portraitIcons.CopyTo(icons);
                POSITION iconPos = icons.GetHeadPosition();
                while (iconPos != NULL) {
                    const int32_t icon = static_cast<int32_t>(reinterpret_cast<INT_PTR>(icons.GetNext(iconPos)));
                    Effect effect;
                    effect.icon = "STATES2";
                    effect.frame = icon;
                    CString description;
                    rule.GetCharacterStateDescription(icon, description);
                    effect.name = CStringText(description);
                    member.effects.push_back(effect);
                }
            }
            for (int k = 0; k < 64; ++k)
                member.skills[k] = sprite->m_derivedStats.m_nSkills[k];
            {
                // SKILLS.2DA rows: row k's id names skill slot k (the same
                // GetSkillId/GetSkillName pair CScreenCharacter uses).
                const SHORT skillRows = rule.m_tSkills.GetHeight();
                const int skillCount = (std::min)(CGAMESPRITE_SKILL_NUMSKILLS, static_cast<int>(skillRows));
                for (int k = 0; k < skillCount; ++k) {
                    const DWORD skillId = rule.GetSkillId(static_cast<DWORD>(k));
                    std::string skillName = FetchText(rule.GetSkillName(skillId));
                    if (skillName.empty())
                        skillName = "Skill " + std::to_string(k);
                    Skill skill;
                    skill.name = std::move(skillName);
                    skill.value = sprite->m_derivedStats.m_nSkills[k];
                    member.skillsNamed.push_back(std::move(skill));
                }
            }
            ReadInventory(sprite, &member);
            ReadSpells(game, sprite, &member);
        }
        out->party.push_back(member);
    }
}

// The party journal: every chapter's entries (CGameJournal::m_aChapters),
// in list order, with their TLK text.
void ReadJournal(CInfGame* game, Snapshot* out)
{
    const int chapters = game->m_cJournal.m_aChapters.GetSize();
    for (int chapter = 0; chapter < chapters; ++chapter) {
        auto list = game->m_cJournal.m_aChapters.GetAt(chapter);
        if (!list)
            continue;
        POSITION pos = list->GetHeadPosition();
        while (pos != NULL) {
            const CGameJournalEntry* entry = list->GetNext(pos);
            if (!entry)
                continue;
            JournalEntry outEntry;
            outEntry.chapter = chapter;
            outEntry.strref = entry->m_strText;
            outEntry.time = entry->m_nTime;
            outEntry.type = entry->m_wType;
            outEntry.character = entry->m_bCharacter;
            outEntry.text = FetchText(entry->m_strText);
            outEntry.typeLabel = platform::companion::JournalTypeLabel(outEntry.type);
            outEntry.timeLabel = platform::companion::JournalTimeLabel(outEntry.time);
            out->journal.push_back(outEntry);
        }
    }
}

// The visible area's resref, explored tile count, doors, non-party sprites
// and the open container; dialog only on the world screen.
void ReadArea(CInfGame* game, bool worldActive, Snapshot* out)
{
    if (game->m_visibleArea < CINFGAME_MAX_AREAS) {
        CGameArea* area = game->m_gameAreas[game->m_visibleArea];
        if (area) {
            char resref[RESREF_SIZE + 1] = {};
            std::memcpy(resref, area->m_resRef.GetResRef(), RESREF_SIZE);
            out->area = resref;
            if (CInfinity* infinity = area->GetInfinity()) {
                out->mapWidth = infinity->nAreaX;
                out->mapHeight = infinity->nAreaY;
            }
            CVisibilityMap& visibility = area->m_visibility;
            if (visibility.m_pMap) {
                CSingleLock mapLock(&visibility.m_critSect, TRUE);
                for (LONG i = 0; i < visibility.m_nMapSize; ++i) {
                    if ((visibility.m_pMap[i] & CVisibilityMap::EXPLORED_FLAG) != 0)
                        ++out->exploredCount;
                }
            }
        }
    }
    out->container = game->m_iContainer;
    if (!worldActive)
        return;
    CGameArea* area = game->m_visibleArea < CINFGAME_MAX_AREAS ? game->m_gameAreas[game->m_visibleArea] : nullptr;
    if (!area)
        return;
    CGameObjectArray* objects = &game->m_cObjectArray;
    std::unordered_set<int32_t> seen;
    game->BeginListManipulation(area);
    {
        POSITION pos = area->m_lVertSort.GetHeadPosition();
        while (pos != NULL) {
            const LONG id = static_cast<LONG>(reinterpret_cast<INT_PTR>(area->m_lVertSort.GetNext(pos)));
            SharedObject shared(objects, id);
            CGameObject* object = shared.get();
            if (!object || !IsExplored(area, object->m_pos))
                continue;
            if (object->m_objectType == CGameObject::TYPE_DOOR) {
                const CGameDoor* door = static_cast<const CGameDoor*>(object);
                // CGameDoor::SetCursor: an unfound secret door is invisible.
                if ((door->m_dwFlags & 0x80) != 0 && (door->m_dwFlags & 0x100) == 0)
                    continue;
                Door d;
                d.id = static_cast<int32_t>(id);
                d.name.assign(door->m_scriptName, strnlen(door->m_scriptName, SCRIPTNAME_SIZE));
                d.open = (door->m_dwFlags & 0x1) != 0;
                d.locked = (door->m_dwFlags & 0x2) != 0;
                out->doors.push_back(d);
            } else if (object->m_objectType == CGameObject::TYPE_CONTAINER) {
                const CGameContainer* container = static_cast<const CGameContainer*>(object);
                if (container->m_bDeleteMe)
                    continue;
                Container c;
                c.id = static_cast<int32_t>(id);
                c.name.assign(container->m_scriptName, strnlen(container->m_scriptName, SCRIPTNAME_SIZE));
                c.kind = container->m_nPileVidCell > 0 ? "pile" : "container";
                out->containers.push_back(c);
            } else if (object->m_objectType == CGameObject::TYPE_SPRITE) {
                if (IsPartyMember(game, id))
                    continue;
                const CGameSprite* sprite = static_cast<const CGameSprite*>(object);
                if (sprite->m_baseStats.m_hitPoints <= 0 || !sprite->m_canBeSeen)
                    continue;
                if (!IsHostileSprite(sprite))
                    continue;
                const int32_t spriteId = static_cast<int32_t>(id);
                if (!seen.insert(spriteId).second)
                    continue;
                Enemy enemy;
                enemy.id = spriteId;
                const char* name = sprite->m_sName.GetString();
                enemy.name = name ? name : "";
                enemy.x = sprite->m_pos.x;
                enemy.y = sprite->m_pos.y;
                enemy.hp = sprite->m_baseStats.m_hitPoints;
                enemy.maxHp = sprite->m_derivedStats.m_nMaxHitPoints;
                out->enemies.push_back(enemy);
            }
        }
        for (CTypedPtrList<CPtrList, int*>* list : { &area->m_lVertSortBack, &area->m_lVertSortFlight }) {
            POSITION listPos = list->GetHeadPosition();
            while (listPos != NULL) {
                const LONG id = static_cast<LONG>(reinterpret_cast<INT_PTR>(list->GetNext(listPos)));
                SharedObject shared(objects, id);
                CGameObject* object = shared.get();
                if (!object || !IsExplored(area, object->m_pos))
                    continue;
                if (object->m_objectType == CGameObject::TYPE_CONTAINER) {
                    const CGameContainer* container = static_cast<const CGameContainer*>(object);
                    if (container->m_bDeleteMe)
                        continue;
                    Container c;
                    c.id = static_cast<int32_t>(id);
                    c.name.assign(container->m_scriptName, strnlen(container->m_scriptName, SCRIPTNAME_SIZE));
                    c.kind = container->m_nPileVidCell > 0 ? "pile" : "container";
                    out->containers.push_back(c);
                    continue;
                }
                if (object->m_objectType != CGameObject::TYPE_SPRITE)
                    continue;
                if (IsPartyMember(game, id))
                    continue;
                const CGameSprite* sprite = static_cast<const CGameSprite*>(object);
                if (sprite->m_baseStats.m_hitPoints <= 0 || !sprite->m_canBeSeen)
                    continue;
                if (!IsHostileSprite(sprite))
                    continue;
                const int32_t spriteId = static_cast<int32_t>(id);
                if (!seen.insert(spriteId).second)
                    continue;
                Enemy enemy;
                enemy.id = spriteId;
                const char* name = sprite->m_sName.GetString();
                enemy.name = name ? name : "";
                enemy.x = sprite->m_pos.x;
                enemy.y = sprite->m_pos.y;
                enemy.hp = sprite->m_baseStats.m_hitPoints;
                enemy.maxHp = sprite->m_derivedStats.m_nMaxHitPoints;
                out->enemies.push_back(enemy);
            }
        }
    }
    game->EndListManipulation(area);
}

void ReadSnapshot(Snapshot* out)
{
    CBaldurChitin* chitin = g_pBaldurChitin;
    if (!chitin)
        return;
    out->ready = true;
    out->screen = ScreenName(chitin);
    out->worldActive = chitin->m_pEngineWorld != nullptr && chitin->GetActiveEngine() == chitin->m_pEngineWorld;
    CInfGame* game = chitin->m_pObjectGame;
    if (!game)
        return;
    out->hasGame = true;
    out->partyGold = game->m_gameSave.m_nPartyGold;
    ReadParty(game, out);
    ReadArea(game, out->worldActive, out);
    out->areaName = AreaDisplayName(game, out->area);
    ReadJournal(game, out);
    CScreenWorld* world = chitin->m_pEngineWorld;
    out->paused = world && world->m_bPaused != FALSE;
    out->partyAi = game->m_bPartyAI != FALSE;
    out->chapter = (std::max)(0, game->GetCurrentChapter());
    if (CTimerWorld* timer = game->GetWorldTimer()) {
        out->gameHour = timer->GetCurrentHour();
        out->gameDay = static_cast<int>(timer->m_gameTime / CTimerWorld::TIMESCALE_MSEC_PER_DAY) + 1;
        if (timer->IsDawn())
            out->gamePhase = "dawn";
        else if (timer->IsDay())
            out->gamePhase = "day";
        else if (timer->IsDusk())
            out->gamePhase = "dusk";
        else
            out->gamePhase = "night";
    }
    out->weather = "clear";
    if (world && world->m_weather.m_nCurrentWeather == 1)
        out->weather = "rain";
    else if (world && world->m_weather.m_nCurrentWeather == 2)
        out->weather = "snow";
    if (out->worldActive) {
        if (world) {
            out->dialogActive = world->m_internalLoadedDialog.field_54 != 0 ? 1 : 0;
            ReadCombatLog(world, out);
        }
        companion_targeting::Read(&out->targeting);
    }
}

const bool g_companionReaderRegistered = (platform::companion::SetSnapshotReader(&ReadSnapshot), true);

}
