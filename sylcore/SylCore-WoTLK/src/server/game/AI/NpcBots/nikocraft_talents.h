/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Refunding one talent point (right-click in the wide talent window, addon/NikoCraftTalents), free.
 *
 * A classless character's points in any tree of a class open the rows of all that class's trees: 50 points in Arms open
 * the last rows of Fury and Protection too (taking a talent there still costs its points). Another class's trees
 * count on their own.
 *
 * Only a point the tree can spare comes back:
 *   - no talent that depends on this one may be left short of the rank it needs;
 *   - every talent with points must still have 5 points per row in the rows above it.
 * Not in combat; your own class's trees only - every tree for a classless character (nikocraft_classless.h) - and
 * not pet talents (those still reset at the stable master).
 * A rank comes off the way learning puts one on (the spell, the auras, what it taught, the point counter).
 *
 * A classless character's window shows every class's trees, which the client's talent API doesn't know, so it
 * learns and reads ranks through the server too.
 *
 * The addon whispers itself addon messages with the prefix "NCTalents" (ChatHandler.cpp hands them here):
 *   client -> server                    server -> client
 *   R<tab>talentId    refund a point    R<tab>1|0<tab>message, then the state
 *   L<tab>talentId    learn a point     R<tab>1|0<tab>message, then the state
 *   Q                 the state         S<tab>part<tab>last 0|1<tab>classless 0|1<tab>deathknight 0|1<tab>id:rank,id:rank...
 * The state is every talent with points in the active spec, in parts of up to 200 characters; a window rebuilds
 * its ranks from part 1 to the part marked last.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_TALENTS_H
#define NIKOCRAFT_TALENTS_H

#include "Define.h"

#include <string>

class Player;
class WorldSession;

namespace NikoCraftTalents
{
    // do points in one talent tree open the rows of the other? The same tree; for a classless character, any two trees
    // of the same class (Arms, Fury and Protection grow together - another class's don't). Player::LearnTalent too
    bool SharesRows(Player const* player, uint32 tabA, uint32 tabB);

    // ChatHandler.cpp, world thread: true if msg was one of the talent window's addon messages (handled)
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);

    // one point of a talent (Talent.dbc id) back to the player, free; message says what happened or why not
    bool Refund(Player* player, uint32 talentId, std::string& message);

    // one more point in a talent, by the usual rules (free points, rank order, prerequisites, 5 per row); message
    // says what happened or why not
    bool Learn(Player* player, uint32 talentId, std::string& message);

    // points in a talent in the active spec (0: none)
    uint32 Rank(Player const* player, uint32 talentId);
}

#endif
