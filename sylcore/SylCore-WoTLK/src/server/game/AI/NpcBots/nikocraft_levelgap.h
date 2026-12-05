/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The level-gap rules (telegraph plan step 7): with every attack telegraphed, skill decides a fight, not a level
 * gap.
 * - A gap counts Max levels at most when your side is the lower one: a player, an NPCBot, or anything theirs (pets,
 *   totems, traps) fighting a creature more than Max levels above it rolls as if Max levels below it - every level-based
 *   roll: melee misses, dodges, parries, blocks, glancing and crushing blows, crit suppression, spell hits, the +5
 *   resistance a level, armor's share (the attacker's level), aggro range, stealth detection, and the weapon and defense
 *   skills counted from the lifted level. Being the higher one still helps as before; creature against creature and
 *   PvP are untouched. What a level brings itself (health, damage, armor) stays.
 * - Hard enrage timers off (HardEnrages = 0): the berserks a boss gets after a set time are not cast.
 * - Wounds stay: a creature that evades goes home as hurt as it was, and doesn't heal for WoundMinutes out of a fight.
 *
 * Settings (npcbots.conf): NikoCraft.LevelGap.Enable, .Max, .HardEnrages, .WoundMinutes.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_LEVELGAP_H
#define NIKOCRAFT_LEVELGAP_H

#include "Define.h"

class Creature;
class Unit;
class WorldObject;

namespace NikoCraftLevelGap
{
    void LoadConfig();

    bool Enabled();
    uint32 Max();

    // a player, an NPCBot, or anything a player or a bot owns or charms
    bool PlayerSide(Unit const* unit);

    // ---- the gap ----
    // `own`, the level `self` would roll with against `target`, lifted: a player's side more than Max levels under an
    // enemy creature rolls Max levels under it (Creature::getLevelForTarget calls it for the bots and the pets)
    uint8 Lift(Unit const* self, WorldObject const* target, uint8 own);
    // the level `self` rolls with against `target` (getLevelForTarget, lifted - a player's isn't virtual-dispatched there)
    uint8 Level(Unit const* self, WorldObject const* target);
    // ... in skill points (5 a level): what `self` rolls with as its maximum skill against `target`
    uint32 MaxSkill(Unit const* self, Unit const* target);
    // the lift in skill points: a player's or a bot's own weapon and defense skills count from the lifted level
    uint32 SkillLift(Unit const* self, Unit const* target);
    // the level `detector` detects `stealthed` with: an enemy creature more than Max above a player's side counts Max above
    uint8 DetectLevel(WorldObject const* detector, WorldObject const* stealthed);

    // ---- hard enrage timers ----
    // they're on (the game's own way); scripts with a timer beside a health enrage ask before they start the timer
    bool HardEnrages();
    // Spell::prepare: a creature's timed berserk, not cast (the timers off)
    bool BlocksEnrage(Unit const* caster, uint32 spellId);

    // ---- wounds ----
    // CreatureAI::_EnterEvadeMode: it leaves the fight hurt - remember how hurt
    void OnEvade(Creature* creature);
    // Creature::RegenerateHealth out of a fight, and HomeMovementGenerator at home: it keeps its wounds (true: it doesn't
    // heal) - and a script's own heal on reset is undone
    bool KeepsWounds(Creature* creature);
    // Creature::setDeathState: killed - nothing to keep
    void Forget(Creature const* creature);
    // the self test: its wounds' time runs out now
}

#endif
