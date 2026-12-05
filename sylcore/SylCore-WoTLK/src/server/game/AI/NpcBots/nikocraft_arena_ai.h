/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Arena AI for NPCBots (phase 1). Applies to every bot inside an arena: your hired bots,
 * generated skirmish teammates and generated opponents.
 *   - team kill target: each team agrees on one target (low health, squishy, healable, not immune,
 *     not hiding behind a defensive cooldown, ideally the one a real player is hitting) and
 *     switches when it pops an immunity, gets crowd-controlled by its own team or walks out of sight
 *   - crowd control: polymorph / hex / fear / repentance / blind / hibernate / traps go to the
 *     enemy healer or the off-target, never the kill target, and respect diminishing returns
 *   - PvP trinket: used like a player would (short reaction delay, only on long crowd control when
 *     it matters), instead of at random
 *   - line of sight: hurt casters / healers / hunters that are being shot at run behind a pillar
 *     (or any other cover) out of sight of the enemy casters, then come back
 *
 * The bot side lives in bot_ai (members prefixed _nikoArena, implemented in nikocraft_arena_ai.cpp).
 *
 * Settings (npcbots.conf): NpcBot.NikoCraft.ArenaAI.Enable, NpcBot.NikoCraft.ArenaAI.LineOfSight
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_ARENA_AI_H
#define NIKOCRAFT_ARENA_AI_H

#include "Define.h"

namespace NikoCraftArena
{
    void LoadConfig();
    bool Enabled();
    bool LineOfSightEnabled();
    bool TeamplayEnabled(); // phase 2: burst windows, defensive trading, peeling, kiting, focus calls

    // kinds of crowd control the bot CC finders look for
    enum CCKind : uint8
    {
        CC_POLY     = 0, // polymorph, hex
        CC_FEAR     = 1, // fear, scare beast
        CC_INCAP    = 2  // repentance, blind, hibernate, scatter shot, wyvern sting, freezing arrow, sleep
    };
}

#endif
