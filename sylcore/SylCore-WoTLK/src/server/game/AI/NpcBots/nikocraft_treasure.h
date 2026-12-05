/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Treasure (docs/TREASURE.md in the repack):
 * - Minichests: tiny chests hidden everywhere you can walk - every zone, every dungeon and raid (the spots:
 *   nikocraft_treasure_spots.cpp samples the ground, tools/treasure/treasure.py picks). In a dungeon or raid one also
 *   gives two pieces of that instance's own loot (its list: reference_loot_template 932000 + the map, written by
 *   treasure.py; the instance's new treasure chests drop one from the same list).
 *   Opening one gives a level's worth of experience (gold instead at the level cap), gold by level, one to three rare
 *   or epic pieces of gear for your level, sometimes a bag, and 50 Glimmershards. One you opened is gone for you - it
 *   refills a week later. Near one, something glitters (the coin sound of looting gold and a line; the Treasure Compass hears further),
 *   and nearer still it says so - within 100, 50, 25, 10 yards (warmer; colder walking away), a marker under the minimap
 *   showing how near (the addon: "NCTR\tH<band>").
 *   Finding 10, 50 and every one are achievements.
 * - Glimmershards: a currency (the Currency tab), spent in the treasure shop (the NikoCraftTreasure addon, "NCTR"
 *   addon messages): talent points past the 100 (five for 500, every time), skill points (500 for 200), the
 *   Bottomless Bag, the Glimmerweave Bag (36 slots, 250), Treasure Compass ranks, a mount, a tabard, a title.
 * - The Bottomless Bag: everything you can't carry goes into it (loot that doesn't fit, rewards), kept as it is (its
 *   enchants, its durability) - a right-click on the bag opens its window, anywhere: take things out, put things in.
 *
 * Settings (npcbots.conf): NikoCraft.Treasure.Enable, .RefillDays, .LevelXpPct, .Shards.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_TREASURE_H
#define NIKOCRAFT_TREASURE_H

#include "Define.h"
#include "ObjectGuid.h"
#include <string>
#include <vector>

class GameObject;
class GameObjectAI;
class Loot;
class Player;
class WorldSession;

namespace NikoCraftTreasure
{
    // ids (tools/treasure/treasure.py keeps the same)
    constexpr uint32 ITEM_GLIMMERSHARD = 930300;
    constexpr uint32 ITEM_BOTTOMLESS_BAG = 930301;
    constexpr uint32 ITEM_GLIMMERWEAVE_BAG = 930302;
    constexpr uint32 GO_MINICHEST = 930300;
    constexpr uint32 INSTANCE_LOOT = 931000;   // + a map: that dungeon's or raid's treasure chest (template and loot)
    constexpr uint32 INSTANCE_LOOT_REF = 932000;   // + a map: its own loot (reference_loot_template)
    constexpr uint32 INSTANCE_LOOT_PIECES = 2; // a minichest there gives this many of them
    constexpr uint32 TITLE_TREASURE_HUNTER = 178;
    constexpr uint32 ACHIEVEMENT_SEEKER = 4900, ACHIEVEMENT_HUNTER = 4901, ACHIEVEMENT_HOARD = 4902;
    constexpr uint32 ITEM_MOUNT = 49284;        // Reins of the Swift Spectral Tiger
    constexpr uint32 ITEM_TABARD = 23705;       // Tabard of Flame

    void LoadConfig();
    void PickSpotsIfAsked();                    // the world loading: nikocraft_treasure_pick.txt -> the spots file
    void OnStartup();                           // the minichests (the world database), the gear they give
    void OnLogin(Player* player);               // its purchases, the minichests it opened
    void OnLogout(Player* player);
    void OnPlayerUpdate(Player* player, uint32 diff);   // the treasure sense: warmer (200/100/50/25/10 yards), colder
    // ChatHandler: the treasure addon's messages ("NCTR\t...") - true: it was its
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);

    // the classless script / the perks: what was bought past the levels' points
    uint32 BoughtTalentPoints(Player const* player);
    uint32 BoughtPerkPoints(Player const* player);

    // Player::StoreLootItem: loot that doesn't fit - true: the Bottomless Bag takes it (the player has one)
    bool TakesOverflow(Player const* player);
    void StoreNew(Player* player, uint32 entry, uint32 count, int32 randomPropertyId);

    // the minichest's AI (scripts/Custom/nikocraft_treasure_script.cpp)
    GameObjectAI* MinichestAI(GameObject* go);

    // loot filled (MiscScript OnAfterLootTemplateProcess): a treasure chest's made for the character's level - its
    // weapons and armor copies at that level (NikoCraftLoot), anything else above it taken out
    void OnLootFilled(Loot* loot, Player* owner);
    // an item for a level: its copy at that level (weapons, armor), itself if usable at it, 0 if not
    uint32 FitToLevel(uint32 item, uint8 level);

    // the self test
    // a minichest's gear as it picks it on that map at that level (its expansion's dungeon loot), what's in each pool

}

#endif
