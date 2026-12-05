/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Personalities and bond for NPCBots - see nikocraft_bot_bond.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_bot_bond.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Field.h"
#include "GameTime.h"
#include "Log.h"
#include "QueryResult.h"
#include "Random.h"
#include "StringFormat.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <mutex>
#include <unordered_map>

namespace NikoCraftBond
{
    static bool _personalityEnabled = true;
    static bool _bondEnabled = true;

    void LoadConfig()
    {
        _personalityEnabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Personality.Enable", true);
        _bondEnabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Bond.Enable", true);
    }

    bool PersonalityEnabled() { return _personalityEnabled; }
    bool BondEnabled() { return _bondEnabled; }

    // ---- names ---------------------------------------------------------------------------------

    static char const* const TalkNames[MAX_TALK] = { "quiet", "normal", "chatty" };
    static char const* const CourageNames[MAX_COURAGE] = { "cautious", "steady", "brave" };
    static char const* const MoodNames[MAX_MOOD] = { "cheerful", "easygoing", "grumpy" };
    static char const* const QuirkNames[MAX_QUIRK] = {
        "joker", "foodie", "loremaster", "competitor", "superstitious",
        "explorer", "penny-pincher", "gear-lover", "night owl", "poet"
    };
    static char const* const BondLevelNames[BOND_LEVEL_COUNT] = { "Acquaintance", "Companion", "Friend", "Close Friend", "Sworn Ally" };
    static float const BondLevelScores[BOND_LEVEL_COUNT] = { 0.f, 50.f, 200.f, 500.f, 1000.f };

    char const* TalkName(uint8 v) { return v < MAX_TALK ? TalkNames[v] : "normal"; }
    char const* CourageName(uint8 v) { return v < MAX_COURAGE ? CourageNames[v] : "steady"; }
    char const* MoodName(uint8 v) { return v < MAX_MOOD ? MoodNames[v] : "easygoing"; }
    char const* QuirkName(uint8 v) { return v < MAX_QUIRK ? QuirkNames[v] : "joker"; }
    char const* BondLevelName(uint8 level) { return BondLevelNames[std::min<uint8>(level, BOND_LEVEL_COUNT - 1)]; }

    template <std::size_t N>
    static bool FindName(std::string value, char const* const (&names)[N], uint8& out)
    {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        for (std::size_t i = 0; i < N; ++i)
        {
            std::string name = names[i];
            if (value == name || (name.find(' ') != std::string::npos && value == std::string(name).replace(name.find(' '), 1, "_")))
            {
                out = uint8(i);
                return true;
            }
        }
        return false;
    }

    bool ParsePersonality(std::string const& talk, std::string const& courage, std::string const& mood, std::string const& quirk, Personality& out)
    {
        return FindName(talk, TalkNames, out.talk) && FindName(courage, CourageNames, out.courage) &&
            FindName(mood, MoodNames, out.mood) && FindName(quirk, QuirkNames, out.quirk);
    }

    // ---- personality -----------------------------------------------------------------------------

    static uint32 Pack(Personality const& p) { return uint32(p.talk) | (uint32(p.courage) << 2) | (uint32(p.mood) << 4) | (uint32(p.quirk) << 6); }

    static Personality Unpack(uint32 v)
    {
        Personality p;
        p.talk = std::min<uint8>(uint8(v & 3), MAX_TALK - 1);
        p.courage = std::min<uint8>(uint8((v >> 2) & 3), MAX_COURAGE - 1);
        p.mood = std::min<uint8>(uint8((v >> 4) & 3), MAX_MOOD - 1);
        p.quirk = std::min<uint8>(uint8((v >> 6) & 31), MAX_QUIRK - 1);
        return p;
    }

    static uint8 Weighted(uint32 roll, uint32 a, uint32 b) // roll 0..99: < a -> 0, < a+b -> 1, else 2
    {
        return roll < a ? 0 : roll < a + b ? 1 : 2;
    }

    static Personality FromSeed(uint32 h)
    {
        Personality p;
        p.talk = Weighted(h % 100, 25, 50);
        p.courage = Weighted((h >> 7) % 100, 25, 50);
        p.mood = Weighted((h >> 14) % 100, 35, 40);
        p.quirk = uint8((h >> 21) % MAX_QUIRK);
        return p;
    }

    static Personality Derived(uint32 entry)
    {
        uint32 h = entry * 2654435761u ^ 0x5bd1e995u;
        h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
        return FromSeed(h);
    }

    Personality RandomPersonality()
    {
        return FromSeed(urand(0, 0xFFFFFFFE));
    }

    // ---- storage ---------------------------------------------------------------------------------

    static std::mutex _lock;
    static std::unordered_map<uint32, BondData> _bonds;

    Personality GetPersonality(uint32 entry)
    {
        {
            std::lock_guard<std::mutex> lock(_lock);
            auto it = _bonds.find(entry);
            if (it != _bonds.end() && it->second.personality)
                return Unpack(it->second.personality - 1);
        }
        return Derived(entry);
    }

    void SetPersonality(uint32 entry, Personality const& personality)
    {
        std::lock_guard<std::mutex> lock(_lock);
        BondData& bond = _bonds[entry];
        bond.personality = Pack(personality) + 1;
        bond.dirty = true;
    }

    void ResetPersonality(uint32 entry)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _bonds.find(entry);
        if (it != _bonds.end() && it->second.personality)
        {
            it->second.personality = 0;
            it->second.dirty = true;
        }
    }

    void LoadBonds()
    {
        std::lock_guard<std::mutex> lock(_lock);
        _bonds.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT entry, owner, personality, first_hired, seconds, kills, bosses, levels, quests, "
            "deaths, owner_deaths, bg_wins, arena_wins, pvp_kills, first_boss, last_boss FROM nikocraft_npcbot_bond"))
        {
            do
            {
                Field* f = result->Fetch();
                BondData& bond = _bonds[f[0].Get<uint32>()];
                bond.owner = f[1].Get<uint32>();
                bond.personality = f[2].Get<uint32>();
                bond.firstHired = f[3].Get<uint32>();
                for (uint8 i = 0; i < MAX_BOND_STATS; ++i)
                    bond.stats[i] = f[4 + i].Get<uint32>();
                bond.firstBoss = f[4 + MAX_BOND_STATS].Get<std::string>();
                bond.lastBoss = f[5 + MAX_BOND_STATS].Get<std::string>();
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft bond: {} bots with a history or personality (personality: {}, bond: {})",
            _bonds.size(), _personalityEnabled ? "on" : "off", _bondEnabled ? "on" : "off");
    }

    void FlushBonds(bool synchronous)
    {
        std::lock_guard<std::mutex> lock(_lock);
        for (auto& [entry, bond] : _bonds)
        {
            if (!bond.dirty)
                continue;
            bond.dirty = false;
            std::string first = bond.firstBoss, last = bond.lastBoss;
            CharacterDatabase.EscapeString(first);
            CharacterDatabase.EscapeString(last);
            uint32 const* s = bond.stats;
            std::string const sql = Acore::StringFormat("REPLACE INTO nikocraft_npcbot_bond (entry, owner, personality, first_hired, seconds, kills, bosses, "
                "levels, quests, deaths, owner_deaths, bg_wins, arena_wins, pvp_kills, first_boss, last_boss) "
                "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, '{}', '{}')",
                entry, bond.owner, bond.personality, bond.firstHired, s[STAT_SECONDS], s[STAT_KILLS], s[STAT_BOSSES], s[STAT_LEVELS],
                s[STAT_QUESTS], s[STAT_DEATHS], s[STAT_OWNER_DEATHS], s[STAT_BG_WINS], s[STAT_ARENA_WINS], s[STAT_PVP_KILLS], first, last);
            if (synchronous)
                CharacterDatabase.DirectExecute(sql);
            else
                CharacterDatabase.Execute(sql);
        }
    }

    bool GetBond(uint32 entry, BondData& out)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _bonds.find(entry);
        if (it == _bonds.end() || !it->second.owner)
            return false;
        out = it->second;
        return true;
    }

    static void StartBond(BondData& bond, uint32 ownerGuidLow)
    {
        bond.owner = ownerGuidLow;
        bond.firstHired = uint32(GameTime::GetGameTime().count());
        std::fill(std::begin(bond.stats), std::end(bond.stats), 0u);
        bond.firstBoss.clear();
        bond.lastBoss.clear();
        bond.dirty = true;
    }

    void OnHired(uint32 entry, uint32 ownerGuidLow)
    {
        if (!_bondEnabled || !ownerGuidLow)
            return;
        std::lock_guard<std::mutex> lock(_lock);
        BondData& bond = _bonds[entry];
        if (bond.owner != ownerGuidLow)
            StartBond(bond, ownerGuidLow);
    }

    float BondScore(BondData const& bond)
    {
        uint32 const* s = bond.stats;
        return float(s[STAT_SECONDS]) / 600.f + float(s[STAT_LEVELS]) * 3.f + float(s[STAT_BOSSES]) * 2.f +
            float(s[STAT_QUESTS]) * 0.5f + float(s[STAT_BG_WINS] + s[STAT_ARENA_WINS]) * 2.f +
            float(s[STAT_KILLS]) / 50.f + float(s[STAT_PVP_KILLS]) * 0.2f;
    }

    uint8 BondLevel(BondData const& bond)
    {
        float const score = BondScore(bond);
        uint8 level = 0;
        for (uint8 i = 0; i < BOND_LEVEL_COUNT; ++i)
            if (score >= BondLevelScores[i])
                level = i;
        return level;
    }

    float SkillExperienceBonus(uint32 entry)
    {
        if (!_bondEnabled)
            return 1.f;
        BondData bond;
        if (!GetBond(entry, bond))
            return 1.f;
        return 1.f + 0.05f * float(BondLevel(bond));
    }

    static std::vector<uint32> const& Thresholds(Stat stat)
    {
        static std::array<std::vector<uint32>, MAX_BOND_STATS> const table = { {
            { 1, 5, 10, 24, 50, 100, 250 },               // seconds (checked in hours)
            { 100, 500, 1000, 2500, 5000, 10000, 25000 }, // kills
            { 1, 10, 25, 50, 100, 250, 500 },             // bosses
            { 5, 10, 20, 40, 60, 79 },                    // levels
            { 10, 50, 100, 250, 500, 1000 },              // quests
            {},                                           // deaths
            {},                                           // owner deaths
            { 1, 10, 25, 50, 100 },                       // bg wins
            { 1, 10, 25, 50, 100 },                       // arena wins
            {}                                            // pvp kills
        } };
        return table[stat];
    }

    static uint8 MilestoneFor(Stat stat)
    {
        switch (stat)
        {
            case STAT_SECONDS:    return MILESTONE_HOURS;
            case STAT_KILLS:      return MILESTONE_KILLS;
            case STAT_BOSSES:     return MILESTONE_BOSSES;
            case STAT_LEVELS:     return MILESTONE_LEVELS;
            case STAT_QUESTS:     return MILESTONE_QUESTS;
            case STAT_BG_WINS:    return MILESTONE_BG_WINS;
            case STAT_ARENA_WINS: return MILESTONE_ARENA_WINS;
            default:              return 0;
        }
    }

    std::vector<Milestone> AddStat(uint32 entry, uint32 ownerGuidLow, Stat stat, uint32 amount, std::string const* bossName)
    {
        std::vector<Milestone> milestones;
        if (!_bondEnabled || !ownerGuidLow || stat >= MAX_BOND_STATS || !amount)
            return milestones;

        std::lock_guard<std::mutex> lock(_lock);
        BondData& bond = _bonds[entry];
        if (bond.owner != ownerGuidLow)
            StartBond(bond, ownerGuidLow); // hired before bonds existed, or by another character

        uint8 const levelBefore = BondLevel(bond);
        uint32 const before = bond.stats[stat];
        bond.stats[stat] = uint32(std::min<uint64>(uint64(before) + amount, 0xFFFFFFFFull));
        uint32 const after = bond.stats[stat];
        if (bossName && !bossName->empty())
        {
            if (bond.firstBoss.empty())
                bond.firstBoss = bossName->substr(0, 100);
            bond.lastBoss = bossName->substr(0, 100);
        }
        bond.dirty = true;

        if (uint8 const kind = MilestoneFor(stat))
        {
            uint32 const b = stat == STAT_SECONDS ? before / 3600 : before;
            uint32 const a = stat == STAT_SECONDS ? after / 3600 : after;
            for (uint32 threshold : Thresholds(stat))
                if (b < threshold && a >= threshold)
                    milestones.push_back({ kind, threshold });
        }

        uint8 const levelAfter = BondLevel(bond);
        if (levelAfter > levelBefore)
            milestones.push_back({ MILESTONE_BOND_LEVEL, levelAfter });

        return milestones;
    }
}
