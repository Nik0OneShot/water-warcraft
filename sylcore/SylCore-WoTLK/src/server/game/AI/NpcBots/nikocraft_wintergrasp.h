/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Wintergrasp with bots. When the battle for Wintergrasp starts and a player who could fight in it
 * (Wintergrasp.PlayerMinLvl) is in Northrend, bots of both factions join the battle:
 *
 *   - level 78+ roaming regulars in Northrend are called up first, the rest are temporary level 80
 *     war bots that leave again when the battle ends;
 *   - attackers come up two lanes (east: south-east -> north-east workshop, west: south-west -> north-west
 *     workshop), then gather in front of the fortress gate and storm the courtyard once it falls;
 *   - defenders hold the two workshops by the fortress early on and the courtyard behind the gate,
 *     falling back to the inner keep when the gate is destroyed;
 *   - fallen bots come back after 30 seconds at a graveyard their side controls (defenders at their post);
 *   - killing an enemy bot counts for Wintergrasp rank like killing a player.
 *
 * Bots hold their post with bot_ai::NikoSetHoldPoint (a spot, a leash and a respawn point) instead of
 * travelling the wander network.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_WINTERGRASP_H
#define NIKOCRAFT_WINTERGRASP_H

#include "Define.h"

class ChatHandler;
class Player;

namespace NikoCraftWintergrasp
{
    void LoadConfig();
    bool Enabled();

    void Update(uint32 diff);               // world thread
    bool IsTemporaryBot(uint32 entry);      // a war bot generated for the current battle (not a regular)

    // commands
    void Show(ChatHandler* handler);
    bool ForceDeploy(ChatHandler* handler); // GM: send the bots in now (battle must be running)
}

#endif
