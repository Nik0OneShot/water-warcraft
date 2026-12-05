/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Factionless, the real one (docs/FACTIONLESS.md in the repack): a factionless character has no faction - it comes from
 * somewhere else entirely and just happens to be of a race.
 *
 * A new character's first login opens a window (the NikoCraftOrigin addon): Choose your path - the Alliance, the Horde
 * or factionless, with any race. Existing characters keep their side (they have no row here).
 * - The Alliance or the Horde against your race (a human in the Horde): a full member of that side from day one - a
 *   native race's starting standings (a human's for the Alliance, an orc's for the Horde: the side's capitals friendly,
 *   the other side's hated and at war), its language, its team (battlegrounds), its player faction, its quests, its
 *   starting zone (Northshire / the Valley of Trials) and your home there.
 * - Factionless: no side. Every faction-side reputation (the capitals, the expeditions, the battleground factions)
 *   starts Neutral and not at war; At War can be declared on any faction. Your people (one of the neutral peoples, or
 *   none) start Friendly, with their kin. You arrive at Booty Bay by ship: your people's envoy waits on the dock with a
 *   short quest to the harbormaster, who gives one free passage anywhere (or you stay). Your hearth is Booty Bay until
 *   you first reach your people's home. Friends and enemies by what you do: quests raise standing, killing a faction's
 *   members (you or your bots) lowers it (and spills over to its allies). A side's creatures without a reputation of
 *   their own (outpost soldiers, wandering bots) treat you by your average standing with that side's capitals (forced
 *   reactions). Battlegrounds and anything else that needs a team: the side that likes you more (a tie: your race's).
 * The Lich King's knight (nikocraft_deathknight.h) is left alone: a pledged knight's faction and reputations are its own.
 *
 * Core hooks (marked //NikoCraft: factionless): Player::SetFactionForRace (SetSide), Player::GetTeamId(true) and the path
 * in Player.h, ReputationMgr::GetDefaultStateFlags (RepFlags) and SetVisible (RepRaceMask), ReputationMgr::SetAtWar
 * (Overriding), Player::SatisfyQuestRace (QuestRaceMask), WorldSession::HandleMessagechatOpcode (HandleAddonMessage).
 * Its hooks: scripts/Custom/nikocraft_factionless_script.cpp. The "no faction" template: FACTION_TEMPLATE_NONE (the
 * world database and the client patch both carry it).
 *
 * Settings (npcbots.conf): NikoCraft.Factionless.Enable, NikoCraft.Factionless.KillLoss.Normal / .Elite / .Leader.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_FACTIONLESS_H
#define NIKOCRAFT_FACTIONLESS_H

#include "Define.h"
#include "SharedDefines.h"
#include <string>
#include <vector>

class ChatHandler;
class Creature;
class Player;
class Unit;
class WorldSession;
struct FactionEntry;

namespace NikoCraftFactionless
{
    // the path a character chose (Player::GetNikoPath holds the one that changes the game: 0 for its race's own side)
    enum Path : uint8
    {
        PATH_RACE        = 0,       // its race's side: a character from before, still choosing, or one that chose its race's side
        PATH_ALLIANCE    = 1,
        PATH_HORDE       = 2,
        PATH_FACTIONLESS = 3,
    };

    enum : uint32
    {
        FACTION_NONE          = 1161,   // Faction.dbc: "Factionless" (no reputation) - new, in the client patch too
        FACTION_TEMPLATE_NONE = 2240,   // FactionTemplate.dbc: ours PLAYER, friends none, enemies MONSTER

        // (the dock's envoys 930500-930520 and the harbormaster 930530 were taken out: the people and the start are picked
        // on the creation screen - 2026_11_28_12 / _13 SQL)

        // the record's flags
        FLAG_PASSAGE_USED     = 0x01,   // (the harbormaster's free passage - no longer given)
        FLAG_HOME_REACHED     = 0x02,
        FLAG_FRESH            = 0x04,   // made through the creation screen's banners: its path is set up at its first login
                                        // (the record's origin: the people picked there, joined then)
    };

    // a neutral people a factionless character can come from
    struct People
    {
        uint32 faction;             // Faction.dbc
        char const* name;
        std::vector<uint32> kin;    // close kin: Friendly too
        uint32 map;                 // its home (your hearth once you first reach it)
        float x, y, z, o;
        char const* home;           // the home's name
        uint32 tabard;              // their tabard (given when you join them), 0: none
    };

    // a place a factionless character can start in, picked on the creation screen (the harbormaster's old destinations)
    struct Start
    {
        char const* name;
        uint32 map;
        float x, y, z, o;
    };
    // the creation screen's Start row: 0 automatic (your people's home; Booty Bay with no people), 1 Booty Bay, then
    // Starts() in order
    constexpr uint8 START_AUTOMATIC = 0;
    constexpr uint8 START_BOOTY_BAY = 1;
    constexpr uint8 START_FIRST_PLACE = 2;

    void LoadConfig();
    bool Enabled();
    // world start: the records, the capitals and the rep-less side factions, both sides' mounts at every flight point
    void OnStartup();

    // ---- core hooks ----
    // Player::SetFactionForRace: a chosen side (or none) sets the team and the faction - true when it did
    bool SetSide(Player* player);
    // ReputationMgr::GetDefaultStateFlags: a chosen side's flags (a native race's), a factionless character's own
    bool RepFlags(Player const* player, FactionEntry const* faction, uint32& flags);
    // ReputationMgr::SetVisible ("never show the opposing team's factions"): the race mask that decides it
    uint32 RepRaceMask(Player const* player);
    // Player::SatisfyQuestRace: the races a character counts as (a chosen side's, or every race for a factionless one)
    uint32 QuestRaceMask(Player const* player);
    // ReputationMgr::SetAtWar: a NikoCraft module changing a war state the game keeps fixed (the Lich King's knight's pledge)
    bool Overriding();
    void OverrideWar(bool on);
    // WorldSession::HandleMessagechatOpcode: the NikoCraftOrigin window's messages (a GM's .origin choose)
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);

    // ---- script hooks (nikocraft_factionless_script.cpp) ----
    void OnLogin(Player* player);
    // a character made through the banners (its record fresh): its path set up a moment after it logs in - its first
    // login, or the next if that one was refused - and the people picked on the creation screen joined (OnLogin)
    void SetUpFresh(Player* player);
    void OnMapChanged(Player* player);
    void OnArea(Player* player);
    void OnDelete(uint32 guidLow);
    void OnReputationChange(Player* player, uint32 factionId, int32 standing);
    void OnKill(Unit* victim, Unit* killer);

    // ---- the choice ----
    // apply a path: reputations from the start, team, faction, language; travel: to the side's starting zone or to
    // Booty Bay (and the home there). False (and why) when it can't
    bool Choose(Player* player, uint8 path, uint32 origin, bool travel, std::string* error = nullptr);

    // ---- the creation screen's Factionless banner (tools/client-patch/build.py GLUE_ADDITIONS) ----
    // The screen sends only race, class and looks, so its path rides in a class it never shows: Rogue for no faction,
    // Mage for the other side. Every character is an Adventurer (classless): the class is read as the path and made the
    // Adventurer as the packet is read. A factionless character's people and start come in 4 more bytes Wow.exe's
    // 'create' patch adds to the packet (tools/client-patch/patch_exe.py): the first 4 characters of the creation
    // screen's setting nikocraftCreate - "NC", '0' + the people (0 none, else its place in Peoples() + 1), '0' + the
    // start (START_*). The character is made where it starts; its path is set up at its first login.
    constexpr uint8 CLASS_PATH_FACTIONLESS = 4;
    constexpr uint8 CLASS_PATH_OTHER_SIDE = 8;
    constexpr uint8 PATH_OTHER_SIDE = 4;            // a creation note: the side its race isn't on
    // WorldSession::HandleCharCreateOpcode, the packet just read: a path class noted and made the Adventurer; `extra`:
    // the 4 bytes after the packet's own (0: none)
    void OnCreatePacket(uint32 accountId, std::string const& name, uint8& cls, uint32 extra = 0);
    // CharacterHandler, the character just made (before it's saved): the path its creation packet carried - it is made
    // where it starts (its people's home, Booty Bay or the place picked with no faction; the side's own start for the
    // other side) and the path is kept for its first login
    void OnCharacterMade(Player* player);
    // the path (and people) a character made through the banners takes at its first login (OnCharacterMade, the self test)
    void SetFresh(Player* player, uint8 path, uint32 people = 0);
    // where a character of this race starts on this path - with no faction, from its people (Faction.dbc id) and the
    // start picked (START_*) - false: where its race starts
    bool StartFor(uint8 path, uint8 race, WorldLocation& out, uint32 people = 0, uint8 start = START_AUTOMATIC);
    std::vector<Start> const& Starts();
    // the choices noted at a character's creation (path 0: its race's side) - TakeCreated removes them
    uint8 CreatedPath(uint32 accountId, std::string const& name);
    uint8 TakeCreated(uint32 accountId, std::string const& name);
    uint8 TakeCreated(uint32 accountId, std::string const& name, uint32& people, uint8& start);
    // a factionless character without a people joins one (the people picked on the creation screen, at its first login):
    // its standing (and its kin's) Friendly, its people's tabard, its home its people's (false + why)
    bool JoinPeople(Player* player, uint32 faction, std::string* error = nullptr);
    // back to its race's side, no record (a GM's, the self test's)
    void Reset(Player* player);
    // choose again: the window opens (a GM's; it starts the character's reputations over when it chooses)
    void Reopen(Player* player);

    bool HasRecord(Player const* player);
    bool Pending(Player const* player);         // the window waits for its choice
    uint8 PathOf(Player const* player);         // the stored path (PATH_RACE while choosing or without a record)
    uint8 FlagsOf(Player const* player);
    void SetFlag(Player* player, uint8 flag);
    bool Factionless(Player const* player);     // factionless and not the Lich King's knight

    // the side that likes a factionless character more (average standing with the capitals; a tie: its race's)
    TeamId PreferredTeam(Player const* player);
    // the side a character fights for in battlegrounds
    TeamId BattlegroundTeam(Player const* player);
    // average standing with a side's capitals
    // the forced reactions of a factionless character: the side's rep-less factions by its standing (none in a
    // battleground or arena) - applied and sent
    void UpdateReactions(Player* player);
    // the player faction template a character wears for a side (its race's when the race is of that side)
    uint32 SideFactionTemplate(uint8 race, TeamId side);

    std::vector<People> const& Peoples();
    People const* PeopleOf(uint32 faction);
    int32 PeopleIndex(uint32 faction);

    // ---- GM / tests ----
    void HandleCommand(ChatHandler* handler, Player* target, std::string const& sub, std::string const& arg1, std::string const& arg2);
}

#endif
