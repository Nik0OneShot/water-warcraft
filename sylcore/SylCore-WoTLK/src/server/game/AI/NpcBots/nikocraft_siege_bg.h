/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Strand of the Ancients and Isle of Conquest for bots.
 *
 * Both maps get a wander node network generated from the navmesh (tools/bg-nodes/gen_nodes.py,
 * data/sql/custom/db_world/2026_11_24_00_nikocraft_siege_bg_nodes.sql). Node ids carry the "zone"
 * the node is in (id = base + zone * stride): areas separated by gates (SotA: beach, between the walls,
 * courtyard, inner yard, relic chamber; IoC: the island and each keep). The only links between zones
 * are gate crossings (usable once the gate is destroyed) and the IoC keep teleporters (used by the
 * keep's own side). Bots don't fight across closed gates / keep walls either.
 *
 *   SotA attackers: two lanes through the outer gates, graveyard flags on the way, the middle gates,
 *                   the Yellow Moon gate, the Chamber gate, then the Titan Relic. They wear the gates
 *                   down by planting charges. Defenders hold the gates the attackers can reach (they
 *                   use the defender portals to get in front of them) and the relic at the end.
 *   IoC: 40% of each side takes and holds the bases (workshop, docks, hangar, quarry, refinery), the
 *        rest besiege the enemy keep's front gate, then go for the keep banner and the enemy leader.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_SIEGE_BG_H
#define NIKOCRAFT_SIEGE_BG_H

#include "Define.h"

class Battleground;

namespace NikoCraftSiege
{
    bool IsSiegeBG(Battleground const* bg); // Strand of the Ancients or Isle of Conquest
}

#endif
