/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Persistent roaming bots ("regulars"). Stock NPCBots re-creates every roaming bot on each start with a
 * new name, look, level and gear. NikoCraft keeps a roster instead: each roaming bot comes back after a
 * restart with the same entry - so the same name, guild, look, race and class, personality, skill tier,
 * level and kill history, gear (re-rolled once it is 5+ levels out of date) - near the waypoint it was
 * heading to. Each restart a small share of regulars "quits" and newcomers take their place
 * (NpcBot.NikoCraft.Roster.Turnover).
 *
 * Saved in the characters table nikocraft_wanderer_roster every 5 minutes and at shutdown.
 * Battleground / arena / Dungeon Finder bots are not part of the roster.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_ROSTER_H
#define NIKOCRAFT_ROSTER_H

#include "Define.h"
#include <array>
#include <string>
#include <vector>

namespace NikoCraftRoster
{
    constexpr uint8 GEAR_SLOTS = 18; // BOT_INVENTORY_SIZE

    // what is saved about a roaming bot
    struct RosterEntry
    {
        uint32 entry = 0;
        uint32 origEntry = 0;   // the spare bot it is cloned from (race, class, look)
        uint8 botClass = 0;
        uint8 race = 0;
        std::string name;
        std::string guild;
        uint8 spec = 0;
        uint8 baseLevel = 0;    // level it started at (current level = base + kills, see bot_ai::SetStats)
        uint8 level = 0;        // level when saved (informational)
        uint32 kills = 0;
        uint32 pvpKills = 0;
        uint32 playerKills = 0;
        uint32 deaths = 0;
        uint8 skillTier = 0;
        uint32 nodeId = 0;
        std::array<uint32, GEAR_SLOTS> gear{};
        uint8 gearLevel = 0;
        uint32 firstSeen = 0;
        uint32 lastSeen = 0;
    };

    // live state collected from a bot (bot_ai::GetNikoRosterState)
    struct LiveState
    {
        uint8 spec = 0;
        uint8 baseLevel = 0;
        uint8 level = 0;
        uint32 kills = 0;
        uint32 pvpKills = 0;
        uint32 playerKills = 0;
        uint32 deaths = 0;
        uint8 skillTier = 0;
        uint32 nodeId = 0;
        std::array<uint32, GEAR_SLOTS> gear{};
    };

    void LoadConfig();
    bool Enabled();

    // startup: regulars to bring back (turnover applied, retired ones deleted), most recently seen first
    std::vector<RosterEntry> LoadForRestore(uint32 desired);
    // a regular was set up for spawning: remember its saved state until the bot picks it up
    void QueueRestore(RosterEntry const& entry);

    // picked up by the bot (bot_ai::SetStats / InitEquips / GetSkillValue)
    bool TakeLevelState(uint32 entry, uint8& baseLevel, uint8& level, uint32& kills, uint32& pvpKills, uint32& playerKills, uint32& deaths);
    bool UseSavedGear(uint32 entry, uint8 currentLevel, uint8& gearLevel); // false: roll new gear (none saved / 5+ levels old)
    uint32 SavedGearItem(uint32 entry, uint8 slot);
    void NoteGearLevel(uint32 entry, uint8 level);                         // level the bot's current gear was made for
    uint8 SavedSkillTier(uint32 entry);

    uint32 FirstSeen(uint32 entry); // unix time a regular was first seen, 0 if not a regular

    void SaveAll(bool synchronous);
}

#endif
