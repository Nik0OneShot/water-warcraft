/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Vigor combos (docs/VIGOR.md in the repack), on top of sprint and Vigor (nikocraft_vigor.h):
 * - The punch (Armless Strike) has no cooldown: it costs Vigor (15; the Light Strikes perk lowers it).
 * - Combo chains: melee abilities landed one after another (each within ChainWindow ms of the last - the Combo buff
 *   counts them) - the third is a finisher: the enemy is Knocked Down (a boss is Exposed instead), and by your main
 *   hand: a dagger opens a bleed (Deep Cut), a one-handed sword hits harder (right after a perfect block or a Tumble
 *   through an attack its next melee ability is a riposte: a finisher of its own), a one-handed axe or mace puts it
 *   Off Balance twice, a two-handed weapon or a polearm sweeps the others in front of you (Sweeping Blow), a staff
 *   knocks it back, a fist weapon or bare hands strike twice more (Flurry Strike). A finisher on an Exposed or Staggered enemy hits half again as hard.
 * - A perfect block or a Tumble through an attack gives Vigor back. Tumble pressed while it's cooling down: a second
 *   Tumble for Vigor (the NikoCraftVigor addon asks, "NCVG\tT"), once a cooldown.
 * - Bots land finishers too, by their skill (casual seldom, a gladiator nearly every chain).
 * Only against creatures (PvP is untouched).
 *
 * Settings (npcbots.conf): NikoCraft.Vigor.Combos, .ChainWindow, .PerfectRestore, .SecondTumbleCost.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_COMBOS_H
#define NIKOCRAFT_COMBOS_H

#include "Define.h"
#include "ObjectGuid.h"

class Player;
class SpellInfo;
class Unit;

namespace NikoCraftCombos
{
    constexpr uint32 SPELL_ARMLESS_STRIKE = 111001;     // the classless punch (tools/classless/classless.py)
    constexpr uint32 SPELL_COMBO = 111143;              // the chain so far: a stack a hit
    constexpr uint32 SPELL_DEEP_CUT = 111144;           // a dagger finisher's bleed
    constexpr uint32 SPELL_KNOCKED_DOWN = 111145;       // a finisher's knockdown
    constexpr uint32 SPELL_SWEEPING_BLOW = 111146;      // a two-hander's finisher: the others in front
    constexpr uint32 SPELL_FLURRY_STRIKE = 111147;      // a fist's finisher: two more quick strikes

    void LoadConfig();
    // UnitScript damage hooks: a melee hit landing (spell: the ability, null for a swing) - the chain; a finisher's
    // harder hit changes `damage`
    void OnMeleeHit(Unit* attacker, Unit* victim, int32& damage, SpellInfo const* spell);
    // a perfect block (nikocraft_tanking.cpp) or a Tumble through an attack (nikocraft_telegraph.cpp): Vigor back, and
    // a one-handed sword's riposte ready
    void OnPerfectDefense(Unit* unit);
    // the addon's "T": Tumble pressed while it's cooling down - a second one for Vigor
    void SecondTumble(Player* player);

    struct Stats
    {
        uint32 hits = 0, finishers = 0, knockdowns = 0, exposed = 0, bleeds = 0, sweeps = 0, flurries = 0, knockbacks = 0,
            offBalance = 0, ripostes = 0, onOpenings = 0, restores = 0, secondTumbles = 0, botFinishers = 0;
    };
}

#endif
