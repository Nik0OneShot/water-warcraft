/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Skill and human imperfection for NPCBots. Every bot has a skill value from 0% (casual) through
 * 50% (veteran) to 100% (gladiator); everything below scales smoothly between those points.
 * Nothing touches stats or damage.
 *
 *                        casual (0%)         veteran (50%)       gladiator (100%)
 *   reaction (combat)    +250-550 ms         +80-220 ms          +0-50 ms
 *   optional abilities   ~77% as often       ~91%                100%
 *   interrupt reaction   0.7-1.3 s into cast 0.35-0.75 s         0.15-0.35 s
 *   standing in AoE      misses 50% checks   20%                 0%
 *   ranged positioning   too close           slightly close      optimal
 *   arena kill target    follows 60%         85%                 always
 *   arena CC / LoS       stock / never       smart / lower HP    smart / yes      (from 25%)
 *   arena PvP trinket    1.0-2.2 s, panicky  0.6-1.2 s           0.3-0.6 s
 *   AFK moments          6% of waypoints     3%                  1.5%  (roaming bots only)
 *
 * Who gets what:
 *   - hired bots start casual and grow with you (skill progression): they earn experience while
 *     they're with you - your XP, kills, quests, battlegrounds and arenas - and reach gladiator
 *     at NpcBot.NikoCraft.Skill.Progression.Gladiator experience. Experience is saved per bot.
 *     With progression off they use the fixed tier NpcBot.NikoCraft.Skill.Hired.
 *   - roaming, battleground / arena and Dungeon Finder bots roll casual / veteran / gladiator
 *     from their own weighted mix when they spawn.
 *
 * Rank names: Casual (0%), Seasoned (25%), Veteran (50%), Elite (75%), Gladiator (100%).
 * The bot side lives in bot_ai (members prefixed _nikoSkill, implemented in nikocraft_bot_skill.cpp);
 * experience is earned in scripts/Custom/nikocraft_bot_progress.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_BOT_SKILL_H
#define NIKOCRAFT_BOT_SKILL_H

#include "Define.h"
#include <utility>

namespace NikoCraftSkill
{
    enum Tier : uint8
    {
        TIER_NONE       = 0,
        TIER_CASUAL     = 1,
        TIER_VETERAN    = 2,
        TIER_GLADIATOR  = 3
    };

    enum Category : uint8
    {
        CATEGORY_WORLD      = 0, // roaming bots
        CATEGORY_PVP        = 1, // battleground / arena bots
        CATEGORY_DUNGEON    = 2, // Dungeon Finder bots
        MAX_CATEGORIES
    };

    constexpr uint8 RANK_COUNT = 5;

    void LoadConfig();
    bool Enabled();
    uint8 HiredTier();
    uint8 RollTier(Category category);
    char const* TierName(uint8 tier);

    float TierValue(uint8 tier);            // casual 0, veteran 0.5, gladiator 1
    uint8 TierForValue(float value);        // nearest tier
    uint8 RankIndex(float value);           // 0..4
    char const* RankName(float value);      // Casual, Seasoned, Veteran, Elite, Gladiator

    // skill progression of hired bots (experience saved per bot entry)
    bool ProgressionEnabled();
    float ExperienceForGladiator();
    float ProgressionRate();
    float ProgressionMaxLevelRate();
    void LoadProgress();
    void FlushProgress(bool synchronous);
    float GetExperience(uint32 entry);
    float ValueForExperience(float experience);
    std::pair<float, float> AddExperience(uint32 entry, float points); // returns skill value before / after
    void SetExperience(uint32 entry, float experience);
}

#endif
