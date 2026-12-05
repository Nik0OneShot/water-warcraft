/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The Death Knight conversion - classless, phase 3 (docs/CLASSLESS.md in the repack).
 *
 * A classless Adventurer (nikocraft_classless.h) of level 60 or more becomes a Death Knight through a questline:
 *   1. An Unholy Summons     Haldor the Pale, a cultist hiding north of the Ruins of Lordaeron (outside the
 *                            Undercity - the Alliance can reach him) sends you to Mordelyn the Hollow at the
 *                            gates of Stratholme.
 *   2. The Dreadlord's Mask  Mordelyn: slay 20 of the Scarlet Crusade in Stratholme (the Crimson soldiers give
 *                            the kill credit) and stand before Grand Crusader Dathrohan. You don't fight him: he
 *                            drops the mask and Balnazzar talks to you (a watcher at his spot hides him and brings
 *                            a friendly Balnazzar for five minutes).
 *   3. Kneel Before the King Balnazzar sends you to the Lich King, who waits for you alone in Acherus (a phase of
 *                            your own). Refuse him and you are back at Stratholme's gates (Mordelyn sends you
 *                            again). Submit (the gossip asks you to confirm) and he kills you: the screen goes
 *                            black, you learn Death Gate, a message tells you what happened and you are logged out.
 *                            The character is a Death Knight when it logs back in - in Acherus.
 * The class is written by the character's save (Player::_SaveCharacter asks SavedClass): from the moment it
 * submitted, every save - the logout's - writes Death Knight, while the character in the world stays an
 * Adventurer until it is gone. A character that has the last quest but not the class (a crash before the save)
 * is logged out again at its next login to finish it.
 *
 * Converted Death Knights stay classless (every class's trainers, trees and gear, plus the Death Knight's). Their
 * talent points are the classless ones in Acherus too (the stock rule there - points from the starting quests -
 * is for Death Knights made at level 55).
 *
 * Then NikoCraft's own starter chain, The Lich King's Due, in the stock starting quests' place (those stay hidden
 * from a converted Death Knight):
 *   1. Risen                     the Lich King in Acherus sends you to Instructor Razuvious.
 *   2. Etched in Runes           engrave a rune on your weapon at a runeforge (Runeforging gives the credit).
 *   3. What the Dreadlord Hid    the Lich King sends you back to Mordelyn at Stratholme's gates.
 *   4. Unmasked                  kill Balnazzar this time (the Grand Crusader's fight as the game has it) - his horn.
 *   5. The Voice Goes Quiet      the Lich King's voice is gone from you; Velric Thorne, Knight of the Ebon Blade, waits
 *                                by the gates. The fork: a branch that stays with the Lich King (Northrend, hostile
 *                                to everyone) may start here once NikoCraft is factionless.
 *   6. The Ebon Hold             Highlord Darion Mograine in Acherus above the Eastern Plaguelands.
 *   7. Knight of the Ebon Blade  15 Scourge in the Plaguelands (your bots' kills count) - the tabard, a deathcharger.
 *
 * The fork (2026-11-28): The Voice Remains, beside The Voice Goes Quiet - the pledge makes the knight the Lich King's,
 * hostile to every side, Acherus its home. Its questline in Northrend (the knight's own Lich King by the throne): Valiance
 * Keep, Warsong Hold, Wintergarde's dead raised, the Ebon Blade's deserters, the Argent Crusade in Zul'Drak, the guard at
 * Icecrown Citadel's door, the armies before the Wrathgate, and their two leaders - the knight becomes his champion.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_DEATHKNIGHT_H
#define NIKOCRAFT_DEATHKNIGHT_H

#include "Define.h"

class Creature;
class Player;
class WorldLocation;

namespace NikoCraftDeathKnight
{
    enum : uint32
    {
        QUEST_SUMMONS     = 930001,
        QUEST_MASK        = 930002,
        QUEST_KNEEL       = 930003,

        NPC_HALDOR        = 930001,
        NPC_MORDELYN      = 930002,
        NPC_BALNAZZAR     = 930003,     // the friendly one the watcher brings
        NPC_LICH_KING     = 930004,     // the one waiting in Acherus
        NPC_WATCHER       = 930005,     // stands at Grand Crusader Dathrohan's spot in Stratholme
        CREDIT_SCARLET    = 930006,     // the Crimson soldiers' KillCredit1
        CREDIT_KNEEL      = 930007,
        CREDIT_CONFRONT   = 930008,

        SCARLET_NEEDED    = 20,

        // the starter chain, The Lich King's Due (2026_11_27_01_nikocraft_dk_starter.sql)
        QUEST_RISEN       = 930011,
        QUEST_RUNES       = 930012,
        QUEST_DREADLORD   = 930013,
        QUEST_UNMASKED    = 930014,
        QUEST_VOICE       = 930015,     // the fork (a branch loyal to the Lich King may start here one day)
        QUEST_EBON_HOLD   = 930016,
        QUEST_EBON_BLADE  = 930017,
        NPC_VELRIC        = 930011,     // Knight of the Ebon Blade, by Stratholme's gates
        CREDIT_RUNE       = 930012,
        CREDIT_SCOURGE    = 930013,
        ITEM_HORN         = 930011,     // Balnazzar drops it for a knight on Unmasked
        SCOURGE_NEEDED    = 15,
        PHASE_THRONE      = 256,        // the Lich King's scene in Acherus: no stock creature there uses it
        // the Lich King's knight (2026-11-28, docs/CLASSLESS.md): the branch that keeps his voice
        QUEST_LOYAL       = 930018,     // The Voice Remains - Mordelyn, beside The Voice Goes Quiet (one or the other)
        NPC_QUARTERMASTER = 930030,     // in Acherus, the throne's phase: a vendor who repairs (930020 is the Sentient Chest)
        NPC_INNKEEPER     = 930031,     // ... makes Acherus your home
        NPC_GRYPHON       = 930032,     // ... the Lich King's wings: Icecrown, Stratholme's gates
        FACTION_SCOURGE_PLAYER = 2023,  // Scourge Invaders: a player's side hostile to everyone but the Scourge
        MIN_LEVEL         = 60,

        // the knight's questline in Northrend (2026-11-28, 2026_11_28_30_nikocraft_dk_knight.sql): the knight's own Lich
        // King by the throne gives and takes every quest, one after the other (the first after the pledge)
        QUEST_KNIGHT_VALIANCE   = 930700,   // Valiance Keep: 15 of the Valiance Expedition, General Arlos
        QUEST_KNIGHT_WARSONG    = 930701,   // Warsong Hold: 15 of the Warsong Offensive, Overlord Razgor
        QUEST_KNIGHT_HARVEST    = 930702,   // Wintergarde Keep: 12 defenders slain - each rises as the knight's ghoul
        QUEST_KNIGHT_DESERTERS  = 930703,   // 8 Knights of the Ebon Blade, anywhere in Northrend
        QUEST_KNIGHT_CRUSADE    = 930704,   // Zul'Drak: 12 of the Argent Crusade, Crusade Commander Korfax
        QUEST_KNIGHT_DOOR       = 930705,   // 6 of the guard before Icecrown Citadel's gates
        QUEST_KNIGHT_WRATHGATE  = 930706,   // 8 at Fordragon Hold, 8 at the Kor'kron Vanguard
        QUEST_KNIGHT_CHAMPION   = 930707,   // Highlord Bolvar Fordragon, Saurfang the Younger: a title, a mount, a tabard
        NPC_KNIGHT_LICH_KING    = 930700,   // the knight's Master, by the throne (the knights' phase)
        CREDIT_KNIGHT_VALIANCE  = 930701,   // the credits KnightKillCredit gives
        CREDIT_KNIGHT_WARSONG   = 930702,
        CREDIT_KNIGHT_RAISED    = 930703,
        CREDIT_KNIGHT_DESERTER  = 930704,
        CREDIT_KNIGHT_CRUSADE   = 930705,
        CREDIT_KNIGHT_DOOR      = 930706,
        CREDIT_KNIGHT_FORDRAGON = 930707,
        CREDIT_KNIGHT_KORKRON   = 930708,
        NPC_WINGKEEPER          = 930710,   // Bonewing Keeper: the Master's wings at a Scourge post in Northrend
        NPC_VAULTKEEPER         = 930711,   // the knight's bank in Acherus (the knights' phase)
        NPC_RISEN_DEFENDER      = 27284,    // Risen Wintergarde Defender: what a slain defender of Wintergarde rises as
        ITEM_DEATHCHARGER_REINS = 13335,    // the last quest's mount: Rivendare's Deathcharger
        TITLE_CHAMPION          = 129,      // CharTitles: "%s, Champion of the Frozen Wastes"
        PHASE_KNIGHT            = 512,      // Acherus: the knights' own bit (nothing stock uses it) - its Master and its vault
        PHASE_KNIGHT_HOME       = PHASE_THRONE | PHASE_KNIGHT,  // a knight in Acherus: the throne's phase and its own
    };

    // the Master's wings: Wingmaster Kral in Acherus and a Bonewing Keeper at each Scourge post in Northrend fly a knight to
    // any of these (Acherus first, then Stratholme's gates, then the posts) - each spot a Scourge creature's own spawn point
    struct KnightFlight
    {
        char const* gossip;     // what the knight asks for
        uint32 map, zone;       // zone 0: not checked (Acherus)
        float x, y, z, o;
    };
    KnightFlight const* KnightFlights(uint32& count);

    // went through the conversion: the last quest is rewarded
    bool Converted(Player const* player);
    // submitted, not logged out yet: its saves write Death Knight
    bool Pending(Player const* player);
    void MarkPending(Player const* player);
    void ClearPending(Player const* player);
    // the class Player::_SaveCharacter writes
    uint8 SavedClass(Player const* player);

    // ---- the Lich King's knight ----
    // pledged to him (The Voice Remains rewarded)
    bool Loyal(Player const* player);
    // on The Voice Remains, not rewarded yet
    bool OnLoyalQuest(Player const* player);
    // the pledge: every reputation hated and at war (the Scourge's aside), then the allegiance
    void Pledge(Player* player);
    // the allegiance, at each login and map change: the Scourge's side (a battleground or arena keeps your race's), the
    // Scourge friendly, the living without a reputation (the Wrathgate's armies, the generic Alliance and Horde) forced
    // hostile, your bots with you, Acherus in the throne's phase and the knights' own (your services and your Master there)
    void ApplyAllegiance(Player* player);
    // where the Master's wings set a knight down beneath Icecrown Citadel: the post on the plaza before its gates (among the
    // Citadel's watchers, 190 yards from the gate's guard - the Crusade and the Ebon Blade, hostile to a knight)
    // a kill by the knight or its bots that counts for its questline: the credit it gives (0: none). The camps: the living
    // (humanoids) of a quest's faction, in its circle or zone, while that quest is under way
    uint32 KnightKillCredit(Player const* killer, Creature const* killed);
}

#endif
