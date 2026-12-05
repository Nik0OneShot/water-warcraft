/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Raid jobs for hired bots: the parts of a fight that need someone to click, carry, visit another realm or drive
 * something - things the scripts only let players do. Written by hand per encounter (the mechanics table covers
 * the positioning and targeting rules):
 *
 *   Vanilla  - Razorgore (orb and eggs), Buru (egg kiting), Ossirian (crystals), Viscidus (frost, then white hits),
 *              C'Thun (the stomach)
 *   TBC      - Magtheridon (Manticron cubes), Kalecgos (spectral realm team), Kil'jaeden (blue dragon shield),
 *              Hydross (form flips), Leotheras (madness cleanup), Teron Gorefiend (driving the spirit)
 *   Wrath    - Skadi (harpoons), Tharon'ja (skeleton form), Four Horsemen (back corners), Thorim (Lightning Charge),
 *              Mimiron (Laser Barrage), Yogg-Saron (the brain room), Gunship (boarding the enemy ship),
 *              Valithria (dream portals and clouds), Halion (both realms, corporeality)
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_RAIDJOBS_H
#define NIKOCRAFT_RAIDJOBS_H

#include "Define.h"
#include "ObjectGuid.h"
#include "Position.h"

class ChatHandler;
class Creature;
class Player;
class Unit;

namespace NikoCraftRaidJobs
{
    // what a job wants from a bot this tick (bot_ai::_nikoJobUpdate carries it out)
    struct Order
    {
        bool active = false; // a job has something for this bot
        bool move = false;   // walk to dest, then stand there
        bool hold = false;   // stand still: no following, no combat positioning
        bool noCast = false; // no spells of its own (channelling, clicking, skeleton form)
        bool direct = false; // straight line, no path (flying)
        float reach = 2.f;
        Position dest;
        ObjectGuid attack;   // the target the job wants hit

        bool Owns() const { return active && (move || hold || noCast); }
    };

    void LoadConfig();
    bool Enabled();
    bool HasJobs(uint32 mapId);

    void Update(Creature* bot, Player* master, uint8 roles, uint32 now, Order& out);
    bool BlocksAttack(Creature const* bot, Unit const* target);  // eggs out of reach, someone else's demon, the brain too early...
    bool KeepsOwnPhase(Creature const* bot);                     // a bot sent to another realm is not pulled back to yours

    void Describe(ChatHandler* handler, Player* player);         // .botmech jobs: who does which job right now
}

#endif
