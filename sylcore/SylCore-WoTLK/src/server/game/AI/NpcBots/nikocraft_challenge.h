/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Challenge (the roadmap, built 2026-11-28 - docs/CHALLENGE.md in the repack): how hard an instance is, on top of the
 * telegraphs.
 * - Scale to you: Dungeon Difficulty set to Heroic on a dungeon without a heroic mode (the vanilla ones) makes the
 *   instance at the group's level - every creature at your level (its lead or lag on the dungeon kept, -5..+3), with
 *   the base stats and spell strength of its new level; each boss drops one more item of your level.
 * - Mythic+: a keystone (one a character: a dungeon and a level) started inside its dungeon's Heroic instance makes it
 *   Mythic+ - health and damage up by level, a timer (deaths cost 5 sec), affixes by the week. Finished in time the key
 *   goes up 1-3 levels, late it goes down; the last boss drops more, and better with the level. Best runs are kept.
 * - The wind-up (telegraph step 8): Heroic shortens every telegraph's wind-up, Mythic+ more with each level (the walk
 *   out of a circle itself never shortens - only the moment to react).
 *
 * Settings (npcbots.conf): NikoCraft.Challenge.*, NikoCraft.Mythic.*.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_CHALLENGE_H
#define NIKOCRAFT_CHALLENGE_H

#include "Define.h"
#include "ObjectGuid.h"
#include <string>
#include <vector>

class ChatHandler;
class Creature;
class Map;
class Player;
class SpellInfo;
class Unit;

namespace NikoCraftChallenge
{
    enum Affix : uint32
    {
        AFFIX_FORTIFIED     = 0x001,    // trash: +20% health, +30% damage
        AFFIX_TYRANNICAL    = 0x002,    // bosses: +30% health, +15% damage
        AFFIX_RAGING        = 0x004,    // trash under 30% health: +50% damage
        AFFIX_BOLSTERING    = 0x008,    // a trash death: the others within 30 yd +20% health and damage (stacking)
        // 0x010 and 0x020 retired (Relentless, Hasty): they changed telegraph timing, which no difficulty may
        AFFIX_VOLCANIC      = 0x040,    // in a fight, plumes erupt under the group now and then (telegraphed)
        AFFIX_QUAKING       = 0x080,    // in a fight, the ground quakes under each of the group (telegraphed)
    };

    enum class Tier : uint8
    {
        Normal,
        Heroic,     // a dungeon's or raid's own heroic mode
        Scaled,     // scaled to the group (Heroic asked of a dungeon without one)
        Mythic,     // Mythic+ (on top of Heroic or Scaled)
    };

    void LoadConfig();
    // world start: the saved instances, keystones, loot pools, the dungeons
    void OnStartup();

    // ---- an instance ----
    // MapInstanced::CreateInstanceForPlayer: a new instance, `asked` the difficulty the group asked for (before the game
    // lowers it to what the map has) - scaled to the group when that was Heroic of a dungeon without a heroic mode
    void OnNewInstance(Map* map, Player* player, uint8 asked);
    Tier TierOf(Map const* map);
    uint32 Affixes(Map const* map);

    // ---- creatures (AllCreatureScript) ----
    void OnBeforeSelectLevel(Creature* creature, uint8& level);
    void OnSelectLevel(Creature* creature);
    void OnRemove(Creature* creature);
    // what a creature's spells' strength numbers are multiplied by as they're cast (its new level's, Mythic+'s, an
    // affix's) - 1 almost always
    float SpellScale(Unit const* caster);
    // ... and what a spell's damage or heal without strength numbers is multiplied by as it lands
    float LandScale(Unit const* caster, SpellInfo const* spellInfo);

    // ---- events ----
    void OnMapUpdate(Map* map, uint32 diff);                  // AllMapScript: Mythic+ timer, affixes
    void OnDamage(Unit* attacker, Unit* victim, uint32 damage);   // UnitScript: Raging
    void OnDeath(Unit* unit);                                  // UnitScript: deaths, Bolstering
    // GlobalScript OnAfterUpdateEncounterState: a boss down (bonus loot); `dungeonCompleted`: the dungeon's last
    void OnEncounter(Map* map, Unit* source, uint32 dungeonCompleted);

    // ---- commands (.mythic) ----
    void HandleCommand(ChatHandler* handler, Player* player, std::string const& sub, std::string const& arg1, std::string const& arg2);

    // ---- the roguelike's floors ----
    std::vector<uint32> ScaledDungeons();       // the one-wing dungeons without a heroic mode (scaled to you)
    std::string NameOf(uint32 mapId);

    // ---- every scaled creature: an instance's, and the open world's for Scale to Me (nikocraft_scale.h) ----
    // a creature's scaling: the level it was made for (its template's roll) and the level it has (false: not scaled)
    bool ScaleOf(Creature const* creature, uint8& orig, uint8& level);
    // a creature the scaling may change: not a bot, a pet, anything of a player's side, nor an affix's hazard
    bool Scalable(Creature const* creature);
    // made again at the level it should have now (Scale to Me turned on or off, a new level) - its share of health kept
    void Remake(Creature* creature);

    // ---- the window at the portal (nikocraft_portal.h) ----
    struct PortalInfo
    {
        std::string name;
        bool raid = false;
        uint32 levelMin = 0, levelMax = 0;  // the levels it was made for
        bool heroic = false;                // it has a heroic mode
        uint32 heroicLevel = 0;
        std::string sizes;                  // "10,25" for a raid of both sizes
        uint8 scaledLevel = 0;              // what "Scaled to you" makes it
        uint8 keyLevel = 0;                 // your keystone, when it's for here
        std::string affixes;                // this week's at that level
        uint32 bestMs = 0;                  // your best time at that level (0: none)
        bool rogue = false;                 // a roguelike run can start here
    };
    void InfoFor(Player* player, uint32 mapId, PortalInfo& out);
    // the panels for where the character is: the Mythic+ timer (hidden elsewhere)
    void SendPanels(Player* player);

    // ---- seasons and the leaderboard (Mythic+) ----
    // a season: the real year's quarter (the year * 4 + the quarter, 0-3) and its name ("Autumn 2026")
    uint32 SeasonNow();
    std::string SeasonName(uint32 season);
    // a character's season score: each place's best in-time key - 10 points a level in a dungeon, 15 in a raid
    uint32 SeasonScore(uint32 guid, uint32 season);
    // the leaderboard window (nikocraft_portal.h, messages Lh / Ls / Ld / Le)
    void SendLeaderboard(Player* player);

    // ---- the self test ----
    uint32 BestTime(Player const* player, uint32 mapId, uint8 level);    // ms, 0: none
    uint32 BonusItemFor(uint8 level, uint32 keyLevel);                  // a pool pick (0: none)
}

#endif
