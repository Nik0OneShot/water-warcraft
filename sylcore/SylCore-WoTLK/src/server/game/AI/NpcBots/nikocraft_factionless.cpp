/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Factionless, the real one - see nikocraft_factionless.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_factionless.h"
#include "botmgr.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Log.h"
#include "Map.h"
#include "MapMgr.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Player.h"
#include "ReputationMgr.h"
#include "StringFormat.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include "nikocraft_deathknight.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace NikoCraftFactionless
{
    namespace
    {
        bool s_enabled = true;
        int32 s_lossNormal = 25, s_lossElite = 100, s_lossLeader = 1000;
        thread_local bool t_overriding = false;     // ReputationMgr lets a NikoCraft module change a fixed war state

        // a character's choice (characters.nikocraft_origin): every row is read at startup and kept here - the core
        // asks while the character loads (its faction, its reputations' flags), before any query could answer
        struct Record
        {
            uint8 path = PATH_RACE;     // PATH_RACE: the window waits
            uint32 origin = 0;
            uint8 flags = 0;
        };
        std::unordered_map<uint32, Record> s_records;
        // what the creation screen chose, by account and name, until the character is made
        struct Created
        {
            uint8 path = 0;
            uint32 people = 0;          // Faction.dbc id, 0: none
            uint8 start = START_AUTOMATIC;
        };
        std::mutex s_createdLock;
        std::map<std::pair<uint32, std::string>, Created> s_created;
        // the forced reactions last applied to a character (so they're sent only when they change)
        struct Applied
        {
            bool on = false;
            ReputationRank rank[2] = { REP_NEUTRAL, REP_NEUTRAL };
        };
        std::unordered_map<uint32, Applied> s_applied;
        std::shared_mutex s_lock;

        // the capitals of each side (Faction.dbc): Stormwind, Ironforge, Darnassus, Gnomeregan, the Exodar; Orgrimmar,
        // the Undercity, Thunder Bluff, Darkspear, Silvermoon
        std::vector<uint32> const s_capitals[2] = { { 72, 47, 69, 54, 930 }, { 76, 68, 81, 530, 911 } };
        uint32 const MAIN_CAPITAL[2] = { 72, 76 };   // what killing a side's rep-less creature costs you with
        std::vector<uint32> s_repless[2];            // a side's factions without reputation (found at startup)
        std::vector<uint32> s_side;                  // reputations that belong to one side (found at startup)

        // a chosen side's native race: its starting standings, its player faction, its starting zone
        uint8 const NATIVE_RACE[2] = { RACE_HUMAN, RACE_ORC };
        // the side's language: Common / Orcish (skill, spell)
        uint32 const LANGUAGE[2][2] = { { 98, 668 }, { 109, 669 } };
        // Booty Bay's flight points (Alliance, Horde): a factionless character knows both
        uint32 const BOOTY_BAY_TAXI[2] = { 19, 18 };

        constexpr int32 FRIENDLY = 3000;
        std::string const PREFIX = "NCOrigin\t";

        // Booty Bay: where a character with no faction and no people starts (the dock), and its first home (the inn)
        WorldLocation const BOOTY_BAY_DOCK(0, -14290.0f, 538.0f, 9.1f, 2.6f);
        WorldLocation const BOOTY_BAY_INN(0, -14457.7f, 495.3f, 15.2f, 3.98f);

        // the peoples - the creation screen's Your People row (tools/client-patch/build.py NIKOCRAFT_PEOPLES) and the addon
        // (addon/NikoCraftOrigin/Origin.lua) list the same, in this order
        std::vector<People> const s_peoples = {
            { 169,  "the Steamwheedle Cartel", { 21, 369, 470, 577 }, 0, -14457.7f, 495.3f, 15.2f, 3.98f, "Booty Bay", 0 },
            { 609,  "the Cenarion Circle", { 942 }, 1, 7797.4f, -2574.3f, 488.6f, 0.0f, "Nighthaven, Moonglade", 0 },
            { 576,  "Timbermaw Hold", {}, 1, 7025.6f, -2135.7f, 586.5f, 2.3f, "Timbermaw Hold", 0 },
            { 59,   "the Thorium Brotherhood", {}, 0, -6513.6f, -1183.8f, 309.3f, 2.2f, "Thorium Point", 0 },
            { 87,   "the Bloodsail Buccaneers", {}, 0, -15024.5f, 269.4f, 7.6f, 0.6f, "Fleet Master Firallon's flagship", 0 },
            { 529,  "the Argent Dawn", { 1106 }, 0, 2251.3f, -5345.0f, 87.0f, 1.9f, "Light's Hope Chapel", 22999 },
            { 270,  "the Zandalar Tribe", {}, 0, -11812.3f, 1260.9f, 6.1f, 4.3f, "Yojamba Isle", 0 },
            { 349,  "Ravenholdt", {}, 0, 27.6f, -1625.3f, 204.0f, 3.1f, "Ravenholdt Manor", 0 },
            { 909,  "the Darkmoon Faire", {}, 0, -9554.4f, 81.8f, 59.0f, 1.1f, "the faire grounds by Goldshire", 0 },
            { 809,  "the Shen'dralar", {}, 1, -3521.3f, 1085.2f, 161.1f, 4.7f, "Dire Maul, Feralas", 0 },
            { 933,  "the Consortium", {}, 530, 4181.3f, 3050.6f, 336.9f, 2.9f, "the Stormspire, Netherstorm", 31776 },
            { 970,  "Sporeggar", {}, 530, 221.3f, 8577.2f, 24.7f, 4.5f, "Sporeggar, Zangarmarsh", 31775 },
            { 1038, "Ogri'la", {}, 530, 2278.7f, 7330.6f, 366.8f, 5.5f, "Ogri'la, Blade's Edge", 0 },
            { 935,  "the Sha'tar", {}, 530, -1837.1f, 5469.4f, -12.3f, 4.1f, "the Terrace of Light, Shattrath", 0 },
            { 1011, "Lower City", {}, 530, -2073.2f, 5325.6f, -37.2f, 3.8f, "Lower City, Shattrath", 31778 },
            { 1073, "the Kalu'ak", {}, 571, 749.8f, -2941.1f, 7.4f, 0.2f, "Kamagua, the Howling Fjord", 0 },
            { 1105, "the Oracles", {}, 571, 5650.8f, 4551.0f, -134.8f, 1.2f, "Rainspeaker Canopy, Sholazar", 0 },
            { 1104, "the Frenzyheart Tribe", {}, 571, 5263.8f, 4511.3f, -84.7f, 2.5f, "Frenzyheart Hill, Sholazar", 0 },
            { 1091, "the Wyrmrest Accord", {}, 571, 3549.4f, 379.4f, 52.3f, 1.9f, "Wyrmrest Temple, Dragonblight", 43156 },
            { 1119, "the Sons of Hodir", {}, 571, 7345.9f, -2813.0f, 798.6f, 1.5f, "Dun Niffelem, the Storm Peaks", 0 },
            { 1090, "the Kirin Tor", {}, 571, 5807.98f, 588.49f, 660.94f, 1.67f, "Dalaran", 43157 },
        };

        // the places a factionless character can start in (the creation screen's Start row lists the same, in this order -
        // tools/client-patch/build.py NIKOCRAFT_STARTS)
        std::vector<Start> const s_starts = {
            // the starting lands
            { "Northshire Valley", 0, -8921.09f, -119.135f, 82.195f, 5.83f },
            { "Coldridge Valley", 0, -6231.77f, 332.993f, 383.171f, 0.48f },
            { "Shadowglen", 1, 10334.0f, 833.902f, 1326.11f, 3.62f },
            { "Ammen Vale", 530, -4021.4f, -13582.1f, 54.7153f, 2.07f },
            { "the Valley of Trials", 1, -601.294f, -4296.76f, 37.8115f, 1.65f },
            { "Deathknell", 0, 1843.5f, 1590.0f, 93.2971f, 3.09f },
            { "Camp Narache", 1, -2919.35f, -264.535f, 53.6197f, 0.41f },
            { "Sunstrider Isle", 530, 10331.1f, -6235.42f, 26.7759f, 1.95f },
            // the Alliance's lands
            { "Westfall", 0, -10235.2f, 1222.47f, 43.6252f, 6.24f },
            { "Elwynn Forest", 0, -9617.06f, -288.949f, 57.3053f, 4.73f },
            { "Dun Morogh", 0, -5451.55f, -656.992f, 392.675f, 0.67f },
            { "Teldrassil", 1, 10111.3f, 1557.73f, 1324.33f, 4.04f },
            { "Azuremyst Isle", 530, -4216.87f, -12336.9f, 4.34247f, 6.02f },
            { "Stormwind City", 0, -8833.38f, 628.628f, 94.0066f, 1.07f },
            // the Horde's lands
            { "Durotar", 1, 1007.78f, -4446.22f, 11.2022f, 0.21f },
            { "the Barrens", 1, 884.54f, -3548.45f, 91.8532f, 2.96f },
            { "Tirisfal Glades", 0, 2036.02f, 161.331f, 33.8674f, 0.14f },
            { "Mulgore", 1, -2192.62f, -736.317f, -13.3274f, 0.49f },
            { "Eversong Woods", 530, 9079.92f, -7193.23f, 55.6013f, 5.95f },
            { "Orgrimmar", 1, 1629.85f, -4373.64f, 31.5573f, 3.70f },
            // the neutral towns
            { "Ratchet", 1, -956.664f, -3754.71f, 5.33239f, 1.0f },
            { "Gadgetzan", 1, -7177.15f, -3785.34f, 8.36981f, 6.10f },
            { "Everlook", 1, 6725.69f, -4619.44f, 720.909f, 4.67f },
            { "Cenarion Hold", 1, -6818.09f, 733.814f, 41.5661f, 2.31f },
            { "Thorium Point", 0, -6506.47f, -1149.95f, 307.708f, 4.18f },
            { "Light's Hope Chapel", 0, 2279.65f, -5310.01f, 87.0759f, 5.08f },
            { "Shattrath City", 530, -1838.16f, 5301.79f, -12.428f, 5.95f },
            { "Area 52", 530, 3043.33f, 3681.33f, 143.065f, 5.07f },
            { "Dalaran", 571, 5807.98f, 588.487f, 660.94f, 1.67f },
            // wild lands, for the strong
            { "Stranglethorn Vale", 0, -12644.3f, -377.411f, 10.1021f, 6.10f },
            { "Tanaris", 1, -7931.2f, -3414.28f, 80.7365f, 0.67f },
            { "Un'Goro Crater", 1, -7943.22f, -2119.09f, -218.343f, 6.07f },
            { "Silithus", 1, -7426.87f, 1005.31f, 1.13359f, 2.96f },
            { "the Eastern Plaguelands", 0, 2300.97f, -4613.36f, 73.6231f, 0.37f },
            { "Hellfire Peninsula", 530, -211.237f, 4278.54f, 86.5678f, 4.60f },
            { "Nagrand", 530, -1145.95f, 8182.35f, 3.60249f, 6.13f },
            { "the Borean Tundra", 571, 3256.57f, 5278.23f, 40.8046f, 0.25f },
            { "the Howling Fjord", 571, 1902.15f, -4883.91f, 171.363f, 3.12f },
            { "Dragonblight", 571, 4379.66f, 1056.62f, 150.566f, 4.33f },
        };

        int SideIndex(TeamId side) { return side == TEAM_HORDE ? 1 : 0; }
        TeamId PathTeam(uint8 path) { return path == PATH_HORDE ? TEAM_HORDE : TEAM_ALLIANCE; }

        Record Get(uint32 guid)
        {
            std::shared_lock lock(s_lock);
            auto const it = s_records.find(guid);
            return it != s_records.end() ? it->second : Record{};
        }

        bool Find(uint32 guid, Record& out)
        {
            std::shared_lock lock(s_lock);
            auto const it = s_records.find(guid);
            if (it == s_records.end())
                return false;
            out = it->second;
            return true;
        }

        void Store(uint32 guid, Record const& r)
        {
            {
                std::unique_lock lock(s_lock);
                s_records[guid] = r;
            }
            CharacterDatabase.Execute(Acore::StringFormat("REPLACE INTO `nikocraft_origin` (`guid`, `path`, `origin`, `flags`) VALUES ({}, {}, {}, {})",
                guid, uint32(r.path), r.origin, uint32(r.flags)));
        }

        void Erase(uint32 guid)
        {
            {
                std::unique_lock lock(s_lock);
                s_records.erase(guid);
                s_applied.erase(guid);
            }
            CharacterDatabase.Execute(Acore::StringFormat("DELETE FROM `nikocraft_origin` WHERE `guid` = {}", guid));
        }

        // the path that changes the game: a side chosen against your race, or none (a side of your race's own is stock)
        uint8 Effective(Record const& r, uint8 race)
        {
            if (!s_enabled)
                return PATH_RACE;
            if (r.path == PATH_FACTIONLESS)
                return PATH_FACTIONLESS;
            if (r.path == PATH_ALLIANCE || r.path == PATH_HORDE)
                return Player::TeamIdForRace(race) == PathTeam(r.path) ? uint8(PATH_RACE) : r.path;
            return PATH_RACE;
        }

        // Faction.dbc's per race / class entries, the way ReputationMgr reads them
        int MatchIndex(FactionEntry const* f, uint32 raceMask, uint32 classMask)
        {
            for (int i = 0; i < 4; ++i)
                if ((f->BaseRepRaceMask[i] & raceMask || (f->BaseRepRaceMask[i] == 0 && f->BaseRepClassMask[i] != 0)) &&
                    (f->BaseRepClassMask[i] & classMask || f->BaseRepClassMask[i] == 0))
                    return i;
            return -1;
        }

        int32 BaseFor(FactionEntry const* f, uint32 raceMask, uint32 classMask)
        {
            int const i = MatchIndex(f, raceMask, classMask);
            return i < 0 ? 0 : f->BaseRepValue[i];
        }

        uint32 FlagsFor(FactionEntry const* f, uint32 raceMask, uint32 classMask)
        {
            int const i = MatchIndex(f, raceMask, classMask);
            return i < 0 ? 0 : f->ReputationFlags[i];
        }

        uint32 RaceBit(uint8 race) { return 1u << (race - 1); }

        bool IsSide(uint32 faction)
        {
            return std::binary_search(s_side.begin(), s_side.end(), faction);
        }

        bool IsCapital(uint32 faction, int& side)
        {
            for (int s = 0; s < 2; ++s)
                if (std::find(s_capitals[s].begin(), s_capitals[s].end(), faction) != s_capitals[s].end())
                {
                    side = s;
                    return true;
                }
            return false;
        }

        // average standing with a side's capitals; `changed` (when set) counts at `standing` (a change on its way in)
        int32 Standing(Player const* player, int side, uint32 changed = 0, int32 standing = 0)
        {
            ReputationMgr const& rep = player->GetReputationMgr();
            int64 sum = 0;
            for (uint32 id : s_capitals[side])
                sum += id == changed ? standing : rep.GetReputation(id);
            return int32(sum / int64(s_capitals[side].size()));
        }

        // at war with most of a side's capitals
        bool AtWarWith(Player const* player, int side)
        {
            ReputationMgr const& rep = player->GetReputationMgr();
            size_t n = 0;
            for (uint32 id : s_capitals[side])
                if (rep.IsAtWar(id))
                    ++n;
            return n * 2 > s_capitals[side].size();
        }

        TeamId Preferred(Player const* player, uint32 changed = 0, int32 standing = 0)
        {
            int32 const a = Standing(player, 0, changed, standing), h = Standing(player, 1, changed, standing);
            if (a != h)
                return a > h ? TEAM_ALLIANCE : TEAM_HORDE;
            return Player::TeamIdForRace(player->getRace(true));
        }

        bool InBattleground(Player const* player)
        {
            Map const* map = player->FindMap();
            return map && map->IsBattlegroundOrArena();
        }

        void Send(Player* player, std::string const& body)
        {
            std::string msg = PREFIX + body;
            if (msg.size() > 254)
                msg.resize(254);
            WorldPacket data;
            ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
            player->SendDirectMessage(&data);
        }

        void Tell(Player* player, std::string const& text)
        {
            if (player && player->GetSession())
                ChatHandler(player->GetSession()).SendSysMessage(text);
        }

        // the window: the character's race and its race's side
        void SendOpen(Player* player)
        {
            ChrRacesEntry const* race = sChrRacesStore.LookupEntry(player->getRace(true));
            Send(player, Acore::StringFormat("O\t{}\t{}", Player::TeamIdForRace(player->getRace(true)) == TEAM_HORDE ? "H" : "A",
                race && race->name[0] ? race->name[0] : "?"));
        }

        void Bind(Player* player, WorldLocation const& loc)
        {
            uint32 const area = sMapMgr->GetAreaId(PHASEMASK_NORMAL, loc.GetMapId(), loc.GetPositionX(), loc.GetPositionY(), loc.GetPositionZ());
            player->SetHomebind(loc, area);
            WorldPacket data(SMSG_BINDPOINTUPDATE, 4 + 4 + 4 + 4 + 4);
            data << float(loc.GetPositionX());
            data << float(loc.GetPositionY());
            data << float(loc.GetPositionZ());
            data << uint32(loc.GetMapId());
            data << uint32(area);
            player->SendDirectMessage(&data);
        }

        // set a reputation's total standing (a no-op when it is there already: a set one shows in the panel)
        void SetStanding(ReputationMgr& rep, FactionEntry const* f, int32 standing)
        {
            if (f && f->CanHaveReputation() && rep.GetReputation(f) != standing)
                rep.SetOneFactionReputation(f, float(standing), false);
        }

        // the reputations from the start, for the character's (new) path: the flags come from RepFlags as they are made
        void StartReputations(Player* player, uint8 path, People const* people)
        {
            ReputationMgr& rep = player->GetReputationMgr();
            rep.LoadFromDB(PreparedQueryResult());      // nothing from the database: every standing at its start, the flags anew
            uint32 const classMask = player->getClassMask(), ownMask = player->getRaceMask();
            for (FactionEntry const* f : sFactionStore)
            {
                if (!f || !f->CanHaveReputation())
                    continue;
                if (path == PATH_ALLIANCE || path == PATH_HORDE)
                {
                    // a native race's starting standing (the base the game reads stays your race's: the client adds it too)
                    int32 const native = BaseFor(f, RaceBit(NATIVE_RACE[SideIndex(PathTeam(path))]), classMask);
                    if (native != BaseFor(f, ownMask, classMask))
                        SetStanding(rep, f, native);
                }
                else if (path == PATH_FACTIONLESS && IsSide(f->ID))
                    SetStanding(rep, f, 0);                  // Neutral, not at war
            }
            if (people)
            {
                std::vector<uint32> friends = people->kin;
                friends.push_back(people->faction);
                for (uint32 id : friends)
                    if (FactionEntry const* f = sFactionStore.LookupEntry(id))
                        if (rep.GetReputation(f) < FRIENDLY)
                            SetStanding(rep, f, FRIENDLY);
            }
        }

        void Travel(Player* player, uint8 path, People const* people)
        {
            if (path == PATH_FACTIONLESS)
            {
                Bind(player, BOOTY_BAY_INN);
                player->TeleportTo(BOOTY_BAY_DOCK.GetMapId(), BOOTY_BAY_DOCK.GetPositionX(), BOOTY_BAY_DOCK.GetPositionY(),
                    BOOTY_BAY_DOCK.GetPositionZ(), BOOTY_BAY_DOCK.GetOrientation());
                Tell(player, people ? Acore::StringFormat("Your ship docks at Booty Bay. You come from {}, and belong to no side here.",
                    people->name) : std::string("Your ship docks at Booty Bay. You belong to no one here."));
                return;
            }
            if (path != PATH_ALLIANCE && path != PATH_HORDE)
                return;
            // the side's starting zone: a native race's (your race's own would be no change of side)
            uint8 const native = NATIVE_RACE[SideIndex(PathTeam(path))];
            PlayerInfo const* info = sObjectMgr->GetPlayerInfo(native, player->getClass());
            for (uint8 cls = CLASS_WARRIOR; !info && cls < MAX_CLASSES; ++cls)
                info = sObjectMgr->GetPlayerInfo(native, cls);
            if (!info)
                return;
            WorldLocation const start(info->mapId, info->positionX, info->positionY, info->positionZ, info->orientation);
            Bind(player, start);
            player->TeleportTo(start.GetMapId(), start.GetPositionX(), start.GetPositionY(), start.GetPositionZ(), start.GetOrientation());
            Tell(player, path == PATH_ALLIANCE ? "The Alliance takes you in: Stormwind's own Northshire Abbey is where you start." :
                "The Horde takes you in: the Valley of Trials is where you start.");
        }

        char const* PathName(uint8 path)
        {
            switch (path)
            {
                case PATH_ALLIANCE: return "the Alliance";
                case PATH_HORDE: return "the Horde";
                case PATH_FACTIONLESS: return "factionless";
                default: return "choosing";
            }
        }
    }

    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Factionless.Enable", true);
        s_lossNormal = sConfigMgr->GetOption<int32>("NikoCraft.Factionless.KillLoss.Normal", 25);
        s_lossElite = sConfigMgr->GetOption<int32>("NikoCraft.Factionless.KillLoss.Elite", 100);
        s_lossLeader = sConfigMgr->GetOption<int32>("NikoCraft.Factionless.KillLoss.Leader", 1000);
    }

    bool Enabled()
    {
        return s_enabled;
    }

    void OnStartup()
    {
        {
            std::unique_lock lock(s_lock);
            s_records.clear();
            s_applied.clear();
        }
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `path`, `origin`, `flags` FROM `nikocraft_origin`"))
        {
            std::unique_lock lock(s_lock);
            do
            {
                Field* fields = result->Fetch();
                Record r;
                r.path = fields[1].Get<uint8>();
                r.origin = fields[2].Get<uint32>();
                r.flags = fields[3].Get<uint8>();
                s_records[fields[0].Get<uint32>()] = r;
            } while (result->NextRow());
        }

        // the reputations that belong to one side: a human's and an orc's start differ (standing or flags) - the capitals,
        // the expeditions, the battleground factions, their headers
        s_side.clear();
        uint32 const classMask = 1u << (CLASS_WARRIOR - 1);
        for (FactionEntry const* f : sFactionStore)
        {
            if (!f || !f->CanHaveReputation())
                continue;
            if (BaseFor(f, RaceBit(RACE_HUMAN), classMask) != BaseFor(f, RaceBit(RACE_ORC), classMask) ||
                FlagsFor(f, RaceBit(RACE_HUMAN), classMask) != FlagsFor(f, RaceBit(RACE_ORC), classMask))
                s_side.push_back(f->ID);
        }
        std::sort(s_side.begin(), s_side.end());

        // a side's factions without reputation of their own: every faction template of it is that side's alone
        // (outpost soldiers, the "Generic" guards, the players' races - the wandering bots)
        std::unordered_map<uint32, uint8> seen;     // Faction.dbc id -> 1 Alliance, 2 Horde, 4 neither
        for (FactionTemplateEntry const* t : sFactionTemplateStore)
        {
            if (!t || t->faction == FACTION_NONE)
                continue;
            FactionEntry const* f = sFactionStore.LookupEntry(t->faction);
            if (!f || f->CanHaveReputation())
                continue;
            bool const a = t->ourMask & FACTION_MASK_ALLIANCE, h = t->ourMask & FACTION_MASK_HORDE;
            seen[t->faction] |= a && !h ? 1 : h && !a ? 2 : 4;
        }
        s_repless[0].clear();
        s_repless[1].clear();
        for (auto const& [faction, sides] : seen)
        {
            if (sides == 1)
                s_repless[0].push_back(faction);
            else if (sides == 2)
                s_repless[1].push_back(faction);
        }
        std::sort(s_repless[0].begin(), s_repless[0].end());
        std::sort(s_repless[1].begin(), s_repless[1].end());

        uint32 nodes = 0;
        if (s_enabled)
        {
            // flight points: each flight master flies both sides (a factionless character's team can be either) - the
            // other side's mount where a point has none (in memory)
            for (TaxiNodesEntry const* node : sTaxiNodesStore)
            {
                if (!node)
                    continue;
                uint32* mount = const_cast<uint32*>(node->MountCreatureID);
                if (!mount[0] && mount[1])
                {
                    mount[0] = mount[1];
                    ++nodes;
                }
                else if (!mount[1] && mount[0])
                {
                    mount[1] = mount[0];
                    ++nodes;
                }
            }
        }
        if (!sFactionTemplateStore.LookupEntry(FACTION_TEMPLATE_NONE))
            LOG_ERROR("server.loading", "NikoCraft factionless: faction template {} (no faction) is missing - factiontemplate_dbc lacks NikoCraft's row", uint32(FACTION_TEMPLATE_NONE));
        LOG_INFO("server.loading", ">> NikoCraft factionless: {} chosen paths, {} one-side reputations, {} / {} rep-less Alliance / Horde factions, {} flight points for both sides",
            s_records.size(), s_side.size(), s_repless[0].size(), s_repless[1].size(), nodes);
    }

    // ---- core hooks ----

    bool SetSide(Player* player)
    {
        if (!player)
            return false;
        uint8 const path = Effective(Get(player->GetGUID().GetCounter()), player->getRace(true));
        player->SetNikoPath(path);
        if (path == PATH_RACE)
            return false;
        bool const bg = InBattleground(player);
        // the Lich King's knight keeps its own (its faction is set by nikocraft_deathknight; its battlegrounds are a side's)
        if (!bg && NikoCraftDeathKnight::Loyal(player))
        {
            player->SetNikoPath(PATH_RACE);
            return false;
        }
        TeamId team;
        if (bg)
            team = player->GetBgTeamId();
        else if (path == PATH_FACTIONLESS)
            team = Preferred(player);
        else
            team = PathTeam(path);
        if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
            team = Player::TeamIdForRace(player->getRace(true));
        player->setTeamId(team);
        player->SetFaction(path == PATH_FACTIONLESS && !bg ? uint32(FACTION_TEMPLATE_NONE) : SideFactionTemplate(player->getRace(true), team));
        return true;
    }

    bool RepFlags(Player const* player, FactionEntry const* faction, uint32& flags)
    {
        if (!player || !faction)
            return false;
        uint8 const path = player->GetNikoPath();
        if (path == PATH_RACE || NikoCraftDeathKnight::Loyal(player))
            return false;
        uint32 const classMask = player->getClassMask();
        if (path == PATH_ALLIANCE || path == PATH_HORDE)
        {
            flags = FlagsFor(faction, RaceBit(NATIVE_RACE[SideIndex(PathTeam(path))]), classMask);
            return true;
        }
        // factionless: At War can be declared on every faction (nothing keeps the peace); one it starts Friendly with isn't
        // at war
        if (!IsSide(faction->ID))
        {
            flags = FlagsFor(faction, player->getRaceMask(), classMask) & ~uint32(FACTION_FLAG_PEACE_FORCED);
            if (BaseFor(faction, player->getRaceMask(), classMask) >= FRIENDLY)
                flags &= ~uint32(FACTION_FLAG_AT_WAR);
            return true;
        }
        // one side's: its own side's flags (visible, its headers), not at war
        uint32 const human = FlagsFor(faction, RaceBit(RACE_HUMAN), classMask), orc = FlagsFor(faction, RaceBit(RACE_ORC), classMask);
        int32 const humanBase = BaseFor(faction, RaceBit(RACE_HUMAN), classMask), orcBase = BaseFor(faction, RaceBit(RACE_ORC), classMask);
        bool const alliance = humanBase != orcBase ? humanBase > orcBase : !(human & FACTION_FLAG_AT_WAR);
        flags = (alliance ? human : orc) & ~uint32(FACTION_FLAG_AT_WAR | FACTION_FLAG_PEACE_FORCED);
        return true;
    }

    uint32 RepRaceMask(Player const* player)
    {
        switch (player->GetNikoPath())
        {
            case PATH_ALLIANCE: return RaceBit(NATIVE_RACE[0]);
            case PATH_HORDE: return RaceBit(NATIVE_RACE[1]);
            case PATH_FACTIONLESS: return NikoCraftDeathKnight::Loyal(player) ? player->getRaceMask() : 0;   // no opposing side
            default: return player->getRaceMask();
        }
    }

    uint32 QuestRaceMask(Player const* player)
    {
        switch (player->GetNikoPath())
        {
            case PATH_ALLIANCE: return RACEMASK_ALLIANCE;
            case PATH_HORDE:
            {
                uint32 const horde = RACEMASK_HORDE;
                return horde;
            }
            case PATH_FACTIONLESS: return 0xFFFFFFFF;   // a quest giver who won't have you won't talk anyway
            default: return player->getRaceMask();
        }
    }

    bool Overriding()
    {
        return t_overriding;
    }

    void OverrideWar(bool on)
    {
        t_overriding = on;
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.compare(0, PREFIX.size(), PREFIX) != 0)
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld())
            return true;
        std::string const body = msg.substr(PREFIX.size());
        if (body == "?")
        {
            if (s_enabled && Pending(player))
                SendOpen(player);
            else
                Send(player, "N");
            return true;
        }
        if (body.size() > 2 && body[0] == 'C' && body[1] == '\t')
        {
            char* end = nullptr;
            uint32 const path = uint32(std::strtoul(body.c_str() + 2, &end, 10));
            uint32 const origin = end && *end == '\t' ? uint32(std::strtoul(end + 1, nullptr, 10)) : 0;
            std::string error;
            if (!Pending(player))
                Send(player, "E\tYour path is chosen already.");
            else if (!Choose(player, uint8(path), origin, true, &error))
                Send(player, "E\t" + error);
        }
        return true;
    }

    // ---- script hooks ----

    void OnLogin(Player* player)
    {
        if (!s_enabled || !player || NikoCraftDeathKnight::Loyal(player))
            return;
        SetUpFresh(player);
        if (Pending(player))
            SendOpen(player);           // the window asks too, once it's loaded
        if (player->GetNikoPath() == PATH_FACTIONLESS)
        {
            player->SetFactionForRace(player->getRace(true));   // its team, now its reputations are in
            UpdateReactions(player);
        }
    }

    void SetUpFresh(Player* player)
    {
        if (!s_enabled || !player)
            return;
        Record r;
        if (!Find(player->GetGUID().GetCounter(), r) || !(r.flags & FLAG_FRESH))
            return;                                 // its race's side, as it was made
        uint8 const path = r.path;
        uint32 const people = path == PATH_FACTIONLESS ? r.origin : 0;
        // the character stands where it starts (it was made there): its standings, languages, flights and home, and the
        // people picked on the creation screen
        player->m_Events.AddEventAtOffset([player, path, people]() {
            std::string error;
            if (!Choose(player, path, 0, false, &error))
            {
                // left fresh: tried again at its next login
                LOG_INFO("module", "NikoCraft factionless: {}'s path ({}) wasn't set up: {}", player->GetName(), PathName(path), error);
                Tell(player, error);
                return;
            }
            WorldLocation start;
            if (path == PATH_FACTIONLESS)
            {
                // its hearth where it starts (Booty Bay's: the inn)
                WorldLocation here(player->GetMapId(), player->GetPositionX(), player->GetPositionY(), player->GetPositionZ(),
                    player->GetOrientation());
                bool const bay = here.GetMapId() == BOOTY_BAY_INN.GetMapId() && BOOTY_BAY_INN.GetExactDist2d(&here) < 200.f;
                Bind(player, bay ? BOOTY_BAY_INN : here);
            }
            else if (StartFor(path, player->getRace(true), start))
                Bind(player, start);
            Tell(player, path == PATH_FACTIONLESS ? std::string("You have no faction to call your own. Every city starts Neutral to you, "
                "and what you do decides who your friends and enemies become.") :
                Acore::StringFormat("{} takes you in as one of its own.", PathName(path)));
            if (people && !JoinPeople(player, people, &error))
                Tell(player, error);
        }, 1s);
    }

    bool StartFor(uint8 path, uint8 race, WorldLocation& out, uint32 people, uint8 start)
    {
        if (path == PATH_FACTIONLESS)
        {
            // the place picked; automatic: its people's home, Booty Bay with no people
            People const* p = people ? PeopleOf(people) : nullptr;
            if (start >= START_FIRST_PLACE && size_t(start - START_FIRST_PLACE) < s_starts.size())
            {
                Start const& s = s_starts[start - START_FIRST_PLACE];
                out = WorldLocation(s.map, s.x, s.y, s.z, s.o);
            }
            else if (start == START_AUTOMATIC && p)
                out = WorldLocation(p->map, p->x, p->y, p->z, p->o);
            else
                out = BOOTY_BAY_DOCK;
            return true;
        }
        if (path != PATH_ALLIANCE && path != PATH_HORDE)
            return false;
        TeamId const team = PathTeam(path);
        if (Player::TeamIdForRace(race) == team)
            return false;                           // its own side: where its race starts
        uint8 const native = NATIVE_RACE[SideIndex(team)];
        PlayerInfo const* info = nullptr;
        for (uint8 cls = CLASS_WARRIOR; !info && cls < MAX_CLASSES; ++cls)
            info = sObjectMgr->GetPlayerInfo(native, cls);
        if (!info)
            return false;
        out = WorldLocation(info->mapId, info->positionX, info->positionY, info->positionZ, info->orientation);
        return true;
    }

    void OnCharacterMade(Player* player)
    {
        if (!s_enabled || !player || !player->GetSession())
            return;
        uint32 people = 0;
        uint8 start = START_AUTOMATIC;
        uint8 path = TakeCreated(player->GetSession()->GetAccountId(), player->GetName(), people, start);
        if (!path)
            return;
        if (path == PATH_OTHER_SIDE)
            path = Player::TeamIdForRace(player->getRace(true)) == TEAM_ALLIANCE ? PATH_HORDE : PATH_ALLIANCE;
        if (path != PATH_FACTIONLESS)
            people = 0;
        WorldLocation loc;
        if (StartFor(path, player->getRace(true), loc, people, start))
        {
            // made where it starts: no trip at its first login (on another continent: that continent's map, as the
            // character is made on its race's)
            if (loc.GetMapId() != player->GetMapId())
            {
                player->ResetMap();
                player->SetMap(sMapMgr->CreateMap(loc.GetMapId(), player));
            }
            player->Relocate(loc.GetPositionX(), loc.GetPositionY(), loc.GetPositionZ(), loc.GetOrientation());
            player->UpdatePositionData();       // its zone, for the character list
        }
        player->setCinematic(1);                    // its race's opening flight is of a place it doesn't start in
        SetFresh(player, path, people);
    }

    void SetFresh(Player* player, uint8 path, uint32 people)
    {
        if (!player)
            return;
        Record r;
        r.path = path;
        r.origin = people;                          // joined once the path is set up (SetUpFresh)
        r.flags = FLAG_FRESH;
        Store(player->GetGUID().GetCounter(), r);
    }

    std::vector<Start> const& Starts()
    {
        return s_starts;
    }

    void OnCreatePacket(uint32 accountId, std::string const& name, uint8& cls, uint32 extra)
    {
        Created c;
        if (cls == CLASS_PATH_FACTIONLESS)
            c.path = PATH_FACTIONLESS;
        else if (cls == CLASS_PATH_OTHER_SIDE)
            c.path = PATH_OTHER_SIDE;
        else
            return;
        cls = CLASS_WARRIOR;                    // the Adventurer, as every character (classless)
        if (!s_enabled)
            return;
        // the people and the start: "NC", '0' + people, '0' + start (the first 4 characters of the setting nikocraftCreate)
        if (c.path == PATH_FACTIONLESS && (extra & 0xFFFF) == ('N' | ('C' << 8)))
        {
            int32 const people = int32((extra >> 16) & 0xFF) - '0', start = int32((extra >> 24) & 0xFF) - '0';
            if (people > 0 && size_t(people) <= s_peoples.size())
                c.people = s_peoples[people - 1].faction;
            if (start >= 0 && size_t(start) < START_FIRST_PLACE + s_starts.size())
                c.start = uint8(start);
        }
        std::string key = name;
        if (!normalizePlayerName(key))
            return;
        std::lock_guard<std::mutex> guard(s_createdLock);
        s_created[{ accountId, key }] = c;
    }

    uint8 CreatedPath(uint32 accountId, std::string const& name)
    {
        std::string key = name;
        normalizePlayerName(key);
        std::lock_guard<std::mutex> guard(s_createdLock);
        auto const it = s_created.find({ accountId, key });
        return it != s_created.end() ? it->second.path : 0;
    }

    uint8 TakeCreated(uint32 accountId, std::string const& name)
    {
        uint32 people = 0;
        uint8 start = START_AUTOMATIC;
        return TakeCreated(accountId, name, people, start);
    }

    uint8 TakeCreated(uint32 accountId, std::string const& name, uint32& people, uint8& start)
    {
        std::string key = name;
        normalizePlayerName(key);
        std::lock_guard<std::mutex> guard(s_createdLock);
        auto const it = s_created.find({ accountId, key });
        if (it == s_created.end())
            return 0;
        Created const c = it->second;
        s_created.erase(it);
        people = c.people;
        start = c.start;
        return c.path;
    }

    bool JoinPeople(Player* player, uint32 faction, std::string* error)
    {
        auto const fail = [error](char const* why) {
            if (error)
                *error = why;
            return false;
        };
        if (!s_enabled)
            return fail("Factionless is turned off on this server.");
        if (!player || !Factionless(player))
            return fail("Only someone with no faction can join a people.");
        uint32 const guid = player->GetGUID().GetCounter();
        Record r = Get(guid);
        if (r.origin)
            return fail("You have a people already.");
        People const* people = PeopleOf(faction);
        if (!people)
            return fail("There's no such people.");
        r.origin = faction;
        if (people->map == BOOTY_BAY_INN.GetMapId() && BOOTY_BAY_INN.GetExactDist2d(people->x, people->y) < 150.f)
            r.flags |= FLAG_HOME_REACHED;           // the Cartel's home is Booty Bay
        Store(guid, r);
        // your people (and their close kin): Friendly - or better, where you have done better already
        ReputationMgr& rep = player->GetReputationMgr();
        std::vector<uint32> friends = people->kin;
        friends.push_back(people->faction);
        for (uint32 id : friends)
            if (FactionEntry const* f = sFactionStore.LookupEntry(id))
                if (rep.GetReputation(f) < FRIENDLY)
                    SetStanding(rep, f, FRIENDLY);
        rep.SendInitialReputations();
        if (people->tabard && !player->HasItemCount(people->tabard, 1, true))
            player->AddItem(people->tabard, 1);     // your people's colours
        Tell(player, Acore::StringFormat("You stand with {}. {} is your home - your hearthstone will bring you there once you've set "
            "foot in it.", people->name, people->home));
        player->SaveToDB(false, false);
        LOG_INFO("module", "NikoCraft factionless: {} joined {}", player->GetName(), people->name);
        return true;
    }

    void OnMapChanged(Player* player)
    {
        // a character on its race's side (stock, or still choosing) has nothing to change
        if (!s_enabled || !player || player->GetNikoPath() == PATH_RACE || NikoCraftDeathKnight::Loyal(player))
            return;
        // in a battleground a side's faction (the side you fight for), outside your own again
        player->SetFactionForRace(player->getRace(true));
        UpdateReactions(player);
        if (BotMgr* mgr = player->GetBotMgr())
        {
            Map const* map = player->FindMap();
            if (!map || !map->IsBattleArena())                  // arenas: the bots' own rules
                mgr->OnOwnerSetGameMaster(player->IsGameMaster());
        }
        OnArea(player);
    }

    void OnArea(Player* player)
    {
        if (!s_enabled || !player || player->GetNikoPath() != PATH_FACTIONLESS)
            return;
        Record const r = Get(player->GetGUID().GetCounter());
        if (!r.origin || (r.flags & FLAG_HOME_REACHED))
            return;
        People const* people = PeopleOf(r.origin);
        if (!people || player->GetMapId() != people->map || player->GetDistance2d(people->x, people->y) > 150.f)
            return;
        // home: your hearth is here now
        Bind(player, WorldLocation(people->map, people->x, people->y, people->z, people->o));
        SetFlag(player, FLAG_HOME_REACHED);
        Tell(player, Acore::StringFormat("You have come home to {}: {} is your home now - your hearthstone brings you here.", people->name, people->home));
    }

    void OnDelete(uint32 guidLow)
    {
        Erase(guidLow);
    }

    void OnReputationChange(Player* player, uint32 factionId, int32 standing)
    {
        int side = 0;
        if (!s_enabled || !player || !player->IsInWorld() || !IsCapital(factionId, side) || !Factionless(player))
            return;
        if (!InBattleground(player))
        {
            TeamId const team = Preferred(player, factionId, standing);
            if (team != player->GetTeamId())
                player->setTeamId(team);
        }
        // the forced reactions with the new standing (the hook comes before it's stored)
        ReputationMgr& rep = player->GetReputationMgr();
        uint32 const guid = player->GetGUID().GetCounter();
        Applied now;
        now.on = !InBattleground(player);
        for (int s = 0; s < 2 && now.on; ++s)
        {
            now.rank[s] = ReputationMgr::ReputationToRank(Standing(player, s, factionId, standing));
            if (AtWarWith(player, s))
                now.rank[s] = std::min(now.rank[s], REP_NEUTRAL);
        }
        {
            std::unique_lock lock(s_lock);
            Applied& was = s_applied[guid];
            if (was.on == now.on && was.rank[0] == now.rank[0] && was.rank[1] == now.rank[1])
                return;
            was = now;
        }
        for (int s = 0; s < 2; ++s)
            for (uint32 f : s_repless[s])
                rep.ApplyForceReaction(f, now.rank[s], now.on);
        rep.SendForceReactions();
    }

    void OnKill(Unit* victim, Unit* killer)
    {
        if (!s_enabled || !victim || !killer)
            return;
        Creature* creature = victim->ToCreature();
        if (!creature || creature->IsControlledByPlayer() || creature->IsTotem())
            return;
        // a player's bots and pets aren't a faction's members; the free (wandering) bots are their side's
        if (creature->IsNPCBotOrPet() && !(creature->IsNPCBot() && creature->IsFreeBot()))
            return;
        CreatureTemplate const* info = creature->GetCreatureTemplate();
        if (!info || info->type == CREATURE_TYPE_CRITTER || (info->flags_extra & CREATURE_FLAG_EXTRA_TRIGGER))
            return;
        Player* player = killer->GetAffectingPlayer();
        if (!player || !Factionless(player) || InBattleground(player))
            return;
        if (sObjectMgr->GetReputationOnKilEntry(creature->GetEntry()))
            return;                     // the game's own kill reputation covers it
        FactionTemplateEntry const* ft = creature->GetFactionTemplateEntry();
        FactionEntry const* f = ft ? sFactionStore.LookupEntry(ft->faction) : nullptr;
        if (!f)
            return;
        if (!f->CanHaveReputation())
        {
            // a side's creature without a reputation of its own: that side's (its capital, spilling over to the rest)
            int side = -1;
            for (int s = 0; s < 2; ++s)
                if (std::binary_search(s_repless[s].begin(), s_repless[s].end(), ft->faction))
                    side = s;
            if (side < 0)
                return;
            f = sFactionStore.LookupEntry(MAIN_CAPITAL[side]);
            if (!f)
                return;
        }
        int32 const loss = info->rank == CREATURE_ELITE_WORLDBOSS || creature->isWorldBoss() ? s_lossLeader :
            creature->isElite() ? s_lossElite : s_lossNormal;
        if (loss <= 0)
            return;
        // the reputation rate is for gains: a kill costs what the settings say (the spillover in step)
        float const rate = std::max(0.01f, sWorld->getRate(RATE_REPUTATION_GAIN));
        player->GetReputationMgr().ModifyReputation(f, -float(loss) / rate);
    }

    // ---- the choice ----

    bool Choose(Player* player, uint8 path, uint32 origin, bool travel, std::string* error)
    {
        auto const fail = [error](char const* why) {
            if (error)
                *error = why;
            return false;
        };
        if (!s_enabled)
            return fail("Factionless is turned off on this server.");
        if (!player || !player->IsInWorld())
            return fail("Not in the world.");
        if (path < PATH_ALLIANCE || path > PATH_FACTIONLESS)
            return fail("There's no such path.");
        if (path != PATH_FACTIONLESS)
            origin = 0;
        People const* people = origin ? PeopleOf(origin) : nullptr;
        if (origin && !people)
            return fail("There's no such people.");
        if (player->IsInCombat())
            return fail("Not while you're fighting.");
        if (NikoCraftDeathKnight::Loyal(player))
            return fail("The Lich King's knight has its side.");

        uint32 const guid = player->GetGUID().GetCounter();
        uint8 const before = player->GetNikoPath();
        Record r;
        r.path = path;
        r.origin = origin;
        if (people && people->map == BOOTY_BAY_INN.GetMapId() && BOOTY_BAY_INN.GetExactDist2d(people->x, people->y) < 150.f)
            r.flags |= FLAG_HOME_REACHED;           // the Cartel's home is Booty Bay
        Store(guid, r);
        uint8 const now = Effective(r, player->getRace(true));
        player->SetNikoPath(now);

        if (now != PATH_RACE || before != PATH_RACE)
            StartReputations(player, now, people);
        if (now == PATH_ALLIANCE || now == PATH_HORDE)
        {
            int const side = SideIndex(PathTeam(now));
            if (!player->HasSkill(LANGUAGE[side][0]))
                player->SetSkill(LANGUAGE[side][0], 0, 300, 300);
            if (!player->HasSpell(LANGUAGE[side][1]))
                player->learnSpell(LANGUAGE[side][1]);
            player->m_taxi.InitTaxiNodesForLevel(NATIVE_RACE[side], player->getClass(), player->GetLevel());   // its capital's flight point
        }
        else if (now == PATH_FACTIONLESS)
            for (uint32 node : BOOTY_BAY_TAXI)
                player->m_taxi.SetTaximaskNode(node);

        player->SetFactionForRace(player->getRace(true));
        UpdateReactions(player);
        if (BotMgr* mgr = player->GetBotMgr())
            mgr->OnOwnerSetGameMaster(player->IsGameMaster());      // your bots take your faction
        player->GetReputationMgr().SendInitialReputations();
        if (travel && now != PATH_RACE)
            Travel(player, now, people);
        else if (travel)
            Tell(player, Acore::StringFormat("You are of {}, as your people are.", PathName(path)));
        Send(player, Acore::StringFormat("D\t{}\t{}", uint32(path), origin));
        player->SaveToDB(false, false);
        LOG_INFO("module", "NikoCraft factionless: {} chose {} (origin {})", player->GetName(), PathName(path), origin);
        return true;
    }

    void Reset(Player* player)
    {
        if (!player)
            return;
        Erase(player->GetGUID().GetCounter());
        uint8 const before = player->GetNikoPath();
        player->SetNikoPath(PATH_RACE);
        if (before != PATH_RACE)
            StartReputations(player, PATH_RACE, nullptr);
        player->SetFactionForRace(player->getRace(true));
        UpdateReactions(player);
        if (BotMgr* mgr = player->GetBotMgr())
            mgr->OnOwnerSetGameMaster(player->IsGameMaster());
        player->GetReputationMgr().SendInitialReputations();
        player->SaveToDB(false, false);
    }

    void Reopen(Player* player)
    {
        if (!player)
            return;
        Reset(player);
        Store(player->GetGUID().GetCounter(), Record{});
        SendOpen(player);
    }

    bool HasRecord(Player const* player)
    {
        Record r;
        return player && Find(player->GetGUID().GetCounter(), r);
    }

    bool Pending(Player const* player)
    {
        Record r;
        return player && Find(player->GetGUID().GetCounter(), r) && r.path == PATH_RACE;
    }

    uint8 PathOf(Player const* player)
    {
        return player ? Get(player->GetGUID().GetCounter()).path : uint8(PATH_RACE);
    }

    uint8 FlagsOf(Player const* player)
    {
        return player ? Get(player->GetGUID().GetCounter()).flags : 0;
    }

    void SetFlag(Player* player, uint8 flag)
    {
        if (!player)
            return;
        uint32 const guid = player->GetGUID().GetCounter();
        Record r;
        if (!Find(guid, r) || (r.flags & flag) == flag)
            return;
        r.flags |= flag;
        Store(guid, r);
    }

    bool Factionless(Player const* player)
    {
        return s_enabled && player && player->GetNikoPath() == PATH_FACTIONLESS && !NikoCraftDeathKnight::Loyal(player);
    }

    TeamId PreferredTeam(Player const* player)
    {
        return Preferred(player);
    }

    TeamId BattlegroundTeam(Player const* player)
    {
        switch (player->GetNikoPath())
        {
            case PATH_ALLIANCE: return TEAM_ALLIANCE;
            case PATH_HORDE: return TEAM_HORDE;
            case PATH_FACTIONLESS: return Preferred(player);
            default: return Player::TeamIdForRace(player->getRace(true));
        }
    }

    void UpdateReactions(Player* player)
    {
        if (!player)
            return;
        uint32 const guid = player->GetGUID().GetCounter();
        Applied now;
        now.on = Factionless(player) && !InBattleground(player);
        for (int s = 0; s < 2 && now.on; ++s)
        {
            now.rank[s] = ReputationMgr::ReputationToRank(Standing(player, s));
            if (AtWarWith(player, s))
                now.rank[s] = std::min(now.rank[s], REP_NEUTRAL);
        }
        bool send;
        {
            std::unique_lock lock(s_lock);
            auto const it = s_applied.find(guid);
            bool const had = it != s_applied.end() && it->second.on;
            send = now.on || had;
            if (now.on)
                s_applied[guid] = now;
            else
                s_applied.erase(guid);
        }
        if (!send)
            return;
        ReputationMgr& rep = player->GetReputationMgr();
        for (int s = 0; s < 2; ++s)
            for (uint32 f : s_repless[s])
                rep.ApplyForceReaction(f, now.rank[s], now.on);
        if (player->IsInWorld())
            rep.SendForceReactions();
    }

    uint32 SideFactionTemplate(uint8 race, TeamId side)
    {
        uint8 const wear = Player::TeamIdForRace(race) == side ? race : NATIVE_RACE[SideIndex(side)];
        ChrRacesEntry const* entry = sChrRacesStore.LookupEntry(wear);
        return entry ? entry->FactionID : (side == TEAM_HORDE ? 2 : 1);
    }

    std::vector<People> const& Peoples()
    {
        return s_peoples;
    }

    People const* PeopleOf(uint32 faction)
    {
        int32 const i = PeopleIndex(faction);
        return i < 0 ? nullptr : &s_peoples[i];
    }

    int32 PeopleIndex(uint32 faction)
    {
        for (size_t i = 0; i < s_peoples.size(); ++i)
            if (s_peoples[i].faction == faction)
                return int32(i);
        return -1;
    }

    // ---- GM / tests: .origin ----

    void HandleCommand(ChatHandler* handler, Player* target, std::string const& sub, std::string const& arg1, std::string const& arg2)
    {
        if (!target)
        {
            handler->SendSysMessage("No character.");
            return;
        }
        if (sub == "choose")
        {
            Reopen(target);
            handler->SendSysMessage(Acore::StringFormat("{}: back on its race's side, the window open to choose again (its reputations start over).", target->GetName()));
            return;
        }
        if (sub == "reset")
        {
            Reset(target);
            handler->SendSysMessage(Acore::StringFormat("{}: back on its race's side, no path recorded.", target->GetName()));
            return;
        }
        if (sub == "set")
        {
            uint8 const path = arg1 == "alliance" ? PATH_ALLIANCE : arg1 == "horde" ? PATH_HORDE : arg1 == "factionless" || arg1 == "none" ? PATH_FACTIONLESS : PATH_RACE;
            uint32 origin = arg2.empty() ? 0 : uint32(std::strtoul(arg2.c_str(), nullptr, 10));
            if (!origin && !arg2.empty())
                for (People const& p : s_peoples)
                    if (std::string(p.name).find(arg2) != std::string::npos)
                        origin = p.faction;
            std::string error;
            if (path == PATH_RACE)
                handler->SendSysMessage("Usage: .origin set alliance|horde|factionless [people: faction id or part of its name]");
            else if (!Choose(target, path, origin, true, &error))
                handler->SendSysMessage(error);
            else
                handler->SendSysMessage(Acore::StringFormat("{}: {}{}.", target->GetName(), PathName(path), origin ? std::string(", of ") + PeopleOf(origin)->name : std::string()));
            return;
        }
        // info
        Record r;
        bool const has = Find(target->GetGUID().GetCounter(), r);
        People const* people = r.origin ? PeopleOf(r.origin) : nullptr;
        handler->SendSysMessage(Acore::StringFormat("{}: {}{} - path in play {}, team {}, faction template {}, battleground side {}",
            target->GetName(), has ? PathName(r.path) : "no record (its race's side)", people ? std::string(", of ") + people->name : std::string(),
            uint32(target->GetNikoPath()), target->GetTeamId() == TEAM_HORDE ? "Horde" : "Alliance", target->GetFaction(),
            BattlegroundTeam(target) == TEAM_HORDE ? "Horde" : "Alliance"));
        handler->SendSysMessage(Acore::StringFormat("  standing with the capitals: Alliance {} (at war {}), Horde {} (at war {}); passage used {}, home reached {}",
            Standing(target, 0), AtWarWith(target, 0), Standing(target, 1), AtWarWith(target, 1), bool(r.flags & FLAG_PASSAGE_USED), bool(r.flags & FLAG_HOME_REACHED)));
        handler->SendSysMessage("  .origin choose | reset | set alliance|horde|factionless [people]");
    }
}
