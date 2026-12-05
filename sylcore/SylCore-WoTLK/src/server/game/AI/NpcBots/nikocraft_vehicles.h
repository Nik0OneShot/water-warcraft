/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Vehicles for bots.
 *
 *   - every vehicle a bot drives or guns uses its abilities: lobbed shots (demolishers, catapults, cannons, glaive
 *     throwers) at enemies or at gates and walls, rams and steam rushes when close, frontal cones (Sonic Horn),
 *     interrupts (Electroshock), self area attacks, speed boosts, repair kits and shields - read from the spell data,
 *     so it works for any vehicle;
 *   - your hired bots in vehicles (Flame Leviathan's siege engines, demolishers and choppers, gunship cannons...)
 *     now fight with them, flee the Leviathan when it pursues them and interrupt its Flame Vents;
 *   - battleground and Wintergrasp bots crew vehicles: attackers take a free demolisher / siege engine / catapult /
 *     glaive thrower of their side, drive it to the next enemy gate or wall and break it; defenders man cannons when
 *     attackers come close; in Wintergrasp the attackers build vehicles at their workshops (within the vehicle cap).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_VEHICLES_H
#define NIKOCRAFT_VEHICLES_H

#include "Define.h"

namespace NikoCraftVehicles
{
    void LoadConfig();
    bool Enabled();
}

#endif
