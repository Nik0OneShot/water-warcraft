/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Daily routines for the roaming regulars - see nikocraft_routines.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_routines.h"
#include "nikocraft_auction.h"
#include "nikocraft_duels.h"
#include "nikocraft_world_pvp.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "botwanderful.h"
#include "CellImpl.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "MoveSplineInit.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "StringFormat.h"
#include "Timer.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NikoCraftRoutines
{
    static bool _enabled = true;
    static bool _flights = true;
    static bool _gathering = true;
    static bool _campfires = true;
    static uint32 _townMinutes = 45;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Routines.Enable", true);
        _flights = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Routines.Flights", true);
        _gathering = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Routines.Gathering", true);
        _campfires = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Routines.Campfires", true);
        _townMinutes = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Routines.TownMinutes", 45);
    }

    bool Enabled() { return _enabled; }
    bool FlightsEnabled() { return _flights; }
    bool GatheringEnabled() { return _gathering; }
    bool CampfiresEnabled() { return _campfires; }
    uint32 TownMinutes() { return _townMinutes; }

    DayPart CurrentDayPart()
    {
        std::tm const tm = Acore::Time::TimeBreakdown(time(nullptr));
        if (tm.tm_hour >= 18)
            return DAYPART_EVENING;
        if (tm.tm_hour < 7)
            return DAYPART_NIGHT;
        return DAYPART_DAY;
    }

    char const* DayPartName(DayPart part)
    {
        switch (part)
        {
            case DAYPART_EVENING: return "evening";
            case DAYPART_NIGHT:   return "night";
            default:              return "day";
        }
    }

    // ---- towns: the faction-only spawn nodes of the wander network ---------------------------------
    struct TownRef
    {
        uint32 id;
        TeamId team;
        float x, y, z;
        uint8 minLevel, maxLevel;
        uint32 zone;
    };

    static std::once_flag _townsOnce;
    static std::unordered_map<uint32, std::vector<TownRef>> _towns; // by map

    static std::vector<TownRef> const* TownsOn(uint32 mapId)
    {
        std::call_once(_townsOnce, [] {
            WanderNode::DoForAllWPs([](WanderNode const* wp) {
                MapEntry const* map = sMapStore.LookupEntry(wp->GetMapId());
                if (!map || !map->IsContinent() || !wp->HasFlag(BotWPFlags::BOTWP_FLAG_SPAWN))
                    return;
                bool const a = wp->HasFlag(BotWPFlags::BOTWP_FLAG_ALLIANCE_ONLY);
                bool const h = wp->HasFlag(BotWPFlags::BOTWP_FLAG_HORDE_ONLY);
                if (a == h)
                    return;
                _towns[wp->GetMapId()].push_back({ wp->GetWPId(), a ? TEAM_ALLIANCE : TEAM_HORDE, wp->GetPositionX(), wp->GetPositionY(),
                    wp->GetPositionZ(), wp->GetLevels().first, wp->GetLevels().second, wp->GetZoneId() });
            });
        });
        auto it = _towns.find(mapId);
        return it != _towns.end() ? &it->second : nullptr;
    }

    uint32 NearestTown(uint32 mapId, TeamId team, float x, float y, bool capitalsFirst)
    {
        static uint32 const capitals[] = { 1519, 1537, 1657, 3557, 1637, 1497, 1638, 3487 }; // SW IF Darn Exodar / Org UC TB Silvermoon
        std::vector<TownRef> const* towns = TownsOn(mapId);
        if (!towns)
            return 0;
        uint32 best = 0;
        float bestDist = 0.f;
        for (int pass = capitalsFirst ? 0 : 1; pass < 2 && !best; ++pass)
        {
            for (TownRef const& t : *towns)
            {
                if (t.team != team)
                    continue;
                if (pass == 0 && std::find(std::begin(capitals), std::end(capitals), t.zone) == std::end(capitals))
                    continue;
                float const d = std::hypot(t.x - x, t.y - y);
                if (!best || d < bestDist)
                {
                    best = t.id;
                    bestDist = d;
                }
            }
        }
        return best;
    }

    // ---- gathering: one bot per node ----------------------------------------------------------------
    static std::mutex _gatherLock;
    static std::unordered_map<ObjectGuid, uint32> _gatherClaims; // node -> claimed at (ms); a claim older than 90 s is stale

    static bool ClaimNode(ObjectGuid guid)
    {
        uint32 const now = getMSTime();
        std::lock_guard<std::mutex> lock(_gatherLock);
        auto [it, fresh] = _gatherClaims.try_emplace(guid, now);
        if (fresh || getMSTimeDiff(it->second, now) > 90000)
        {
            it->second = now;
            return true;
        }
        return false;
    }

    static void ReleaseNode(ObjectGuid guid)
    {
        if (!guid)
            return;
        std::lock_guard<std::mutex> lock(_gatherLock);
        _gatherClaims.erase(guid);
    }

    // ---- searches -------------------------------------------------------------------------------------
    struct NpcFlagCheck
    {
        Creature const* bot;
        uint32 flags;
        float range;
        bool operator()(Creature* c)
        {
            if (!c->IsAlive() || c->IsNPCBotOrPet() || !(c->GetUInt32Value(UNIT_NPC_FLAGS) & flags))
                return false;
            if (bot->IsHostileTo(c) || !bot->IsWithinDist2d(c, range))
                return false;
            range = bot->GetDistance2d(c); // keep the nearest
            return true;
        }
    };

    static Creature* NearestNpc(Creature* bot, uint32 flags, float range)
    {
        NpcFlagCheck check{ bot, flags, range };
        Creature* found = nullptr;
        Acore::CreatureLastSearcher<NpcFlagCheck> searcher(bot, found, check);
        Cell::VisitGridObjects(bot, searcher, range);
        return found;
    }

    struct GatherCheck
    {
        Creature const* bot;
        uint32 lockType;
        uint32 maxSkill;
        float range;
        bool operator()(GameObject* go)
        {
            if (!go->isSpawned() || go->GetGoType() != GAMEOBJECT_TYPE_CHEST || go->getLootState() != GO_READY)
                return false;
            if (!bot->IsWithinDist2d(go, range) || std::fabs(go->GetPositionZ() - bot->GetPositionZ()) > 8.f)
                return false;
            LockEntry const* lock = sLockStore.LookupEntry(go->GetGOInfo()->GetLockId());
            if (!lock)
                return false;
            bool match = false;
            for (uint8 i = 0; i < MAX_LOCK_CASE; ++i)
                if (lock->Type[i] == LOCK_KEY_SKILL && lock->Index[i] == lockType && lock->Skill[i] <= maxSkill)
                    match = true;
            if (!match)
                return false;
            range = bot->GetDistance2d(go);
            return true;
        }
    };

    // herbalist / miner / neither, fixed per bot
    static uint32 GatherLockType(Creature const* bot)
    {
        uint32 const roll = ((bot->GetEntry() * 2654435761u) >> 16) % 100;
        if (roll < 28)
            return LOCKTYPE_HERBALISM;
        if (roll < 52)
            return LOCKTYPE_MINING;
        return 0;
    }

    static uint32 MinutesMs(uint32 m) { return m * MINUTE * IN_MILLISECONDS; }
    static bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }
}

using namespace NikoCraftRoutines;

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

enum NikoRoutineStep : uint8
{
    NIKO_RT_NONE,
    NIKO_RT_TO_TOWN,    // travelling to _nikoRtTown along the wander network
    NIKO_RT_VENDOR,     // selling loot / repairing
    NIKO_RT_INN,        // resting at the inn
    NIKO_RT_SOCIAL,     // evening: dancing / chatting in town
    NIKO_RT_TO_FLIGHT,  // walking to the flight master
    NIKO_RT_FLYING,     // on a taxi path
    NIKO_RT_CAMP,       // resting at a campfire
    NIKO_RT_GATHER,     // picking a herb / mining a vein
};

static char const* RoutineStepName(uint8 step)
{
    switch (step)
    {
        case NIKO_RT_TO_TOWN:   return "heading to town";
        case NIKO_RT_VENDOR:    return "at a vendor";
        case NIKO_RT_INN:       return "at the inn";
        case NIKO_RT_SOCIAL:    return "hanging out in town";
        case NIKO_RT_TO_FLIGHT: return "going to the flight master";
        case NIKO_RT_FLYING:    return "flying";
        case NIKO_RT_CAMP:      return "camping";
        case NIKO_RT_GATHER:    return "gathering";
        default:                return "wandering";
    }
}

// next town trip: about TownMinutes, twice as often in the evening, less at night
static uint32 NextTownDelay()
{
    float factor = 1.f;
    switch (CurrentDayPart())
    {
        case DAYPART_EVENING: factor = 0.5f; break;
        case DAYPART_NIGHT:   factor = 1.3f; break;
        default:              break;
    }
    uint32 const base = std::max<uint32>(TownMinutes(), 5u);
    return uint32(float(MinutesMs(urand(base * 6 / 10, base * 14 / 10))) * factor);
}

void bot_ai::_nikoRoutineReset(bool clearTrip)
{
    if (_nikoRtSeated || me->IsSitState())
        me->SetStandState(UNIT_STAND_STATE_STAND);
    if (me->GetUInt32Value(UNIT_NPC_EMOTESTATE))
        me->SetEmoteState(EMOTE_ONESHOT_NONE);
    _nikoRtSeated = false;
    if (_nikoRtStep == NIKO_RT_GATHER)
        ReleaseNode(_nikoRtTarget);
    _nikoRtTarget.Clear();
    _nikoRtPhase = 0;
    _nikoRtTries = 0;
    if (clearTrip || _nikoRtStep != NIKO_RT_TO_TOWN)
    {
        _nikoRtStep = NIKO_RT_NONE;
        _nikoRtTown = 0;
        _nikoRtMeetUntil = 0;
    }
}

void bot_ai::_nikoRoutineOnCombat()
{
    switch (_nikoRtStep)
    {
        case NIKO_RT_CAMP:
        case NIKO_RT_GATHER:
        case NIKO_RT_SOCIAL:
            _nikoRoutineReset(true);
            break;
        case NIKO_RT_VENDOR:
        case NIKO_RT_INN:
        case NIKO_RT_TO_FLIGHT:
            // pick it up again after the fight
            if (_nikoRtSeated || me->IsSitState())
                me->SetStandState(UNIT_STAND_STATE_STAND);
            if (me->GetUInt32Value(UNIT_NPC_EMOTESTATE))
                me->SetEmoteState(EMOTE_ONESHOT_NONE);
            _nikoRtSeated = false;
            _nikoRtPhase = 0;
            break;
        default:
            break;
    }
}

bool bot_ai::_nikoRoutineWalkTo(Position const& pos, float within)
{
    if (me->GetExactDist2d(pos) <= within)
    {
        _nikoRtTries = 0;
        return true;
    }
    if (!me->isMoving())
    {
        if (++_nikoRtTries > 25)
        {
            _nikoRtTries = 0;
            return true; // close enough, can't get any nearer
        }
        BotMovement(BOT_MOVE_POINT, &pos, nullptr, true);
    }
    return false;
}

WanderNode const* bot_ai::_nikoRoutineNextNode() const
{
    if (!_nikoRtStep)
        return nullptr;
    if (_nikoRtStep != NIKO_RT_TO_TOWN)
        return _travel_node_cur; // busy here
    WanderNode const* town = WanderNode::FindInMapWPs(me->GetMapId(), _nikoRtTown);
    if (!town || !_travel_node_cur)
        return nullptr;
    if (town == _travel_node_cur)
        return _travel_node_cur;
    std::list<WanderNode::WanderNodeLink> links;
    for (WanderNode::WanderNodeLink const& l : _travel_node_cur->GetLinks())
        if (l.wp && IsWanderNodeAvailableForBotFaction(l.wp, me->GetFaction(), false))
            links.push_back(l);
    std::list<WanderNode::WanderNodeLink> path = _travel_node_cur->GetShortestPathLinks(town, links, BotWPLevel::BOTWP_LEVEL_ONE);
    if (path.empty())
        path = _travel_node_cur->GetShortestPathLinks(town, links);
    if (path.empty())
        return nullptr;
    return path.size() == 1u ? path.front().wp : Bcore::Containers::SelectRandomContainerElement(path).wp;
}

bool bot_ai::_nikoRoutineStartTown()
{
    std::vector<TownRef> const* towns = TownsOn(me->GetMapId());
    if (!towns)
        return false;
    TeamId const team = BotDataMgr::GetTeamIdForFaction(me->GetFaction());
    uint8 const lvl = me->GetLevel();
    TownRef const* best = nullptr;
    float bestDist = 1500.f;
    for (TownRef const& t : *towns)
    {
        if (t.team != team || lvl + 5 < t.minLevel || lvl > t.maxLevel + 5)
            continue;
        float const d = me->GetExactDist2d(t.x, t.y);
        if (d < bestDist)
        {
            bestDist = d;
            best = &t;
        }
    }
    if (!best)
        return false;
    _nikoRtStep = NIKO_RT_TO_TOWN;
    _nikoRtTown = best->id;
    _nikoRtPhase = 0;
    _nikoRtStarted = getMSTime();
    return true;
}

bool bot_ai::_nikoRoutineStartCamp()
{
    // out in the wild only: no town of either side close by
    if (std::vector<TownRef> const* towns = TownsOn(me->GetMapId()))
        for (TownRef const& t : *towns)
            if (me->GetExactDist2d(t.x, t.y) < 200.f)
                return false;
    if (me->IsInWater() || !IsOutdoors() || me->SelectNearestPlayer(25.f))
        return false;

    Position const fire = me->GetFirstCollisionPosition(2.0f, 0.f);
    uint32 const minutes = CurrentDayPart() == DAYPART_NIGHT ? urand(2, 4) : urand(1, 2);
    uint32 const duration = MinutesMs(minutes) + urand(0, 30) * IN_MILLISECONDS;
    if (me->IsMounted())
        DismountBot();
    me->SummonGameObject(29784, fire.GetPositionX(), fire.GetPositionY(), fire.GetPositionZ(), me->GetOrientation(), 0.f, 0.f, 0.f, 0.f,
        duration / IN_MILLISECONDS + 5);
    me->SetStandState(UNIT_STAND_STATE_SIT);
    _nikoRtSeated = true;
    _nikoRtStep = NIKO_RT_CAMP;
    _nikoRtPhase = 1;
    _nikoRtUntil = getMSTime() + duration;
    return true;
}

bool bot_ai::_nikoRoutineStartGather()
{
    uint32 const lockType = GatherLockType(me);
    if (!lockType || me->GetLevel() < 5 || (me->IsMounted() && me->isMoving()))
        return false;
    GatherCheck check{ me, lockType, std::min<uint32>(450u, me->GetLevel() * 5u + 25u), 30.f };
    GameObject* go = nullptr;
    Acore::GameObjectLastSearcher<GatherCheck> searcher(me, go, check);
    Cell::VisitGridObjects(me, searcher, 30.f);
    if (!go || go->SelectNearestPlayer(40.f) || !ClaimNode(go->GetGUID()))
        return false;
    _nikoRtStep = NIKO_RT_GATHER;
    _nikoRtPhase = 1;
    _nikoRtTarget = go->GetGUID();
    _nikoRtSpot = go->GetFirstCollisionPosition(1.5f, go->GetRelativeAngle(me));
    _nikoRtUntil = getMSTime() + 60 * IN_MILLISECONDS; // give up after a minute
    return true;
}

bool bot_ai::_nikoRoutineStartFlight()
{
    Creature* fm = NearestNpc(me, UNIT_NPC_FLAG_FLIGHTMASTER, 90.f);
    if (!fm)
        return false;
    TeamId const team = BotDataMgr::GetTeamIdForFaction(me->GetFaction());
    uint32 const mapId = me->GetMapId();
    uint32 const src = sObjectMgr->GetNearestTaxiNode(fm->GetPositionX(), fm->GetPositionY(), fm->GetPositionZ(), mapId, team);
    TaxiNodesEntry const* srcNode = src ? sTaxiNodesStore.LookupEntry(src) : nullptr;
    if (!srcNode || fm->GetExactDist2d(srcNode->x, srcNode->y) > 60.f)
        return false;
    auto routes = sTaxiPathSetBySource.find(src);
    if (routes == sTaxiPathSetBySource.end())
        return false;

    uint8 const lvl = me->GetLevel();
    struct Option { uint32 path; uint32 land; };
    std::vector<Option> options;
    for (auto const& [dest, pathEntry] : routes->second)
    {
        TaxiNodesEntry const* dn = sTaxiNodesStore.LookupEntry(dest);
        if (!dn || dn->map_id != mapId || !dn->MountCreatureID[team == TEAM_ALLIANCE ? 1 : 0] || !pathEntry)
            continue;
        if (pathEntry->ID >= sTaxiPathNodesByPath.size())
            continue;
        TaxiPathNodeList const& nodes = sTaxiPathNodesByPath[pathEntry->ID];
        if (nodes.size() < 2 || std::any_of(nodes.begin(), nodes.end(), [mapId](TaxiPathNodeEntry const* n) { return !n || n->mapid != mapId; }))
            continue;
        // a wander node near the landing place that suits this bot
        WanderNode const* land = nullptr;
        float landDist = 250.f;
        uint32 const faction = me->GetFaction();
        WanderNode::DoForAllMapWPs(mapId, [&](WanderNode const* wp) {
            float const d = wp->GetExactDist2d(dn->x, dn->y);
            if (d < landDist && IsWanderNodeAvailableForBotFaction(wp, faction, false) &&
                lvl + 2 >= wp->GetLevels().first && lvl <= wp->GetLevels().second)
            {
                landDist = d;
                land = wp;
            }
        });
        if (land)
            options.push_back({ pathEntry->ID, land->GetWPId() });
    }
    if (options.empty())
        return false;
    uint32 const mount = sObjectMgr->GetTaxiMountDisplayId(src, team);
    if (!mount)
        return false;

    Option const& pick = Bcore::Containers::SelectRandomContainerElement(options);
    _nikoRtPath = pick.path;
    _nikoRtLandNode = pick.land;
    _nikoRtMount = mount;
    _nikoRtTarget = fm->GetGUID();
    _nikoRtSpot = fm->GetFirstCollisionPosition(2.5f, fm->GetRelativeAngle(me));
    _nikoRtStep = NIKO_RT_TO_FLIGHT;
    _nikoRtPhase = 1;
    _nikoRtTries = 0;
    return true;
}

// a town visit is over: maybe fly on, else back to wandering
static uint32 FlightChance()
{
    switch (CurrentDayPart())
    {
        case DAYPART_EVENING: return 20;
        case DAYPART_NIGHT:   return 10;
        default:              return 30;
    }
}

bool bot_ai::_nikoRoutineEvade()
{
    bool const eligible = NikoCraftRoutines::Enabled() && IAmFree() && IsWanderer() && me->IsAlive() && !GetBG() &&
        me->GetMap()->GetEntry()->IsContinent() && !_nikoHolding && !NikoCraftWorldPvP::HoldsPosition(me) && !NikoCraftDuels::IsBusy(me);
    TeamId const team = BotDataMgr::GetTeamIdForFaction(me->GetFaction());
    if (!eligible || team > TEAM_HORDE)
    {
        if (_nikoRtStep)
            _nikoRoutineReset(true);
        return false;
    }

    uint32 const now = getMSTime();
    if (!_nikoRtNextTown)
        _nikoRtNextTown = now + MinutesMs(urand(10, 40));
    if (!_nikoRtNextCamp)
        _nikoRtNextCamp = now + MinutesMs(urand(5, 30));

    _evadeMode = true;
    auto finishTown = [this, now]() {
        _nikoRoutineReset(true);
        _nikoRtNextTown = now + NextTownDelay();
        if (NikoCraftRoutines::FlightsEnabled() && urand(1, 100) <= FlightChance())
            _nikoRoutineStartFlight();
    };

    switch (_nikoRtStep)
    {
        case NIKO_RT_NONE:
        {
            if (NikoCraftRoutines::GatheringEnabled() && TimeReached(_nikoRtNextGather, now))
            {
                _nikoRtNextGather = now + 4000;
                if (_nikoRoutineStartGather())
                    return true;
            }
            if (TimeReached(_nikoRtNextTown, now))
            {
                _nikoRtNextTown = now + MinutesMs(20); // retry later if there's no town around
                _nikoRoutineStartTown();
                return false; // travel there the normal way
            }
            if (NikoCraftRoutines::CampfiresEnabled() && TimeReached(_nikoRtNextCamp, now) && !me->isMoving())
            {
                _nikoRtNextCamp = now + MinutesMs(1);
                bool const night = CurrentDayPart() == DAYPART_NIGHT;
                if (urand(1, 100) <= (night ? 25u : 4u) && _nikoRoutineStartCamp())
                    return true;
            }
            return false;
        }
        case NIKO_RT_TO_TOWN:
        {
            WanderNode const* town = WanderNode::FindInMapWPs(me->GetMapId(), _nikoRtTown);
            if (!town || TimeReached(_nikoRtStarted + MinutesMs(25), now))
            {
                _nikoRoutineReset(true);
                _nikoRtNextTown = now + NextTownDelay();
                return false;
            }
            if (_travel_node_cur == town && me->GetExactDist2d(town) < 35.f)
            {
                _nikoRtStep = _nikoRtMeetUntil ? NIKO_RT_SOCIAL : NIKO_RT_VENDOR; // a guild meet-up: straight to the party
                _nikoRtPhase = 0;
                return true;
            }
            return false;
        }
        case NIKO_RT_VENDOR:
        {
            if (_nikoRtPhase == 0)
            {
                Creature* vendor = NearestNpc(me, UNIT_NPC_FLAG_VENDOR | UNIT_NPC_FLAG_REPAIR, 70.f);
                if (!vendor)
                {
                    _nikoRtStep = NIKO_RT_INN;
                    return true;
                }
                if (me->IsMounted())
                    DismountBot();
                _nikoRtTarget = vendor->GetGUID();
                _nikoRtSpot = vendor->GetFirstCollisionPosition(2.5f, vendor->GetRelativeAngle(me));
                _nikoRtPhase = 1;
                _nikoRtTries = 0;
            }
            if (_nikoRtPhase == 1)
            {
                if (!_nikoRoutineWalkTo(_nikoRtSpot, 2.0f))
                    return true;
                if (Creature* vendor = ObjectAccessor::GetCreature(*me, _nikoRtTarget))
                    me->SetFacingToObject(vendor);
                me->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
                _nikoRtUntil = now + urand(6, 14) * IN_MILLISECONDS;
                NikoCraftAuction::OnTownVisit(me); // sells its loot: up on the auction house
                _nikoRtPhase = 2;
                return true;
            }
            if (!TimeReached(_nikoRtUntil, now))
            {
                if (urand(0, 3) == 0)
                    me->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
                evadeDelayTimer = 2000;
                return true;
            }
            uint32 const innChance = CurrentDayPart() == DAYPART_NIGHT ? 90 : CurrentDayPart() == DAYPART_EVENING ? 75 : 45;
            if (urand(1, 100) <= innChance)
            {
                _nikoRtStep = NIKO_RT_INN;
                _nikoRtPhase = 0;
                return true;
            }
            finishTown();
            return true;
        }
        case NIKO_RT_INN:
        {
            Creature* keeper = _nikoRtTarget ? ObjectAccessor::GetCreature(*me, _nikoRtTarget) : nullptr;
            if (_nikoRtPhase == 0)
            {
                keeper = NearestNpc(me, UNIT_NPC_FLAG_INNKEEPER, 90.f);
                if (!keeper)
                {
                    finishTown();
                    return true;
                }
                if (me->IsMounted())
                    DismountBot();
                _nikoRtTarget = keeper->GetGUID();
                _nikoRtSpot = keeper->GetFirstCollisionPosition(2.5f, keeper->GetRelativeAngle(me));
                _nikoRtPhase = 1;
                _nikoRtTries = 0;
            }
            if (_nikoRtPhase == 1)
            {
                if (!_nikoRoutineWalkTo(_nikoRtSpot, 2.0f))
                    return true;
                if (keeper)
                    me->SetFacingToObject(keeper);
                me->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
                if (CurrentDayPart() == DAYPART_EVENING && urand(1, 100) <= 35)
                {
                    _nikoRtStep = NIKO_RT_SOCIAL;
                    _nikoRtPhase = 0;
                    return true;
                }
                // find a place to sit near the innkeeper
                Unit const* anchor = keeper ? static_cast<Unit const*>(keeper) : me;
                _nikoRtSpot = anchor->GetFirstCollisionPosition(frand(3.f, 8.f), frand(0.f, float(M_PI) * 2.f));
                _nikoRtPhase = 2;
                _nikoRtTries = 0;
                return true;
            }
            if (_nikoRtPhase == 2)
            {
                if (!_nikoRoutineWalkTo(_nikoRtSpot, 1.5f))
                    return true;
                me->SetStandState(UNIT_STAND_STATE_SIT);
                _nikoRtSeated = true;
                uint32 seconds;
                switch (CurrentDayPart())
                {
                    case DAYPART_NIGHT:   seconds = urand(180, 480); break;
                    case DAYPART_EVENING: seconds = urand(60, 180); break;
                    default:              seconds = urand(40, 100); break;
                }
                _nikoRtUntil = now + seconds * IN_MILLISECONDS;
                _nikoRtPhase = 3;
                return true;
            }
            if (!TimeReached(_nikoRtUntil, now))
            {
                if (!me->IsSitState())
                    me->SetStandState(UNIT_STAND_STATE_SIT);
                evadeDelayTimer = 3000;
                return true;
            }
            finishTown();
            return true;
        }
        case NIKO_RT_SOCIAL:
        {
            if (_nikoRtPhase == 0)
            {
                _nikoRtSpot = me->GetFirstCollisionPosition(frand(4.f, 10.f), frand(0.f, float(M_PI) * 2.f));
                _nikoRtPhase = 1;
                _nikoRtTries = 0;
            }
            if (_nikoRtPhase == 1)
            {
                if (!_nikoRoutineWalkTo(_nikoRtSpot, 1.5f))
                    return true;
                if (urand(1, 100) <= 60)
                    me->SetEmoteState(EMOTE_STATE_DANCE);
                _nikoRtUntil = _nikoRtMeetUntil && !TimeReached(_nikoRtMeetUntil, now) ? _nikoRtMeetUntil : now + urand(30, 90) * IN_MILLISECONDS;
                _nikoRtPhase = 2;
                return true;
            }
            if (!TimeReached(_nikoRtUntil, now))
            {
                if (!me->GetUInt32Value(UNIT_NPC_EMOTESTATE) && urand(0, 2) == 0)
                {
                    static Emote const chatter[] = { EMOTE_ONESHOT_TALK, EMOTE_ONESHOT_LAUGH, EMOTE_ONESHOT_CHEER };
                    me->HandleEmoteCommand(chatter[urand(0, 2)]);
                }
                evadeDelayTimer = urand(4000, 8000);
                return true;
            }
            finishTown();
            return true;
        }
        case NIKO_RT_TO_FLIGHT:
        {
            if (_nikoRtPhase == 0)
            {
                // after a fight: back to the flight master
                Creature* fm = ObjectAccessor::GetCreature(*me, _nikoRtTarget);
                if (!fm)
                {
                    _nikoRoutineReset(true);
                    return false;
                }
                _nikoRtSpot = fm->GetFirstCollisionPosition(2.5f, fm->GetRelativeAngle(me));
                _nikoRtPhase = 1;
                _nikoRtTries = 0;
            }
            if (_nikoRtPhase == 1)
            {
                if (!_nikoRoutineWalkTo(_nikoRtSpot, 2.5f))
                    return true;
                if (Creature* fm = ObjectAccessor::GetCreature(*me, _nikoRtTarget))
                    me->SetFacingToObject(fm);
                me->HandleEmoteCommand(EMOTE_ONESHOT_TALK);
                _nikoRtUntil = now + 3000;
                _nikoRtPhase = 2;
                return true;
            }
            if (!TimeReached(_nikoRtUntil, now))
                return true;

            // take off
            if (_nikoRtPath >= sTaxiPathNodesByPath.size())
            {
                _nikoRoutineReset(true);
                return false;
            }
            Movement::PointsArray points;
            points.emplace_back(me->GetPositionX(), me->GetPositionY(), me->GetPositionZ());
            for (TaxiPathNodeEntry const* n : sTaxiPathNodesByPath[_nikoRtPath])
                if (n)
                    points.emplace_back(n->x, n->y, n->z);
            if (points.size() < 3)
            {
                _nikoRoutineReset(true);
                return false;
            }
            if (me->IsMounted())
                DismountBot();
            me->CombatStop(true);
            me->SetStandState(UNIT_STAND_STATE_STAND);
            me->Mount(_nikoRtMount);
            me->SetCanFly(true);
            me->SetDisableGravity(true);
            me->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
            me->GetMotionMaster()->Clear(false);
            Movement::MoveSplineInit init(me);
            init.MovebyPath(points);
            init.SetFly();
            init.SetVelocity(32.0f);
            int32 const duration = init.Launch();
            _nikoRtUntil = now + uint32(std::max<int32>(duration, 1000)) + 20 * IN_MILLISECONDS;
            _nikoRtStep = NIKO_RT_FLYING;
            _nikoRtFlying = true;
            return true;
        }
        case NIKO_RT_CAMP:
        {
            if (!TimeReached(_nikoRtUntil, now))
            {
                if (!me->IsSitState())
                    me->SetStandState(UNIT_STAND_STATE_SIT);
                evadeDelayTimer = 3000;
                return true;
            }
            _nikoRoutineReset(true);
            _nikoRtNextCamp = now + MinutesMs(urand(30, 60));
            return true;
        }
        case NIKO_RT_GATHER:
        {
            GameObject* go = ObjectAccessor::GetGameObject(*me, _nikoRtTarget);
            if (!go || !go->isSpawned() || go->getLootState() != GO_READY || (TimeReached(_nikoRtUntil, now) && _nikoRtPhase < 2))
            {
                _nikoRoutineReset(true);
                return false;
            }
            if (_nikoRtPhase == 1)
            {
                if (!_nikoRoutineWalkTo(_nikoRtSpot, 2.5f))
                    return true;
                if (me->IsMounted())
                    DismountBot();
                me->SetFacingToObject(go);
                me->SetEmoteState(GatherLockType(me) == LOCKTYPE_MINING ? EMOTE_STATE_WORK_MINING : EMOTE_STATE_KNEEL);
                _nikoRtUntil = now + urand(3500, 5500);
                _nikoRtPhase = 2;
                return true;
            }
            if (!TimeReached(_nikoRtUntil, now))
            {
                evadeDelayTimer = 1000;
                return true;
            }
            // picked: the node is gone until it respawns - unless a player turned up meanwhile
            if (!go->SelectNearestPlayer(40.f))
            {
                NikoCraftAuction::OnGather(me, go); // into the loot bag (living auction house)
                go->SetLootState(GO_JUST_DEACTIVATED);
            }
            _nikoRoutineReset(true);
            return true;
        }
        default:
            _nikoRoutineReset(true);
            return false;
    }
}

void bot_ai::_nikoRoutineFlightUpdate()
{
    uint32 const now = getMSTime();
    if (!me->movespline->Finalized() && !TimeReached(_nikoRtUntil, now))
        return;

    if (!me->movespline->Finalized())
    {
        // took far too long: finish the trip at the last path point
        me->StopMoving();
        if (_nikoRtPath < sTaxiPathNodesByPath.size() && !sTaxiPathNodesByPath[_nikoRtPath].empty())
            if (TaxiPathNodeEntry const* last = sTaxiPathNodesByPath[_nikoRtPath].back())
                me->NearTeleportTo(last->x, last->y, last->z, me->GetOrientation());
    }
    me->RemoveUnitFlag(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_IMMUNE_TO_PC | UNIT_FLAG_IMMUNE_TO_NPC);
    DismountBot();
    _nikoRtFlying = false;
    if (WanderNode const* land = WanderNode::FindInMapWPs(me->GetMapId(), _nikoRtLandNode))
        NikoSetTravelNode(land);
    _nikoRoutineReset(true);
    _nikoRtNextTown = now + NextTownDelay();
}

std::string bot_ai::NikoRoutineDescribe() const
{
    uint32 const now = getMSTime();
    auto minutesUntil = [now](uint32 stamp) -> int32 { return stamp ? int32(stamp - now) / int32(MINUTE * IN_MILLISECONDS) : -1; };
    uint32 const lock = GatherLockType(me);
    std::string out = Acore::StringFormat("{}: {} (it's {})", me->GetName(), RoutineStepName(_nikoRtStep), DayPartName(CurrentDayPart()));
    if (_nikoRtStep == NIKO_RT_TO_TOWN)
        if (WanderNode const* town = WanderNode::FindInMapWPs(me->GetMapId(), _nikoRtTown))
            out += Acore::StringFormat(" - destination {} ({:.0f} yd)", town->GetName(), me->GetExactDist2d(town));
    out += Acore::StringFormat(". Next town trip in {} min, {}.", std::max<int32>(0, minutesUntil(_nikoRtNextTown)),
        lock == LOCKTYPE_HERBALISM ? "picks herbs" : lock == LOCKTYPE_MINING ? "mines ore" : "doesn't gather");
    return out;
}

bool bot_ai::NikoRoutineMeetUp(uint32 townNodeId, uint32 seconds)
{
    if (!NikoCraftRoutines::Enabled() || !IAmFree() || !IsWanderer() || !me->IsAlive() || _nikoRtFlying || !townNodeId)
        return false;
    if (!WanderNode::FindInMapWPs(me->GetMapId(), townNodeId))
        return false;
    _nikoRoutineReset(true);
    _nikoRtStep = NIKO_RT_TO_TOWN;
    _nikoRtTown = townNodeId;
    _nikoRtPhase = 0;
    _nikoRtStarted = getMSTime();
    _nikoRtMeetUntil = getMSTime() + seconds * IN_MILLISECONDS;
    if (!_nikoRtMeetUntil)
        _nikoRtMeetUntil = 1;
    return true;
}

bool bot_ai::NikoRoutineForce(std::string const& what)
{
    if (!IAmFree() || !IsWanderer() || !me->IsAlive() || _nikoRtFlying)
        return false;
    _nikoRoutineReset(true);
    if (what == "town")
        return _nikoRoutineStartTown();
    if (what == "inn")
    {
        _nikoRtStep = NIKO_RT_INN;
        return true;
    }
    if (what == "camp")
        return _nikoRoutineStartCamp();
    if (what == "fly")
        return _nikoRoutineStartFlight();
    if (what == "gather")
        return _nikoRoutineStartGather();
    if (what == "stop")
        return true;
    return false;
}
