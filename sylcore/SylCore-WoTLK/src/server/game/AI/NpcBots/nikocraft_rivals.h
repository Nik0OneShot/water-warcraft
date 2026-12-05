/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Rivals: persistent roaming bots ("regulars", nikocraft_roster.h) remember fights with players.
 * Every kill between a player (or the player's hired bots and pets) and a regular in the open world is
 * counted per bot and character. 1-2 encounters make a Grudge, 3-7 a Rival, 8+ a Nemesis.
 *   - a regular goes for a rival player it can attack instead of a random target (brave bots for any
 *     grudge, steady ones for rivals, cautious ones only for a nemesis)
 *   - each kill is sent to Lua (BotEvents.ON_RIVAL_KILL) so rivals can gloat or swear revenge, and
 *     the player gets a message when a rivalry escalates
 * Battlegrounds and arenas don't count. Saved in the characters table nikocraft_rivalry; rivalries of
 * regulars who retire (roster turnover) are removed with them.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_RIVALS_H
#define NIKOCRAFT_RIVALS_H

#include "Define.h"
#include <string>
#include <vector>

namespace NikoCraftRivals
{
    enum Level : uint8
    {
        LEVEL_NONE      = 0,
        LEVEL_GRUDGE    = 1, // 1-2 encounters
        LEVEL_RIVAL     = 2, // 3-7
        LEVEL_NEMESIS   = 3  // 8+
    };

    struct Rivalry
    {
        uint32 botEntry = 0;
        uint32 playerGuid = 0;
        std::string botName;
        uint32 botKills = 0;     // the bot killed the player
        uint32 playerKills = 0;  // the player (or their bots / pets) killed the bot
        uint32 lastKill = 0;     // unix time
        uint8 lastWinner = 0;    // 1 bot, 2 player
        bool dirty = false;
    };

    void LoadConfig();
    bool Enabled();

    void Load();
    void Flush(bool synchronous);
    void ForgetBot(uint32 botEntry); // the regular retired: drop its rivalries (also in the database, synchronously)

    // records a kill; returns the updated rivalry (copy) and the level before it
    Rivalry RecordKill(uint32 botEntry, std::string const& botName, uint32 playerGuid, bool botWon, uint8& levelBefore);

    bool Get(uint32 botEntry, uint32 playerGuid, Rivalry& out);
    uint8 GetLevel(uint32 botEntry, uint32 playerGuid);
    std::vector<Rivalry> ForPlayer(uint32 playerGuid); // strongest first

    uint8 LevelFor(Rivalry const& r);
    char const* LevelName(uint8 level);
}

#endif
