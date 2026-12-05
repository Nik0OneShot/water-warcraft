/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Battleground roles and adaptive strategy for generated (wandering) battleground bots.
 * Each team gets a "brain" that hands out roles and adapts them to the score:
 *   Warsong Gulch   runners go for the enemy flag, defenders guard the flag room (and chase their
 *                   carrier when it's close), escorts stay with our carrier, hunters chase theirs;
 *                   ahead -> an extra defender, behind -> more runners
 *   Arathi Basin /  owned bases get defenders (hold / balanced / all-in by how many bases the team
 *   Eye of Storm    owns); when enemies outnumber a base's defenders, the closest teammates go help
 *                   ("Heading to Lumber Mill!"); everyone else attacks (stock NPCBots logic)
 * Alterac Valley keeps the stock logic. Your hired bots follow you as usual.
 * Setting: NpcBot.NikoCraft.BGRoles.Enable. GM/player command: .bgroles
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_BG_BRAIN_H
#define NIKOCRAFT_BG_BRAIN_H

#include "Define.h"
#include "SharedDefines.h"
#include <string>
#include <vector>

class Battleground;

namespace NikoCraftBGBrain
{
    void LoadConfig();
    bool Enabled();

    // lines describing a team's roles (for .bgroles)
    std::vector<std::string> Describe(Battleground* bg, TeamId team);

    // Warsong Gulch, for the self test: each generated bot of a team - role, nearest wander node, distance to the enemy
    // flag room, fighting / dead / carrying a flag
}

#endif
