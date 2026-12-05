/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Loot made at your level (Scale to Me - docs/SCALING.md in the repack): while Scale to Me is on, every piece of
 * equipment that drops for you (creatures, chests, containers) or that a quest gives you is made for your level - the
 * same item (its look, name, quality, set, sockets, effects), asking your level, its item level, stats, armor, damage
 * and price those of an item of your level.
 *
 * How: the game client keeps an item's stats under its item id, so an item of another level must be another item id.
 * Each piece of equipment that can drop or be a quest reward gets a slot (kept in the world table
 * nikocraft_item_copies, so a slot never changes), and its copy for level L is COPY_BASE + slot * STRIDE + L - 1. The
 * client patch has a row for each copy in its Item.dbc (tools/client-patch/build.py reads nikocraft_item_copies.txt,
 * written here at startup); the server makes a copy's template the first time it is asked for
 * (ObjectMgr::GetItemTemplate) - only the copies that exist cost memory.
 *
 * Not scaled: what an item casts (equip effects, procs, use effects - the client's tooltips come from its spell data),
 * materials, consumables, quest items, bags. Vendors sell their own items.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_LOOT_H
#define NIKOCRAFT_LOOT_H

#include "Define.h"

class Loot;
class Player;
struct ItemTemplate;

namespace NikoCraftLoot
{
    constexpr uint32 COPY_BASE = 2000000;       // above every item id of the game and of NikoCraft
    constexpr uint32 STRIDE = 80;               // ids per item: one per level (up to the game's top level)

    void LoadConfig();
    // world start: which items get copies (their slots), nikocraft_item_copies.txt for the client patch
    void OnStartup();
    bool Enabled();

    bool IsCopy(uint32 entry);
    // the item a copy was made from (the item itself if it isn't one) and the level it was made for (0: not a copy)
    uint32 BaseOf(uint32 entry);
    uint8 LevelOf(uint32 entry);
    // the copy of an item for a level (0: the item has none)
    uint32 CopyFor(uint32 itemId, uint8 level);
    // what a character gets for an item: its copy at the character's level while Scale to Me is on, else the item
    uint32 ForPlayer(Player const* player, uint32 itemId);

    // ObjectMgr::GetItemTemplate for an id past the game's items: a copy, made the first time it's asked for
    ItemTemplate const* CopyTemplate(uint32 entry);
    // GlobalScript OnAfterLootTemplateProcess: loot filled for a character - its equipment made for its level
    void OnLootFilled(Loot* loot, Player* owner);

    // the self test
    uint32 Slots();
    uint32 CopiesMade();
}

#endif
