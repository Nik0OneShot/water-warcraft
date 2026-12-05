/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Compatibility shim: newer AzerothCore versions have a data-driven RaceMgr.
 * SylCore's AzerothCore base uses the fixed race masks from SharedDefines.h,
 * so this maps the sRaceMgr calls used by ported NPCBots code onto those.
 */

#ifndef NIKOCRAFT_RACEMGR_COMPAT_H
#define NIKOCRAFT_RACEMGR_COMPAT_H

#include "SharedDefines.h"

class RaceMgr
{
public:
    static RaceMgr* instance()
    {
        static RaceMgr instance;
        return &instance;
    }

    [[nodiscard]] uint32 GetPlayableRaceMask() const { return RACEMASK_ALL_PLAYABLE; }
    [[nodiscard]] uint32 GetAllianceRaceMask() const { return RACEMASK_ALLIANCE; }
    [[nodiscard]] uint32 GetHordeRaceMask() const { return (RACEMASK_HORDE); }
    [[nodiscard]] uint8 GetMaxRaces() const { return MAX_RACES; }
};

#define sRaceMgr RaceMgr::instance()

#endif
