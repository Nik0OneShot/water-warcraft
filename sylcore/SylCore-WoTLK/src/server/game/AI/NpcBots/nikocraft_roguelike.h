/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The roguelike (built 2026-11-28 - docs/ROGUELIKE.md in the repack): an endless run, dungeon after dungeon, alone -
 * how far can you get? Your bots wait outside (hidden). Each floor is a random dungeon scaled to you with a
 * Mythic+-like strength that grows floor by floor (affixes from floor 3); its last boss down, you pick a boon - a
 * talent of any class, yours for the run - and go on. Death ends the run. Floors cleared become marks (meta
 * progression: more boons to choose from, boons to start with); a seed makes a run repeatable.
 *
 * Settings (npcbots.conf): NikoCraft.Roguelike.Enable.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_ROGUELIKE_H
#define NIKOCRAFT_ROGUELIKE_H

#include "Define.h"
#include <string>
#include <vector>

class ChatHandler;
class Map;
class Player;

namespace NikoCraftRoguelike
{
    void LoadConfig();
    // world start: the boon pool (talents of every class that work on their own), the runs under way
    void OnStartup();

    bool InRun(Player const* player);
    // the challenge's new instance: a run's floor - its strength (a key level) and affixes; no timer (true: a floor)
    bool OnNewInstance(Map* map, Player* player, uint8& keyLevel, uint32& affixes);
    // the challenge's encounter: a floor's last boss down - the boons on offer
    void OnFloorCleared(Map* map);
    // hooks
    void OnDeath(Player* player);
    void OnLogin(Player* player);
    bool OnGossip(Player* player, uint32 menuId, uint32 action);

    // the window at the portal (nikocraft_portal.h): a run starts here - its first floor this dungeon when it's one of the
    // floors (else a random one), alone. False with why in `error`
    bool Start(Player* player, uint32 firstMap, uint32 seed, std::string& error);
    // a boon card taken (its spell; 0 when none was left) - the next floor follows
    bool PickBoon(Player* player, uint32 spell);
    void Quit(Player* player);
    // the run panel (and the boon cards when some are on offer)
    void SendPanel(Player* player);

    // .rogue (game masters, testing)
    void HandleCommand(ChatHandler* handler, Player* player, std::string const& sub, std::string const& arg);

    // the self test
    uint32 DungeonFor(uint32 seed, uint32 floor, uint32 notMap);
    constexpr uint32 MENU_BOONS = 930400;
}

#endif
