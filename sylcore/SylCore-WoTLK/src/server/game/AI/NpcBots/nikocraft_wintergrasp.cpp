/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Wintergrasp with bots - see nikocraft_wintergrasp.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_wintergrasp.h"
#include "nikocraft_duels.h"
#include "nikocraft_world_pvp.h"
#include "nikocraft_levels.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "BattlefieldMgr.h"
#include "BattlefieldWG.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "GridTerrainData.h"
#include "Log.h"
#include "Map.h"
#include "MapMgr.h"
#include "Player.h"
#include "Random.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace NikoCraftWintergrasp
{
    static constexpr uint32 MAP_NORTHREND = 571;
    static constexpr uint32 ZONE_WINTERGRASP = 4197;
    static constexpr uint32 GO_FORTRESS_DOOR = 190375;
    static constexpr float GATE_X = 5162.99f;
    static constexpr float GATE_Y = 2841.23f;
    static constexpr uint8 WAR_BOT_LEVEL = 80;
    static constexpr uint8 MIN_REGULAR_LEVEL = 78;
    static constexpr uint32 UPDATE_INTERVAL = 2000;

    static bool _enabled = true;
    static uint32 _attackersWanted = 10;
    static uint32 _defendersWanted = 8;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Wintergrasp.Enable", true);
        _attackersWanted = std::min<uint32>(sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Wintergrasp.Attackers", 10), 30);
        _defendersWanted = std::min<uint32>(sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Wintergrasp.Defenders", 8), 30);
    }

    bool Enabled() { return _enabled; }

    // ---- posts -----------------------------------------------------------------------------------
    enum Post : uint8
    {
        POST_SE,
        POST_SW,
        POST_NE,
        POST_NW,
        POST_GATE,
        POST_COURTYARD,
        POST_INNER,
        POST_MAX,
        POST_NONE = 0xFF
    };

    struct PostInfo
    {
        float x, y, z;
        float radius; // bots mill about inside this
        float leash;  // ...and don't chase enemies further than this from the post
        char const* name;
    };

    // workshops at their graveyards (BattlefieldWG.h WGGraveyard), the gate post well in front of the door,
    // the courtyard and inner keep posts far enough from the walls that nobody chases through them
    static PostInfo const Posts[POST_MAX] =
    {
        { 4314.65f, 2408.52f, 392.64f, 15.f, 55.f, "the south-east workshop" },
        { 4331.72f, 3235.70f, 390.25f, 15.f, 55.f, "the south-west workshop" },
        { 5104.75f, 2300.94f, 368.58f, 15.f, 55.f, "the north-east workshop" },
        { 5099.12f, 3466.04f, 368.48f, 15.f, 55.f, "the north-west workshop" },
        { 5085.00f, 2842.00f, 398.50f, 18.f, 48.f, "the fortress gate" },
        { 5235.00f, 2841.00f, 409.30f, 20.f, 75.f, "the courtyard" },
        { 5340.00f, 2841.00f, 409.30f, 15.f, 50.f, "the inner keep" },
    };

    struct Fighter
    {
        ObjectGuid guid;
        uint32 entry = 0;
        TeamId team = TEAM_NEUTRAL;
        bool attacker = false;
        uint8 lane = 0;          // 0 east, 1 west
        bool forward = false;    // defenders posted at their lane's workshop early on
        bool temporary = false;  // generated for this battle
        bool deployed = false;   // sent to the battlefield
        uint32 addedAt = 0;
        uint8 post = POST_NONE;
        int8 respawnGy = -2;     // graveyard index used as respawn point, -1 = the post itself
    };

    static std::recursive_mutex _lock;
    static std::vector<Fighter> _fighters;
    static bool _warSeen = false;   // the current battle was noticed
    static bool _deployed = false;  // bots were sent in for the current battle
    static uint32 _nextDeployTry = 0;
    static ObjectGuid _doorGuid;
    static bool _gateDown = false;
    static uint32 _timer = 0;

    static std::mutex _tempLock;
    static std::unordered_set<uint32> _tempEntries;

    static uint32 Now() { return getMSTime(); }
    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }
    static char const* TeamName(TeamId t) { return t == TEAM_ALLIANCE ? "Alliance" : "Horde"; }

    static Battlefield* WG()
    {
        return sBattlefieldMgr->GetBattlefieldByBattleId(BATTLEFIELD_BATTLEID_WG);
    }

    static uint32 ElapsedMs(Battlefield* bf)
    {
        uint32 const battle = std::max<uint32>(sWorld->getIntConfig(CONFIG_WINTERGRASP_BATTLETIME), 1u) * MINUTE * IN_MILLISECONDS;
        uint32 const left = bf->GetTimer();
        return left < battle ? battle - left : 0;
    }

    static TeamId GyTeam(Battlefield* bf, uint32 gyId)
    {
        BfGraveyard const* gy = bf->GetGraveyardById(gyId);
        return gy ? gy->GetControlTeamId() : TEAM_NEUTRAL;
    }

    static uint8 MinPlayerLevel()
    {
        return uint8(std::clamp<uint32>(sWorld->getIntConfig(CONFIG_WINTERGRASP_PLR_MIN_LVL), 1u, 80u));
    }

    static void ForPlayersOnMap(std::function<void(Player*)> const& fn)
    {
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
            if (Player* p = session ? session->GetPlayer() : nullptr)
                if (p->IsInWorld() && p->GetMapId() == MAP_NORTHREND)
                    fn(p);
    }

    static bool QualifyingPlayerInNorthrend()
    {
        bool found = false;
        uint8 const minLevel = MinPlayerLevel();
        ForPlayersOnMap([&found, minLevel](Player* p) {
            if (p->GetLevel() >= minLevel)
                found = true;
        });
        return found;
    }

    static Position Spot(Creature const* bot, float x, float y, float z, float spread)
    {
        float const angle = frand(0.f, float(M_PI) * 2.f);
        float const dist = spread > 0.f ? frand(0.f, spread) : 0.f;
        float nx = x + dist * std::cos(angle);
        float ny = y + dist * std::sin(angle);
        float nz = bot->GetMap()->GetHeight(bot->GetPhaseMask(), nx, ny, z + 10.f, true, 40.f);
        if (nz <= INVALID_HEIGHT || std::fabs(nz - z) > 15.f)
        {
            nx = x;
            ny = y;
            nz = z;
        }
        return Position(nx, ny, nz, frand(0.f, float(M_PI) * 2.f));
    }

    // ---- battle plan -----------------------------------------------------------------------------
    static uint8 AttackerPost(Battlefield* bf, Fighter const& f, uint32 elapsed)
    {
        if (_gateDown)
            return POST_COURTYARD;
        uint8 const south = f.lane == 0 ? POST_SE : POST_SW;
        uint8 const north = f.lane == 0 ? POST_NE : POST_NW;
        uint32 const northGy = f.lane == 0 ? BATTLEFIELD_WG_GY_WORKSHOP_NE : BATTLEFIELD_WG_GY_WORKSHOP_NW;
        if (elapsed < 3 * MINUTE * IN_MILLISECONDS)
            return south; // gather at our workshop
        if (elapsed < 12 * MINUTE * IN_MILLISECONDS && GyTeam(bf, northGy) != f.team)
            return north; // take the workshop by the fortress
        return POST_GATE;
    }

    static uint8 DefenderPost(Battlefield* bf, Fighter const& f, uint32 elapsed)
    {
        if (_gateDown)
            return POST_INNER;
        uint32 const northGy = f.lane == 0 ? BATTLEFIELD_WG_GY_WORKSHOP_NE : BATTLEFIELD_WG_GY_WORKSHOP_NW;
        if (f.forward && elapsed < 10 * MINUTE * IN_MILLISECONDS && GyTeam(bf, northGy) == f.team)
            return f.lane == 0 ? POST_NE : POST_NW;
        return POST_COURTYARD;
    }

    // attackers come back at the graveyard of theirs closest to their post (defenders at the post itself)
    static int8 RespawnGy(Battlefield* bf, TeamId team, uint8 post)
    {
        static uint32 const candidates[] = { BATTLEFIELD_WG_GY_WORKSHOP_NE, BATTLEFIELD_WG_GY_WORKSHOP_NW, BATTLEFIELD_WG_GY_WORKSHOP_SE,
            BATTLEFIELD_WG_GY_WORKSHOP_SW, BATTLEFIELD_WG_GY_HORDE, BATTLEFIELD_WG_GY_ALLIANCE };
        int8 best = -1;
        float bestDist = 0.f;
        for (uint32 id : candidates)
        {
            if (GyTeam(bf, id) != team)
                continue;
            float const d = std::hypot(WGGraveyard[id].x - Posts[post].x, WGGraveyard[id].y - Posts[post].y);
            if (best < 0 || d < bestDist)
            {
                best = int8(id);
                bestDist = d;
            }
        }
        return best;
    }

    static void SetPost(Creature* bot, Fighter& f, uint8 post, int8 gy)
    {
        PostInfo const& p = Posts[post];
        Position const center(p.x, p.y, p.z);
        Position respawn = center;
        if (gy >= 0)
            respawn.Relocate(WGGraveyard[gy].x, WGGraveyard[gy].y, WGGraveyard[gy].z);
        bot->GetBotAI()->NikoSetHoldPoint(center, p.radius, p.leash, respawn);
        f.post = post;
        f.respawnGy = gy;
    }

    // ---- recruiting ------------------------------------------------------------------------------
    static uint32 CountSide(bool attacker)
    {
        uint32 n = 0;
        for (Fighter const& f : _fighters)
            if (f.attacker == attacker)
                ++n;
        return n;
    }

    static void AddFighter(Creature* bot, TeamId team, bool attacker, bool temporary)
    {
        Fighter f;
        f.guid = bot->GetGUID();
        f.entry = bot->GetEntry();
        f.team = team;
        f.attacker = attacker;
        f.temporary = temporary;
        uint32 const index = CountSide(attacker);
        f.lane = uint8(index % 2);
        f.forward = !attacker && index < 4; // two defenders per workshop by the fortress
        f.addedAt = Now();
        _fighters.push_back(f);
        if (temporary)
        {
            std::lock_guard<std::mutex> lock(_tempLock);
            _tempEntries.insert(f.entry);
        }
        // stand still until sent in (next update)
        if (bot_ai* ai = bot->GetBotAI())
            ai->NikoSetHoldPoint(bot->GetPosition(), 8.f, 30.f, bot->GetPosition());
    }

    static void Recruit(TeamId team, bool attacker, uint32 wanted, uint32& regulars, uint32& temporaries)
    {
        regulars = temporaries = 0;
        if (!wanted)
            return;

        std::vector<Creature*> picked;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
        {
            if (picked.size() >= wanted)
                break;
            if (!bot || !bot->IsInWorld() || !bot->IsAlive() || !bot->IsWandererBot() || !bot->IsFreeBot() || !BotMgr::IsWanderingWorldBot(bot))
                continue;
            if (bot->GetMapId() != MAP_NORTHREND || bot->GetLevel() < NikoCraftLevels::BotLevel(MIN_REGULAR_LEVEL) - (NikoCraftLevels::Enabled() ? 2 : 0) ||
                bot->IsInCombat())
                continue;
            bot_ai const* ai = bot->GetBotAI();
            if (!ai || ai->NikoIsHolding() || NikoCraftDuels::IsBusy(bot) || NikoCraftWorldPvP::HoldsPosition(bot))
                continue;
            if (BotDataMgr::GetTeamIdForFaction(bot->GetFaction()) != team)
                continue;
            picked.push_back(const_cast<Creature*>(bot));
        }
        for (Creature* bot : picked)
            AddFighter(bot, team, attacker, false);
        regulars = uint32(picked.size());

        if (regulars < wanted)
        {
            NpcBotRegistry spawned;
            BotDataMgr::NikoGenerateWarBots(wanted - regulars, MAP_NORTHREND, team == TEAM_ALLIANCE ? ALLIANCE : HORDE,
                NikoCraftLevels::BotLevel(WAR_BOT_LEVEL), spawned);   // at the cap with the level cap on
            for (Creature const* bot : spawned)
            {
                AddFighter(const_cast<Creature*>(bot), team, attacker, true);
                ++temporaries;
            }
        }
    }

    static void BeginWar()
    {
        _warSeen = true;
        _deployed = false;
        _gateDown = false;
        _doorGuid.Clear();
        _nextDeployTry = 0;
        _fighters.clear();
    }

    static void Deploy(Battlefield* bf)
    {
        {
            std::lock_guard<std::mutex> lock(_tempLock);
            _tempEntries.clear(); // war bots of earlier battles are long gone
        }
        _fighters.clear();
        _deployed = true;

        TeamId const attackers = bf->GetAttackerTeam();
        TeamId const defenders = bf->GetDefenderTeam();
        uint32 regA, tmpA, regD, tmpD;
        Recruit(attackers, true, _attackersWanted, regA, tmpA);
        Recruit(defenders, false, _defendersWanted, regD, tmpD);

        LOG_INFO("server.worldserver", "NikoCraft Wintergrasp: {} attack with {} bots ({} regulars), {} defend with {} bots ({} regulars)",
            TeamName(attackers), regA + tmpA, regA, TeamName(defenders), regD + tmpD, regD);
        if (_fighters.empty())
            return;

        ForPlayersOnMap([&](Player* p) {
            ChatHandler(p->GetSession()).PSendSysMessage("|cff3fa7ff[Wintergrasp]|r Bots have joined the battle for Wintergrasp: {} {} attackers and {} {} defenders.",
                regA + tmpA, TeamName(attackers), regD + tmpD, TeamName(defenders));
        });
    }

    static void CheckGate(Map* map)
    {
        GameObject* door = _doorGuid ? map->GetGameObject(_doorGuid) : nullptr;
        if (!door)
        {
            for (Fighter const& f : _fighters)
            {
                Creature* bot = map->GetCreature(f.guid);
                if (!bot || !bot->IsInWorld() || bot->GetExactDist2d(GATE_X, GATE_Y) > 250.f)
                    continue;
                if ((door = bot->FindNearestGameObject(GO_FORTRESS_DOOR, 300.f)))
                {
                    _doorGuid = door->GetGUID();
                    break;
                }
            }
        }
        if (door && door->GetDestructibleState() == GO_DESTRUCTIBLE_DESTROYED)
        {
            _gateDown = true;
            ForPlayersOnMap([](Player* p) {
                if (p->GetZoneId() == ZONE_WINTERGRASP)
                    ChatHandler(p->GetSession()).PSendSysMessage("|cff3fa7ff[Wintergrasp]|r The fortress gate has fallen - the bots storm the courtyard!");
            });
        }
    }

    static void UpdateFighters(Battlefield* bf)
    {
        Map* map = sMapMgr->FindMap(MAP_NORTHREND, 0);
        if (!map)
            return;

        if (!_gateDown)
            CheckGate(map);

        uint32 const elapsed = ElapsedMs(bf);
        uint32 const now = Now();
        for (Fighter& f : _fighters)
        {
            Creature* bot = map->GetCreature(f.guid);
            if (!bot || !bot->GetBotAI())
                continue;

            uint8 const post = f.attacker ? AttackerPost(bf, f, elapsed) : DefenderPost(bf, f, elapsed);
            int8 const gy = f.attacker ? RespawnGy(bf, f.team, post) : int8(-1);
            if (!f.deployed)
            {
                if (!bot->IsInWorld() || !bot->IsAlive() || now - f.addedAt < 1500)
                    continue;
                SetPost(bot, f, post, gy);
                Position const pos = Spot(bot, Posts[post].x, Posts[post].y, Posts[post].z, Posts[post].radius * 0.8f);
                BotMgr::TeleportBot(bot, map, &pos, true);
                f.deployed = true;
                continue;
            }
            if (post != f.post || gy != f.respawnGy)
                SetPost(bot, f, post, gy);
        }
    }

    static void EndBattle(Battlefield* bf)
    {
        _warSeen = false;
        if (!_deployed)
        {
            _fighters.clear();
            return;
        }
        _deployed = false;

        Map* map = sMapMgr->FindMap(MAP_NORTHREND, 0);
        uint32 gone = 0, home = 0;
        for (Fighter const& f : _fighters)
        {
            if (f.temporary)
            {
                if (BotDataMgr::FindBot(f.entry))
                {
                    BotDataMgr::DespawnWandererBot(f.entry);
                    ++gone;
                }
            }
            else if (Creature* bot = map ? map->GetCreature(f.guid) : nullptr)
            {
                if (bot_ai* ai = bot->GetBotAI())
                {
                    ai->NikoClearHoldPoint(); // back to their travels (a hearthstone if they're far from home)
                    ++home;
                }
            }
            else if (Creature const* found = BotDataMgr::FindBot(f.entry))
            {
                if (found->GetBotAI())
                    const_cast<Creature*>(found)->GetBotAI()->NikoClearHoldPoint();
                ++home;
            }
        }
        _fighters.clear();

        TeamId const winner = bf ? bf->GetDefenderTeam() : TEAM_NEUTRAL;
        LOG_INFO("server.worldserver", "NikoCraft Wintergrasp: battle over ({} hold the fortress), {} war bots left, {} regulars went home",
            bf ? TeamName(winner) : "?", gone, home);
        ForPlayersOnMap([&](Player* p) {
            ChatHandler(p->GetSession()).PSendSysMessage("|cff3fa7ff[Wintergrasp]|r The battle is over{} - the bots head home.",
                bf ? Acore::StringFormat(": the {} hold Wintergrasp", TeamName(winner)) : std::string());
        });
    }

    // ---- update ----------------------------------------------------------------------------------
    void Update(uint32 diff)
    {
        _timer += diff;
        if (_timer < UPDATE_INTERVAL)
            return;
        _timer = 0;

        std::lock_guard<std::recursive_mutex> lock(_lock);
        Battlefield* bf = WG();
        if (!bf || !bf->IsWarTime())
        {
            if (_warSeen)
                EndBattle(bf);
            return;
        }

        if (!_warSeen)
            BeginWar();

        if (!_deployed)
        {
            uint32 const now = Now();
            if (_enabled && TimeReached(_nextDeployTry, now))
            {
                _nextDeployTry = now + 10000;
                if (QualifyingPlayerInNorthrend())
                    Deploy(bf);
            }
            return;
        }

        UpdateFighters(bf);
    }

    bool IsTemporaryBot(uint32 entry)
    {
        std::lock_guard<std::mutex> lock(_tempLock);
        return _tempEntries.contains(entry);
    }

    // ---- commands --------------------------------------------------------------------------------
    static std::string PostSummary(bool attacker, Map* map, uint32& total, uint32& alive, uint32& regulars)
    {
        std::array<uint32, POST_MAX> perPost{};
        total = alive = regulars = 0;
        for (Fighter const& f : _fighters)
        {
            if (f.attacker != attacker)
                continue;
            ++total;
            if (!f.temporary)
                ++regulars;
            Creature* bot = map ? map->GetCreature(f.guid) : nullptr;
            if (bot && bot->IsAlive())
                ++alive;
            if (f.post < POST_MAX)
                ++perPost[f.post];
        }
        std::string out;
        for (uint8 i = 0; i < POST_MAX; ++i)
        {
            if (!perPost[i])
                continue;
            if (!out.empty())
                out += ", ";
            out += Acore::StringFormat("{} at {}", perPost[i], Posts[i].name);
        }
        return out.empty() ? std::string("on their way") : out;
    }

    void Show(ChatHandler* handler)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        Battlefield* bf = WG();
        if (!bf || !bf->IsEnabled())
        {
            handler->SendSysMessage("|cff3fa7ff[Wintergrasp]|r Wintergrasp is disabled on this server (Wintergrasp.Enable).");
            return;
        }
        if (!bf->IsWarTime())
        {
            handler->PSendSysMessage("|cff3fa7ff[Wintergrasp]|r No battle right now - the next one starts in {} minutes, the {} hold the fortress.{}",
                bf->GetTimer() / (MINUTE * IN_MILLISECONDS), TeamName(bf->GetDefenderTeam()),
                _enabled ? Acore::StringFormat(" Bots join the battle when a level {}+ player is in Northrend.", MinPlayerLevel()) : std::string(" (Bots are turned off.)"));
            return;
        }

        uint32 const left = bf->GetTimer() / IN_MILLISECONDS;
        if (!_deployed)
        {
            handler->PSendSysMessage("|cff3fa7ff[Wintergrasp]|r The battle is on ({}:{:02} left) - no bots yet: they join when a level {}+ player is in Northrend.{}",
                left / 60, left % 60, MinPlayerLevel(), _enabled ? "" : " (Bots are turned off.)");
            return;
        }

        Map* map = sMapMgr->FindMap(MAP_NORTHREND, 0);
        uint32 totalA, aliveA, regA, totalD, aliveD, regD;
        std::string const att = PostSummary(true, map, totalA, aliveA, regA);
        std::string const def = PostSummary(false, map, totalD, aliveD, regD);
        handler->PSendSysMessage("|cff3fa7ff[Wintergrasp]|r The {} attack, the {} defend - {}:{:02} left, the fortress gate is {}.",
            TeamName(bf->GetAttackerTeam()), TeamName(bf->GetDefenderTeam()), left / 60, left % 60, _gateDown ? "down" : "standing");
        handler->PSendSysMessage("  Attacking bots: {} ({} alive, {} regulars) - {}", totalA, aliveA, regA, att);
        handler->PSendSysMessage("  Defending bots: {} ({} alive, {} regulars) - {}", totalD, aliveD, regD, def);
    }

    bool ForceDeploy(ChatHandler* handler)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        Battlefield* bf = WG();
        if (!bf || !bf->IsWarTime())
        {
            handler->SendSysMessage("No Wintergrasp battle is running (start one with .bf start 1).");
            return true;
        }
        if (!_warSeen)
            BeginWar();
        if (_deployed)
        {
            handler->SendSysMessage("The bots are already in this battle.");
            return true;
        }
        Deploy(bf);
        handler->PSendSysMessage("Sent {} bots to Wintergrasp.", uint32(_fighters.size()));
        return true;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members: hold points
//////////////////////////////////////////////////////////////////////////////////////////////////////

void bot_ai::NikoSetHoldPoint(Position const& post, float radius, float leash, Position const& respawn)
{
    _nikoHoldPos.Relocate(post);
    _nikoHoldRespawn.Relocate(respawn);
    _nikoHoldRadius = std::max(radius, 3.f);
    _nikoHoldLeash = std::max(leash, _nikoHoldRadius);
    _nikoHoldTries = 0;
    _nikoHolding = true;
    _evadeMode = true;
    evadeDelayTimer = 0;
}

void bot_ai::NikoClearHoldPoint()
{
    if (!_nikoHolding)
        return;
    _nikoHolding = false;
    _nikoHoldTries = 0;
    _evadeMode = true;
    evadeDelayTimer = 0;
}

Position bot_ai::_nikoHoldRespawnSpot() const
{
    Position pos(_nikoHoldRespawn);
    float const angle = frand(0.f, float(M_PI) * 2.f);
    float const dist = frand(0.f, 6.f);
    pos.m_positionX += dist * std::cos(angle);
    pos.m_positionY += dist * std::sin(angle);
    float z = pos.m_positionZ;
    me->UpdateGroundPositionZ(pos.m_positionX, pos.m_positionY, z);
    if (z <= INVALID_HEIGHT || std::fabs(z - _nikoHoldRespawn.m_positionZ) > 15.f)
        return _nikoHoldRespawn;
    pos.m_positionZ = z;
    return pos;
}

// called from Evade() instead of the wander network travel
void bot_ai::_nikoHoldUpdate()
{
    _evadeMode = true;
    if (me->isMoving())
        return;

    float const dist = me->GetExactDist2d(&_nikoHoldPos);
    if (dist <= _nikoHoldRadius)
    {
        // at the post: mill about now and then
        _nikoHoldTries = 0;
        float const angle = frand(0.f, float(M_PI) * 2.f);
        float const r = frand(0.f, _nikoHoldRadius * 0.8f);
        float x = _nikoHoldPos.m_positionX + r * std::cos(angle);
        float y = _nikoHoldPos.m_positionY + r * std::sin(angle);
        float z = _nikoHoldPos.m_positionZ;
        me->UpdateGroundPositionZ(x, y, z);
        if (z > INVALID_HEIGHT && std::fabs(z - _nikoHoldPos.m_positionZ) < 15.f)
        {
            Position const spot(x, y, z);
            BotMovement(BOT_MOVE_POINT, &spot, nullptr, true);
        }
        evadeDelayTimer = urand(6000, 14000);
        return;
    }

    // stuck somewhere (no path, terrain): give up walking and go straight there
    if (++_nikoHoldTries > 40)
    {
        _nikoHoldTries = 0;
        BotMgr::TeleportBot(me, me->GetMap(), &_nikoHoldPos, true);
        return;
    }

    // head (back) to the post, in steps the path finder can handle
    Position dest(_nikoHoldPos);
    float const angle = frand(0.f, float(M_PI) * 2.f);
    float const r = frand(0.f, _nikoHoldRadius * 0.5f);
    dest.m_positionX += r * std::cos(angle);
    dest.m_positionY += r * std::sin(angle);
    float z = dest.m_positionZ;
    me->UpdateGroundPositionZ(dest.m_positionX, dest.m_positionY, z);
    if (z > INVALID_HEIGHT && std::fabs(z - _nikoHoldPos.m_positionZ) < 15.f)
        dest.m_positionZ = z;
    else
        dest.Relocate(_nikoHoldPos);

    bool use_path = true;
    if (dist > 30.f)
        GetNextEvadeMovePoint(dest, use_path);
    if (dest.m_positionZ <= INVALID_HEIGHT)
        dest.Relocate(_nikoHoldPos);

    movepos.Relocate(me);
    BotMovement(BOT_MOVE_POINT, &dest, nullptr, use_path);
}
