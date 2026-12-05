/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Daily routines for the roaming regulars, so the world looks lived in:
 *
 *   - town trips: every so often (more often in the evening) a regular walks to the nearest town of its
 *     side, sells its loot / repairs at a vendor, rests at the inn (longer at night) or, in the evening,
 *     dances and chats in front of it;
 *   - flight paths: from a town with a flight master a regular may fly a real taxi route, on the right
 *     mount, to another flight master in its level range and carry on from there;
 *   - campfires: at night, out in the wild, regulars make camp for a while;
 *   - gathering: herbalists and miners (about half the regulars) pick herbs and mine veins they pass -
 *     never one a player is close to.
 *
 * Evening = 18:00-23:59, night = 00:00-06:59, server local time.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_ROUTINES_H
#define NIKOCRAFT_ROUTINES_H

#include "Define.h"
#include "SharedDefines.h"

namespace NikoCraftRoutines
{
    void LoadConfig();
    bool Enabled();
    bool FlightsEnabled();
    bool GatheringEnabled();
    bool CampfiresEnabled();
    uint32 TownMinutes();

    enum DayPart : uint8
    {
        DAYPART_DAY,
        DAYPART_EVENING,
        DAYPART_NIGHT
    };
    DayPart CurrentDayPart();
    uint32 NearestTown(uint32 mapId, TeamId team, float x, float y, bool capitalsFirst); // wander node id, 0 if none
    char const* DayPartName(DayPart part);
}

#endif
