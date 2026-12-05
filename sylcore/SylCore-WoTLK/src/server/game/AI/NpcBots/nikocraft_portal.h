/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The window at the portal (docs/SCALING.md, docs/CHALLENGE.md in the repack): step into a dungeon's or raid's portal
 * and, before you go in, a window asks how you want it - Normal, Heroic (where it has one), Scaled to you, Mythic+
 * (your keystone, when it's for this place) or a roguelike run - and a raid's size (10 or 25 where both exist). Enter
 * takes you in as chosen. An instance you're already bound to (you were inside, you died) lets you straight in.
 * The addon addon/NikoCraftChallenge draws it, and the panels inside: the Mythic+ timer and its results, the
 * roguelike's run and its boon cards.
 *
 * Addon messages, prefix "NCChal", fields tab-separated (WHISPER to yourself, LANG_ADDON - as the other NikoCraft
 * addons):
 *
 *   server -> client
 *   O trigger map name raid levels heroic heroicLevel sizes scaledLevel scaledDefault keyLevel affixes bestMs rogue
 *                        open the window (sizes "10,25", "" for one size; keyLevel 0: no keystone for here)
 *   X                    close the window
 *   M name key affixes limit elapsed deaths down total penalty     the Mythic+ panel (limit, elapsed: seconds)
 *   R name key time limit deaths change newKeyName newKeyLevel      a Mythic+ finished: its results
 *   H                    hide the Mythic+ panel
 *   F floor seed marks boons                                        the roguelike run panel (boons: spell ids, commas)
 *   B spells                                                        boon cards (spell ids, commas; 0: none left)
 *   E cleared seed marks best                                       the run is over
 *   T text               a line to show in the window's status
 *   Lh season score rank / Ls rank name score / Ld place level seconds name / Le key keyLevel raidKey raidLevel
 *                        the leaderboard: your season, the top scores, each place's best run, your keystones
 *
 *   client -> server
 *   E trigger mode size  enter (mode: 1 Normal, 2 Heroic, 3 Scaled, 4 Mythic+, 5 roguelike; size 10/25 for a raid)
 *   C trigger            cancel
 *   P spell              take a boon
 *   Q                    end the roguelike run
 *   S                    send me what's showing (the addon loaded or reloaded)
 *   L                    the leaderboard
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_PORTAL_H
#define NIKOCRAFT_PORTAL_H

#include "Define.h"
#include <string>
#include <vector>

class Player;
class WorldSession;

namespace NikoCraftPortal
{
    enum Mode : uint8
    {
        MODE_NONE   = 0,
        MODE_NORMAL = 1,
        MODE_HEROIC = 2,
        MODE_SCALED = 3,
        MODE_MYTHIC = 4,
        MODE_ROGUE  = 5,
    };

    void LoadConfig();
    bool Enabled();

    // WorldSession::HandleAreaTriggerOpcode, once the trigger lets the player into a dungeon or raid: true when the window
    // opened instead (the way in waits for the choice)
    bool Intercept(Player* player, uint32 triggerId, uint32 mapId);
    // the trigger chosen in the window: the handler lets the player through it even a few steps out of it
    bool Confirmed(Player const* player, uint32 triggerId);
    // ChatHandler.cpp: the addon's messages (true: one of ours, handled)
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);
    // the challenge's new instance: the mode chosen for it in the window (MODE_NONE: no choice made - came in another way)
    uint8 TakeMode(Player* player, uint32 mapId);

    // to the addon
    void Send(Player* player, std::string const& body);
    void SendBoons(Player* player, std::vector<uint32> const& spells);
    void SendRun(Player* player, uint32 floor, uint32 seed, uint32 marks, std::vector<uint32> const& boons);
    void SendRunEnd(Player* player, uint32 cleared, uint32 seed, uint32 marks, uint32 best);

    // the self test: the last message of a kind ('O', 'M', 'R', 'B', 'F', 'E') sent to a character
    // the self test: act as the window does
}

#endif
