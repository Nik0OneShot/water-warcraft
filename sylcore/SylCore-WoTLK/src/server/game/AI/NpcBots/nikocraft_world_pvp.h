/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * World PvP events with persistent roaming bots ("regulars"):
 *   - Raids: every so often a war party of one faction's regulars attacks a town near your level (your
 *     town - defend it - or an enemy town your faction assaults); defenders of the other faction rally.
 *     Announced on the continent; lasts up to 8 minutes or until the attackers are wiped out; fighting
 *     near the town during a raid earns bonus honor. Towns are the faction spawn points of the bot wander
 *     network (Crossroads, Southshore, Tarren Mill, Astranaar, ...; no capitals or starting areas).
 *   - Bounties: a price on an enemy regular near your level (your rivals first); kill it (you, your bots
 *     or pets) within an hour for gold and honor.
 * Settings: NpcBot.NikoCraft.WorldPvP.*. Commands: .worldpvp, .bounty (scripts/Custom/nikocraft_world_pvp_script.cpp).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_WORLD_PVP_H
#define NIKOCRAFT_WORLD_PVP_H

#include "Define.h"

class ChatHandler;
class Creature;
class Player;
class Unit;

namespace NikoCraftWorldPvP
{
    void LoadConfig();
    bool Enabled();

    void Update(uint32 diff);                          // world thread
    bool HoldsPosition(Creature const* bot);           // raiders / defenders stay in the town during a raid
    void OnBotDeath(Creature* bot, Unit* killer);      // bounty claims

    // commands
    void ShowRaid(ChatHandler* handler, Player* player);
    bool StartRaidNear(ChatHandler* handler, Player* player); // GM
    void ShowBounty(ChatHandler* handler, Player* player);
    bool NewBounty(ChatHandler* handler, Player* player);     // GM
}

#endif
