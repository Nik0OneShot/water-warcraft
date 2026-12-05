/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The living auction house: the roaming regulars sell what they really loot and gather.
 *
 *   - every regular carries a loot bag: its kills roll the creature's real loot table, the herbs and
 *     veins it picks (daily routines) roll the node's - tradeable goods and green+ gear are kept;
 *   - on a town visit (daily routines: the vendor stop) it puts the bag up at its side's auction house,
 *     listed under its own name; prices come from the item's value and how much of it is on offer
 *     already, so a glut makes things cheap and rare goods expensive;
 *   - bots buy your auctions when the buyout is at or under the market price (the cheaper, the
 *     sooner) - you get the gold by mail as usual.
 *
 * Bot sellers / buyers use player-style guids in a reserved range (0x7E000000 + bot entry) so the
 * auction tables survive restarts; their names come from nikocraft_ah_seller (name queries are
 * answered from there). Mails to them are skipped by the core (no such character), items they win
 * are deleted.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_AUCTION_H
#define NIKOCRAFT_AUCTION_H

#include "Define.h"
#include "ObjectGuid.h"

#include <string>

class ChatHandler;
class Creature;
class GameObject;
class Unit;

namespace NikoCraftAuction
{
    void LoadConfig();
    bool Enabled();
    void Load();                                  // startup: bot seller names
    void Update(uint32 diff);                     // world thread: posting, buying

    void OnBotKill(Creature* bot, Unit* victim);  // map thread
    void OnGather(Creature* bot, GameObject* node); // map thread (daily routines)
    void OnTownVisit(Creature* bot);              // map thread (daily routines): post the bag

    bool IsSellerGuid(ObjectGuid guid);
    ObjectGuid BotPlayerGuid(Creature const* bot); // a regular's player-style guid, its name answered in name queries (bot guild too)
    bool GetSeller(ObjectGuid guid, std::string& name, uint8& race, uint8& gender, uint8& playerClass);

    // command
    void ShowStats(ChatHandler* handler);
    void PostAllNow(ChatHandler* handler);        // GM
}

#endif
