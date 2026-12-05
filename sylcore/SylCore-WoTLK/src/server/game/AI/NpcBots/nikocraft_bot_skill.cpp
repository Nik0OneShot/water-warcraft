/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Skill, human imperfection and skill progression for NPCBots - see nikocraft_bot_skill.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_bot_skill.h"
#include "nikocraft_bot_bond.h"
#include "nikocraft_roster.h"
#include "nikocraft_arena_teams.h"
#include "bot_ai.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Field.h"
#include "Log.h"
#include "Map.h"
#include "QueryResult.h"
#include "Random.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "Timer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>

namespace NikoCraftSkill
{
    static bool _enabled = true;
    static uint8 _hiredTier = TIER_GLADIATOR;
    static std::array<std::array<uint32, 3>, MAX_CATEGORIES> _mix = { {
        { 35, 45, 20 },  // world
        { 25, 50, 25 },  // pvp
        { 20, 55, 25 }   // dungeon
    } };
    static bool _progression = true;
    static float _gladiatorExperience = 15000.f;
    static float _progressionRate = 1.f;
    static float _maxLevelRate = 3.f;

    static void LoadMix(char const* key, char const* def, std::array<uint32, 3>& out)
    {
        std::string const value = sConfigMgr->GetOption<std::string>(key, def);
        std::istringstream in(value);
        uint32 c = 0, v = 0, g = 0;
        if (!(in >> c >> v >> g) || c + v + g == 0)
        {
            LOG_ERROR("server.loading", ">> NikoCraft skill: '{}' must be three weights like \"{}\" (got \"{}\"), using the default", key, def, value);
            std::istringstream fallback(def);
            fallback >> c >> v >> g;
        }
        out = { c, v, g };
    }

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Skill.Enable", true);
        _hiredTier = uint8(std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Skill.Hired", TIER_GLADIATOR), TIER_CASUAL, TIER_GLADIATOR));
        LoadMix("NpcBot.NikoCraft.Skill.Mix.World", "35 45 20", _mix[CATEGORY_WORLD]);
        LoadMix("NpcBot.NikoCraft.Skill.Mix.PvP", "25 50 25", _mix[CATEGORY_PVP]);
        LoadMix("NpcBot.NikoCraft.Skill.Mix.Dungeon", "20 55 25", _mix[CATEGORY_DUNGEON]);
        _progression = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Skill.Progression.Enable", true);
        _gladiatorExperience = std::max(1.f, sConfigMgr->GetOption<float>("NpcBot.NikoCraft.Skill.Progression.Gladiator", 15000.f));
        _progressionRate = std::max(0.f, sConfigMgr->GetOption<float>("NpcBot.NikoCraft.Skill.Progression.Rate", 1.f));
        _maxLevelRate = std::max(0.f, sConfigMgr->GetOption<float>("NpcBot.NikoCraft.Skill.Progression.MaxLevelRate", 3.f));
    }

    bool Enabled() { return _enabled; }
    uint8 HiredTier() { return _hiredTier; }
    bool ProgressionEnabled() { return _enabled && _progression; }
    float ExperienceForGladiator() { return _gladiatorExperience; }
    float ProgressionRate() { return _progressionRate; }
    float ProgressionMaxLevelRate() { return _maxLevelRate; }

    uint8 RollTier(Category category)
    {
        auto const& w = _mix[category];
        uint32 const total = w[0] + w[1] + w[2];
        if (!total)
            return TIER_VETERAN;
        uint32 const r = urand(1, total);
        if (r <= w[0])
            return TIER_CASUAL;
        if (r <= w[0] + w[1])
            return TIER_VETERAN;
        return TIER_GLADIATOR;
    }

    char const* TierName(uint8 tier)
    {
        switch (tier)
        {
            case TIER_CASUAL:    return "casual";
            case TIER_VETERAN:   return "veteran";
            case TIER_GLADIATOR: return "gladiator";
            default:             return "none";
        }
    }

    float TierValue(uint8 tier)
    {
        switch (tier)
        {
            case TIER_CASUAL:  return 0.f;
            case TIER_VETERAN: return 0.5f;
            default:           return 1.f;
        }
    }

    uint8 TierForValue(float value)
    {
        return value < 0.25f ? TIER_CASUAL : value < 0.75f ? TIER_VETERAN : TIER_GLADIATOR;
    }

    uint8 RankIndex(float value)
    {
        if (value >= 0.9999f)
            return RANK_COUNT - 1;
        return uint8(std::clamp(value, 0.f, 0.9999f) * float(RANK_COUNT - 1));
    }

    char const* RankName(float value)
    {
        static char const* const names[RANK_COUNT] = { "Casual", "Seasoned", "Veteran", "Elite", "Gladiator" };
        return names[RankIndex(value)];
    }

    // ---- skill progression storage --------------------------------------------------------------

    struct ProgressEntry
    {
        uint32 centi = 0; // experience x100
        bool dirty = false;
    };

    static std::mutex _progressLock;
    static std::unordered_map<uint32, ProgressEntry> _progress;

    float ValueForExperience(float experience)
    {
        return std::clamp(experience / _gladiatorExperience, 0.f, 1.f);
    }

    void LoadProgress()
    {
        std::lock_guard<std::mutex> lock(_progressLock);
        _progress.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT entry, experience FROM nikocraft_npcbot_progress"))
        {
            do
            {
                Field* fields = result->Fetch();
                _progress[fields[0].Get<uint32>()].centi = fields[1].Get<uint32>();
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft skill progression: {} hired bots with experience (gladiator at {:.0f}, {})",
            _progress.size(), _gladiatorExperience, ProgressionEnabled() ? "on" : "off");
    }

    void FlushProgress(bool synchronous)
    {
        std::lock_guard<std::mutex> lock(_progressLock);
        for (auto& [entry, data] : _progress)
        {
            if (!data.dirty)
                continue;
            data.dirty = false;
            if (synchronous)
                CharacterDatabase.DirectExecute("REPLACE INTO nikocraft_npcbot_progress (entry, experience) VALUES ({}, {})", entry, data.centi);
            else
                CharacterDatabase.Execute("REPLACE INTO nikocraft_npcbot_progress (entry, experience) VALUES ({}, {})", entry, data.centi);
        }
    }

    float GetExperience(uint32 entry)
    {
        std::lock_guard<std::mutex> lock(_progressLock);
        auto it = _progress.find(entry);
        return it != _progress.end() ? float(it->second.centi) / 100.f : 0.f;
    }

    std::pair<float, float> AddExperience(uint32 entry, float points)
    {
        std::lock_guard<std::mutex> lock(_progressLock);
        ProgressEntry& data = _progress[entry];
        float const before = ValueForExperience(float(data.centi) / 100.f);
        uint64 const added = uint64(std::max(0.f, points) * 100.f + 0.5f);
        uint64 const cap = uint64(_gladiatorExperience * 100.f * 4.f); // keep some headroom if the target is lowered later
        data.centi = uint32(std::min<uint64>(uint64(data.centi) + added, std::min<uint64>(cap, 0xFFFFFFFFull)));
        data.dirty = data.dirty || added > 0;
        return { before, ValueForExperience(float(data.centi) / 100.f) };
    }

    void SetExperience(uint32 entry, float experience)
    {
        std::lock_guard<std::mutex> lock(_progressLock);
        ProgressEntry& data = _progress[entry];
        data.centi = uint32(std::clamp(experience, 0.f, 40000000.f) * 100.f);
        data.dirty = true;
    }
}

namespace
{
    inline bool TimeReached(uint32 stamp, uint32 now) { return !stamp || int32(now - stamp) >= 0; }

    // piecewise linear: casual at 0, veteran at 0.5, gladiator at 1
    inline float Lerp3(float v, float casual, float veteran, float gladiator)
    {
        v = std::clamp(v, 0.f, 1.f);
        return v < 0.5f ? casual + (veteran - casual) * (v * 2.f) : veteran + (gladiator - veteran) * ((v - 0.5f) * 2.f);
    }

    inline uint32 RandBetween(float lo, float hi)
    {
        uint32 const a = uint32(std::max(0.f, lo));
        uint32 const b = std::max(a, uint32(std::max(0.f, hi)));
        return urand(a, b);
    }
}

using namespace NikoCraftSkill;

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

bool bot_ai::_nikoSkillActive() const
{
    return _nikoSkillOverride || NikoCraftSkill::Enabled();
}

bool bot_ai::IsSkillProgressionBot() const
{
    return !IAmFree() && !me->IsSummon() && !IsTempBot();
}

float bot_ai::GetSkillValue() const
{
    if (_nikoSkillOverride)
        return TierValue(_nikoSkillOverride);
    if (!NikoCraftSkill::Enabled())
        return 1.f;

    // hired bots
    if (IsSkillProgressionBot())
    {
        if (!ProgressionEnabled())
            return TierValue(HiredTier());

        uint32 const now = getMSTime();
        if (TimeReached(_nikoSkillCacheUntil, now))
        {
            _nikoSkillCachedValue = ValueForExperience(GetExperience(me->GetEntry()));
            _nikoSkillCacheUntil = now + 3000;
            if (!_nikoSkillCacheUntil)
                _nikoSkillCacheUntil = 1;
        }
        return _nikoSkillCachedValue;
    }

    // generated bots: roaming, battleground / arena, Dungeon Finder
    if (!_nikoSkillTier && me->IsInWorld())
    {
        Category const category = !IAmFree() ? CATEGORY_DUNGEON :
            me->GetMap()->IsBattlegroundOrArena() ? CATEGORY_PVP : CATEGORY_WORLD;
        uint8 saved = IsWanderer() ? NikoCraftRoster::SavedSkillTier(me->GetEntry()) : 0; // regulars keep their tier
        if (!saved && IsWanderer())
            saved = NikoCraftArenaTeams::MemberSkillTier(me->GetEntry()); // arena team members play at their team's level
        _nikoSkillTier = (saved >= TIER_CASUAL && saved <= TIER_GLADIATOR) ? saved : RollTier(category);
    }
    return TierValue(_nikoSkillTier ? _nikoSkillTier : TIER_VETERAN);
}

uint8 bot_ai::GetSkillTier() const
{
    if (!_nikoSkillActive())
        return TIER_NONE;
    return TierForValue(GetSkillValue());
}

void bot_ai::SetSkillTier(uint8 tier)
{
    _nikoSkillOverride = tier <= TIER_GLADIATOR ? tier : TIER_NONE;
}

void bot_ai::RefreshSkillValue()
{
    _nikoSkillCacheUntil = 0;
}

// optional abilities are gated by "Rand() < N" everywhere: a larger roll means fewer of them
uint16 bot_ai::_nikoSkillScaleRand(uint16 roll) const
{
    if (!_nikoSkillActive())
        return roll;
    uint32 const pct = uint32(Lerp3(GetSkillValue(), 130.f, 110.f, 100.f) + 0.5f);
    return uint16(std::min<uint32>(uint32(roll) * pct / 100u, 0xFFFFu));
}

// extra delay before the next combat decision
uint32 bot_ai::_nikoSkillReactionDelay() const
{
    if (!_nikoSkillActive() || (!me->IsInCombat() && !me->GetVictim()))
        return 0;
    float const v = GetSkillValue();
    return RandBetween(Lerp3(v, 250.f, 80.f, 0.f), Lerp3(v, 550.f, 220.f, 50.f));
}

// interrupts / reactive CC: the enemy cast must have been going for a moment before the bot "sees" it
bool bot_ai::_nikoSkillNoticedCast(Unit const* caster) const
{
    if (!_nikoSkillActive())
        return true;
    float const v = GetSkillValue();
    uint32 const minMs = uint32(Lerp3(v, 700.f, 350.f, 150.f));
    uint32 const maxMs = std::max(minMs, uint32(Lerp3(v, 1300.f, 750.f, 350.f)));

    int32 elapsed = 0;
    Spell const* spell = caster->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (spell && spell->GetCastTime() > 0)
        elapsed = spell->GetCastTime() - spell->GetTimer();
    else if ((spell = caster->GetCurrentSpell(CURRENT_CHANNELED_SPELL)) != nullptr)
    {
        int32 const total = spell->GetSpellInfo()->GetMaxDuration();
        elapsed = total > 0 ? total - spell->GetTimer() : int32(maxMs);
    }
    else
        return true;

    // one reaction time per bot and cast (re-rolling every update would always hit the minimum)
    uint32 const seed = uint32(reinterpret_cast<uintptr_t>(spell) >> 4) ^ (me->GetGUID().GetCounter() * 2654435761u);
    uint32 const reaction = minMs + seed % (maxMs - minMs + 1);
    return elapsed >= int32(reaction);
}

// "standing in the fire": the bot doesn't notice the AoE under it this time
bool bot_ai::_nikoSkillMissesAoe() const
{
    if (!_nikoSkillActive())
        return false;
    float const chance = Lerp3(GetSkillValue(), 50.f, 20.f, 0.f);
    return chance > 0.f && frand(0.f, 100.f) < chance;
}

// less skilled ranged bots stand closer than they should (fixed per bot so they don't fidget)
float bot_ai::_nikoSkillAttackRange(float dist) const
{
    if (me->GetVehicle() || dist <= 8.f)
        return dist;
    float factor = 1.f;
    if (_nikoSkillActive())
    {
        float const v = GetSkillValue();
        float const lo = Lerp3(v, 0.55f, 0.80f, 1.f);
        float const hi = Lerp3(v, 0.85f, 1.f, 1.f);
        uint32 const seed = me->GetEntry() * 2654435761u;
        factor = lo + (hi - lo) * float(seed % 101u) / 100.f;
    }
    // personality: cautious bots keep their distance, brave ones get a little closer
    switch (_nikoCourage())
    {
        case NikoCraftBond::COURAGE_CAUTIOUS: factor = std::min(1.f, factor + 0.12f); break;
        case NikoCraftBond::COURAGE_BRAVE:    factor *= 0.88f; break;
        default: break;
    }
    return std::max(8.f, dist * factor);
}

// a roaming bot that just reached a waypoint sometimes goes AFK for a bit (sits down or just stands there)
void bot_ai::_nikoSkillMaybeAfk()
{
    if (!_nikoSkillActive() || !IAmFree() || !IsWanderer() || me->IsInCombat() || me->GetVictim())
        return;

    float const v = GetSkillValue();
    if (frand(0.f, 1000.f) >= Lerp3(v, 60.f, 30.f, 15.f))
        return;

    uint32 const duration = RandBetween(Lerp3(v, 30.f, 20.f, 15.f), Lerp3(v, 120.f, 75.f, 45.f)) * 1000u;
    evadeDelayTimer = std::max<uint32>(evadeDelayTimer, duration);
    _nikoSkillAfkUntil = getMSTime() + duration;
    if (!_nikoSkillAfkUntil)
        _nikoSkillAfkUntil = 1;

    me->SetFacingTo(frand(0.f, float(M_PI) * 2.f));
    if (!me->IsMounted() && me->GetShapeshiftForm() == FORM_NONE && urand(0, 99) < 60)
        me->SetStandState(UNIT_STAND_STATE_SIT);
}

bool bot_ai::_nikoSkillIsAfk() const
{
    return _nikoSkillAfkUntil && !TimeReached(_nikoSkillAfkUntil, getMSTime()) && !me->IsInCombat();
}

// arena: does the bot stick to the team's kill target right now (re-decided every few seconds)
bool bot_ai::_nikoSkillFollowsFocus() const
{
    if (!_nikoSkillActive())
        return true;
    float const chance = Lerp3(GetSkillValue(), 60.f, 85.f, 100.f);
    if (chance >= 99.9f)
        return true;

    uint32 const now = getMSTime();
    if (TimeReached(_nikoSkillFocusRollAt, now))
    {
        _nikoSkillFocusRollAt = now + urand(5000, 9000);
        if (!_nikoSkillFocusRollAt)
            _nikoSkillFocusRollAt = 1;
        _nikoSkillFocusFollow = frand(0.f, 100.f) < chance;
    }
    return _nikoSkillFocusFollow;
}

// arena helpers used by nikocraft_arena_ai.cpp
bool bot_ai::_nikoSkillArenaSmart() const
{
    return !_nikoSkillActive() || GetSkillValue() >= 0.25f;
}

uint32 bot_ai::_nikoSkillTrinketReaction() const
{
    if (!_nikoSkillActive())
        return urand(300, 600);
    float const v = GetSkillValue();
    return RandBetween(Lerp3(v, 1000.f, 600.f, 300.f), Lerp3(v, 2200.f, 1200.f, 600.f));
}

float bot_ai::_nikoSkillArenaRetreatHealth(bool healer) const
{
    float const v = _nikoSkillActive() ? GetSkillValue() : 1.f;
    float pct = Lerp3(v, 35.f, 40.f, 50.f);
    // personality: cautious bots hide sooner, brave ones later
    switch (_nikoCourage())
    {
        case NikoCraftBond::COURAGE_CAUTIOUS: pct += 8.f; break;
        case NikoCraftBond::COURAGE_BRAVE:    pct -= 8.f; break;
        default: break;
    }
    return healer ? pct : pct - 10.f;
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// personality (nikocraft_bot_bond.h)
//////////////////////////////////////////////////////////////////////////////////////////////////////

uint8 bot_ai::_nikoCourage() const
{
    if (!NikoCraftBond::PersonalityEnabled())
        return NikoCraftBond::COURAGE_STEADY;
    uint32 const now = getMSTime();
    if (TimeReached(_nikoPersonalityCacheUntil, now))
    {
        _nikoCourageCached = NikoCraftBond::GetPersonality(me->GetEntry()).courage;
        _nikoPersonalityCacheUntil = now + 10000;
        if (!_nikoPersonalityCacheUntil)
            _nikoPersonalityCacheUntil = 1;
    }
    return _nikoCourageCached;
}

// cautious bots drink a healing potion well before the usual ~50% health
void bot_ai::_nikoPersonalityUpdate()
{
    if (_nikoCourage() != NikoCraftBond::COURAGE_CAUTIOUS || !me->IsInCombat() || me->IsMounted() || IsCasting())
        return;
    if (GetHealthPCT(me) < 62 && GetHealthPCT(me) > 20 && IsPotionReady())
        DrinkPotion(false);
}

uint32 bot_ai::_nikoSkillArenaCheckInterval() const
{
    float const v = _nikoSkillActive() ? GetSkillValue() : 1.f;
    return RandBetween(Lerp3(v, 2000.f, 1200.f, 700.f), Lerp3(v, 2600.f, 1800.f, 1100.f));
}
