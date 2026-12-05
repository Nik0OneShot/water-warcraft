/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Class trainers for a classless character (docs/CLASSLESS.md): the server teaches the Adventurer every class's
 * spells, but the WoW client only lists the spells its own data gives the character's class - a paladin trainer's
 * window came up empty. So the trainer's list also goes to the NikoCraft Trainer addon, which feeds it to the
 * game's own trainer window (the window's data functions answer from it); Train comes back here and goes through
 * the game's own purchase (WorldSession::HandleTrainerBuySpellOpcode).
 *
 * Protocol (addon whispers, prefix "NCTrainer"): server -> client
 *   B <trainer guid> <count>            a list begins
 *   H <skill line> <name>               a header (the skill line's name)
 *   S <spell>,<state>,<cost>,<level>,<line>,<skill>,<skill value>,<skill met>,<req spell>,<req met>;...
 *                                       services (state: 0 can learn, 1 can't yet, 2 known)
 *   E                                   the list is complete
 * client -> server: "T <spell>" (train), "Q" (the list again).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_TRAINER_H
#define NIKOCRAFT_TRAINER_H

#include "Define.h"
#include <string>
#include <vector>

class Creature;
class Player;
class WorldSession;

namespace NikoCraftTrainer
{
    struct Service
    {
        uint32 spell = 0;
        uint8 state = 0;        // TrainerSpellState: 0 green, 1 red, 2 gray
        uint32 cost = 0;
        uint32 level = 0;       // the level it needs, as the client shows levels
        uint32 line = 0;        // the skill line it is listed under
        uint32 skill = 0;       // a skill it needs, and how much
        uint32 skillValue = 0;
        bool skillMet = true;
        uint32 reqSpell = 0;    // the rank before it (or another spell it needs)
        bool reqMet = true;
    };

    // a classless character at a class or pet trainer: the trainer's list goes to the addon too
    bool Wanted(Player const* player, Creature const* trainer);
    // what the trainer offers the character, as the game's own trainer list would show it
    std::vector<Service> Services(Player* player, Creature* trainer);
    // after the game's trainer list (WorldSession::SendTrainerList)
    void OnTrainerList(Player* player, Creature* trainer);
    // an addon message from the client: true when it was the trainer addon's
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);
}

#endif
