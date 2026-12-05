/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Battleground callouts: bots on your team announce what they see, in party-colored
 * chat with their own name, so a battleground full of bots feels like a real team.
 *
 *   - enemies attacking an objective   "Incoming 3 at Lumber Mill!"
 *   - the enemy flag carrier           "Enemy flag carrier at Silverwing Flag Room!"
 *
 * Objectives come from the NPCBots battleground wander nodes; names come from the
 * game's area table. Settings: NpcBot.NikoCraft.Callouts.* in npcbots.conf.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "Battleground.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Log.h"
#include "Map.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"
#include "WorldPacket.h"
#include "bot_ai.h"
#include "botwanderful.h"
#include <cctype>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr float OBJECTIVE_RADIUS = 45.0f;   // bot must be this close to an objective for "incoming"
    constexpr float COUNT_RADIUS = 40.0f;       // enemies counted around the bot
    constexpr float EFC_PLACE_RADIUS = 90.0f;   // nearest objective used to describe the flag carrier's position
    constexpr uint32 EFC_KEY = 0x0FFFFFFF;      // throttle slot for flag carrier callouts

    constexpr uint32 OBJECTIVE_FLAGS = uint32(BotWPFlags::BOTWP_FLAG_BG_FLAG_DELIVER_TARGET) | uint32(BotWPFlags::BOTWP_FLAG_BG_FLAG_PICKUP_TARGET) |
        uint32(BotWPFlags::BOTWP_FLAG_BG_BOSS_ROOM) | uint32(BotWPFlags::BOTWP_FLAG_BG_MISC_OBJECTIVE_1) | uint32(BotWPFlags::BOTWP_FLAG_BG_MISC_OBJECTIVE_2);

    uint32 const BG_MAPS[] = { 30 /*AV*/, 489 /*WSG*/, 529 /*AB*/, 566 /*EotS*/ };

    struct Objective
    {
        uint32 nodeId;
        Position pos;
        std::string name;
    };

    struct CalloutConfig
    {
        bool enabled = true;
        uint32 cooldownMs = 30000;
    } s_config;

    std::mutex s_lock;                                              // hooks run on parallel map threads
    std::unordered_map<uint32, std::vector<Objective>> s_objectives; // mapId -> objectives (built lazily)
    std::unordered_map<uint64, uint32> s_lastCallout;               // throttle key -> game time (ms)

    std::string PrettyNodeName(std::string name)
    {
        for (char const* prefix : { "AlteracValley", "ArathiBasin", "EyeOfTheStorm", "WarsongGulch" })
            if (name.rfind(prefix, 0) == 0)
                name.erase(0, std::strlen(prefix));

        std::string out;
        for (size_t i = 0; i < name.size(); ++i)
        {
            if (i && std::isupper(static_cast<unsigned char>(name[i])) && std::islower(static_cast<unsigned char>(name[i - 1])))
                out += ' ';
            out += name[i];
        }
        return out;
    }

    // Nodes whose area is too general (or the battleground zone itself); matched to the named
    // positions in BattlegroundAV.h (BG_AV_ObjectPos)
    std::unordered_map<std::string, std::string> const NAME_OVERRIDES =
    {
        { "EyeOfTheStormFlagC",         "the center flag" },
        { "AlteracValleyGYH1",          "Iceblood Graveyard" },
        { "AlteracValleyGYH2",          "Frostwolf Graveyard" },
        { "AlteracValleyGYH3",          "Frostwolf Relief Hut" },
        { "AlteracValleyGYA3",          "Stormpike Aid Station" },
        { "AlteracValleyTower1Inside",  "Iceblood Tower" },
        { "AlteracValleyTower3Inside",  "West Frostwolf Tower" },
        { "AlteracValleyTower4Inside",  "East Frostwolf Tower" },
        { "AlteracValleyBunker3Inside", "Dun Baldar North Bunker" },
        { "AlteracValleyBunker4Inside", "Dun Baldar South Bunker" },
    };

    std::string ObjectiveName(WanderNode const* wp)
    {
        auto overrideItr = NAME_OVERRIDES.find(wp->GetName());
        if (overrideItr != NAME_OVERRIDES.end())
            return overrideItr->second;

        if (wp->GetAreaId() && wp->GetAreaId() != wp->GetZoneId())
            if (AreaTableEntry const* area = sAreaTableStore.LookupEntry(wp->GetAreaId()))
                if (area->area_name[0] && *area->area_name[0])
                    return area->area_name[0];

        return PrettyNodeName(wp->GetName());
    }

    bool IsObjectiveNode(WanderNode const* wp)
    {
        if (!(wp->GetFlags() & OBJECTIVE_FLAGS))
            return false;
        std::string const& n = wp->GetName();
        for (char const* skip : { "Buff", "Cliff", "Drop", "Bottom", "Lock" })
            if (n.find(skip) != std::string::npos)
                return false;
        // spawn nodes are only objectives in Warsong Gulch (they are the flag rooms)
        if (n.find("Spawn") != std::string::npos && wp->GetMapId() != 489)
            return false;
        return true;
    }

    // caller must hold s_lock
    std::vector<Objective> const& GetObjectivesLocked(uint32 mapId)
    {
        auto itr = s_objectives.find(mapId);
        if (itr != s_objectives.end())
            return itr->second;

        std::vector<Objective> list;
        WanderNode::DoForAllMapWPs(mapId, [&list](WanderNode const* wp) {
            if (IsObjectiveNode(wp))
                list.push_back({ wp->GetWPId(), Position(*wp), ObjectiveName(wp) });
        });
        return s_objectives.emplace(mapId, std::move(list)).first->second;
    }

    Objective const* FindNearestObjective(std::vector<Objective> const& list, WorldObject const* obj, float maxDist)
    {
        Objective const* best = nullptr;
        float bestDist = maxDist;
        for (Objective const& o : list)
        {
            float d = obj->GetExactDist(&o.pos);
            if (d <= bestDist)
            {
                bestDist = d;
                best = &o;
            }
        }
        return best;
    }

    // caller must hold s_lock; returns true if the callout may be sent now
    bool PassThrottleLocked(uint32 instanceId, TeamId team, uint32 slot)
    {
        uint64 key = (uint64(instanceId) << 32) | (uint64(team & 0xF) << 28) | (slot & 0x0FFFFFFF);
        uint32 now = uint32(GameTime::GetGameTimeMS().count());
        auto itr = s_lastCallout.find(key);
        if (itr != s_lastCallout.end() && now - itr->second < s_config.cooldownMs)
            return false;
        s_lastCallout[key] = now;
        if (s_lastCallout.size() > 512) //NikoCraft: old battlegrounds' keys - it only ever grew
            std::erase_if(s_lastCallout, [now](auto const& kv) { return now - kv.second >= s_config.cooldownMs; });
        return true;
    }

    uint32 CountEnemiesAround(Creature* bot)
    {
        std::list<Unit*> units;
        Acore::AnyUnfriendlyUnitInObjectRangeCheck check(bot, bot, COUNT_RADIUS);
        Acore::UnitListSearcher<Acore::AnyUnfriendlyUnitInObjectRangeCheck> searcher(bot, units, check);
        Cell::VisitAllObjects(bot, searcher, COUNT_RADIUS);

        uint32 count = 0;
        for (Unit const* u : units)
            if ((u->IsPlayer() || u->IsNPCBot()) && bot->IsHostileTo(u))
                ++count;
        return count;
    }

    void SendTeamCallout(Battleground* bg, TeamId team, Creature* bot, std::string const& text)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_MONSTER_PARTY, LANG_UNIVERSAL, bot, nullptr, text);
        bg->SendPacketToTeam(team, &data);
    }

    std::string IncomingText(uint32 count, std::string const& place)
    {
        std::string n = std::to_string(count);
        switch (urand(0, 2))
        {
            case 0:  return "Incoming " + n + " at " + place + "!";
            case 1:  return place + " is under attack, " + n + (count == 1 ? " enemy!" : " enemies!");
            default: return "Need help at " + place + "! " + n + " incoming!";
        }
    }

    std::string FlagCarrierText(std::string const& place)
    {
        switch (urand(0, 2))
        {
            case 0:  return "Enemy flag carrier at " + place + "!";
            case 1:  return "EFC spotted near " + place + "!";
            default: return "Their flag carrier is at " + place + ", get them!";
        }
    }

    std::string DescribePosition(std::vector<Objective> const& objectives, Unit const* unit)
    {
        if (Objective const* o = FindNearestObjective(objectives, unit, EFC_PLACE_RADIUS))
            return o->name;
        if (AreaTableEntry const* area = sAreaTableStore.LookupEntry(unit->GetAreaId()))
            if (area->zone && area->area_name[0] && *area->area_name[0])
                return area->area_name[0];
        return "the middle";
    }
}

class NikoCraft_BGCallouts : public NpcBotScript
{
public:
    NikoCraft_BGCallouts() : NpcBotScript("NikoCraft_BGCallouts", { NPCBOTHOOK_ON_ENTER_COMBAT }) { }

    void OnNpcBotEnterCombat(Creature* bot, Unit* target) override
    {
        if (!s_config.enabled || !target || !(target->IsPlayer() || target->IsNPCBot()))
            return;

        BattlegroundMap* bgMap = bot->GetMap()->ToBattlegroundMap();
        Battleground* bg = bgMap ? bgMap->GetBG() : nullptr;
        if (!bg || bg->isArena() || bg->GetStatus() != STATUS_IN_PROGRESS)
            return;

        TeamId team = bg->GetBotTeamId(bot->GetGUID());
        if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
            return;

        std::string text;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            std::vector<Objective> const& objectives = GetObjectivesLocked(bot->GetMapId());

            if (bot_ai::IsFlagCarrier(target, bg->GetBgTypeID()))
            {
                if (PassThrottleLocked(bg->GetInstanceID(), team, EFC_KEY))
                    text = FlagCarrierText(DescribePosition(objectives, target));
            }
            else if (Objective const* objective = FindNearestObjective(objectives, bot, OBJECTIVE_RADIUS))
            {
                if (PassThrottleLocked(bg->GetInstanceID(), team, objective->nodeId))
                {
                    uint32 enemies = std::max<uint32>(1, CountEnemiesAround(bot));
                    text = IncomingText(enemies, objective->name);
                }
            }
        }

        if (!text.empty())
            SendTeamCallout(bg, team, bot, text);
    }
};

class NikoCraft_BGCalloutsWorld : public WorldScript
{
public:
    NikoCraft_BGCalloutsWorld() : WorldScript("NikoCraft_BGCalloutsWorld") { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        s_config.enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Callouts.Enable", true);
        s_config.cooldownMs = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Callouts.Cooldown", 30) * IN_MILLISECONDS;
    }

    void OnStartup() override
    {
        std::lock_guard<std::mutex> guard(s_lock);
        s_objectives.clear();
        for (uint32 mapId : BG_MAPS)
        {
            std::string names;
            for (Objective const& o : GetObjectivesLocked(mapId))
                names += (names.empty() ? "" : ", ") + o.name;
            LOG_INFO("server.loading", ">> NikoCraft BG callouts, map {}: {}", mapId, names.empty() ? "(no objectives)" : names);
        }
    }
};

void AddSC_nikocraft_bg_callouts()
{
    new NikoCraft_BGCallouts();
    new NikoCraft_BGCalloutsWorld();
}
