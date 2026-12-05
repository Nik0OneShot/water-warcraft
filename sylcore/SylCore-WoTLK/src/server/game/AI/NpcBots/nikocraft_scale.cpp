/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Scale to Me - see nikocraft_scale.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_scale.h"
#include "nikocraft_challenge.h"
#include "nikocraft_levels.h"
#include "CellImpl.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Log.h"
#include "Map.h"
#include "MapMgr.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "SpellAuras.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <unordered_map>

namespace
{
    bool s_enabled = true;
    uint32 s_sweepMs = 2500;
    float s_sweepRange = 80.f;
    constexpr int32 AREA_LEAD = 3;          // a creature keeps at most this lead or lag on its area's level

    // the money curve: what a creature of each level carries (copper, the average of the game's normal creatures)
    constexpr uint32 LEVELS = 84;
    std::array<double, LEVELS> s_money{};

    // each player's sweep: what the creatures around were last made for
    struct Sweep
    {
        bool scaled = false;
        uint8 level = 0;
        uint32 timer = 0;
        bool force = true;
    };
    std::mutex s_sweepLock;
    std::unordered_map<uint32, Sweep> s_sweeps;

    double Curve(uint32 level)
    {
        return s_money[std::clamp<uint32>(level, 1, LEVELS - 1)];
    }

    // the level of the area a spot is in (its zone's when the area has none), at most the level cap
    uint32 AreaLevelOf(uint32 areaId)
    {
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(areaId);
        if (!area)
            return 0;
        int32 level = area->area_level;
        if (level <= 0 && area->zone)
            if (AreaTableEntry const* zone = sAreaTableStore.LookupEntry(area->zone))
                level = zone->area_level;
        return level > 0 ? NikoCraftLevels::Requirement(uint32(level)) : 0;
    }

    // the level an item is priced for: the level it asks for, else its item level (at most the cap)
    uint32 ItemLevelOf(ItemTemplate const* item)
    {
        if (!item)
            return 0;
        if (item->RequiredLevel)
            return item->RequiredLevel;
        return item->ItemLevel ? NikoCraftLevels::Requirement(item->ItemLevel) : 0;
    }

    uint32 AtPlayer(Player const* player, uint32 amount, uint32 madeFor)
    {
        if (!amount || !madeFor || !NikoCraftScale::Scaled(player))
            return amount;
        return std::max<uint32>(1, NikoCraftScale::MoneyAt(amount, madeFor, player->GetLevel()));
    }
}

namespace NikoCraftScale
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Scale.Enable", true);
        s_sweepMs = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Scale.SweepMs", 2500), 500, 60000);
        s_sweepRange = std::clamp<float>(sConfigMgr->GetOption<float>("NikoCraft.Scale.SweepRange", 80.f), 20.f, 250.f);
    }

    void OnStartup()
    {
        // the money curve from the creatures as they are now (the level cap brought the ones above it down)
        std::array<double, LEVELS> sum{};
        std::array<uint32, LEVELS> count{};
        for (auto const& [entry, t] : *sObjectMgr->GetCreatureTemplates())
        {
            // the game's ordinary creatures that drop loot (not vendors, quest givers and the like, some of which carry
            // odd sums)
            if (t.rank != CREATURE_ELITE_NORMAL || !t.maxgold || t.npcflag || !t.lootid || t.minlevel == 0 || t.minlevel >= LEVELS)
                continue;
            sum[t.minlevel] += (double(t.mingold) + double(t.maxgold)) / 2.0;
            ++count[t.minlevel];
        }
        // levels with few creatures take their neighbours' (interpolated); then never less than the level below
        std::array<double, LEVELS> raw{};
        for (uint32 l = 1; l < LEVELS; ++l)
            raw[l] = count[l] >= 3 ? sum[l] / count[l] : 0.0;
        for (uint32 l = 1; l < LEVELS; ++l)
        {
            if (raw[l] > 0.0)
                continue;
            uint32 lo = l, hi = l;
            while (lo > 1 && raw[lo] <= 0.0) --lo;
            while (hi < LEVELS - 1 && raw[hi] <= 0.0) ++hi;
            double const a = raw[lo] > 0.0 ? raw[lo] : 0.0, b = raw[hi] > 0.0 ? raw[hi] : 0.0;
            if (a > 0.0 && b > 0.0)
                raw[l] = a + (b - a) * double(l - lo) / double(hi - lo);
            else
                raw[l] = a > 0.0 ? a : b;
        }
        uint32 filled = 0;
        for (uint32 l = 1; l < LEVELS; ++l)
        {
            double const fallback = 10.0 * l + double(l) * l;        // no data at all: a gentle curve
            double v = raw[l] > 0.0 ? raw[l] : fallback;
            if (raw[l] > 0.0)
                ++filled;
            s_money[l] = std::max(v, l > 1 ? s_money[l - 1] : 1.0);
        }
        s_money[0] = s_money[1];
        LOG_INFO("server.loading", ">> NikoCraft Scale to Me: money curve from {} levels (level 1: {:.0f}c, 30: {:.0f}c, 60: {:.0f}c)",
            filled, s_money[1], s_money[30], s_money[60]);
    }

    bool Enabled() { return s_enabled; }

    bool Scaled(Player const* player)
    {
        return s_enabled && player && player->HasAura(SPELL_SCALE_TO_ME);
    }

    uint8 WorldLevel(Creature const* creature, uint8 level)
    {
        if (!s_enabled || !creature)
            return 0;
        Map* map = creature->FindMap();
        if (!map || map->Instanceable())
            return 0;
        Player* nearest = nullptr;
        float best = 0.f;
        Map::PlayerList const& players = map->GetPlayers();
        for (Map::PlayerList::const_iterator itr = players.begin(); itr != players.end(); ++itr)
        {
            Player* p = itr->GetSource();
            if (!p || !Scaled(p))
                continue;
            float const d = p->GetExactDist2dSq(creature->GetPositionX(), creature->GetPositionY());
            if (!nearest || d < best)
            {
                nearest = p;
                best = d;
            }
        }
        if (!nearest)
            return 0;
        // its place in its area: the area's tougher creatures stay a little above you, its weaker a little below
        uint32 const areaId = creature->IsInWorld() ? creature->GetAreaId()
            : map->GetAreaId(creature->GetPhaseMask(), creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ());
        uint32 const areaLevel = AreaLevelOf(areaId);
        int32 const lead = areaLevel ? std::clamp<int32>(int32(level) - int32(areaLevel), -AREA_LEAD, AREA_LEAD) : 0;
        int32 const scaled = std::clamp<int32>(int32(nearest->GetLevel()) + lead, 1, 83);
        // only up to you: a creature above that keeps its own level (a level 20 stays 20 for a level 1)
        return scaled > int32(level) ? uint8(scaled) : 0;
    }

    uint32 MoneyAt(uint32 amount, uint32 fromLevel, uint32 toLevel)
    {
        if (!amount || !fromLevel || !toLevel || fromLevel == toLevel)
            return amount;
        double const ratio = std::clamp(Curve(toLevel) / std::max(1.0, Curve(fromLevel)), 0.001, 1000.0);
        return uint32(std::min<double>(double(amount) * ratio, double(MAX_MONEY_AMOUNT)));
    }

    uint32 CreatureMoney(Creature const* creature, uint32 amount)
    {
        uint8 orig = 0, level = 0;
        if (!s_enabled || !amount || !NikoCraftChallenge::ScaleOf(creature, orig, level) || orig == level)
            return amount;
        return std::max<uint32>(1, MoneyAt(amount, orig, level));
    }

    int32 QuestMoney(Player const* player, Quest const* quest, int32 money)
    {
        if (!money || !quest || !Scaled(player))
            return money;
        // a quest whose gold already follows your level (Wrath's): as it is
        if (money > 0 && quest->GetRewOrReqMoney(0) != quest->GetRewOrReqMoney(player->GetLevel()))
            return money;
        int32 const madeFor = quest->GetQuestLevel() > 0 ? quest->GetQuestLevel() : int32(quest->GetMinLevel());
        if (madeFor <= 0)
            return money;
        uint32 const scaled = AtPlayer(player, uint32(std::abs(money)), NikoCraftLevels::Requirement(uint32(madeFor)));
        return money < 0 ? -int32(std::min<uint32>(scaled, INT32_MAX)) : int32(std::min<uint32>(scaled, INT32_MAX));
    }

    uint32 QuestXP(Player const* player, Quest const* quest, uint32 xp)
    {
        if (!quest || !Scaled(player))
            return xp;
        // a quest of your own level: the full XP of its difficulty at your level (Quest::XPValue's rounding)
        QuestXPEntry const* entry = sQuestXPStore.LookupEntry(player->GetLevel());
        if (!entry || quest->GetXPId() >= 10)
            return xp;
        uint32 v = entry->Exp[quest->GetXPId()];
        if (v <= 100)
            v = 5 * ((v + 2) / 5);
        else if (v <= 500)
            v = 10 * ((v + 5) / 10);
        else if (v <= 1000)
            v = 25 * ((v + 12) / 25);
        else
            v = 50 * ((v + 25) / 50);
        return v;
    }

    bool LiftsQuestLevel(Player const* player) { return Scaled(player); }

    int32 QuestLevelFor(Player const* player, int32 level)
    {
        return Scaled(player) ? -1 : level;
    }

    uint32 ItemPrice(Player const* player, ItemTemplate const* item, uint32 price)
    {
        return AtPlayer(player, price, ItemLevelOf(item));
    }

    uint32 RepairCost(Player const* player, ItemTemplate const* item, uint32 cost)
    {
        return AtPlayer(player, cost, ItemLevelOf(item));
    }

    uint32 TrainingCost(Player const* player, uint32 spellLevel, uint32 cost)
    {
        return AtPlayer(player, cost, spellLevel ? NikoCraftLevels::Requirement(spellLevel) : 0);
    }

    uint32 FlightCost(Player const* player, uint32 destinationNode, uint32 cost)
    {
        if (!cost || !Scaled(player))
            return cost;
        TaxiNodesEntry const* node = sTaxiNodesStore.LookupEntry(destinationNode);
        if (!node)
            return cost;
        uint32 const areaId = sMapMgr->GetAreaId(PHASEMASK_NORMAL, node->map_id, node->x, node->y, node->z);
        return AtPlayer(player, cost, AreaLevelOf(areaId));
    }

    void OnLogin(Player* player)
    {
        if (!player)
            return;
        if (!player->HasSpell(SPELL_SCALE_TO_ME))
            player->learnSpell(SPELL_SCALE_TO_ME);
        OnToggled(player);
    }

    void OnToggled(Player* player)
    {
        if (!player)
            return;
        std::lock_guard<std::mutex> guard(s_sweepLock);
        s_sweeps[player->GetGUID().GetCounter()].force = true;
    }

    bool OnCast(Player* player)
    {
        if (!player || !player->HasAura(SPELL_SCALE_TO_ME))
            return false;
        player->RemoveAurasDueToSpell(SPELL_SCALE_TO_ME);
        return true;
    }

    void OnUpdate(Player* player, uint32 diff)
    {
        if (!s_enabled || !player || !player->IsInWorld() || player->IsBeingTeleported())
            return;
        bool const scaled = Scaled(player);
        {
            std::lock_guard<std::mutex> guard(s_sweepLock);
            Sweep& s = s_sweeps[player->GetGUID().GetCounter()];
            s.timer += diff;
            bool const changed = s.force || scaled != s.scaled || (scaled && player->GetLevel() != s.level);
            if (!changed && s.timer < s_sweepMs)
                return;
            s.timer = 0;
            s.force = false;
            s.scaled = scaled;
            s.level = player->GetLevel();
        }
        RescaleAround(player);
    }

    uint32 RescaleAround(Player* player)
    {
        Map* map = player ? player->FindMap() : nullptr;
        if (!map || map->Instanceable())
            return 0;
        Acore::AnyUnitInObjectRangeCheck check(player, s_sweepRange);
        std::list<Unit*> units;
        Acore::UnitListSearcher<Acore::AnyUnitInObjectRangeCheck> searcher(player, units, check);
        Cell::VisitAllObjects(player, searcher, s_sweepRange);
        uint32 changed = 0;
        for (Unit* u : units)
        {
            Creature* creature = u->ToCreature();
            if (!creature || !creature->IsAlive() || creature->IsInCombat() || creature->IsTrigger() ||
                !NikoCraftChallenge::Scalable(creature))
                continue;
            uint8 orig = 0, level = 0;
            bool const scaled = NikoCraftChallenge::ScaleOf(creature, orig, level);
            if (!scaled)
                orig = level = creature->GetLevel();
            uint8 const wanted = WorldLevel(creature, orig);
            if (wanted ? wanted != level : (scaled && orig != level))
            {
                NikoCraftChallenge::Remake(creature);
                ++changed;
            }
        }
        return changed;
    }
}
