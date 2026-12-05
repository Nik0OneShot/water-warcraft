/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Personalities and bond for NPCBots.
 *
 * Personality: every bot has four lasting traits, derived from its entry (so roaming and battleground
 * bots have one too) unless a GM set or rerolled it:
 *   talk      quiet / normal / chatty          how often it speaks (Lua companion and chatter scripts)
 *   courage   cautious / steady / brave        cautious bots drink potions earlier, keep more distance and
 *                                              break line of sight sooner in arenas; brave bots push in
 *   mood      cheerful / easygoing / grumpy    the tone of what it says
 *   quirk     joker, foodie, loremaster, ...   what it likes to talk about
 *
 * Bond: a hired bot remembers its history with its owner - time together, kills, bosses (first and
 * latest by name), levels, quests, deaths, battleground and arena wins - which adds up to a bond level
 * (Acquaintance, Companion, Friend, Close Friend, Sworn Ally). Higher bond levels make the bot learn
 * faster (+5% skill experience per level). Hired by another character, the bond starts over.
 * Milestones (100th kill, first boss, 10 hours together, bond level up, skill rank up, ...) are sent to
 * Lua as BotEvents.ON_MILESTONE.
 *
 * Saved in the characters table nikocraft_npcbot_bond; tracking lives in
 * scripts/Custom/nikocraft_bot_progress.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_BOT_BOND_H
#define NIKOCRAFT_BOT_BOND_H

#include "Define.h"
#include <string>
#include <vector>

namespace NikoCraftBond
{
    enum Talk : uint8 { TALK_QUIET = 0, TALK_NORMAL = 1, TALK_CHATTY = 2, MAX_TALK };
    enum Courage : uint8 { COURAGE_CAUTIOUS = 0, COURAGE_STEADY = 1, COURAGE_BRAVE = 2, MAX_COURAGE };
    enum Mood : uint8 { MOOD_CHEERFUL = 0, MOOD_EASYGOING = 1, MOOD_GRUMPY = 2, MAX_MOOD };
    enum Quirk : uint8
    {
        QUIRK_JOKER = 0, QUIRK_FOODIE, QUIRK_LOREMASTER, QUIRK_COMPETITOR, QUIRK_SUPERSTITIOUS,
        QUIRK_EXPLORER, QUIRK_PENNY_PINCHER, QUIRK_GEAR_LOVER, QUIRK_NIGHT_OWL, QUIRK_POET,
        MAX_QUIRK
    };

    struct Personality
    {
        uint8 talk = TALK_NORMAL;
        uint8 courage = COURAGE_STEADY;
        uint8 mood = MOOD_EASYGOING;
        uint8 quirk = QUIRK_JOKER;
    };

    enum Stat : uint8
    {
        STAT_SECONDS = 0, STAT_KILLS, STAT_BOSSES, STAT_LEVELS, STAT_QUESTS, STAT_DEATHS, STAT_OWNER_DEATHS,
        STAT_BG_WINS, STAT_ARENA_WINS, STAT_PVP_KILLS,
        MAX_BOND_STATS
    };

    // BotEvents.ON_MILESTONE kinds (keep in sync with BotMilestone in NpcBots.ext)
    enum MilestoneKind : uint8
    {
        MILESTONE_SKILL_RANK  = 1, // value = new rank 1..4 (Seasoned..Gladiator)
        MILESTONE_BOND_LEVEL  = 2, // value = new bond level 1..4 (Companion..Sworn Ally)
        MILESTONE_KILLS       = 3, // value = kills together
        MILESTONE_BOSSES      = 4, // value = bosses together (1 = first boss)
        MILESTONE_LEVELS      = 5, // value = levels gained together
        MILESTONE_HOURS       = 6, // value = hours together
        MILESTONE_BG_WINS     = 7,
        MILESTONE_ARENA_WINS  = 8,
        MILESTONE_QUESTS      = 9
    };

    struct Milestone
    {
        uint8 kind;
        uint32 value;
    };

    struct BondData
    {
        uint32 owner = 0;             // character guid (low) the bond belongs to
        uint32 personality = 0;       // 0 = derived from the entry, else packed traits + 1
        uint32 firstHired = 0;        // unix time
        uint32 stats[MAX_BOND_STATS] = {};
        std::string firstBoss;
        std::string lastBoss;
        bool dirty = false;
    };

    constexpr uint8 BOND_LEVEL_COUNT = 5;

    void LoadConfig();
    bool PersonalityEnabled();
    bool BondEnabled();

    // personality
    Personality GetPersonality(uint32 entry);
    void SetPersonality(uint32 entry, Personality const& personality); // saved
    void ResetPersonality(uint32 entry);                               // back to the derived one
    Personality RandomPersonality();
    char const* TalkName(uint8 talk);
    char const* CourageName(uint8 courage);
    char const* MoodName(uint8 mood);
    char const* QuirkName(uint8 quirk);
    bool ParsePersonality(std::string const& talk, std::string const& courage, std::string const& mood, std::string const& quirk, Personality& out);

    // bond
    void LoadBonds();
    void FlushBonds(bool synchronous);
    bool GetBond(uint32 entry, BondData& out);       // false if the bot has no bond record
    void OnHired(uint32 entry, uint32 ownerGuidLow); // starts a new bond if another character hired it
    // adds to a stat of a hired bot's bond; returns the milestones it crossed (bond level ups included)
    std::vector<Milestone> AddStat(uint32 entry, uint32 ownerGuidLow, Stat stat, uint32 amount, std::string const* bossName = nullptr);
    float BondScore(BondData const& bond);
    uint8 BondLevel(BondData const& bond);           // 0..4
    char const* BondLevelName(uint8 level);
    float SkillExperienceBonus(uint32 entry);        // 1.0 .. 1.2 by bond level
}

#endif
