/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Formations & tactics presets for your hired bots (saved per character).
 *
 *   Formations (out of combat, while following you):
 *     default  - stock NPCBots: tanks ahead, melee at the sides, ranged and healers behind
 *     line     - side by side with you
 *     column   - single file behind you (tunnels, bridges, dungeon corridors)
 *     wedge    - a V behind you, you at the tip
 *     circle   - a ring around you
 *     spread   - the stock layout, but loose (2.5x the distance) against area damage
 *   Spacing follows your bot follow distance.
 *
 *   Tactics (who they fight):
 *     balanced - stock: your target, their own, the group's, then whatever is close
 *     focus    - everyone on one target: yours, else the tank's, else the weakest enemy in the fight
 *     protect  - peel first: enemies on you, then on the healers, then on anyone squishy
 *     passive  - never pull: only your target and whatever attacks the group
 *   Options:
 *     spread   - in combat, ranged bots each take their own slice of the arc around the target
 *     kite     - ranged bots and healers step away from melee that is hitting them
 *
 * Raid target icons and direct orders still come first. Commands: .formation, .tactics
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_TACTICS_H
#define NIKOCRAFT_TACTICS_H

#include "Define.h"

#include <string>

class ChatHandler;
class Player;

namespace NikoCraftTactics
{
    enum Formation : uint8
    {
        FORMATION_DEFAULT,
        FORMATION_LINE,
        FORMATION_COLUMN,
        FORMATION_WEDGE,
        FORMATION_CIRCLE,
        FORMATION_SPREAD,
        MAX_FORMATIONS
    };

    enum Tactic : uint8
    {
        TACTIC_BALANCED,
        TACTIC_FOCUS,
        TACTIC_PROTECT,
        TACTIC_PASSIVE,
        MAX_TACTICS
    };

    enum TacticFlags : uint8
    {
        TACTIC_FLAG_SPREAD = 0x1,
        TACTIC_FLAG_KITE   = 0x2,
    };

    struct Settings
    {
        uint8 formation = FORMATION_DEFAULT;
        uint8 tactic = TACTIC_BALANCED;
        uint8 flags = 0;
    };

    void LoadConfig();
    bool Enabled();
    void Load();                         // startup
    Settings Get(uint32 playerGuidLow);  // defaults if the player never set anything

    // commands
    void HandleFormation(ChatHandler* handler, Player* player, std::string const& arg);
    void HandleTactics(ChatHandler* handler, Player* player, std::string const& arg, std::string const& value);
}

#endif
