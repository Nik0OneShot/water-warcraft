/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Persistent bot arena teams, ratings and seasons for arena skirmishes.
 *   - per bracket (2v2, 3v3, 5v5) and faction there are named bot teams with fixed members (name,
 *     race, class, spec, a real composition like healer + dps); members always use the same entry, so
 *     their names stay the same, and the team name is shown under their name
 *   - every character has a skirmish rating per bracket (starts at 1500); queuing a skirmish matches
 *     you against the opposite-faction team closest to your rating; a team's rating decides its skill
 *     (low: casual, high: gladiator)
 *   - ratings change after every match (Elo); bot teams also play each other off-screen, so the ladder
 *     keeps moving
 *   - seasons (NpcBot.NikoCraft.ArenaSeason.Days): at the end the standings are announced, players get
 *     titles for their rank (1 Gladiator, 2-3 Duelist, 4-6 Rival, 7-10 Challenger), ratings soft-reset and
 *     the weakest teams disband for new ones
 * Rated arenas are not affected. Command: .ladder (scripts/Custom/nikocraft_arena_ladder.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_ARENA_TEAMS_H
#define NIKOCRAFT_ARENA_TEAMS_H

#include "Define.h"
#include "SharedDefines.h"
#include <string>
#include <vector>

class Battleground;
class ChatHandler;
class Player;

namespace NikoCraftArenaTeams
{
    // what botdatamgr needs to spawn a team member
    struct MemberSpawn
    {
        uint32 entry = 0;
        uint32 origEntry = 0;
        uint8 botClass = 0;
        uint8 race = 0;
        std::string name;
        uint8 spec = 0;
    };

    struct OpponentInfo
    {
        uint32 teamId = 0;
        std::string teamName;
        uint32 faction = 0;
        std::vector<MemberSpawn> members;
    };

    void LoadConfig();
    bool Enabled();

    // startup: load teams, players and season; create missing teams
    void Load();
    void Flush(bool synchronous);
    void Update(uint32 diff); // ladder simulation, season end, saving

    // skirmish queue: the team to fight (enemySide is the faction side the bots play on)
    bool PickOpponent(Player const* leader, uint8 arenaType, TeamId enemySide, OpponentInfo& out);
    void OpponentSpawnFailed(Player const* leader);

    // a spawned bot belongs to a team: its skill tier (0 = not a team member)
    uint8 MemberSkillTier(uint32 entry);

    // battleground hooks
    void OnArenaStart(Battleground* bg);
    void OnArenaEnd(Battleground* bg, TeamId winner);
    void OnLogin(Player* player); // titles earned while offline

    // .ladder
    void ShowPlayer(ChatHandler* handler, Player* player);
    void ShowLadder(ChatHandler* handler, Player* player, uint8 bracket);
    void EndSeasonNow();
}

#endif
