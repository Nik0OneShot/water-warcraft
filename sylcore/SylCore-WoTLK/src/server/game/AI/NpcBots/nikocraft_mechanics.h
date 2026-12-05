/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Boss mechanics for hired bots, driven by a table (world database, nikocraft_bot_mechanic):
 *
 *   - movement: run out with a bomb, keep away from its holder, gather on a marked player, keep away from
 *     NPC / object void zones and from casters of novas and stomps, stay out of breaths and tail sweeps,
 *     stay near a boss, spread out, stack up, keep moving or stand still while a debuff says so;
 *   - fighting: kill these adds first, stop hitting shielded / reflecting targets, stop casting with a
 *     debuff, interrupt these casts first, dispel these first, never dispel those.
 *
 * The rows cover vanilla, TBC and Wrath dungeons, raids and world bosses; add your own and .botmech reload.
 * Difficulty variants of a spell (10/25/heroic) are matched automatically.
 *
 * The fight recorder (.botmech log on) notes what hits your group in instances and saves it to the
 * characters database (nikocraft_bot_mech_log); .botmech report lists the worst things no row covers yet.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_MECHANICS_H
#define NIKOCRAFT_MECHANICS_H

#include "Define.h"
#include "botcommon.h"

#include <functional>
#include <list>
#include <string>

class Aura;
class Spell;
class ChatHandler;
class Creature;
class Map;
class Player;
class SpellInfo;
class Unit;
class WorldObject;
struct Position;

namespace NikoCraftMechanics
{
    enum Type : uint8
    {
        RUN_OUT = 1,
        AVOID_HOLDER,
        GATHER_HOLDER,
        AVOID_NPC,
        AVOID_OBJECT,
        AVOID_CAST,
        AVOID_FRONT,
        AVOID_REAR,
        STAY_NEAR,
        SPREAD,
        STACK_UP,
        STOP_ATTACK,
        HOLD_CAST,
        KEEP_MOVING,
        STAND_STILL,
        KILL_FIRST,
        INTERRUPT,
        DISPEL_FIRST,
        NO_DISPEL,
        HIDE_BEHIND,  // while creature `entry` casts `spell`, stand behind the nearest gameobject `param` (radius yd) as seen from it
        BREAK_LOS,    // while creature `entry` casts / has aura `spell` (0: while it fights), get out of its line of sight (search `radius` yd)
        AVOID_CAST_TARGET, // while a creature (`entry`, 0 any) casts `spell`, keep `radius` yd from the spell's target spot / unit (+ `param` ms)
        HEAL_NPC,     // healers also heal friendly creature `entry` within `radius` yd while its health is below `param` % (0 = 100)
        FACE_AWAY,    // while creature `entry` casts / has aura `spell`, bots turn their back to it and don't cast (gazes)
        TANK_SWAP,    // when the tank of creature `entry` has `param` stacks of `spell`, another tank bot taunts it
        KILL_EVENLY,  // dps bots bring creatures `entry` (all rows of the map) down together: the one with the most health %
        KILL_OWN,     // a bot (any role) kills creature `entry` first when it is attacking that bot (inner demons, fixates)
        STAND_BETWEEN, // one bot per creature `entry` (a beam source) stands `radius` yd from creature `param` towards it
        AVOID_BEAM,   // keep `radius` yd from the line between creature `entry` and the nearest creature `param`
        MAX_TYPES
    };

    enum RoleBits : uint8
    {
        ROLE_TANK   = 0x1,
        ROLE_HEALER = 0x2,
        ROLE_MELEE  = 0x4,
        ROLE_RANGED = 0x8,
    };

    void LoadConfig();
    bool Enabled();
    bool BotsTakePlayerMechanics(); // boss abilities that pick players only may pick bots too
    void Load();                    // startup and .botmech reload (world database)

    bool HasRulesFor(uint32 mapId);

    // bot AI hooks
    void AddAoeSpots(Unit const* unit, AoeSpotsVec& spots);                       // NPC / object / cast zones for combat positioning
    Unit* PriorityTarget(Creature const* bot, uint8 botRoles);                     // KILL_FIRST
    bool IsAttackBlocked(Creature const* bot, Unit const* target, bool bySpell);   // STOP_ATTACK
    bool IsPriorityInterrupt(Unit const* caster);                                  // INTERRUPT
    bool IsPriorityDispel(Unit const* target);                                     // DISPEL_FIRST
    bool IsPriorityDispelSpell(uint32 mapId, uint32 spellId);                      // DISPEL_FIRST (charms on the party too)
    bool IsNoDispel(uint32 spellId);                                               // NO_DISPEL
    void AddHealNpcs(Creature const* bot, std::list<Unit*>& out);                  // HEAL_NPC
    void Specials(Creature* bot);                                                  // hand-written fights (Twin Val'kyr essences)

    // the boss scripts' "is any player still here?" checks (wipe / reset): a living bot hired by a player on this map
    // within `range` yd of `center` (3D, or 2D if `flat`; in line of sight of `losFrom` if given) counts too
    bool HiredBotNear(WorldObject const* center, float range, bool flat = false);
    bool HiredBotNear(Map* map, Position const& center, float range, bool flat, WorldObject const* losFrom = nullptr);
    // living bots hired by players on this map (not counting `ignoredOwner`'s - a player on the way out takes his along)
    uint32 HiredBotsAlive(Map* map, Player const* ignoredOwner = nullptr);
    // every living bot hired by a player on this map (boss scripts that hand something out to "everyone")
    void ForEachHiredBot(Map* map, std::function<void(Creature*)> const& fn);

    // boss abilities that pick "a player" (BotsTakePlayerMechanics): may this unit be picked as one?
    bool PickableBot(Unit const* unit);
    // ForEachHiredBot, but only while BotsTakePlayerMechanics is on (adding bots to a script's own player list)
    void ForEachPickableBot(Map* map, std::function<void(Creature*)> const& fn);
    // ScriptedAI::SelectTargetFromPlayerList with hired bots among the candidates (BotsTakePlayerMechanics)
    Unit* SelectPlayerOrBot(Creature const* source, float maxdist, uint32 excludeAura = 0, bool mustBeInLOS = false);
    // a hired bot's ROLE_* bits (0 for anything else)
    uint8 BotRoles(Unit const* unit);

    // fight recorder (UnitScript hooks, map threads)
    void RecordDamage(Unit* victim, Unit* attacker, uint32 damage, SpellInfo const* spell);
    void RecordAura(Unit* victim, Aura* aura);
    void RecordDeath(Unit* victim);
    void OnCreatureSpellLaunch(Spell const* spell); // Spell::_cast: where boss shots land, instant missiles too
    void Update(uint32 diff);       // world thread: saves the recorder now and then

    // commands
    void ShowStatus(ChatHandler* handler, Player* player);
    void ListRules(ChatHandler* handler, Player* player);
    void SetLogging(ChatHandler* handler, Player* player, bool on);
    void Report(ChatHandler* handler, Player* player, bool allMaps);
    void Reload(ChatHandler* handler);
}

#endif
