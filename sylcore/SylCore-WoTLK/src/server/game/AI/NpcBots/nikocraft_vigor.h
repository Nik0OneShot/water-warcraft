/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Sprint and Vigor (docs/VIGOR.md in the repack):
 * - Vigor: a stamina bar every player has, on the Focus power (no player uses it in 3.3.5; the client calls it Vigor).
 *   Shown under the player frame (the NikoCraftBars addon). It comes back on its own a second after you last spent it -
 *   faster out of combat, much faster while eating or drinking, a quarter faster when Well Fed; a potion gives some back.
 * - Sprint: hold Shift (the NikoCraftVigor addon tells the server, "NCVG" addon messages) while running on foot: you run
 *   SprintSpeed % faster and it drains Vigor. Run dry and you are Winded - slowed, no sprint until a quarter is back.
 *   Sprinting is loud: enemies notice you from further away. Heavy armor (a classless character's encumbrance) gives a
 *   smaller bar that drains faster; the Pathfinder perk makes it drain slower. A faster speed buff (a rogue's Sprint)
 *   wins - the sprint adds nothing then and costs nothing. Mounted, swimming, walking or backing up: no sprint.
 * - Sprinting into an attack: a lunge - an out-of-reach attack on an enemy up to 12 yards away charges you in and the
 *   first hit lands harder (it costs Vigor). A Tumble while sprinting is a dive: half again as far (costs Vigor).
 * - Your bots following you sprint with you. Enemies tire too: one that chases you a long way gets Winded (an opening) -
 *   nikocraft_telegraph.cpp (mob mentality) asks CreaturesTire / TireMs.
 *
 * Settings (npcbots.conf): NikoCraft.Vigor.Enable, .Max, .SprintSpeed, .SprintDrain, .Regen, .RegenCombat,
 * .RegenDelay, .PunchRegenDelay, .WindedPct, .WindedSlow, .Loud, .LungeCost, .DiveCost, .DivePct, .Potion, .CreaturesTire,
 * .TireSeconds; NikoCraft.GlobalCooldown.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_VIGOR_H
#define NIKOCRAFT_VIGOR_H

#include "Define.h"
#include <string>

class Player;
class Spell;
class SpellInfo;
class Unit;
class WorldSession;

namespace NikoCraftVigor
{
    constexpr uint32 SPELL_SPRINTING = 111140;  // Shift held, running: faster and louder (tools/classless/classless.py)
    constexpr uint32 SPELL_WINDED = 111141;     // out of Vigor (a player) or a long chase (a creature): slowed
    constexpr uint32 SPELL_LUNGE = 111142;      // sprinting into an attack: a charge at the enemy, the first hit harder

    void LoadConfig();
    bool Enabled();

    // PlayerScript: the sprint, the drain, the regen - every update; gone at logout
    void OnPlayerUpdate(Player* player, uint32 diff);
    void OnLogout(Player* player);
    // ChatHandler: the addon's messages ("NCVG\t1" Shift down, "0" up, "L" an attack out of reach while sprinting) -
    // true: it was its
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);
    // Player::UpdateMaxPower (the classless script's hook): the Focus power's maximum is the Vigor bar's
    void OnAfterUpdateMaxPower(Player* player, uint8 power, float& value);
    // WorldSession::HandleAttackSwingOpcode: an attack started - sprinting at an enemy out of reach, a lunge
    void OnAttackSwing(Player* player, Unit* target);
    // a Tumble: how far it goes - sprinting (and the Vigor for it), a dive that goes further
    float DiveDistance(Unit* unit, float distance);
    // a lunge's harder first hit (UnitScript damage hooks): the lunge's buff goes once it has landed one
    void OnHitDone(Unit* attacker);
    // PlayerScript::OnPlayerSpellCast: a potion drunk gives Vigor back
    void OnSpellCast(Player* player, Spell* spell);     // a potion's Vigor; a punch's wait before Vigor comes back

    bool IsSprinting(Unit const* unit);
    // SpellInfo::CalcPowerCost: a spell's Vigor cost for this player (the Light Strikes perk lowers it)
    int32 CostOf(Player const* player, int32 cost);
    // a spell whose Vigor cost no perk or skill changes: the punch (Armless Strike) - its 15, always
    bool FixedCost(uint32 spellId);
    // the global cooldown a player's spells start (NikoCraft.GlobalCooldown, ms; 0: the game's own 1 to 1.5 sec)
    uint32 GlobalCooldown();
    // the Vigor combos to come (and the self test): what a player has, spending it (false: not enough), giving it back
    float Get(Player const* player);
    bool Spend(Player* player, float amount);
    void Restore(Player* player, float amount);

    // enemies tire: a creature chasing its target this long (ms) out of reach gets Winded
    bool CreaturesTire();
    uint32 TireMs();

    // Shift held or let go, as the addon sends it (HandleAddonMessage; the self test too)
    void SetKeyHeld(Player* player, bool down);
}

#endif
