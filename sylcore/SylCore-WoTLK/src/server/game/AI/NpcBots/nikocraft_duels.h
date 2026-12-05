/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Duels with and between bots. Real duels are player-only, so NikoCraft runs its own:
 *   - regulars (persistent roaming bots) of the same faction duel each other near you every few minutes
 *   - regulars sometimes challenge you (accept with /bow at them or .duel accept)
 *   - .duel challenges the bot you target: a regular of your faction or one of your hired bots (sparring);
 *     bots accept or decline by courage, mood, quirk and level
 * During a duel only the two duelists can hurt each other (Unit::_IsValidAttackTarget bypass); a bot that
 * duels you turns neutral (yellow) so your client lets you attack it. A blow that would kill leaves the loser
 * at 1 health and ends the duel. Leaving the flag area (60 yd) forfeits, 2 minutes is a draw, anyone else
 * joining in (or a mob attacking) cancels it. A duel flag marks the spot.
 * Settings: NpcBot.NikoCraft.Duels.* (scripts/Custom/nikocraft_duels_script.cpp wires the hooks).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_DUELS_H
#define NIKOCRAFT_DUELS_H

#include "Define.h"
#include "ObjectGuid.h"

class ChatHandler;
class Creature;
class Player;
class Unit;

namespace NikoCraftDuels
{
    void LoadConfig();
    bool Enabled();

    // hot paths (any thread)
    bool AnyFighting();                                   // cheap: is any duel in the fighting phase
    bool AreDueling(Unit const* a, Unit const* b);        // a and b (or their pets) fight each other in a duel
    ObjectGuid FightingOpponent(Unit const* u);           // who u is fighting in a duel, or empty
    bool IsBusy(Unit const* u);                           // in a duel (countdown or fight): hold position, keep faction
    void OnDamage(Unit* attacker, Unit* victim, uint32& damage); // lethal blows end the duel, outsiders cancel it

    // world thread
    void Update(uint32 diff);

    // commands / emotes
    void PlayerChallenge(ChatHandler* handler, Player* player, Creature* bot);
    bool PlayerAccept(Player* player, Creature const* fromBot = nullptr); // false: no pending challenge
    bool PlayerDecline(Player* player);
}

#endif
