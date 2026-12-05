/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * World PvP events (raids on towns, bounties) - see nikocraft_world_pvp.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_world_pvp.h"
#include "nikocraft_duels.h"
#include "nikocraft_rivals.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "botwanderful.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GridTerrainData.h"
#include "Log.h"
#include "Map.h"
#include "MapMgr.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "StringFormat.h"
#include "Timer.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"

#include <atomic>
#include <cmath>
#include <functional>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace NikoCraftWorldPvP
{
    static bool _enabled = true;
    static uint32 _raidMinutes = 45;
    static uint32 _bountyMinutes = 30;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.WorldPvP.Enable", true);
        _raidMinutes = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.WorldPvP.RaidMinutes", 45);
        _bountyMinutes = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.WorldPvP.BountyMinutes", 30);
    }

    bool Enabled() { return _enabled; }

    // ---- towns -----------------------------------------------------------------------------------
    struct Town
    {
        WanderNode const* node = nullptr;
        uint32 mapId = 0, zoneId = 0, areaId = 0;
        uint8 side = 0; // 0 Alliance, 1 Horde
        uint8 minLevel = 0, maxLevel = 0;
        std::string name, zoneName;
    };

    struct Raid
    {
        Town const* town = nullptr;
        uint8 attackerSide = 0;
        std::vector<ObjectGuid> attackers, defenders;
        std::set<ObjectGuid> participants;
        uint32 endsAt = 0;
    };

    struct Bounty
    {
        ObjectGuid target;
        std::string name;
        uint8 level = 0, botClass = 0, race = 0;
        uint32 copper = 0, honor = 0;
        uint32 expiresAt = 0;
    };

    static std::recursive_mutex _lock;
    static std::vector<Town> _towns;
    static bool _townsBuilt = false;
    static Raid _raid;
    static std::atomic<bool> _raidActive{ false };
    static uint32 _nextRaidAt = 0;
    static std::unordered_map<ObjectGuid, Bounty> _bounties;   // by player
    static std::atomic<uint32> _bountyCount{ 0 };
    static std::unordered_map<ObjectGuid, uint32> _nextBountyAt;
    static uint32 _raidTimer = 0, _bountyTimer = 0;

    static uint32 Now() { return getMSTime(); }
    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }
    static uint32 Jitter(uint32 minutes) { return urand(minutes * 60000u * 6 / 10, minutes * 60000u * 14 / 10); }
    static char const* SideName(uint8 side) { return side == 0 ? "Alliance" : "Horde"; }
    static uint8 SideOf(Unit const* u)
    {
        TeamId const team = u->IsPlayer() ? u->ToPlayer()->GetTeamId() : BotDataMgr::GetTeamIdForFaction(u->GetFaction());
        return team == TEAM_ALLIANCE ? 0 : 1;
    }

    static char const* AreaName(uint32 id)
    {
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(id);
        return (area && area->area_name[0] && *area->area_name[0]) ? area->area_name[0] : "";
    }

    static char const* ClassName(uint8 c)
    {
        switch (c)
        {
            case CLASS_WARRIOR: return "Warrior"; case CLASS_PALADIN: return "Paladin"; case CLASS_HUNTER: return "Hunter";
            case CLASS_ROGUE: return "Rogue"; case CLASS_PRIEST: return "Priest"; case CLASS_DEATH_KNIGHT: return "Death Knight";
            case CLASS_SHAMAN: return "Shaman"; case CLASS_MAGE: return "Mage"; case CLASS_WARLOCK: return "Warlock";
            case CLASS_DRUID: return "Druid"; default: return "fighter";
        }
    }

    static char const* RaceName(uint8 r)
    {
        switch (r)
        {
            case RACE_HUMAN: return "Human"; case RACE_ORC: return "Orc"; case RACE_DWARF: return "Dwarf";
            case RACE_NIGHTELF: return "Night Elf"; case RACE_UNDEAD_PLAYER: return "Undead"; case RACE_TAUREN: return "Tauren";
            case RACE_GNOME: return "Gnome"; case RACE_TROLL: return "Troll"; case RACE_BLOODELF: return "Blood Elf";
            case RACE_DRAENEI: return "Draenei"; default: return "";
        }
    }

    static void BuildTowns()
    {
        _townsBuilt = true;
        static std::set<uint32> const capitals = { 1519, 1537, 1657, 1637, 1638, 1497, 3487, 3557, 3703, 4395 };
        std::set<uint32> seen;
        WanderNode::DoForAllWPs([&](WanderNode const* wp) {
            uint32 const map = wp->GetMapId();
            if (map != 0 && map != 1 && map != 530 && map != 571)
                return;
            if (!wp->HasFlag(BotWPFlags::BOTWP_FLAG_SPAWN))
                return;
            bool const alliance = wp->HasFlag(BotWPFlags::BOTWP_FLAG_ALLIANCE_ONLY);
            bool const horde = wp->HasFlag(BotWPFlags::BOTWP_FLAG_HORDE_ONLY);
            if (alliance == horde || wp->GetLevels().first < 8 || capitals.contains(wp->GetZoneId()) || seen.contains(wp->GetAreaId()))
                return;
            std::string const name = AreaName(wp->GetAreaId());
            if (name.empty())
                return;
            seen.insert(wp->GetAreaId());
            _towns.push_back({ wp, map, wp->GetZoneId(), wp->GetAreaId(), uint8(alliance ? 0 : 1), wp->GetLevels().first, wp->GetLevels().second,
                name, AreaName(wp->GetZoneId()) });
        });
        LOG_INFO("server.loading", ">> NikoCraft world PvP: {} towns can be raided", _towns.size());
    }

    static bool IsRegular(Creature const* c)
    {
        return c && c->IsInWorld() && c->IsAlive() && c->IsNPCBot() && c->IsWandererBot() && c->IsFreeBot() && BotMgr::IsWanderingWorldBot(c) &&
            !(c->GetBotAI() && c->GetBotAI()->NikoIsHolding()); // busy holding a post (Wintergrasp)
    }

    static std::vector<Creature*> Regulars(uint32 mapId, uint8 side, uint8 minLevel, uint8 maxLevel, std::set<ObjectGuid> const& exclude)
    {
        std::vector<Creature*> out;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
        {
            if (!IsRegular(bot) || bot->GetMapId() != mapId || bot->IsInCombat() || NikoCraftDuels::IsBusy(bot) || exclude.contains(bot->GetGUID()))
                continue;
            if (SideOf(bot) != side || bot->GetLevel() < minLevel || bot->GetLevel() > maxLevel)
                continue;
            out.push_back(const_cast<Creature*>(bot));
        }
        return out;
    }

    static void SendToTown(Creature* bot, Town const& town, float minDist, float maxDist)
    {
        Map* map = bot->GetMap();
        Position const center(town.node->GetPositionX(), town.node->GetPositionY(), town.node->GetPositionZ());
        float const angle = frand(0.f, float(M_PI) * 2.f);
        float const dist = frand(minDist, maxDist);
        float x = center.m_positionX + dist * std::cos(angle);
        float y = center.m_positionY + dist * std::sin(angle);
        float z = map->GetHeight(bot->GetPhaseMask(), x, y, center.m_positionZ + 10.f, true, 30.f);
        if (z <= INVALID_HEIGHT || std::fabs(z - center.m_positionZ) > 15.f)
        {
            x = center.m_positionX;
            y = center.m_positionY;
            z = center.m_positionZ;
        }
        Position const pos(x, y, z, Position::NormalizeOrientation(angle + float(M_PI)));
        bot->GetBotAI()->NikoSetTravelNode(town.node);
        BotMgr::TeleportBot(bot, map, &pos, true);
    }

    static void ForPlayersOnMap(uint32 mapId, std::function<void(Player*)> const& fn)
    {
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
            if (Player* p = session ? session->GetPlayer() : nullptr)
                if (p->IsInWorld() && p->GetMapId() == mapId)
                    fn(p);
    }

    // ---- raids -----------------------------------------------------------------------------------
    static bool StartRaid(Player* player, bool forced)
    {
        if (_raidActive)
            return false;
        if (!_townsBuilt)
            BuildTowns();

        uint8 const level = player->GetLevel();
        std::vector<Town const*> candidates, inZone;
        for (Town const& t : _towns)
        {
            if (t.mapId != player->GetMapId() || t.minLevel > level + 6 || t.maxLevel + 6 < level)
                continue;
            candidates.push_back(&t);
            if (t.zoneId == player->GetZoneId())
                inZone.push_back(&t);
        }
        std::vector<Town const*>& pool = (!inZone.empty() && (forced || urand(0, 1))) ? inZone : candidates;
        Acore::Containers::RandomShuffle(pool);

        for (Town const* town : pool)
        {
            uint8 const attackerSide = town->side == 0 ? 1 : 0;
            uint8 const minL = town->minLevel > 3 ? town->minLevel - 3 : 1;
            uint8 const maxL = std::min<uint8>(town->maxLevel + 5, DEFAULT_MAX_LEVEL);

            std::vector<Creature*> attackers = Regulars(town->mapId, attackerSide, minL, maxL, {});
            if (attackers.size() < 3)
                continue;
            Acore::Containers::RandomShuffle(attackers);
            attackers.resize(std::min<std::size_t>(attackers.size(), 6));
            std::set<ObjectGuid> taken;
            for (Creature const* a : attackers)
                taken.insert(a->GetGUID());
            std::vector<Creature*> defenders = Regulars(town->mapId, town->side, minL, maxL, taken);
            Acore::Containers::RandomShuffle(defenders);
            defenders.resize(std::min<std::size_t>(defenders.size(), 4));

            _raid = Raid();
            _raid.town = town;
            _raid.attackerSide = attackerSide;
            _raid.endsAt = Now() + 8 * MINUTE * IN_MILLISECONDS;
            for (Creature* a : attackers)
            {
                _raid.attackers.push_back(a->GetGUID());
                SendToTown(a, *town, 45.f, 60.f); // they gather outside and march in
            }
            for (Creature* d : defenders)
            {
                _raid.defenders.push_back(d->GetGUID());
                SendToTown(d, *town, 4.f, 15.f);
            }
            _raidActive = true;

            ForPlayersOnMap(town->mapId, [town, attackerSide](Player* p) {
                ChatHandler handler(p->GetSession());
                bool const mine = SideOf(p) == town->side;
                handler.PSendSysMessage("|cffff2020[World PvP]|r {} {} war party is attacking {} ({})!{}", attackerSide == 0 ? "An" : "A",
                    SideName(attackerSide), town->name, town->zoneName, mine ? " Defend it!" : " Join the assault!");
                if (p->GetZoneId() == town->zoneId)
                    handler.SendNotification(Acore::StringFormat("{} is under attack!", town->name));
            });
            LOG_INFO("server.worldserver", "NikoCraft world PvP: {} raid on {} ({} attackers, {} defenders)", SideName(attackerSide), town->name,
                _raid.attackers.size(), _raid.defenders.size());
            return true;
        }
        return false;
    }

    static void EndRaid(uint32 aliveAttackers)
    {
        Town const* town = _raid.town;
        bool const defended = aliveAttackers * 3 <= _raid.attackers.size();
        uint8 const winners = defended ? town->side : _raid.attackerSide;

        ForPlayersOnMap(town->mapId, [&](Player* p) {
            ChatHandler handler(p->GetSession());
            if (defended)
                handler.PSendSysMessage("|cffff2020[World PvP]|r The defenders of {} drove off the {} attack!", town->name, SideName(_raid.attackerSide));
            else
                handler.PSendSysMessage("|cffff2020[World PvP]|r The {} raiders ransacked {} and withdrew.", SideName(_raid.attackerSide), town->name);
            if (_raid.participants.contains(p->GetGUID()))
            {
                int32 honor = 15 + int32(p->GetLevel()) / 2;
                if (SideOf(p) == winners)
                    honor *= 2;
                p->RewardHonor(nullptr, 1, honor, false);
                handler.PSendSysMessage("|cffff2020[World PvP]|r You fought in the battle for {}: +{} honor.", town->name, honor);
            }
        });

        _raid = Raid();
        _raidActive = false;
        _nextRaidAt = Now() + Jitter(std::max<uint32>(_raidMinutes, 1));
    }

    static void UpdateRaid()
    {
        Town const* town = _raid.town;
        Map* map = sMapMgr->FindMap(town->mapId, 0);
        uint32 alive = 0;
        if (!map) //NikoCraft: no map, no count - it ended as "defended" at once
        {
            if (TimeReached(_raid.endsAt, Now()))
                EndRaid(0);
            return;
        }
        if (map)
            for (ObjectGuid const& guid : _raid.attackers)
                if (Creature* c = map->GetCreature(guid))
                    if (c->IsInWorld() && c->IsAlive())
                        ++alive;

        ForPlayersOnMap(town->mapId, [town](Player* p) {
            if (p->IsInCombat() && p->GetExactDist2d(town->node) < 120.f)
                _raid.participants.insert(p->GetGUID());
        });

        if (alive == 0 || TimeReached(_raid.endsAt, Now()))
            EndRaid(alive);
    }

    bool HoldsPosition(Creature const* bot)
    {
        if (!_raidActive || !bot)
            return false;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (!_raidActive)
            return false;
        ObjectGuid const guid = bot->GetGUID();
        return std::find(_raid.attackers.begin(), _raid.attackers.end(), guid) != _raid.attackers.end() ||
            std::find(_raid.defenders.begin(), _raid.defenders.end(), guid) != _raid.defenders.end();
    }

    // ---- bounties --------------------------------------------------------------------------------
    static bool CreateBounty(Player* player)
    {
        uint8 const mySide = SideOf(player);
        uint8 const level = player->GetLevel();
        Creature* best = nullptr;
        int32 bestScore = -1;
        bool bestRival = false;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
        {
            if (!IsRegular(bot) || bot->GetMapId() != player->GetMapId() || SideOf(bot) == mySide)
                continue;
            if (std::abs(int32(bot->GetLevel()) - int32(level)) > 8)
                continue;
            uint8 const rivalry = NikoCraftRivals::GetLevel(bot->GetEntry(), player->GetGUID().GetCounter());
            int32 const score = int32(rivalry) * 100 + int32(bot->GetBotAI()->GetPvPKillsCount()) * 2 + int32(urand(0, 20));
            if (score > bestScore)
            {
                bestScore = score;
                best = const_cast<Creature*>(bot);
                bestRival = rivalry > 0;
            }
        }
        if (!best)
            return false;

        Bounty b;
        b.target = best->GetGUID();
        b.name = best->GetName();
        b.level = best->GetLevel();
        b.botClass = best->GetBotClass();
        b.race = best->GetRace();
        b.copper = uint32(best->GetLevel()) * 3000u * (bestRival ? 3u : 2u) / 2u;
        b.honor = 20 + best->GetLevel() / 2;
        b.expiresAt = Now() + HOUR * IN_MILLISECONDS;
        _bounties[player->GetGUID()] = b;
        _bountyCount = uint32(_bounties.size());

        ChatHandler(player->GetSession()).PSendSysMessage("|cffffd200[Bounty]|r A bounty has been placed on {} ({} {}, level {}){}: {}g {}s and {} honor. Last seen in {}. (.bounty)",
            b.name, RaceName(b.race), ClassName(b.botClass), b.level, bestRival ? " - your rival" : "",
            b.copper / 10000, (b.copper % 10000) / 100, b.honor, AreaName(best->GetZoneId()));
        return true;
    }

    static void UpdateBounties()
    {
        uint32 const now = Now();
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
        {
            Player* player = session ? session->GetPlayer() : nullptr;
            if (!player || !player->IsInWorld())
                continue;
            auto it = _bounties.find(player->GetGUID());
            if (it != _bounties.end() && TimeReached(it->second.expiresAt, now))
            {
                ChatHandler(session).PSendSysMessage("|cffffd200[Bounty]|r The bounty on {} has expired.", it->second.name);
                _bounties.erase(it);
                it = _bounties.end();
            }
            if (it != _bounties.end() || !_bountyMinutes || player->GetLevel() < 10)
                continue;
            Map const* map = player->GetMap();
            if (!map || map->IsDungeon() || map->IsBattlegroundOrArena())
                continue;
            uint32& next = _nextBountyAt[player->GetGUID()];
            if (!next)
                next = now + Jitter(_bountyMinutes);
            if (!TimeReached(next, now))
                continue;
            next = now + Jitter(_bountyMinutes);
            CreateBounty(player);
        }
        _bountyCount = uint32(_bounties.size());
    }

    void OnBotDeath(Creature* bot, Unit* killer)
    {
        if (!_bountyCount || !bot)
            return;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        Player* killerPlayer = nullptr;
        if (killer)
        {
            killerPlayer = killer->GetCharmerOrOwnerPlayerOrPlayerItself();
            if (!killerPlayer && killer->IsNPCBot() && !killer->ToCreature()->IsFreeBot())
                killerPlayer = killer->ToCreature()->GetBotOwner();
            if (!killerPlayer && killer->IsNPCBotPet())
                if (Unit* creator = killer->GetCreator())
                    if (creator->IsNPCBot() && !creator->ToCreature()->IsFreeBot())
                        killerPlayer = creator->ToCreature()->GetBotOwner();
        }

        for (auto it = _bounties.begin(); it != _bounties.end();)
        {
            if (it->second.target != bot->GetGUID())
            {
                ++it;
                continue;
            }
            Bounty const b = it->second;
            if (killerPlayer && killerPlayer->GetGUID() == it->first)
            {
                killerPlayer->ModifyMoney(int32(b.copper));
                killerPlayer->RewardHonor(nullptr, 1, int32(b.honor), false);
                ChatHandler(killerPlayer->GetSession()).PSendSysMessage("|cffffd200[Bounty]|r Bounty collected on {}: {}g {}s and {} honor!",
                    b.name, b.copper / 10000, (b.copper % 10000) / 100, b.honor);
            }
            else if (Player* holder = ObjectAccessor::FindPlayer(it->first))
                ChatHandler(holder->GetSession()).PSendSysMessage("|cffffd200[Bounty]|r Somebody else got to {} first - the bounty is void.", b.name);
            it = _bounties.erase(it);
        }
        _bountyCount = uint32(_bounties.size());
    }

    // ---- update ----------------------------------------------------------------------------------
    void Update(uint32 diff)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (!_townsBuilt && _enabled)
            BuildTowns();
        _raidTimer += diff;
        if (_raidTimer >= 2000)
        {
            _raidTimer = 0;
            if (_raidActive)
                UpdateRaid();
            else if (_enabled && _raidMinutes)
            {
                uint32 const now = Now();
                if (!_nextRaidAt)
                    _nextRaidAt = now + Jitter(_raidMinutes);
                else if (TimeReached(_nextRaidAt, now))
                {
                    _nextRaidAt = now + 60000; // try again in a minute if nobody qualifies
                    for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
                    {
                        Player* p = session ? session->GetPlayer() : nullptr;
                        Map const* map = p && p->IsInWorld() ? p->GetMap() : nullptr;
                        if (!map || map->IsDungeon() || map->IsBattlegroundOrArena() || p->GetLevel() < 8)
                            continue;
                        if (StartRaid(p, false))
                            break;
                    }
                }
            }
        }
        _bountyTimer += diff;
        if (_bountyTimer >= 30000)
        {
            _bountyTimer = 0;
            if (_enabled)
                UpdateBounties();
        }
    }

    // ---- commands --------------------------------------------------------------------------------
    void ShowRaid(ChatHandler* handler, Player* /*player*/)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (!_raidActive || !_raid.town)
        {
            uint32 const now = Now();
            uint32 const left = (_nextRaidAt && !TimeReached(_nextRaidAt, now)) ? (_nextRaidAt - now) / 60000 : 0;
            handler->PSendSysMessage("|cffff2020[World PvP]|r No raid right now.{}", _enabled && _raidMinutes ?
                Acore::StringFormat(" The next war party forms in about {} minutes.", left) : std::string(" Raids are turned off."));
            return;
        }
        Map* map = sMapMgr->FindMap(_raid.town->mapId, 0);
        uint32 alive = 0;
        if (map)
            for (ObjectGuid const& guid : _raid.attackers)
                if (Creature* c = map->GetCreature(guid))
                    if (c->IsInWorld() && c->IsAlive())
                        ++alive;
        uint32 const now = Now();
        uint32 const left = TimeReached(_raid.endsAt, now) ? 0 : (_raid.endsAt - now) / 1000;
        handler->PSendSysMessage("|cffff2020[World PvP]|r The {} are raiding {} ({}): {} of {} attackers still standing, {} defenders, {}:{:02} left.",
            SideName(_raid.attackerSide), _raid.town->name, _raid.town->zoneName, alive, _raid.attackers.size(), _raid.defenders.size(), left / 60, left % 60);
    }

    bool StartRaidNear(ChatHandler* handler, Player* player)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (_raidActive)
        {
            handler->SendSysMessage("|cffff2020[World PvP]|r A raid is already going on.");
            return true;
        }
        if (!StartRaid(player, true))
            handler->SendSysMessage("|cffff2020[World PvP]|r No town near your level has enough roaming bots around for a raid right now.");
        return true;
    }

    void ShowBounty(ChatHandler* handler, Player* player)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _bounties.find(player->GetGUID());
        if (it == _bounties.end())
        {
            handler->SendSysMessage("|cffffd200[Bounty]|r No bounty for you right now - one will turn up.");
            return;
        }
        Bounty const& b = it->second;
        std::string where = "unknown";
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
            if (bot && bot->GetGUID() == b.target && bot->IsInWorld())
                where = AreaName(bot->GetZoneId());
        uint32 const now = Now();
        uint32 const left = TimeReached(b.expiresAt, now) ? 0 : (b.expiresAt - now) / 60000;
        handler->PSendSysMessage("|cffffd200[Bounty]|r {} (level {} {}) - {}g {}s and {} honor - last seen in {} - {} minutes left.",
            b.name, b.level, ClassName(b.botClass), b.copper / 10000, (b.copper % 10000) / 100, b.honor, where, left);
    }

    bool NewBounty(ChatHandler* handler, Player* player)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        _bounties.erase(player->GetGUID());
        bool const placed = CreateBounty(player);
        if (!placed)
            handler->SendSysMessage("|cffffd200[Bounty]|r No enemy roaming bot near your level on this continent right now.");
        _bountyCount = uint32(_bounties.size());
        return placed; // NikoCraft: was always true - the self test then looked for a bounty that was never placed
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai member
//////////////////////////////////////////////////////////////////////////////////////////////////////

void bot_ai::NikoSetTravelNode(WanderNode const* node)
{
    if (!node)
        return;
    _travel_node_last = _travel_node_cur;
    _travel_node_cur = node;
    homepos.Relocate(node->GetPositionX(), node->GetPositionY(), node->GetPositionZ(), node->GetOrientation());
    evadeDelayTimer = 0;
}
