/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Perk points - see nikocraft_perks.h and docs/CLASSLESS.md in the repack.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_perks.h"
#include "nikocraft_treasure.h"
#include "nikocraft_classless.h"
#include "AchievementMgr.h"
#include "DBCStores.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "Player.h"
#include "StringFormat.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <atomic>
#include <cstdlib>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace
{
    std::string const PREFIX = "NCPerks\t";
    constexpr uint8 MAX_RANK = 5;
    constexpr uint32 COST[MAX_RANK] = { 25, 50, 100, 200, 400 };   // of rank 1 .. 5
    constexpr uint8 LEVEL[MAX_RANK] = { 1, 10, 20, 40, 60 };        // to take rank 1 .. 5
    // a perk goes on past its ranks: every rank after the fifth costs what the fifth does and needs its level. A
    // rank is saved in a byte
    constexpr uint8 TOP_RANK = 255;

    // the cost of a rank (1, 2, ...) and the level it needs
    uint32 CostOf(uint8 rank)
    {
        return COST[std::min<uint8>(rank, MAX_RANK) - 1];
    }

    uint8 LevelOf(uint8 rank)
    {
        return LEVEL[std::min<uint8>(rank, MAX_RANK) - 1];
    }

    // the percentages that would break the game at 100 or more (crowd control gone, no threat): where they stop
    constexpr int32 WILLPOWER_CAP = 75;
    constexpr int32 DISCRETION_CAP = 90;
    constexpr int32 ROAD_CAP = 100;     // speed, falls, flights, durability

    enum class Effect : uint8
    {
        Stat,           // arg: Stats, step: points
        Willpower,      // step: percent shorter crowd control
        Skill,          // skills: the skills, step: skill points
        OffhandPct,     // step: percent off-hand damage
        ArmorPct,       // step: percent armor
        BlockValue,     // step: shield block value
        ResistAll,      // step: every magic resistance
        HealthPct,      // step: percent health
        ManaPct,        // step: percent mana
        Speed,          // step: percent faster running, swimming, flying
        FallDamage,     // step: percent less fall damage
        FlightCost,     // step: percent cheaper flights
        Durability,     // step: percent slower durability loss
        ThreatUp,       // step: percent more threat
        ThreatDown,     // step: percent less threat
        SpellFromAttack,    // step: percent of the attack power as spell power
        AttackFromIntellect, // step: percent of the intellect as attack power
        Encumbrance,        // read elsewhere (nikocraft_classless.cpp: encumbrance) - the ranks alone
        VigorRegen,         // step: percent faster Vigor (nikocraft_vigor.cpp)
        VigorCost,          // step: percent cheaper Vigor costs
        VigorRhythm,        // step: Vigor back for a melee ability landed; a tenth of the regen each, right after spending
    };

    struct PerkDef
    {
        uint32 id;
        char const* category;
        char const* name;
        uint8 ranks;
        Effect effect;
        int32 step;
        char const* text;                 // {v}: the effect at a rank
        uint32 arg = 0;
        std::vector<uint32> skills = {};
        uint8 cap = 0;          // the most ranks it takes (0: it goes on past its ranks)
        uint8 divisor = 1;      // {v} is step x rank / divisor (12.5 a rank: step 25, divisor 2)
    };

    std::vector<PerkDef> const PERKS = {
        { 1, "Attributes", "Strength", 5, Effect::Stat, 6, "+{v} Strength", STAT_STRENGTH },
        { 2, "Attributes", "Agility", 5, Effect::Stat, 6, "+{v} Agility", STAT_AGILITY },
        { 3, "Attributes", "Stamina", 5, Effect::Stat, 6, "+{v} Stamina", STAT_STAMINA },
        { 4, "Attributes", "Intellect", 5, Effect::Stat, 6, "+{v} Intellect", STAT_INTELLECT },
        { 5, "Attributes", "Spirit", 5, Effect::Stat, 6, "+{v} Spirit", STAT_SPIRIT },
        { 6, "Attributes", "Willpower", 5, Effect::Willpower, 4, "Stuns, fears, roots and other crowd control on you last {v}% shorter" },
        { 10, "Weapons", "Swords", 5, Effect::Skill, 3, "+{v} One- and Two-Handed Swords skill", 0, { 43, 55 } },
        { 11, "Weapons", "Axes", 5, Effect::Skill, 3, "+{v} One- and Two-Handed Axes skill", 0, { 44, 172 } },
        { 12, "Weapons", "Maces", 5, Effect::Skill, 3, "+{v} One- and Two-Handed Maces skill", 0, { 54, 160 } },
        { 13, "Weapons", "Daggers", 5, Effect::Skill, 3, "+{v} Daggers skill", 0, { 173 } },
        { 14, "Weapons", "Fist Weapons", 5, Effect::Skill, 3, "+{v} Fist Weapons and Unarmed skill", 0, { 473, 162 } },
        { 15, "Weapons", "Polearms", 5, Effect::Skill, 3, "+{v} Polearms skill", 0, { 229 } },
        { 16, "Weapons", "Staves", 5, Effect::Skill, 3, "+{v} Staves skill", 0, { 136 } },
        { 17, "Weapons", "Bows", 5, Effect::Skill, 3, "+{v} Bows skill", 0, { 45 } },
        { 18, "Weapons", "Guns", 5, Effect::Skill, 3, "+{v} Guns skill", 0, { 46 } },
        { 19, "Weapons", "Crossbows", 5, Effect::Skill, 3, "+{v} Crossbows skill", 0, { 226 } },
        { 20, "Weapons", "Thrown", 5, Effect::Skill, 3, "+{v} Thrown skill", 0, { 176 } },
        { 21, "Weapons", "Wands", 5, Effect::Skill, 3, "+{v} Wands skill", 0, { 228 } },
        { 22, "Weapons", "Dual Wield Mastery", 3, Effect::OffhandPct, 5, "+{v}% off-hand damage" },
        { 30, "Defense", "Defense", 5, Effect::Skill, 3, "+{v} Defense skill", 0, { 95 } },
        { 31, "Defense", "Armor Mastery", 5, Effect::ArmorPct, 2, "+{v}% armor" },
        { 32, "Defense", "Shield Mastery", 5, Effect::BlockValue, 10, "+{v} shield block value" },
        { 33, "Defense", "Warding", 5, Effect::ResistAll, 5, "+{v} to every resistance" },
        { 34, "Defense", "Vitality", 5, Effect::HealthPct, 2, "+{v}% health" },
        { 35, "Defense", "Menace", 5, Effect::ThreatUp, 10, "You cause {v}% more threat" },
        { 36, "Defense", "Discretion", 5, Effect::ThreatDown, 6, "You cause {v}% less threat" },
        { 37, "Defense", "Armored Casting", 8, Effect::Encumbrance, 25,
            "Your armor slows your Arcane, Fire, Frost and Shadow spells and raises their mana cost {v}% less", 0, {}, 8, 2 },
        { 38, "Defense", "Armored Sneaking", 8, Effect::Encumbrance, 25,
            "Stealth and Prowl in mail and plate; your armor slows your energy and gives you away while sneaking {v}% less", 0, {}, 8, 2 },
        { 40, "Resources", "Deep Wells", 5, Effect::ManaPct, 3, "+{v}% mana" },
        { 41, "Resources", "Battlemage", 5, Effect::SpellFromAttack, 4, "Spell power and healing: +{v}% of your attack power" },
        { 42, "Resources", "Spellblade", 5, Effect::AttackFromIntellect, 10, "Attack power: +{v}% of your Intellect" },
        { 43, "Resources", "Second Wind", 5, Effect::VigorRegen, 10, "Your Vigor comes back {v}% faster" },
        { 44, "Resources", "Light Strikes", 5, Effect::VigorCost, 6, "Your punches and other Vigor costs are {v}% lower" },
        { 45, "Resources", "Battle Rhythm", 5, Effect::VigorRhythm, 2,
            "Each melee ability you land gives back {v} Vigor, and Vigor keeps coming back right after you spend it (a tenth of its pace a point)" },
        { 50, "Professions", "Gatherer", 5, Effect::Skill, 5, "+{v} Herbalism, Mining and Skinning", 0, { 182, 186, 393 } },
        { 51, "Professions", "Craftsman", 5, Effect::Skill, 5, "+{v} to every crafting profession", 0, { 171, 164, 333, 202, 773, 755, 165, 197 } },
        { 52, "Professions", "Angler", 5, Effect::Skill, 5, "+{v} Fishing", 0, { 356 } },
        { 53, "Professions", "Camp Skills", 5, Effect::Skill, 5, "+{v} Cooking and First Aid", 0, { 185, 129 } },
        { 60, "Life", "Pathfinder", 5, Effect::Speed, 2, "You run, swim and fly {v}% faster, and sprinting drains your Vigor slower" },
        { 61, "Life", "Featherfall", 5, Effect::FallDamage, 10, "Falls hurt {v}% less" },
        { 62, "Life", "Frugal Flyer", 5, Effect::FlightCost, 10, "Flights cost {v}% less" },
        { 63, "Life", "Durable", 5, Effect::Durability, 10, "Your gear wears out {v}% slower" },
    };

    PerkDef const* Find(uint32 id)
    {
        for (PerkDef const& p : PERKS)
            if (p.id == id)
                return &p;
        return nullptr;
    }

    std::string Text(PerkDef const& p, uint8 rank)
    {
        std::string t = p.text;
        std::size_t const at = t.find("{v}");
        if (at != std::string::npos)
        {
            int32 const value = p.step * rank;
            uint8 const div = std::max<uint8>(1, p.divisor);
            std::string shown = std::to_string(value / div);
            if (value % div)
                shown += "." + std::to_string((value % div) * 10 / div);
            t.replace(at, 3, shown);
        }
        return t;
    }

    uint32 CostUpTo(uint8 rank)
    {
        uint32 cost = 0;
        for (uint8 r = 1; r <= rank && r; ++r)
            cost += CostOf(r);
        return cost;
    }

    struct State
    {
        std::map<uint32, uint8> ranks;           // perk -> rank
        std::map<uint32, int32> skillApplied;    // skill -> bonus this module put on it
        int32 willpower = 0;
    };

    std::atomic<bool> s_enabled{ true };          // .reload config may change them on a map thread
    std::atomic<uint32> s_pointsPerLevel{ 100 };
    std::atomic<uint32> s_achievementPointsPerPoint{ 10 };
    std::unordered_map<uint32, State> s_states;  // by character GUID
    std::shared_mutex s_lock;

    // the totals the game reads while it computes things (speeds, attack and spell power, threat, Willpower, the
    // road): a lock of their own. A rank being put on (s_lock held) changes stats, and the game reads these on the
    // same thread while it recomputes them - with s_lock that was a deadlock. Order: s_lock, then s_totalsLock; never
    // the other way round (Total takes s_totalsLock alone and calls nothing)
    std::unordered_map<uint32, std::map<Effect, int32>> s_totals;
    std::shared_mutex s_totalsLock;

    // a perk's effects on (apply) or off at a rank - skills go through SyncSkills
    void ApplyEffect(Player* player, PerkDef const& p, uint8 rank, bool apply)
    {
        if (!rank)
            return;
        float const value = float(p.step * rank);
        switch (p.effect)
        {
            case Effect::Stat:
                player->HandleStatModifier(UnitMods(UNIT_MOD_STAT_START + p.arg), TOTAL_VALUE, value, apply);
                break;
            case Effect::OffhandPct:
                player->HandleStatModifier(UNIT_MOD_DAMAGE_OFFHAND, TOTAL_PCT, value, apply);
                break;
            case Effect::ArmorPct:
                player->HandleStatModifier(UNIT_MOD_ARMOR, TOTAL_PCT, value, apply);
                break;
            case Effect::BlockValue:
                player->HandleBaseModValue(SHIELD_BLOCK_VALUE, FLAT_MOD, value, apply);
                break;
            case Effect::ResistAll:
                for (uint8 school = SPELL_SCHOOL_FIRE; school < MAX_SPELL_SCHOOL; ++school)
                    player->HandleStatModifier(UnitMods(UNIT_MOD_RESISTANCE_START + school), TOTAL_VALUE, value, apply);
                break;
            case Effect::HealthPct:
                player->HandleStatModifier(UNIT_MOD_HEALTH, TOTAL_PCT, value, apply);
                break;
            case Effect::ManaPct:
                player->HandleStatModifier(UNIT_MOD_MANA, TOTAL_PCT, value, apply);
                break;
            case Effect::Willpower:
            case Effect::Skill:
            case Effect::Speed:
            case Effect::FallDamage:
            case Effect::FlightCost:
            case Effect::Durability:
            case Effect::ThreatUp:
            case Effect::ThreatDown:
            case Effect::SpellFromAttack:
            case Effect::AttackFromIntellect:
            case Effect::Encumbrance:
            case Effect::VigorRegen:
            case Effect::VigorCost:
            case Effect::VigorRhythm:
                break;
        }
    }

    // the skill bonuses the perks call for, against what is on: only skills the character has take one (a
    // profession learned later gets it then)
    void SyncSkills(Player* player, State& s)
    {
        std::map<uint32, int32> wanted;
        for (auto const& [id, rank] : s.ranks)
            if (PerkDef const* p = Find(id))
                if (p->effect == Effect::Skill)
                    for (uint32 skill : p->skills)
                        wanted[skill] += p->step * rank;
        std::map<uint32, int32> all = wanted;
        for (auto const& [skill, bonus] : s.skillApplied)
            all.emplace(skill, 0);
        for (auto const& [skill, unused] : all)
        {
            int32 const want = wanted.count(skill) ? wanted[skill] : 0;
            int32& have = s.skillApplied[skill];
            if (want != have && player->HasSkill(skill))
            {
                player->ModifySkillBonus(skill, want - have, true);
                have = want;
            }
        }
    }

    int32 WillpowerOf(State const& s)
    {
        int32 pct = 0;
        for (auto const& [id, rank] : s.ranks)
            if (PerkDef const* p = Find(id))
                if (p->effect == Effect::Willpower)
                    pct += p->step * rank;
        return pct;
    }

    // publishes a character's totals (s_lock held)
    void Totals(uint32 guid, State& s)
    {
        std::map<Effect, int32> totals;
        for (auto const& [id, rank] : s.ranks)
            if (PerkDef const* p = Find(id))
                totals[p->effect] += p->step * rank;
        s.willpower = WillpowerOf(s);
        std::unique_lock lock(s_totalsLock);
        s_totals[guid] = std::move(totals);
    }

    int32 Total(Player const* player, Effect effect)
    {
        std::shared_lock lock(s_totalsLock);
        auto const it = s_totals.find(player->GetGUID().GetCounter());
        if (it == s_totals.end())
            return 0;
        auto const t = it->second.find(effect);
        return t != it->second.end() ? t->second : 0;
    }

    // what reads Total (speeds, attack power, spell power) is brought up to date - never while s_lock is held
    void UpdateSpeeds(Player* player)
    {
        player->UpdateSpeed(MOVE_RUN, true);
        player->UpdateSpeed(MOVE_SWIM, true);
        player->UpdateSpeed(MOVE_FLIGHT, true);
        player->UpdateAttackPowerAndDamage(false);
        player->UpdateSpellDamageAndHealingBonus();
    }

    bool Derived(Effect e)
    {
        return e == Effect::Speed || e == Effect::SpellFromAttack || e == Effect::AttackFromIntellect;
    }

    uint32 Spent(State const& s)
    {
        uint32 spent = 0;
        for (auto const& [id, rank] : s.ranks)
            spent += CostUpTo(rank);
        return spent;
    }

    void Save(uint32 guid, uint32 perk, uint8 rank)
    {
        if (rank)
            CharacterDatabase.Execute("REPLACE INTO character_nikocraft_perks (guid, perk, perkRank) VALUES ({}, {}, {})", guid, perk, rank);
        else
            CharacterDatabase.Execute("DELETE FROM character_nikocraft_perks WHERE guid = {} AND perk = {}", guid, perk);
    }

    // a rank changed: effects off at the old rank, on at the new one
    void SetRank(Player* player, State& s, PerkDef const& p, uint8 rank)
    {
        uint8 const old = s.ranks.count(p.id) ? s.ranks[p.id] : 0;
        ApplyEffect(player, p, old, false);
        if (rank)
            s.ranks[p.id] = rank;
        else
            s.ranks.erase(p.id);
        ApplyEffect(player, p, rank, true);
        if (p.effect == Effect::Skill)
            SyncSkills(player, s);
        Totals(player->GetGUID().GetCounter(), s);
        Save(player->GetGUID().GetCounter(), p.id, rank);
    }

    void Send(Player* player, std::string msg)
    {
        if (msg.size() > 254)
            msg.resize(254);
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    void SendCatalog(Player* player)
    {
        std::string costs, levels;
        for (uint8 r = 0; r < MAX_RANK; ++r)
        {
            costs += (r ? "," : "") + std::to_string(COST[r]);
            levels += (r ? "," : "") + std::to_string(LEVEL[r]);
        }
        Send(player, PREFIX + "K\t" + costs + "\t" + levels);
        std::vector<std::string> parts(1);
        for (PerkDef const& p : PERKS)
        {
            std::string const entry = Acore::StringFormat("{}|{}|{}|{}|{}|{}|{}|{};", p.id, p.category, p.name, p.ranks, p.step,
                p.text, uint32(p.cap), uint32(std::max<uint8>(1, p.divisor)));
            if (parts.back().size() + entry.size() > 200)
                parts.emplace_back();
            parts.back() += entry;
        }
        for (std::size_t i = 0; i < parts.size(); ++i)
            Send(player, Acore::StringFormat("{}P\t{}\t{}\t{}", PREFIX, i + 1, i + 1 == parts.size() ? 1 : 0, parts[i]));
    }

    void SendState(Player* player)
    {
        std::string list;
        {
            std::shared_lock lock(s_lock);
            auto const it = s_states.find(player->GetGUID().GetCounter());
            if (it != s_states.end())
                for (auto const& [id, rank] : it->second.ranks)
                    list += (list.empty() ? "" : ",") + Acore::StringFormat("{}:{}", id, rank);
        }
        Send(player, Acore::StringFormat("{}S\t{}\t{}\t{}", PREFIX, NikoCraftPerks::TotalPoints(player),
            NikoCraftPerks::FreePoints(player), list));
    }

    void Reply(Player* player, bool ok, std::string const& message)
    {
        Send(player, PREFIX + "R\t" + (ok ? "1" : "0") + "\t" + message);
    }
}

namespace NikoCraftPerks
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Perks.Enable", true);
        s_pointsPerLevel = sConfigMgr->GetOption<uint32>("NikoCraft.Perks.PointsPerLevel", 100);
        s_achievementPointsPerPoint = sConfigMgr->GetOption<uint32>("NikoCraft.Perks.AchievementPointsPerPoint", 10);
    }

    void OnLogin(Player* player)
    {
        if (!s_enabled || !NikoCraftClassless::Is(player))
            return;
        uint32 const guid = player->GetGUID().GetCounter();
        State fresh;
        if (QueryResult result = CharacterDatabase.Query("SELECT perk, perkRank FROM character_nikocraft_perks WHERE guid = {}", guid))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 const id = f[0].Get<uint32>();
                PerkDef const* p = Find(id);
                uint8 const rank = f[1].Get<uint8>();
                if (p && rank)
                    fresh.ranks[id] = rank;     // past its ranks too
            } while (result->NextRow());
        }
        uint32 const total = TotalPoints(player);
        {
            std::unique_lock lock(s_lock);
            State& s = s_states[guid];
            s = State();
            Totals(guid, s);
            // fewer points than ranks (a lower PointsPerLevel): everything comes back
            if (Spent(fresh) > total)
            {
                LOG_INFO("module", "NikoCraft perks: {} had more perks than points - all taken back", player->GetName());
                CharacterDatabase.Execute("DELETE FROM character_nikocraft_perks WHERE guid = {}", guid);
                return;
            }
            s.ranks = fresh.ranks;
            for (auto const& [id, rank] : s.ranks)
                if (PerkDef const* p = Find(id))
                    ApplyEffect(player, *p, rank, true);
            SyncSkills(player, s);
            Totals(guid, s);
        }
        UpdateSpeeds(player);
    }

    void OnLogout(Player* player)
    {
        std::unique_lock lock(s_lock);
        s_states.erase(player->GetGUID().GetCounter());
        std::unique_lock totals(s_totalsLock);
        s_totals.erase(player->GetGUID().GetCounter());
    }

    void OnDelete(uint32 guidLow)
    {
        CharacterDatabase.Execute("DELETE FROM character_nikocraft_perks WHERE guid = {}", guidLow);
    }

    void OnSkillsChanged(Player* player)
    {
        std::unique_lock lock(s_lock);
        auto const it = s_states.find(player->GetGUID().GetCounter());
        if (it != s_states.end())
            SyncSkills(player, it->second);
    }

    uint32 AchievementPoints(Player const* player)
    {
        uint32 const per = s_achievementPointsPerPoint.load();
        if (!per)
            return 0;
        uint32 points = 0;
        for (auto const& [id, data] : const_cast<Player*>(player)->GetAchievementMgr()->GetCompletedAchievements())
            if (AchievementEntry const* a = sAchievementStore.LookupEntry(id))
                points += a->points;
        return points / per;
    }

    uint32 TotalPoints(Player const* player)
    {
        uint8 const level = player->GetLevel();
        return (level > 1 ? s_pointsPerLevel.load() * (level - 1) : 0) + AchievementPoints(player) +
            NikoCraftTreasure::BoughtPerkPoints(player);    // bought with Glimmershards
    }

    uint32 FreePoints(Player const* player)
    {
        uint32 spent = 0;
        {
            std::shared_lock lock(s_lock);
            auto const it = s_states.find(player->GetGUID().GetCounter());
            if (it != s_states.end())
                spent = Spent(it->second);
        }
        uint32 const total = TotalPoints(player);
        return total > spent ? total - spent : 0;
    }

    uint8 Rank(Player const* player, uint32 perkId)
    {
        std::shared_lock lock(s_lock);
        auto const it = s_states.find(player->GetGUID().GetCounter());
        if (it == s_states.end())
            return 0;
        auto const r = it->second.ranks.find(perkId);
        return r != it->second.ranks.end() ? r->second : 0;
    }

    bool Learn(Player* player, uint32 perkId, std::string& message)
    {
        PerkDef const* p = Find(perkId);
        if (!p)
        {
            message = "There is no such perk.";
            return false;
        }
        if (!s_enabled || !NikoCraftClassless::Is(player))
        {
            message = "Perks are for classless characters.";
            return false;
        }
        uint8 const rank = Rank(player, perkId);
        if (rank >= TOP_RANK || (p->cap && rank >= p->cap))
        {
            message = Acore::StringFormat("{} has all its ranks already.", p->name);
            return false;
        }
        if (player->GetLevel() < LevelOf(rank + 1))
        {
            message = Acore::StringFormat("Rank {} of {} needs level {}.", rank + 1, p->name, LevelOf(rank + 1));
            return false;
        }
        uint32 const free = FreePoints(player);
        if (free < CostOf(rank + 1))
        {
            message = Acore::StringFormat("Rank {} of {} costs {} perk points - you have {}.", rank + 1, p->name, CostOf(rank + 1), free);
            return false;
        }
        {
            std::unique_lock lock(s_lock);
            auto const it = s_states.find(player->GetGUID().GetCounter());
            if (it == s_states.end())
            {
                message = "Your perks aren't loaded - log in again.";
                return false;
            }
            SetRank(player, it->second, *p, rank + 1);
        }
        if (Derived(p->effect))
            UpdateSpeeds(player);
        if (p->effect == Effect::Encumbrance)
            NikoCraftClassless::UpdateEncumbrance(player);
        message = Acore::StringFormat("{} rank {}: {}.", p->name, rank + 1, Text(*p, rank + 1));
        return true;
    }

    bool Unlearn(Player* player, uint32 perkId, std::string& message)
    {
        PerkDef const* p = Find(perkId);
        uint8 const rank = p ? Rank(player, perkId) : 0;
        if (!p || !rank)
        {
            message = p ? Acore::StringFormat("You have no ranks of {}.", p->name) : "There is no such perk.";
            return false;
        }
        {
            std::unique_lock lock(s_lock);
            auto const it = s_states.find(player->GetGUID().GetCounter());
            if (it == s_states.end())
                return false;
            SetRank(player, it->second, *p, rank - 1);
        }
        if (Derived(p->effect))
            UpdateSpeeds(player);
        if (p->effect == Effect::Encumbrance)
            NikoCraftClassless::UpdateEncumbrance(player);
        message = Acore::StringFormat("Took back rank {} of {} - its {} perk points are free again.", rank, p->name, CostOf(rank));
        return true;
    }

    void ResetAll(Player* player)
    {
        std::unique_lock lock(s_lock);
        auto const it = s_states.find(player->GetGUID().GetCounter());
        if (it == s_states.end())
            return;
        std::vector<uint32> ids;
        for (auto const& [id, rank] : it->second.ranks)
            ids.push_back(id);
        for (uint32 id : ids)
            if (PerkDef const* p = Find(id))
                SetRank(player, it->second, *p, 0);
        lock.unlock();
        UpdateSpeeds(player);
        NikoCraftClassless::UpdateEncumbrance(player);
    }

    int32 SpeedPct(Player const* player) { return std::min(ROAD_CAP, Total(player, Effect::Speed)); }
    int32 VigorRegenPct(Player const* player) { return Total(player, Effect::VigorRegen); }
    int32 VigorCostPct(Player const* player) { return Total(player, Effect::VigorCost); }
    int32 VigorRhythm(Player const* player) { return Total(player, Effect::VigorRhythm); }
    int32 ThreatPct(Player const* player) { return Total(player, Effect::ThreatUp) - std::min(DISCRETION_CAP, Total(player, Effect::ThreatDown)); }
    int32 SpellPowerFromAttackPowerPct(Player const* player) { return Total(player, Effect::SpellFromAttack); }
    int32 AttackPowerFromIntellectPct(Player const* player) { return Total(player, Effect::AttackFromIntellect); }
    int32 FallDamagePct(Player const* player) { return std::min(ROAD_CAP, Total(player, Effect::FallDamage)); }
    int32 FlightCostPct(Player const* player) { return std::min(ROAD_CAP, Total(player, Effect::FlightCost)); }
    int32 DurabilityPct(Player const* player) { return std::min(ROAD_CAP, Total(player, Effect::Durability)); }

    int32 WillpowerPct(Player const* player)
    {
        return std::min(WILLPOWER_CAP, Total(player, Effect::Willpower));
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.compare(0, PREFIX.size(), PREFIX) != 0)
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld())
            return true;
        std::string const body = msg.substr(PREFIX.size());
        std::string message;
        if (body == "C")
            SendCatalog(player);
        else if (body == "Q")
            SendState(player);
        else if (body == "X")
        {
            ResetAll(player);
            Reply(player, true, "Every perk point is free again.");
            SendState(player);
        }
        else if (body.size() > 2 && (body[0] == 'L' || body[0] == 'U') && body[1] == '\t')
        {
            uint32 const id = uint32(std::strtoul(body.c_str() + 2, nullptr, 10));
            bool const ok = body[0] == 'L' ? Learn(player, id, message) : Unlearn(player, id, message);
            Reply(player, ok, message);
            SendState(player);
        }
        return true;
    }
}
