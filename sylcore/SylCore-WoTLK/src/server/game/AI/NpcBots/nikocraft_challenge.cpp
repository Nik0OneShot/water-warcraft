/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Challenge: scale to you, Mythic+ - see nikocraft_challenge.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_challenge.h"
#include "nikocraft_portal.h"
#include "nikocraft_scale.h"
#include "nikocraft_loot.h"
#include "nikocraft_levelgap.h"
#include "nikocraft_levels.h"
#include "nikocraft_roguelike.h"
#include "botmgr.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "CharacterCache.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "LootMgr.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "SpellInfo.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "WorldSession.h"
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace
{
    using namespace NikoCraftChallenge;

    // ---- settings
    bool s_enabled = true, s_scaleToYou = true, s_bonusLoot = true, s_mythic = true;
    uint32 s_healthPerLevel = 8, s_damagePerLevel = 8, s_baseMinutes = 10, s_minutesPerBoss = 7, s_deathPenalty = 5;
    bool s_raidKeysOn = true, s_seasons = true;
    uint32 s_raidBaseMinutes = 20, s_raidMinutesPerBoss = 10;

    // the season's rewards: a title for each score reached (CharTitles ids - none other NikoCraft hands out)
    struct SeasonReward
    {
        uint32 score, title;
        char const* name;
    };
    SeasonReward const SEASON_REWARDS[] = {
        { 300, 45, "Challenger" }, { 600, 44, "Rival" }, { 1000, 43, "Duelist" }, { 1600, 163, "Vanquisher" },
    };

    // the affixes' hazards: an unseen creature at the spot casts its spell there, telegraphed like any creature's (the
    // world custom SQL makes them: not a trigger - the telegraphs skip triggers)
    constexpr uint32 NPC_PLUME = 930300, NPC_QUAKE = 930301;
    constexpr uint32 SPELL_PLUME = 35132;      // Boom - fire around the caster, 4 yd
    constexpr uint32 SPELL_QUAKE = 31756;      // Pulverize - physical around the caster, 5 yd
    constexpr uint32 VOLCANIC_EVERY = 10000, QUAKE_EVERY = 20000;

    struct State
    {
        uint32 map = 0;
        uint8 level = 0;            // scaled to (0: not scaled - a real heroic)
        uint8 keyLevel = 0;         // Mythic+ (0: none)
        uint32 affixes = 0;
        uint64 started = 0;         // unix seconds
        uint32 timeLimit = 0;       // seconds
        uint32 deaths = 0;
        bool done = false;
        uint32 owner = 0;           // the keystone's character
        // not saved
        uint32 warned = 0;          // the time-left warnings given (bits)
        uint32 volcanicIn = VOLCANIC_EVERY, quakeIn = QUAKE_EVERY;
    };
    std::shared_mutex s_stateLock;
    std::unordered_map<uint32, State> s_states;    // by instance id

    struct Scale
    {
        uint8 orig = 0, level = 0;
        float spell = 1.f;          // its spells' strength numbers: the new level's, Mythic+'s
        float extra = 1.f;          // Raging, Bolstering
        bool raged = false;
        uint8 bolster = 0;
    };
    std::shared_mutex s_scaleLock;
    std::unordered_map<ObjectGuid, Scale> s_scales;

    struct Dungeon
    {
        std::vector<std::pair<uint32, uint32>> ranges;     // the LFG entries' target levels (a map can have wings)
        uint32 top = 0;
        uint32 lfgEntries = 0;
        bool raid = false;
        bool heroic = false;
        uint32 heroicLevel = 0;
        std::string name;
    };
    std::unordered_map<uint32, Dungeon> s_dungeons;     // filled at startup, read only after
    std::unordered_set<uint32> s_bosses;                // encounter credit creatures

    struct PoolItem
    {
        uint32 id = 0, required = 0, itemLevel = 0;
        uint8 quality = 0;
    };
    std::vector<PoolItem> s_pool;

    std::mutex s_keyLock;
    std::unordered_map<uint32, std::pair<uint32, uint8>> s_keys;               // character -> map, level
    std::unordered_map<uint32, std::pair<uint32, uint8>> s_raidKeys;           // character -> raid, level (a raid keystone)
    std::map<std::tuple<uint32, uint32, uint8>, uint32> s_best;               // character, map, level -> ms

    uint64 Now()
    {
        return uint64(GameTime::GetGameTime().count());
    }

    void SaveState(uint32 instance, State const& st)
    {
        CharacterDatabase.Execute(Acore::StringFormat("REPLACE INTO `nikocraft_challenge_instances` (`instance`, `map`, `level`, `key_level`, "
            "`affixes`, `started`, `time_limit`, `deaths`, `done`, `owner`) VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {})", instance, st.map,
            uint32(st.level), uint32(st.keyLevel), st.affixes, st.started, st.timeLimit, st.deaths, st.done ? 1 : 0, st.owner));
    }

    void DeleteState(uint32 instance)
    {
        CharacterDatabase.Execute(Acore::StringFormat("DELETE FROM `nikocraft_challenge_instances` WHERE `instance` = {}", instance));
    }

    bool StateOf(Map const* map, State& out)
    {
        if (!map || !map->GetInstanceId() || !map->Instanceable())
            return false;
        std::shared_lock lock(s_stateLock);
        auto const it = s_states.find(map->GetInstanceId());
        if (it == s_states.end() || it->second.map != map->GetId())
            return false;
        out = it->second;
        return true;
    }

    bool IsBoss(Creature const* creature)
    {
        return creature && (s_bosses.count(creature->GetEntry()) || creature->IsDungeonBoss() || creature->isWorldBoss());
    }

    bool Hazard(Creature const* creature)
    {
        return creature->GetEntry() == NPC_PLUME || creature->GetEntry() == NPC_QUAKE;
    }

    // a creature the challenge changes: not a bot, a pet, anything of a player's side, nor a hazard
    bool Ours(Creature const* creature)
    {
        return creature && !creature->IsNPCBotOrPet() && !Hazard(creature) && !NikoCraftLevelGap::PlayerSide(creature);
    }

    // the level a creature was made for, on its map: the LFG entry its level falls in (a map with wings has several)
    uint32 DungeonLevel(uint32 mapId, uint32 level)
    {
        auto const it = s_dungeons.find(mapId);
        if (it == s_dungeons.end())
            return level;
        uint32 best = 0, width = UINT32_MAX;
        for (auto const& [low, high] : it->second.ranges)
            if (level + 3 >= low && level <= high + 3 && high - low < width)
            {
                best = high;
                width = high - low;
            }
        return best ? best : it->second.top;
    }

    float Compound(uint32 pctPerLevel, uint32 keyLevel)
    {
        return keyLevel > 1 ? std::pow(1.f + float(pctPerLevel) / 100.f, float(keyLevel - 1)) : 1.f;
    }

    std::string AffixNames(uint32 affixes)
    {
        static std::pair<uint32, char const*> const names[] = {
            { AFFIX_FORTIFIED, "Fortified" }, { AFFIX_TYRANNICAL, "Tyrannical" }, { AFFIX_RAGING, "Raging" }, { AFFIX_BOLSTERING, "Bolstering" },
            { AFFIX_VOLCANIC, "Volcanic" }, { AFFIX_QUAKING, "Quaking" } };
        std::string out;
        for (auto const& [bit, name] : names)
            if (affixes & bit)
                out += (out.empty() ? "" : ", ") + std::string(name);
        return out.empty() ? "none" : out;
    }

    // this week's affixes for a key level (the week turns on the real calendar)
    uint32 WeeklyAffixes(uint32 keyLevel)
    {
        uint64 const week = Now() / (7 * DAY);
        uint32 affixes = (week % 2 == 0) ? AFFIX_FORTIFIED : AFFIX_TYRANNICAL;
        if (keyLevel >= 4)
        {
            static uint32 const second[] = { AFFIX_RAGING, AFFIX_BOLSTERING };
            affixes |= second[(week / 2) % 2];
        }
        if (keyLevel >= 7)
        {
            static uint32 const third[] = { AFFIX_VOLCANIC, AFFIX_QUAKING };
            affixes |= third[(week / 4) % 2];
        }
        if (keyLevel >= 10)
            affixes |= AFFIX_FORTIFIED | AFFIX_TYRANNICAL;
        return affixes;
    }

    std::string DungeonName(uint32 mapId)
    {
        auto const it = s_dungeons.find(mapId);
        if (it != s_dungeons.end() && !it->second.name.empty())
            return it->second.name;
        MapEntry const* entry = sMapStore.LookupEntry(mapId);
        return entry ? std::string(entry->name[0]) : Acore::StringFormat("map {}", mapId);
    }

    std::string Clock(uint32 seconds)
    {
        return Acore::StringFormat("{}:{:02}", seconds / 60, seconds % 60);
    }

    void Tell(Player* player, std::string const& text)
    {
        if (player && player->GetSession())
            ChatHandler(player->GetSession()).SendSysMessage("|cffff8000[Mythic+]|r " + text);
    }

    template <typename F>
    void ForPlayers(Map* map, F&& f)
    {
        Map::PlayerList const& players = map->GetPlayers();
        for (Map::PlayerList::const_iterator i = players.begin(); i != players.end(); ++i)
            if (Player* player = i->GetSource())
                f(player);
    }

    void TellMap(Map* map, std::string const& text)
    {
        ForPlayers(map, [&text](Player* p) { Tell(p, text); });
    }

    // the dungeons a keystone can be for: one LFG entry on its map (no wings - one timer), and either no heroic mode
    // (scaled to you) or a heroic the character is high enough for
    std::vector<uint32> KeyDungeons(Player* player)
    {
        std::vector<uint32> out;
        for (auto const& [mapId, d] : s_dungeons)
        {
            if (d.lfgEntries != 1 || d.raid)
                continue;
            if (d.heroic ? player->GetLevel() >= d.heroicLevel : s_scaleToYou)
                out.push_back(mapId);
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    void SetKey(uint32 guid, uint32 mapId, uint8 level)
    {
        {
            std::lock_guard<std::mutex> guard(s_keyLock);
            s_keys[guid] = { mapId, level };
        }
        CharacterDatabase.Execute(Acore::StringFormat("REPLACE INTO `nikocraft_keystones` (`guid`, `map`, `level`) VALUES ({}, {}, {})",
            guid, mapId, uint32(level)));
    }

    void DropKey(uint32 guid)
    {
        {
            std::lock_guard<std::mutex> guard(s_keyLock);
            s_keys.erase(guid);
        }
        CharacterDatabase.Execute(Acore::StringFormat("DELETE FROM `nikocraft_keystones` WHERE `guid` = {}", guid));
    }

    bool GetKey(uint32 guid, uint32& mapId, uint8& level)
    {
        std::lock_guard<std::mutex> guard(s_keyLock);
        auto const it = s_keys.find(guid);
        if (it == s_keys.end())
            return false;
        mapId = it->second.first;
        level = it->second.second;
        return true;
    }

    // the raids a raid keystone can be for: one-wing raids with a way in (scaled to you: any level)
    std::vector<uint32> KeyRaids()
    {
        std::vector<uint32> out;
        for (auto const& [mapId, d] : s_dungeons)
            if (d.raid && d.lfgEntries == 1 && sObjectMgr->GetMapEntranceTrigger(mapId))
                out.push_back(mapId);
        std::sort(out.begin(), out.end());
        return out;
    }

    void SetRaidKey(uint32 guid, uint32 mapId, uint8 level)
    {
        {
            std::lock_guard<std::mutex> guard(s_keyLock);
            s_raidKeys[guid] = { mapId, level };
        }
        CharacterDatabase.Execute(Acore::StringFormat("REPLACE INTO `nikocraft_raid_keystones` (`guid`, `map`, `level`) VALUES ({}, {}, {})",
            guid, mapId, uint32(level)));
    }

    void DropRaidKeyOf(uint32 guid)
    {
        {
            std::lock_guard<std::mutex> guard(s_keyLock);
            s_raidKeys.erase(guid);
        }
        CharacterDatabase.Execute(Acore::StringFormat("DELETE FROM `nikocraft_raid_keystones` WHERE `guid` = {}", guid));
    }

    bool GetRaidKey(uint32 guid, uint32& mapId, uint8& level)
    {
        std::lock_guard<std::mutex> guard(s_keyLock);
        auto const it = s_raidKeys.find(guid);
        if (it == s_raidKeys.end())
            return false;
        mapId = it->second.first;
        level = it->second.second;
        return true;
    }

    // the keystone (a dungeon's or a raid's) that is for this place
    bool KeyFor(uint32 guid, uint32 mapId, uint8& level)
    {
        uint32 keyMap = 0;
        MapEntry const* entry = sMapStore.LookupEntry(mapId);
        if (entry && entry->IsRaid())
            return s_raidKeysOn && GetRaidKey(guid, keyMap, level) && keyMap == mapId;
        return GetKey(guid, keyMap, level) && keyMap == mapId;
    }

    // a new raid keystone for a random raid (not `notMap` when there's another)
    bool NewRaidKey(Player* player, uint8 level, uint32 notMap = 0)
    {
        if (!s_raidKeysOn)
            return false;
        std::vector<uint32> maps = KeyRaids();
        if (maps.size() > 1)
            maps.erase(std::remove(maps.begin(), maps.end(), notMap), maps.end());
        if (maps.empty())
            return false;
        uint32 const mapId = maps[urand(0, uint32(maps.size()) - 1)];
        SetRaidKey(player->GetGUID().GetCounter(), mapId, level);
        Tell(player, Acore::StringFormat("You have a raid keystone: {} +{}. Choose Mythic+ in the window at its portal.",
            DungeonName(mapId), uint32(level)));
        return true;
    }

    // ---- seasons
    uint32 SeasonOf(uint64 unixTime)
    {
        time_t const t = time_t(unixTime);
        std::tm tm{};
#ifdef _WIN32
        localtime_s(&tm, &t);
#else
        localtime_r(&t, &tm);
#endif
        return uint32(tm.tm_year + 1900) * 4 + uint32(tm.tm_mon / 3);
    }

    // a new keystone for a random dungeon (not `notMap` when there's another)
    bool NewKey(Player* player, uint8 level, uint32 notMap = 0)
    {
        std::vector<uint32> maps = KeyDungeons(player);
        if (maps.size() > 1)
            maps.erase(std::remove(maps.begin(), maps.end(), notMap), maps.end());
        if (maps.empty())
            return false;
        uint32 const mapId = maps[urand(0, uint32(maps.size()) - 1)];
        SetKey(player->GetGUID().GetCounter(), mapId, level);
        Tell(player, Acore::StringFormat("You have a keystone: {} +{}. Choose Mythic+ in the window at its portal.",
            DungeonName(mapId), uint32(level)));
        return true;
    }

    uint32 PickPool(std::function<bool(PoolItem const&)> const& fits)
    {
        std::vector<uint32> found;
        for (PoolItem const& item : s_pool)
            if (fits(item))
                found.push_back(item.id);
        return found.empty() ? 0 : found[urand(0, uint32(found.size()) - 1)];
    }

    void AddLoot(Creature* boss, uint32 itemId)
    {
        if (!boss || !itemId)
            return;
        boss->loot.AddItem(LootStoreItem(itemId, 0, 100.f, false, LOOT_MODE_DEFAULT, 0, 1, 1));
    }

    // the party in a map: its characters and their bots
    std::vector<Unit*> PartyIn(Map* map)
    {
        std::vector<Unit*> out;
        ForPlayers(map, [map, &out](Player* player) {
            if (!player->IsAlive() || player->IsGameMaster())
                return;
            out.push_back(player);
            if (BotMgr const* mgr = player->GetBotMgr())
                for (auto const& [guid, bot] : *mgr->GetBotMap())
                    if (bot && bot->IsInWorld() && bot->IsAlive() && bot->FindMap() == map)
                        out.push_back(bot);
        });
        return out;
    }

    ObjectGuid Hazard(Map* map, Unit* at, uint32 entry, uint32 spellId, uint8 level, uint32 keyLevel)
    {
        Position const pos = at->GetPosition();
        TempSummon* hazard = map->SummonCreature(entry, pos, nullptr, 5000);
        if (!hazard)
            return ObjectGuid::Empty;
        hazard->SetLevel(level ? level : at->GetLevel());
        hazard->SetReactState(REACT_PASSIVE);
        float const lv = float(hazard->GetLevel());
        int32 const damage = int32((lv * lv * 0.35f + 30.f) * Compound(s_damagePerLevel, keyLevel));
        hazard->CastCustomSpell(spellId, SPELLVALUE_BASE_POINT0, damage, hazard, false);
        return hazard->GetGUID();
    }

    void Rescale(Map* map)
    {
        std::vector<Creature*> list;
        for (auto const& [spawnId, creature] : map->GetCreatureBySpawnIdStore())
            if (creature && creature->IsAlive() && !creature->IsInCombat() && Ours(creature))
                list.push_back(creature);
        for (Creature* creature : list)
        {
            creature->SelectLevel(true);
            creature->UpdateAllStats();
        }
    }

    // the bosses down here and how many there are
    uint32 BossesDown(Map* map, uint32& total)
    {
        total = 0;
        if (DungeonEncounterList const* list = sObjectMgr->GetDungeonEncounterList(map->GetId(), map->GetDifficulty()))
            total = uint32(list->size());
        InstanceScript const* script = map->ToInstanceMap() ? map->ToInstanceMap()->GetInstanceScript() : nullptr;
        uint32 down = 0;
        for (uint32 mask = script ? script->GetCompletedEncounterMask() : 0; mask; mask &= mask - 1)
            ++down;
        return down;
    }

    // the Mythic+ panel (nikocraft_portal.h, message M)
    std::string HudLine(Map* map, State const& st)
    {
        uint64 const now = Now();
        uint32 const elapsed = uint32(now > st.started ? now - st.started : 0) + st.deaths * s_deathPenalty;
        uint32 total = 0;
        uint32 const down = BossesDown(map, total);
        return Acore::StringFormat("M\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}", DungeonName(st.map), uint32(st.keyLevel), AffixNames(st.affixes),
            st.timeLimit, elapsed, st.deaths, down, total, s_deathPenalty);
    }

    // everyone inside sees the clock (a roguelike floor has no clock - its own panel)
    void SendHud(Map* map)
    {
        State st;
        if (!StateOf(map, st) || !st.keyLevel || !st.timeLimit || st.done)
            return;
        std::string const line = HudLine(map, st);
        ForPlayers(map, [&line](Player* p) { NikoCraftPortal::Send(p, line); });
    }

    // a keystone started in a fresh instance: its level, the week's affixes, the clock; the keystone is in use
    void StartMythic(Map* map, Player* player, uint8 keyLevel)
    {
        uint32 bosses = 0;
        if (DungeonEncounterList const* list = sObjectMgr->GetDungeonEncounterList(map->GetId(), map->GetDifficulty()))
            bosses = uint32(list->size());
        uint32 const guid = player->GetGUID().GetCounter();
        State st;
        StateOf(map, st);
        st.map = map->GetId();
        if (!st.level)
            st.level = player->GetLevel();          // a keystone is always at your level
        st.keyLevel = keyLevel;
        st.affixes = WeeklyAffixes(keyLevel);
        st.started = Now();
        st.timeLimit = map->IsRaid() ? (s_raidBaseMinutes + s_raidMinutesPerBoss * std::max<uint32>(bosses, 1)) * 60
                                     : (s_baseMinutes + s_minutesPerBoss * std::max<uint32>(bosses, 1)) * 60;
        st.deaths = 0;
        st.done = false;
        st.owner = guid;
        st.warned = 0;
        {
            std::unique_lock lock(s_stateLock);
            s_states[map->GetInstanceId()] = st;
        }
        SaveState(map->GetInstanceId(), st);
        if (map->IsRaid())              // in use - finished, it comes back changed
            DropRaidKeyOf(guid);
        else
            DropKey(guid);
        Rescale(map);
        std::string const text = Acore::StringFormat("{} +{} begins! Affixes: {}. Time: {}. Each death costs {} sec.", DungeonName(st.map),
            uint32(st.keyLevel), AffixNames(st.affixes), Clock(st.timeLimit), s_deathPenalty);
        if (player->GetMap() == map)
            TellMap(map, text);
        else
            Tell(player, text);
        SendHud(map);
    }
}

namespace NikoCraftChallenge
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Challenge.Enable", true);
        s_scaleToYou = sConfigMgr->GetOption<bool>("NikoCraft.Challenge.ScaleToYou", true);
        s_bonusLoot = sConfigMgr->GetOption<bool>("NikoCraft.Challenge.BonusLoot", true);
        s_mythic = sConfigMgr->GetOption<bool>("NikoCraft.Mythic.Enable", true);
        s_healthPerLevel = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.HealthPerLevel", 8), 50);
        s_damagePerLevel = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.DamagePerLevel", 8), 50);
        s_baseMinutes = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.BaseMinutes", 10), 600);
        s_minutesPerBoss = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.MinutesPerBoss", 7), 120);
        s_deathPenalty = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.DeathPenalty", 5), 600);
        s_raidKeysOn = sConfigMgr->GetOption<bool>("NikoCraft.Mythic.RaidKeys", true);
        s_raidBaseMinutes = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.RaidBaseMinutes", 20), 600);
        s_raidMinutesPerBoss = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Mythic.RaidMinutesPerBoss", 10), 120);
        s_seasons = sConfigMgr->GetOption<bool>("NikoCraft.Mythic.Seasons", true);
    }

    void OnStartup()
    {
        // the dungeons: their LFG entries' levels, their heroic modes
        s_dungeons.clear();
        for (LFGDungeonEntry const* e : sLFGDungeonStore)
        {
            if (!e || (e->TypeID != 1 /*LFG_TYPE_DUNGEON*/ && e->TypeID != 2 /*LFG_TYPE_RAID*/) || e->Difficulty != DUNGEON_DIFFICULTY_NORMAL)
                continue;
            MapEntry const* map = sMapStore.LookupEntry(e->MapID);
            if (!map || !map->IsDungeon())
                continue;
            Dungeon& d = s_dungeons[e->MapID];
            d.raid = map->IsRaid();
            d.ranges.emplace_back(e->TargetLevelMin ? e->TargetLevelMin : e->MinLevel, e->TargetLevelMax ? e->TargetLevelMax : e->MaxLevel);
            d.top = std::max(d.top, e->TargetLevelMax ? e->TargetLevelMax : e->MaxLevel);
            ++d.lfgEntries;
            if (d.name.empty() && e->Name[0])
                d.name = e->Name[0];
        }
        for (auto& [mapId, d] : s_dungeons)
        {
            // (Naxxramas's 10-player heroic is the 40-player vanilla version - docs/NAXX40.md - not a heroic mode)
            d.heroic = d.raid ? ((GetMapDifficultyData(mapId, RAID_DIFFICULTY_10MAN_HEROIC) && mapId != 533) || GetMapDifficultyData(mapId, RAID_DIFFICULTY_25MAN_HEROIC))
                              : GetMapDifficultyData(mapId, DUNGEON_DIFFICULTY_HEROIC) != nullptr;
            if (d.heroic && !d.raid)
            {
                DungeonProgressionRequirements const* ar = sObjectMgr->GetAccessRequirement(mapId, DUNGEON_DIFFICULTY_HEROIC);
                d.heroicLevel = NikoCraftLevels::Requirement(ar ? ar->levelMin : 0);
            }
        }

        // the bosses: every encounter's kill credit
        s_bosses.clear();
        for (MapEntry const* map : sMapStore)
            for (uint8 diff = 0; diff < MAX_DIFFICULTY; ++diff)
                if (DungeonEncounterList const* list = sObjectMgr->GetDungeonEncounterList(map->MapID, Difficulty(diff)))
                    for (DungeonEncounter const* enc : *list)
                        if (enc->creditType == ENCOUNTER_CREDIT_KILL_CREATURE)
                            s_bosses.insert(enc->creditEntry);

        // the loot pools: equipment that drops from creatures (uncommon to epic)
        s_pool.clear();
        if (QueryResult result = WorldDatabase.Query("SELECT DISTINCT `Item` FROM `creature_loot_template` WHERE `Reference` = 0 "
            "UNION SELECT DISTINCT `Item` FROM `reference_loot_template` WHERE `Reference` = 0"))
        {
            do
            {
                uint32 const id = (*result)[0].Get<uint32>();
                ItemTemplate const* t = sObjectMgr->GetItemTemplate(id);
                if (!t || (t->Class != ITEM_CLASS_WEAPON && t->Class != ITEM_CLASS_ARMOR) || !t->InventoryType || t->Quality < ITEM_QUALITY_UNCOMMON ||
                    t->Quality > ITEM_QUALITY_EPIC || !t->RequiredLevel || t->RequiredReputationFaction || t->RequiredSkill || t->StartQuest)
                    continue;
                s_pool.push_back({ id, t->RequiredLevel, t->ItemLevel, uint8(t->Quality) });
            } while (result->NextRow());
        }

        // what was saved
        s_states.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT `instance`, `map`, `level`, `key_level`, `affixes`, `started`, `time_limit`, "
            "`deaths`, `done`, `owner` FROM `nikocraft_challenge_instances`"))
        {
            do
            {
                Field* f = result->Fetch();
                State st;
                st.map = f[1].Get<uint32>();
                st.level = uint8(f[2].Get<uint32>());
                st.keyLevel = uint8(f[3].Get<uint32>());
                st.affixes = f[4].Get<uint32>();
                st.started = f[5].Get<uint64>();
                st.timeLimit = f[6].Get<uint32>();
                st.deaths = f[7].Get<uint32>();
                st.done = f[8].Get<uint32>() != 0;
                st.owner = f[9].Get<uint32>();
                st.warned = UINT32_MAX;     // no stale warnings after a restart
                s_states[f[0].Get<uint32>()] = st;
            } while (result->NextRow());
        }
        s_keys.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `map`, `level` FROM `nikocraft_keystones`"))
        {
            do
            {
                Field* f = result->Fetch();
                s_keys[f[0].Get<uint32>()] = { f[1].Get<uint32>(), uint8(f[2].Get<uint32>()) };
            } while (result->NextRow());
        }
        s_raidKeys.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `map`, `level` FROM `nikocraft_raid_keystones`"))
        {
            do
            {
                Field* f = result->Fetch();
                s_raidKeys[f[0].Get<uint32>()] = { f[1].Get<uint32>(), uint8(f[2].Get<uint32>()) };
            } while (result->NextRow());
        }
        s_best.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `map`, `level`, MIN(`time_ms`) FROM `nikocraft_mythic_runs` "
            "WHERE `in_time` = 1 GROUP BY `guid`, `map`, `level`"))
        {
            do
            {
                Field* f = result->Fetch();
                s_best[{ f[0].Get<uint32>(), f[1].Get<uint32>(), uint8(f[2].Get<uint32>()) }] = f[3].Get<uint32>();
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft challenge: {} dungeons, {} bosses, {} pool items, {} instances, {} keystones",
            s_dungeons.size(), s_bosses.size(), s_pool.size(), s_states.size(), s_keys.size());
    }

    void OnNewInstance(Map* map, Player* player, uint8 /*asked*/)
    {
        if (!map || !map->GetInstanceId())
            return;
        uint32 const id = map->GetInstanceId();
        bool stale;
        {
            std::unique_lock lock(s_stateLock);
            stale = s_states.erase(id) != 0;   // instance ids come round again
        }
        if (stale)
            DeleteState(id);
        if (!s_enabled || !player || !map->IsDungeon())
            return;
        // how it was asked for: the window at the portal; coming in another way (a summons, the Dungeon Finder), Scale to
        // Me decides
        uint8 mode = NikoCraftPortal::TakeMode(player, map->GetId());
        State st;
        st.map = map->GetId();
        // a roguelike run's floor: its strength grows floor by floor, no timer (a time limit of 0)
        bool const floor = NikoCraftRoguelike::OnNewInstance(map, player, st.keyLevel, st.affixes);
        if (!floor)
        {
            if (mode == NikoCraftPortal::MODE_NONE && NikoCraftScale::Scaled(player))
                mode = NikoCraftPortal::MODE_SCALED;
            if (mode == NikoCraftPortal::MODE_SCALED && !s_scaleToYou)
                return;
            if (mode != NikoCraftPortal::MODE_SCALED && mode != NikoCraftPortal::MODE_MYTHIC)
                return;
        }
        uint8 level = player->GetLevel();
        if (Group const* group = player->GetGroup())
            for (GroupReference const* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player const* member = ref->GetSource())
                    level = std::max(level, member->GetLevel());
        st.level = level;
        if (floor)
        {
            st.started = Now();
            st.owner = player->GetGUID().GetCounter();
            st.warned = 0xF;
        }
        {
            std::unique_lock lock(s_stateLock);
            s_states[id] = st;
        }
        SaveState(id, st);
        // a new instance loads all its grids as it's made (Map::OnCreateMap) - every creature was made before this, at
        // its own level: made again at the new one
        Rescale(map);
        if (mode == NikoCraftPortal::MODE_MYTHIC && !floor)
        {
            uint8 keyLevel = 0;
            if (s_mythic && KeyFor(player->GetGUID().GetCounter(), map->GetId(), keyLevel))
                StartMythic(map, player, keyLevel);
            return;
        }
        if (!floor)
            Tell(player, Acore::StringFormat("{} is scaled to level {}: every creature at your level, each boss a little more loot.",
                DungeonName(map->GetId()), uint32(level)));
    }

    Tier TierOf(Map const* map)
    {
        State st;
        if (StateOf(map, st))
            return st.keyLevel ? Tier::Mythic : st.level ? Tier::Scaled : (map->IsHeroic() ? Tier::Heroic : Tier::Normal);
        return map && map->IsHeroic() ? Tier::Heroic : Tier::Normal;
    }

    uint32 Affixes(Map const* map)
    {
        State st;
        return StateOf(map, st) ? st.affixes : 0;
    }

    void OnBeforeSelectLevel(Creature* creature, uint8& level)
    {
        if (!s_enabled || !creature)
            return;
        Map* map = creature->FindMap();
        if (!map || !Ours(creature))
            return;
        uint8 scaled = 0;
        if (map->IsDungeon())
        {
            State st;
            if (!StateOf(map, st) || !st.level)
                return;
            int32 const offset = std::clamp<int32>(int32(level) - int32(DungeonLevel(map->GetId(), level)), -5, 3);
            scaled = uint8(std::clamp<int32>(int32(st.level) + offset, 1, 83));
            // scaled to you (not a Mythic+ key or a roguelike floor): only up - a creature above that keeps its own level,
            // as in the open world (nikocraft_scale.h)
            if (!st.keyLevel && scaled <= level)
            {
                std::unique_lock lock(s_scaleLock);
                s_scales.erase(creature->GetGUID());
                return;
            }
        }
        else
        {
            scaled = NikoCraftScale::WorldLevel(creature, level);
            if (!scaled)
            {
                // nobody scaling around it (Scale to Me turned off): its own level again
                std::unique_lock lock(s_scaleLock);
                s_scales.erase(creature->GetGUID());
                return;
            }
        }
        {
            std::unique_lock lock(s_scaleLock);
            Scale& s = s_scales[creature->GetGUID()];
            s = Scale();
            s.orig = level;
            s.level = scaled;
        }
        level = scaled;
    }

    void OnSelectLevel(Creature* creature)
    {
        if (!s_enabled || !creature)
            return;
        Map* map = creature->FindMap();
        if (!map || !Ours(creature))
            return;
        State st;
        bool const instance = map->IsDungeon() && StateOf(map, st);
        CreatureTemplate const* info = creature->GetCreatureTemplate();
        Scale s;
        {
            std::shared_lock lock(s_scaleLock);
            auto const it = s_scales.find(creature->GetGUID());
            if (it != s_scales.end())
                s = it->second;
            else if (instance)
                s.orig = s.level = creature->GetLevel();
            else
                return;                             // the open world, not scaled
        }
        // its spells: the new level's strength (the classic table's base damage, as the level cap does)
        float spell = 1.f;
        if (s.level != s.orig)
        {
            uint8 const exp = uint8(std::min<uint32>(info->expansion, MAX_EXPANSIONS - 1));
            CreatureBaseStats const* from = sObjectMgr->GetCreatureBaseStats(s.orig, info->unit_class);
            CreatureBaseStats const* to = sObjectMgr->GetCreatureBaseStats(s.level, info->unit_class);
            if (from && to && from->BaseDamage[exp] > 0.f)
                spell = std::clamp(to->BaseDamage[exp] / from->BaseDamage[exp], 0.05f, 40.f);
        }
        float health = 1.f, damage = 1.f;
        if (instance && st.keyLevel)
        {
            health = Compound(s_healthPerLevel, st.keyLevel);
            damage = Compound(s_damagePerLevel, st.keyLevel);
            bool const boss = IsBoss(creature);
            if ((st.affixes & AFFIX_FORTIFIED) && !boss)
            {
                health *= 1.2f;
                damage *= 1.3f;
            }
            if ((st.affixes & AFFIX_TYRANNICAL) && boss)
            {
                health *= 1.3f;
                damage *= 1.15f;
            }
        }
        if (health != 1.f)
        {
            uint32 const hp = std::max<uint32>(1, uint32(float(creature->GetCreateHealth()) * health));
            creature->SetCreateHealth(hp);
            creature->SetMaxHealth(hp);
            creature->SetHealth(hp);
            creature->SetModifierValue(UNIT_MOD_HEALTH, BASE_VALUE, float(hp));
        }
        if (damage != 1.f)
            for (uint8 att = BASE_ATTACK; att < MAX_ATTACK; ++att)
                for (uint8 range = MINDAMAGE; range <= MAXDAMAGE; ++range)
                    creature->SetBaseWeaponDamage(WeaponAttackType(att), WeaponDamageRange(range),
                        creature->GetWeaponDamageRange(WeaponAttackType(att), WeaponDamageRange(range)) * damage);
        {
            std::unique_lock lock(s_scaleLock);
            Scale& stored = s_scales[creature->GetGUID()];
            stored.orig = s.orig;
            stored.level = s.level;
            stored.spell = spell * damage;
            stored.extra = 1.f;
            stored.raged = false;
            stored.bolster = 0;
        }
        if (creature->IsInWorld())
            creature->UpdateAllStats();     // a respawn: what the stats show follows (a new creature gets it as it's made)
    }

    void OnRemove(Creature* creature)
    {
        if (!creature)
            return;
        std::unique_lock lock(s_scaleLock);
        s_scales.erase(creature->GetGUID());
    }

    float SpellScale(Unit const* caster)
    {
        Creature const* creature = caster ? caster->ToCreature() : nullptr;
        if (!creature || !s_enabled)
            return 1.f;
        std::shared_lock lock(s_scaleLock);
        auto const it = s_scales.find(creature->GetGUID());
        return it != s_scales.end() ? it->second.spell * it->second.extra : 1.f;
    }

    float LandScale(Unit const* caster, SpellInfo const* spellInfo)
    {
        // a spell with strength numbers was scaled as it was cast; a weapon's damage is the creature's own (scaled)
        if (NikoCraftLevels::CastScaled(spellInfo))
            return 1.f;
        return SpellScale(caster);
    }

    void OnMapUpdate(Map* map, uint32 diff)
    {
        if (!s_enabled || !map || !map->IsDungeon() || !map->GetInstanceId())
            return;
        State st;
        if (!StateOf(map, st) || !st.keyLevel || st.done)
            return;
        bool const timed = st.timeLimit != 0;      // a roguelike floor has none
        // the timer's warnings
        uint64 const now = Now();
        uint32 const elapsed = uint32(now > st.started ? now - st.started : 0) + st.deaths * s_deathPenalty;
        uint32 const left = elapsed < st.timeLimit ? st.timeLimit - elapsed : 0;
        static uint32 const marks[] = { 600, 300, 60, 0 };
        uint32 warned = st.warned;
        for (uint32 i = 0; i < 4; ++i)
            if (timed && left <= marks[i] && !(warned & (1u << i)))
            {
                warned |= 1u << i;
                if (st.warned != UINT32_MAX)
                    TellMap(map, marks[i] ? Acore::StringFormat("{} left.", Clock(left)) :
                        "Time's up - finish it for the loot; the keystone will go down a level.");
            }
        // the affixes' hazards, in a fight
        uint32 volcanic = st.volcanicIn, quake = st.quakeIn;
        bool const volc = (st.affixes & AFFIX_VOLCANIC) != 0, quak = (st.affixes & AFFIX_QUAKING) != 0;
        if (volc || quak)
        {
            std::vector<Unit*> party = PartyIn(map);
            std::vector<Unit*> fighting;
            for (Unit* u : party)
                if (u->IsInCombat())
                    fighting.push_back(u);
            if (volc)
            {
                volcanic = volcanic > diff ? volcanic - diff : 0;
                if (!volcanic)
                {
                    volcanic = VOLCANIC_EVERY;
                    for (uint32 n = 0; n < 2 && !fighting.empty(); ++n)
                    {
                        uint32 const pick = urand(0, uint32(fighting.size()) - 1);
                        Hazard(map, fighting[pick], NPC_PLUME, SPELL_PLUME, st.level, st.keyLevel);
                        fighting.erase(fighting.begin() + pick);
                    }
                }
            }
            if (quak)
            {
                quake = quake > diff ? quake - diff : 0;
                if (!quake)
                {
                    quake = QUAKE_EVERY;
                    for (Unit* u : party)
                        if (u->IsInCombat())
                            Hazard(map, u, NPC_QUAKE, SPELL_QUAKE, st.level, st.keyLevel);
                }
            }
        }
        std::unique_lock lock(s_stateLock);
        auto const it = s_states.find(map->GetInstanceId());
        if (it != s_states.end())
        {
            it->second.warned = warned == UINT32_MAX ? 0xF : warned;
            if (st.warned == UINT32_MAX)
            {
                // after a restart: the marks already passed count as given
                uint32 given = 0;
                for (uint32 i = 0; i < 4; ++i)
                    if (left <= marks[i])
                        given |= 1u << i;
                it->second.warned = given;
            }
            it->second.volcanicIn = volcanic;
            it->second.quakeIn = quake;
        }
    }

    void OnDamage(Unit* /*attacker*/, Unit* victim, uint32 damage)
    {
        Creature* creature = victim ? victim->ToCreature() : nullptr;
        if (!creature || !s_enabled || !creature->IsAlive() || !Ours(creature) || IsBoss(creature))
            return;
        Map* map = creature->FindMap();
        if (!map || !map->IsDungeon())
            return;
        State st;
        if (!StateOf(map, st) || !st.keyLevel || !(st.affixes & AFFIX_RAGING))
            return;
        if (creature->GetHealth() <= damage || (creature->GetHealth() - damage) * 100 >= uint64(creature->GetMaxHealth()) * 30)
            return;
        {
            std::unique_lock lock(s_scaleLock);
            Scale& s = s_scales[creature->GetGUID()];
            if (s.raged)
                return;
            s.raged = true;
            s.extra *= 1.5f;
        }
        for (uint8 att = BASE_ATTACK; att < MAX_ATTACK; ++att)
            for (uint8 range = MINDAMAGE; range <= MAXDAMAGE; ++range)
                creature->SetBaseWeaponDamage(WeaponAttackType(att), WeaponDamageRange(range),
                    creature->GetWeaponDamageRange(WeaponAttackType(att), WeaponDamageRange(range)) * 1.5f);
        creature->UpdateAllStats();
        creature->TextEmote("%s becomes enraged!");
    }

    void OnDeath(Unit* unit)
    {
        if (!unit || !s_enabled)
            return;
        Map* map = unit->FindMap();
        if (!map || !map->IsDungeon())
            return;
        State st;
        if (!StateOf(map, st) || !st.keyLevel || st.done)
            return;
        // one of the party: the clock loses its penalty (a roguelike floor has no clock)
        if (unit->IsPlayer() || (unit->IsNPCBot()))
        {
            if (!st.timeLimit)
                return;
            {
                std::unique_lock lock(s_stateLock);
                auto const it = s_states.find(map->GetInstanceId());
                if (it == s_states.end())
                    return;
                ++it->second.deaths;
                st = it->second;
            }
            SaveState(map->GetInstanceId(), st);
            if (s_deathPenalty)
                TellMap(map, Acore::StringFormat("{} died: -{} sec.", unit->GetName(), s_deathPenalty));
            SendHud(map);
            return;
        }
        Creature* dead = unit->ToCreature();
        if (!dead || !Ours(dead) || IsBoss(dead) || !(st.affixes & AFFIX_BOLSTERING))
            return;
        // Bolstering: the others around it grow
        std::list<Unit*> found;
        Acore::AnyUnitInObjectRangeCheck check(dead, 30.f);
        Acore::UnitListSearcher<Acore::AnyUnitInObjectRangeCheck> searcher(dead, found, check);
        Cell::VisitAllObjects(dead, searcher, 30.f);
        for (Unit* u : found)
        {
            Creature* other = u->ToCreature();
            if (!other || other == dead || !other->IsAlive() || !Ours(other) || IsBoss(other) || other->IsTrigger())
                continue;
            {
                std::unique_lock lock(s_scaleLock);
                Scale& s = s_scales[other->GetGUID()];
                ++s.bolster;
                s.extra *= 1.2f;
            }
            float const pct = other->GetHealthPct();
            uint32 const hp = uint32(float(other->GetCreateHealth()) * 1.2f);
            other->SetCreateHealth(hp);
            other->SetModifierValue(UNIT_MOD_HEALTH, BASE_VALUE, float(hp));
            for (uint8 att = BASE_ATTACK; att < MAX_ATTACK; ++att)
                for (uint8 range = MINDAMAGE; range <= MAXDAMAGE; ++range)
                    other->SetBaseWeaponDamage(WeaponAttackType(att), WeaponDamageRange(range),
                        other->GetWeaponDamageRange(WeaponAttackType(att), WeaponDamageRange(range)) * 1.2f);
            other->UpdateAllStats();
            other->SetHealth(std::max<uint32>(1, other->CountPctFromMaxHealth(int32(pct))));
        }
    }

    void OnEncounter(Map* map, Unit* source, uint32 dungeonCompleted)
    {
        if (!s_enabled || !map || !map->IsDungeon())
            return;
        Creature* boss = source ? source->ToCreature() : nullptr;
        State st;
        bool const has = StateOf(map, st);
        uint8 partyLevel = 1;
        ForPlayers(map, [&partyLevel](Player* p) { partyLevel = std::max(partyLevel, p->GetLevel()); });
        // a boss of a scaled or Mythic+ instance: one more item, of your level (made for it: the loot at your level)
        auto const bonus = [&](uint32 id) {
            uint32 const copy = id ? NikoCraftLoot::CopyFor(id, st.level ? st.level : partyLevel) : 0;
            return copy ? copy : id;
        };
        if (s_bonusLoot && boss && has && (st.level || st.keyLevel))
            AddLoot(boss, bonus(BonusItemFor(st.level ? st.level : partyLevel, 0)));
        if (!dungeonCompleted)
        {
            SendHud(map);                           // a boss down on the clock
            return;
        }

        if (has && st.keyLevel && !st.done && !st.timeLimit)
        {
            // a roguelike floor cleared: the boons
            {
                std::unique_lock lock(s_stateLock);
                auto const it = s_states.find(map->GetInstanceId());
                if (it != s_states.end())
                    it->second.done = true;
            }
            NikoCraftRoguelike::OnFloorCleared(map);
            return;
        }
        if (has && st.keyLevel && !st.done)
        {
            uint64 const now = Now();
            uint32 const elapsed = uint32(now > st.started ? now - st.started : 0) + st.deaths * s_deathPenalty;
            bool const inTime = elapsed <= st.timeLimit;
            int32 const change = !inTime ? -1 : elapsed * 10 <= st.timeLimit * 6 ? 3 : elapsed * 10 <= st.timeLimit * 8 ? 2 : 1;
            {
                std::unique_lock lock(s_stateLock);
                auto const it = s_states.find(map->GetInstanceId());
                if (it != s_states.end())
                {
                    it->second.done = true;
                    st = it->second;
                }
            }
            SaveState(map->GetInstanceId(), st);
            // the last boss's chest: more, and better with the level
            if (s_bonusLoot && boss)
                for (uint32 n = 0; n < 1 + st.keyLevel / 4u; ++n)
                    AddLoot(boss, bonus(BonusItemFor(st.level ? st.level : partyLevel, st.keyLevel)));
            TellMap(map, Acore::StringFormat("{} +{} done in {} of {} ({} deaths){}", DungeonName(st.map), uint32(st.keyLevel), Clock(elapsed),
                Clock(st.timeLimit), st.deaths, inTime ? Acore::StringFormat(" - in time: the keystone goes up {}!", change) : " - too late: the keystone goes down a level."));
            ForPlayers(map, [&](Player* p) {
                uint32 const guid = p->GetGUID().GetCounter();
                CharacterDatabase.Execute(Acore::StringFormat("INSERT INTO `nikocraft_mythic_runs` (`guid`, `map`, `level`, `time_ms`, `in_time`, "
                    "`deaths`, `affixes`, `finished`) VALUES ({}, {}, {}, {}, {}, {}, {}, {})", guid, st.map, uint32(st.keyLevel), elapsed * 1000,
                    inTime ? 1 : 0, st.deaths, st.affixes, now));
                if (inTime)
                {
                    std::lock_guard<std::mutex> guard(s_keyLock);
                    auto const key = std::make_tuple(guid, st.map, st.keyLevel);
                    auto const it = s_best.find(key);
                    if (it == s_best.end() || it->second > elapsed * 1000)
                        s_best[key] = elapsed * 1000;
                }
                // the keystone's holder gets it back, changed; anyone else without one gets one at the new level too (a raid's
                // keystone is a raid keystone)
                uint32 mapId = 0;
                uint8 level = 0;
                uint8 const next = uint8(std::clamp<int32>(int32(st.keyLevel) + change, 2, 40));
                if (map->IsRaid())
                {
                    if (guid == st.owner || !GetRaidKey(guid, mapId, level))
                        NewRaidKey(p, next, st.map);
                }
                else if (guid == st.owner || !GetKey(guid, mapId, level))
                    NewKey(p, next, st.map);
                // the season: a title for each score reached
                if (s_seasons && inTime)
                {
                    uint32 const score = SeasonScore(guid, SeasonOf(now));
                    for (SeasonReward const& r : SEASON_REWARDS)
                        if (score >= r.score)
                            if (CharTitlesEntry const* title = sCharTitlesStore.LookupEntry(r.title))
                                if (!p->HasTitle(title))
                                {
                                    p->SetTitle(title);
                                    Tell(p, Acore::StringFormat("Season score {}: the title {} is yours.", score, r.name));
                                }
                }
                // the results window (nikocraft_portal.h, message R)
                if (map->IsRaid())
                    GetRaidKey(guid, mapId, level);
                else
                    GetKey(guid, mapId, level);
                NikoCraftPortal::Send(p, Acore::StringFormat("R\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}", DungeonName(st.map), uint32(st.keyLevel),
                    elapsed, st.timeLimit, st.deaths, change, mapId ? DungeonName(mapId) : std::string(), uint32(level)));
            });
            return;
        }
        // a Heroic (or scaled) dungeon or raid done: a first keystone (a raid keystone for a raid) for anyone without one
        if (s_mythic && (TierOf(map) == Tier::Heroic || TierOf(map) == Tier::Scaled))
        {
            bool const raid = map->IsRaid();
            ForPlayers(map, [raid](Player* p) {
                uint32 mapId = 0;
                uint8 level = 0;
                if (raid ? !GetRaidKey(p->GetGUID().GetCounter(), mapId, level) : !GetKey(p->GetGUID().GetCounter(), mapId, level))
                    raid ? NewRaidKey(p, 2) : NewKey(p, 2);
            });
        }
    }

    void HandleCommand(ChatHandler* handler, Player* player, std::string const& sub, std::string const& arg1, std::string const& arg2)
    {
        uint32 const guid = player->GetGUID().GetCounter();
        uint32 keyMap = 0;
        uint8 keyLevel = 0;
        bool const hasKey = GetKey(guid, keyMap, keyLevel);
        Map* map = player->GetMap();

        if (sub.empty() || sub == "status")
        {
            handler->SendSysMessage(hasKey ? Acore::StringFormat("Your keystone: {} +{} (affixes this week: {}).", DungeonName(keyMap),
                uint32(keyLevel), AffixNames(WeeklyAffixes(keyLevel))) : std::string("You have no keystone - finish a Heroic dungeon to get one "
                "- choose Heroic or Scaled to you in the window at its portal)."));
            State st;
            if (StateOf(map, st))
            {
                if (st.keyLevel)
                {
                    uint64 const now = Now();
                    uint32 const elapsed = uint32(now > st.started ? now - st.started : 0) + st.deaths * s_deathPenalty;
                    handler->SendSysMessage(Acore::StringFormat("Here: Mythic+ {} - {}; {} of {} ({} deaths){}.", uint32(st.keyLevel),
                        AffixNames(st.affixes), Clock(elapsed), Clock(st.timeLimit), st.deaths, st.done ? ", finished" : ""));
                }
                else if (st.level)
                    handler->SendSysMessage(Acore::StringFormat("Here: scaled to level {}.", uint32(st.level)));
            }
            handler->SendSysMessage("Commands: .mythic start | abandon | best | affixes");
            return;
        }
        if (sub == "affixes")
        {
            for (uint32 level : { 2u, 4u, 7u, 10u })
                handler->SendSysMessage(Acore::StringFormat("+{} and up: {}", level, AffixNames(WeeklyAffixes(level))));
            return;
        }
        if (sub == "best")
        {
            std::vector<std::pair<std::tuple<uint32, uint32, uint8>, uint32>> mine;
            {
                std::lock_guard<std::mutex> guard(s_keyLock);
                for (auto const& entry : s_best)
                    if (std::get<0>(entry.first) == guid)
                        mine.push_back(entry);
            }
            if (mine.empty())
                handler->SendSysMessage("No Mythic+ finished in time yet.");
            for (auto const& [key, ms] : mine)
                handler->SendSysMessage(Acore::StringFormat("{} +{}: {}", DungeonName(std::get<1>(key)), uint32(std::get<2>(key)), Clock(ms / 1000)));
            return;
        }
        if (sub == "key")
        {
            if (handler->GetSession() && handler->GetSession()->GetSecurity() < SEC_GAMEMASTER)
            {
                handler->SendSysMessage("Only a game master sets keystones.");
                return;
            }
            uint32 const level = arg1.empty() ? 2 : uint32(std::strtoul(arg1.c_str(), nullptr, 10));
            uint32 const mapId = arg2.empty() ? 0 : uint32(std::strtoul(arg2.c_str(), nullptr, 10));
            if (mapId && s_dungeons.count(mapId))
            {
                SetKey(guid, mapId, uint8(std::clamp<uint32>(level, 2, 40)));
                handler->SendSysMessage(Acore::StringFormat("Keystone set: {} +{}.", DungeonName(mapId), std::clamp<uint32>(level, 2, 40)));
            }
            else if (!NewKey(player, uint8(std::clamp<uint32>(level, 2, 40))))
                handler->SendSysMessage("No dungeon fits a keystone for you.");
            return;
        }
        if (sub == "abandon")
        {
            State st;
            if (!StateOf(map, st) || !st.keyLevel || st.done)
            {
                handler->SendSysMessage("No Mythic+ under way here.");
                return;
            }
            {
                std::unique_lock lock(s_stateLock);
                auto const it = s_states.find(map->GetInstanceId());
                if (it != s_states.end())
                {
                    it->second.done = true;
                    st = it->second;
                }
            }
            SaveState(map->GetInstanceId(), st);
            if (Player* owner = ObjectAccessor::FindPlayerByLowGUID(st.owner))
                NewKey(owner, uint8(std::max<int32>(2, int32(st.keyLevel) - 1)));
            TellMap(map, "The Mythic+ was abandoned; the keystone went down a level.");
            return;
        }
        if (sub == "start")
        {
            if (!s_mythic)
            {
                handler->SendSysMessage("Mythic+ is off (NikoCraft.Mythic.Enable).");
                return;
            }
            if (!hasKey)
            {
                handler->SendSysMessage("You have no keystone.");
                return;
            }
            if (!map || map->GetId() != keyMap || !map->IsDungeon())
            {
                handler->SendSysMessage(Acore::StringFormat("Your keystone is for {}: start it inside.", DungeonName(keyMap)));
                return;
            }
            Tier const tier = TierOf(map);
            if (tier == Tier::Mythic)
            {
                handler->SendSysMessage("A Mythic+ is under way here already.");
                return;
            }
            InstanceScript const* script = map->ToInstanceMap() ? map->ToInstanceMap()->GetInstanceScript() : nullptr;
            if (script && script->GetCompletedEncounterMask())
            {
                handler->SendSysMessage("A boss is down here already - a keystone needs a fresh instance (reset it).");
                return;
            }
            StartMythic(map, player, keyLevel);
            return;
        }
        handler->SendSysMessage("Commands: .mythic [status] | start | abandon | best | affixes");
    }

    bool ScaleOf(Creature const* creature, uint8& orig, uint8& level)
    {
        if (!creature)
            return false;
        std::shared_lock lock(s_scaleLock);
        auto const it = s_scales.find(creature->GetGUID());
        if (it == s_scales.end())
            return false;
        orig = it->second.orig;
        level = it->second.level;
        return true;
    }

    bool Scalable(Creature const* creature)
    {
        return Ours(creature);
    }

    void Remake(Creature* creature)
    {
        if (!creature || !creature->IsAlive())
            return;
        float const pct = creature->GetHealthPct();
        creature->SelectLevel(true);
        creature->UpdateAllStats();
        creature->SetHealth(std::max<uint32>(1, creature->CountPctFromMaxHealth(int32(std::lround(pct)))));
    }

    void InfoFor(Player* player, uint32 mapId, PortalInfo& out)
    {
        out = PortalInfo();
        MapEntry const* entry = sMapStore.LookupEntry(mapId);
        out.name = DungeonName(mapId);
        out.raid = entry && entry->IsRaid();
        auto const it = s_dungeons.find(mapId);
        if (it != s_dungeons.end())
        {
            out.levelMin = UINT32_MAX;
            for (auto const& range : it->second.ranges)
                out.levelMin = std::min(out.levelMin, range.first);
            out.levelMax = it->second.top;
            out.heroic = it->second.heroic;
            out.heroicLevel = it->second.heroicLevel;
        }
        else
        {
            DungeonProgressionRequirements const* ar = sObjectMgr->GetAccessRequirement(mapId, Difficulty(0));
            out.levelMin = out.levelMax = ar ? ar->levelMin : 0;
            out.heroic = out.raid ? ((GetMapDifficultyData(mapId, RAID_DIFFICULTY_10MAN_HEROIC) && mapId != 533) || GetMapDifficultyData(mapId, RAID_DIFFICULTY_25MAN_HEROIC))
                                  : GetMapDifficultyData(mapId, DUNGEON_DIFFICULTY_HEROIC) != nullptr;
        }
        out.levelMin = NikoCraftLevels::Requirement(out.levelMin == UINT32_MAX ? 0 : out.levelMin);
        out.levelMax = NikoCraftLevels::Requirement(out.levelMax);
        if (out.raid && GetMapDifficultyData(mapId, RAID_DIFFICULTY_25MAN_NORMAL) && GetMapDifficultyData(mapId, RAID_DIFFICULTY_10MAN_NORMAL))
            out.sizes = "10,25";
        uint8 level = player->GetLevel();
        if (Group const* group = player->GetGroup())
            for (GroupReference const* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player const* member = ref->GetSource())
                    level = std::max(level, member->GetLevel());
        out.scaledLevel = level;
        uint8 keyLevel = 0;
        uint32 const guid = player->GetGUID().GetCounter();
        if (s_mythic && KeyFor(guid, mapId, keyLevel))
        {
            out.keyLevel = keyLevel;
            out.affixes = AffixNames(WeeklyAffixes(keyLevel));
            std::lock_guard<std::mutex> guard(s_keyLock);
            auto const best = s_best.find(std::make_tuple(guid, mapId, keyLevel));
            out.bestMs = best != s_best.end() ? best->second : 0;
        }
        std::vector<uint32> const floors = ScaledDungeons();
        out.rogue = std::find(floors.begin(), floors.end(), mapId) != floors.end();
    }

    void SendPanels(Player* player)
    {
        if (!player)
            return;
        Map* map = player->GetMap();
        State st;
        if (map && StateOf(map, st) && st.keyLevel && st.timeLimit && !st.done)
            NikoCraftPortal::Send(player, HudLine(map, st));
        else
            NikoCraftPortal::Send(player, "H");
    }

    std::vector<uint32> ScaledDungeons()
    {
        std::vector<uint32> out;
        for (auto const& [mapId, d] : s_dungeons)
            if (d.lfgEntries == 1 && !d.heroic && !d.raid && sObjectMgr->GetMapEntranceTrigger(mapId))
                out.push_back(mapId);
        std::sort(out.begin(), out.end());
        return out;
    }

    std::string NameOf(uint32 mapId)
    {
        return DungeonName(mapId);
    }

    uint32 SeasonNow()
    {
        return SeasonOf(Now());
    }

    std::string SeasonName(uint32 season)
    {
        static char const* const names[] = { "Winter", "Spring", "Summer", "Autumn" };
        return Acore::StringFormat("{} {}", names[season % 4], season / 4);
    }

    uint32 SeasonScore(uint32 guid, uint32 season)
    {
        uint32 score = 0;
        if (QueryResult result = CharacterDatabase.Query(Acore::StringFormat("SELECT `map`, MAX(`level`) FROM `nikocraft_mythic_runs` WHERE `guid` = {} "
            "AND `in_time` = 1 AND (YEAR(FROM_UNIXTIME(`finished`)) * 4 + QUARTER(FROM_UNIXTIME(`finished`)) - 1) = {} GROUP BY `map`", guid, season)))
        {
            do
            {
                Field* f = result->Fetch();
                MapEntry const* entry = sMapStore.LookupEntry(f[0].Get<uint32>());
                score += uint32(f[1].Get<uint32>()) * (entry && entry->IsRaid() ? 15 : 10);
            } while (result->NextRow());
        }
        return score;
    }

    void SendLeaderboard(Player* player)
    {
        if (!player)
            return;
        uint32 const season = SeasonNow();
        std::string const inSeason = Acore::StringFormat("`in_time` = 1 AND (YEAR(FROM_UNIXTIME(`finished`)) * 4 + QUARTER(FROM_UNIXTIME(`finished`)) - 1) = {}",
            season);
        auto const nameOf = [](uint32 guid) {
            std::string name;
            if (!sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(guid), name))
                name = "?";
            return name;
        };
        // every character's score this season (each place's best key)
        std::map<uint32, uint32> scores;
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `map`, MAX(`level`) FROM `nikocraft_mythic_runs` WHERE " + inSeason +
            " GROUP BY `guid`, `map`"))
        {
            do
            {
                Field* f = result->Fetch();
                MapEntry const* entry = sMapStore.LookupEntry(f[1].Get<uint32>());
                scores[f[0].Get<uint32>()] += uint32(f[2].Get<uint32>()) * (entry && entry->IsRaid() ? 15 : 10);
            } while (result->NextRow());
        }
        std::vector<std::pair<uint32, uint32>> ranked(scores.begin(), scores.end());
        std::sort(ranked.begin(), ranked.end(), [](auto const& a, auto const& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
        uint32 const me = player->GetGUID().GetCounter();
        uint32 myScore = 0, myRank = 0;
        for (uint32 i = 0; i < ranked.size(); ++i)
            if (ranked[i].first == me)
            {
                myScore = ranked[i].second;
                myRank = i + 1;
            }
        NikoCraftPortal::Send(player, Acore::StringFormat("Lh\t{}\t{}\t{}", SeasonName(season), myScore, myRank));
        for (uint32 i = 0; i < ranked.size() && i < 10; ++i)
            NikoCraftPortal::Send(player, Acore::StringFormat("Ls\t{}\t{}\t{}", i + 1, nameOf(ranked[i].first), ranked[i].second));
        // each place's best run this season: the highest key, the quickest at it
        if (QueryResult result = CharacterDatabase.Query("SELECT `map`, `level`, `time_ms`, `guid` FROM `nikocraft_mythic_runs` WHERE " + inSeason +
            " ORDER BY `map`, `level` DESC, `time_ms` ASC"))
        {
            uint32 last = UINT32_MAX;
            do
            {
                Field* f = result->Fetch();
                uint32 const mapId = f[0].Get<uint32>();
                if (mapId == last)
                    continue;
                last = mapId;
                NikoCraftPortal::Send(player, Acore::StringFormat("Ld\t{}\t{}\t{}\t{}", DungeonName(mapId), uint32(f[1].Get<uint32>()),
                    f[2].Get<uint32>() / 1000, nameOf(f[3].Get<uint32>())));
            } while (result->NextRow());
        }
        // your keystones
        uint32 keyMap = 0, raidMap = 0;
        uint8 keyLevel = 0, raidLevel = 0;
        GetKey(me, keyMap, keyLevel);
        GetRaidKey(me, raidMap, raidLevel);
        NikoCraftPortal::Send(player, Acore::StringFormat("Le\t{}\t{}\t{}\t{}", keyMap ? DungeonName(keyMap) : std::string(), uint32(keyLevel),
            raidMap ? DungeonName(raidMap) : std::string(), uint32(raidLevel)));
    }

    uint32 BestTime(Player const* player, uint32 mapId, uint8 level)
    {
        if (!player)
            return 0;
        std::lock_guard<std::mutex> guard(s_keyLock);
        auto const it = s_best.find({ player->GetGUID().GetCounter(), mapId, level });
        return it != s_best.end() ? it->second : 0;
    }

    uint32 BonusItemFor(uint8 level, uint32 keyLevel)
    {
        // a dungeon item of your level: a rare (an uncommon low down, where few rares are)
        auto const dungeonItem = [level]() {
            uint32 const id = PickPool([level](PoolItem const& i) { return i.quality == ITEM_QUALITY_RARE && i.required <= level && i.required + 4 >= level; });
            return id ? id : PickPool([level](PoolItem const& i) { return i.quality == ITEM_QUALITY_UNCOMMON && i.required <= level && i.required + 4 >= level; });
        };
        // a raid epic of a tier (by item level: the old world's raids, Outland's, Northrend's - all at the cap's strength)
        auto const epic = [level](uint32 low, uint32 high) {
            return PickPool([=](PoolItem const& i) { return i.quality == ITEM_QUALITY_EPIC && i.required <= level && i.itemLevel >= low && i.itemLevel <= high; });
        };
        if (keyLevel < 5)
            return dungeonItem();
        uint32 id = 0;
        if (keyLevel < 8)
            id = roll_chance_i(30) ? epic(60, 79) : 0;
        else if (keyLevel < 11)
            id = roll_chance_i(50) ? epic(60, 79) : epic(80, 99);
        else if (keyLevel < 15)
            id = roll_chance_i(50) ? epic(80, 99) : epic(100, 170);
        else
            id = roll_chance_i(50) ? epic(100, 170) : epic(171, 300);
        return id ? id : dungeonItem();
    }
}
