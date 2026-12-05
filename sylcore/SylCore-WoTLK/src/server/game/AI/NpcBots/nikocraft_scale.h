/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Scale to Me (docs/SCALING.md in the repack): a spell every character knows - on or off, out of combat; a buff shows
 * while it's on. While it's on, everything meets you at your level:
 *
 * - creatures in the open world: each below your level comes up to it, keeping its lead or lag on the area it stands in
 *   (-3..+3: the area's tougher creatures and its elites stay a little above you); its health, damage and armor that
 *   level's, its spells that level's strength (the challenge's scaling engine - nikocraft_challenge.cpp). One already
 *   above that keeps its own level - a level 20 stays 20 for a level 1 (only those that can be scaled to you). The
 *   creatures around you follow as you turn it on or off and as you level (not while they fight);
 * - dungeons, raids and world bosses: a new instance you make while it's on is scaled to you the same way - its
 *   creatures below you come up to you, the rest keep theirs (the window at the portal - nikocraft_portal.h - lets you
 *   choose otherwise); a raid is never made weaker for a small group;
 * - quests: no level is too high or too low for you - the level asked to take one is lifted, each counts as your
 *   level (XP, a quest never goes grey, reputation in full), its gold is paid at your level;
 * - gold: a creature's gold is what a creature of its new level carries; vendor prices (buying and selling), repairs,
 *   training and flights cost what they would at your level - money weighs the same at every level;
 * - loot: what drops or a quest gives is made for your level (nikocraft_loot.h).
 *
 * Off: everything keeps its own level.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_SCALE_H
#define NIKOCRAFT_SCALE_H

#include "Define.h"

class Creature;
class Player;
class Quest;
struct ItemTemplate;

namespace NikoCraftScale
{
    constexpr uint32 SPELL_SCALE_TO_ME = 111200;    // tools/classless/classless.py (its buff is its aura)

    void LoadConfig();
    // world start: the money curve (what creatures of each level carry)
    void OnStartup();
    bool Enabled();

    // Scale to Me is on for this character
    bool Scaled(Player const* player);
    // the level a creature in the open world is made at: the scaling player nearest it on its map, plus the creature's
    // lead or lag on its area (0: not scaled - nobody scaling there, an instance, a battleground, or that level would be
    // below its own: it is never scaled down)
    uint8 WorldLevel(Creature const* creature, uint8 level);

    // ---- money: what `amount` made for `fromLevel` is worth at `toLevel` (the money curve)
    uint32 MoneyAt(uint32 amount, uint32 fromLevel, uint32 toLevel);
    // a creature's gold, made for its template's level: at the level it was made at
    uint32 CreatureMoney(Creature const* creature, uint32 amount);
    // a quest's gold (reward, or money asked when negative) for this character
    int32 QuestMoney(Player const* player, Quest const* quest, int32 money);
    // a quest's XP for this character: as a quest of its own level while scaled (else `xp` as it is)
    uint32 QuestXP(Player const* player, Quest const* quest, uint32 xp);
    // the level a quest asks to take it doesn't hold this character back
    bool LiftsQuestLevel(Player const* player);
    // a quest's level as sent to this character: -1 (the client shows the character's level) while scaled
    int32 QuestLevelFor(Player const* player, int32 level);
    // an item's vendor price (buying or selling), a repair, training, a flight - at this character's level
    uint32 ItemPrice(Player const* player, ItemTemplate const* item, uint32 price);
    uint32 RepairCost(Player const* player, ItemTemplate const* item, uint32 cost);
    uint32 TrainingCost(Player const* player, uint32 spellLevel, uint32 cost);
    uint32 FlightCost(Player const* player, uint32 destinationNode, uint32 cost);

    // ---- hooks
    void OnLogin(Player* player);                       // knows the spell
    void OnUpdate(Player* player, uint32 diff);         // the creatures around follow (on/off, a new level)
    void OnToggled(Player* player);                     // the spell went on or off: follow at once
    // the spell cast while on: turns it off (true: the cast is cancelled)
    bool OnCast(Player* player);

    // ---- the self test
    uint32 RescaleAround(Player* player);               // the sweep now: how many creatures changed
}

#endif
