// The engine's read side for the optional companion server
// (platform/companion.h, issue #384 P3). Nothing here is a recovered function
// and nothing is written to the game: it reads the party, party gold, the
// visible area's explored count, doors and non-party sprites into the
// platform's Snapshot, the same way src/StateDumpSources.cpp reads the replay
// dump and src/ControllerSources.cpp reads the gamepad's world.
//
// Called on the window's main thread from platform::companion::Pump. Every
// object is read under a CGameObjectArray::THREAD_1 share (GetShare looping
// while DENIED, ReleaseShare when done; the CGameArea::Render pattern), the
// area lists under CInfGame::BeginListManipulation, and hidden things are
// left out as the gamepad's target collection leaves them out: unfound
// secret doors, unseen or dead sprites and anything on an unexplored tile.
// Only while the world screen is the active engine are the area's lists and
// the dialog read; the party itself comes from CInfGame's portrait list.

#include "mfc.h"

#include "CBaldurChitin.h"
#include "CBaldurEngine.h"
#include "CGameArea.h"
#include "CGameDialog.h"
#include "CGameDoor.h"
#include "CGameObjectArray.h"
#include "CGameSprite.h"
#include "CInfGame.h"
#include "CScreenWorld.h"
#include "platform/companion.h"

#include <cstdint>
#include <cstring>
#include <unordered_set>

namespace {

using platform::companion::Door;
using platform::companion::Enemy;
using platform::companion::Member;
using platform::companion::Snapshot;

// A CGameObject held under a THREAD_1 share, the CGameArea::Render pattern
// (see src/ControllerSources.cpp). The AI thread may delete objects, so a
// bare array pointer is not safe here.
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
            rc = objects_->GetShare(id_, CGameObjectArray::THREAD_1, &object_, INFINITE);
        } while (rc == CGameObjectArray::DENIED);
        shared_ = rc == CGameObjectArray::SUCCESS;
        if (!shared_)
            object_ = nullptr;
    }

    ~SharedObject()
    {
        if (shared_)
            objects_->ReleaseShare(id_, CGameObjectArray::THREAD_1, INFINITE);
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
    CVisibilityMap& visibility = area->m_visibility;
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
            for (int k = 0; k < 64; ++k)
                member.skills[k] = sprite->m_derivedStats.m_nSkills[k];
        }
        out->party.push_back(member);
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
            const CVisibilityMap& visibility = area->m_visibility;
            if (visibility.m_pMap) {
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
                d.name.assign(door->m_scriptName, strnlen(door->m_scriptName, SCRIPTNAME_SIZE));
                d.open = (door->m_dwFlags & 0x1) != 0;
                d.locked = (door->m_dwFlags & 0x2) != 0;
                out->doors.push_back(d);
            } else if (object->m_objectType == CGameObject::TYPE_SPRITE) {
                if (IsPartyMember(game, id))
                    continue;
                const CGameSprite* sprite = static_cast<const CGameSprite*>(object);
                if (sprite->m_baseStats.m_hitPoints <= 0 || !sprite->m_canBeSeen)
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
                if (!object || object->m_objectType != CGameObject::TYPE_SPRITE)
                    continue;
                if (!IsExplored(area, object->m_pos) || IsPartyMember(game, id))
                    continue;
                const CGameSprite* sprite = static_cast<const CGameSprite*>(object);
                if (sprite->m_baseStats.m_hitPoints <= 0 || !sprite->m_canBeSeen)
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
    if (out->worldActive && chitin->m_pEngineWorld)
        out->dialogActive = chitin->m_pEngineWorld->m_internalLoadedDialog.field_54 != 0 ? 1 : 0;
}

const bool g_companionReaderRegistered = (platform::companion::SetSnapshotReader(&ReadSnapshot), true);

}
