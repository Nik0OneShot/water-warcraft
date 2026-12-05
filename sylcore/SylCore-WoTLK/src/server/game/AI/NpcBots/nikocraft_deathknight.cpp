/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The Death Knight conversion: the core's part (see nikocraft_deathknight.h). The quests, the scene and the
 * logout are in scripts/Custom/nikocraft_deathknight_script.cpp.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_deathknight.h"
#include "Player.h"
#include "botmgr.h"
#include "Creature.h"
#include "DBCStores.h"
#include "Map.h"
#include "ObjectMgr.h"
#include <cmath>
#include "ReputationMgr.h"
#include "nikocraft_factionless.h"
#include <algorithm>
#include <atomic>
#include <mutex>
#include <set>

namespace NikoCraftDeathKnight
{
    namespace
    {
        std::mutex s_lock;
        std::set<uint32> s_pending;
        std::atomic<bool> s_any{ false };   // every save asks: no lock while nobody is converting
    }

    bool Converted(Player const* player)
    {
        return player && player->GetQuestRewardStatus(QUEST_KNEEL);
    }

    bool Pending(Player const* player)
    {
        if (!player || !s_any.load(std::memory_order_acquire))
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        return s_pending.count(player->GetGUID().GetCounter()) != 0;
    }

    void MarkPending(Player const* player)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        s_pending.insert(player->GetGUID().GetCounter());
        s_any.store(true, std::memory_order_release);
    }

    void ClearPending(Player const* player)
    {
        if (!s_any.load(std::memory_order_acquire))
            return;
        std::lock_guard<std::mutex> guard(s_lock);
        s_pending.erase(player->GetGUID().GetCounter());
        s_any.store(!s_pending.empty(), std::memory_order_release);
    }

    uint8 SavedClass(Player const* player)
    {
        return Pending(player) ? uint8(CLASS_DEATH_KNIGHT) : player->getClass();
    }

    // ---- the Lich King's knight (2026-11-28) ----
    namespace
    {
        // the Scourge's factions: the Scourge (most of Northrend's undead), its invaders, the Wrathgate's, the Culling's
        constexpr uint32 SCOURGE_FACTIONS[] = { 20, 928, 1099, 1110 };

        bool ScourgeFaction(uint32 id)
        {
            return std::find(std::begin(SCOURGE_FACTIONS), std::end(SCOURGE_FACTIONS), id) != std::end(SCOURGE_FACTIONS);
        }

        // the living a knight can't be at war with, having no reputation: their reaction is their faction template's, and
        // most of those leave a Scourge player alone (neutral) - the Horde's and the Alliance's generic people, and the
        // Wrathgate's two armies (Fordragon Hold, the Kor'kron Vanguard). Forced hostile, as everyone else is
        constexpr uint32 FORCED_FOES[] = { 66, 189, 1100, 1101 };

        // the Master's wings. The posts: a Scourge creature's own spawn point each (solid ground, no camp of the living
        // within 110 yards), facing the camp the quests send a knight to
        constexpr KnightFlight FLIGHTS[] = {
            { "Carry me home to Acherus.",                                                609,   0, 2355.84f, -5664.77f, 426.028f, 3.66f },
            { "Carry me to the gates of Stratholme.",                                     0,   139, 3235.46f, -4050.6f,  108.45f,  1.935f },
            { "Carry me to the Borean Tundra - the Cult's camp above Valiance Keep.",     571, 3537, 2503.34f, 5448.97f,  30.57f,  3.52f },
            { "Carry me to the Dragonblight - the siege lines below Wintergarde Keep.",   571,   65, 3538.44f, -971.47f,  76.06f,  0.70f },
            { "Carry me to the Dragonblight - your lines before the Wrathgate.",          571,   65, 4840.50f, 1505.28f,  209.70f, 4.30f },
            { "Carry me to Zul'Drak - the dead's ground north of the Argent Stand.",      571,   66, 5748.21f, -2417.11f, 291.05f, 3.78f },
            { "Carry me to Icecrown - the plaza before the Citadel's gates.",             571,  210, 6062.04f, 2142.98f,  636.14f, 3.26f },
        };
        constexpr uint32 FLIGHT_ICECROWN = 6;

        // the questline's camps: a kill of the living (a humanoid) of `faction` (or `faction2`) while `quest` is under way,
        // within `radius` of x, y (0: anywhere) in `zone` (0: any) of Northrend. Circles from the camps' spawns
        struct Hunt
        {
            uint32 quest, credit, faction, faction2, zone;
            float x, y, radius;
        };
        constexpr uint32 MAP_NORTHREND = 571;
        constexpr Hunt HUNTS[] = {
            { QUEST_KNIGHT_VALIANCE,  CREDIT_KNIGHT_VALIANCE,  1050, 0,      0, 2236.f, 5342.f, 350.f },  // Valiance Keep (and its post)
            { QUEST_KNIGHT_WARSONG,   CREDIT_KNIGHT_WARSONG,   1085, 0,      0, 2808.f, 6237.f, 600.f },  // Warsong Hold and its grounds
            { QUEST_KNIGHT_HARVEST,   CREDIT_KNIGHT_RAISED,    1050, 0,      0, 3700.f, -900.f, 500.f },  // Wintergarde Keep, its mine
            { QUEST_KNIGHT_DESERTERS, CREDIT_KNIGHT_DESERTER,  1098, 0,      0, 0.f, 0.f, 0.f },          // the Ebon Blade, anywhere
            { QUEST_KNIGHT_CRUSADE,   CREDIT_KNIGHT_CRUSADE,   1106, 0,     66, 0.f, 0.f, 0.f },          // the Crusade in Zul'Drak
            { QUEST_KNIGHT_DOOR,      CREDIT_KNIGHT_DOOR,      1106, 1098,   0, 5870.f, 2120.f, 160.f },  // the guard at the Citadel's gate
            { QUEST_KNIGHT_WRATHGATE, CREDIT_KNIGHT_FORDRAGON, 1100, 0,      0, 4631.f, 1421.f, 260.f },  // Fordragon Hold
            { QUEST_KNIGHT_WRATHGATE, CREDIT_KNIGHT_KORKRON,   1101, 0,      0, 4910.f, 1266.f, 220.f },  // the Kor'kron Vanguard
        };
    }

    bool Loyal(Player const* player)
    {
        return player && player->GetQuestRewardStatus(QUEST_LOYAL);
    }

    bool OnLoyalQuest(Player const* player)
    {
        if (!player)
            return false;
        QuestStatus const status = player->GetQuestStatus(QUEST_LOYAL);
        return (status == QUEST_STATUS_INCOMPLETE || status == QUEST_STATUS_COMPLETE) && !player->GetQuestRewardStatus(QUEST_LOYAL);
    }

    void Pledge(Player* player)
    {
        if (!player)
            return;
        ReputationMgr& rep = player->GetReputationMgr();
        for (FactionEntry const* f : sFactionStore)
        {
            if (!f || !f->CanHaveReputation() || ScourgeFaction(f->ID))
                continue;
            if (rep.GetReputation(f) > -42000)
                rep.SetOneFactionReputation(f, -42000.f, false);   // Hated
            if (FactionState const* state = rep.GetState(f))
                if (!(state->Flags & FACTION_FLAG_AT_WAR))
                {
                    // your own side's and the hidden ones are kept from war by the game: the pledge breaks with them
                    NikoCraftFactionless::OverrideWar(true);
                    rep.SetAtWar(state->ReputationListID, true);
                    NikoCraftFactionless::OverrideWar(false);
                }
        }
        ApplyAllegiance(player);
    }

    void ApplyAllegiance(Player* player)
    {
        if (!Loyal(player))
            return;
        Map const* map = player->FindMap();
        if (map && map->IsBattlegroundOrArena())
        {
            player->SetFactionForRace(player->getRace());       // the sides of a battleground are your race's
            return;
        }
        player->SetFaction(FACTION_SCOURGE_PLAYER);
        ReputationMgr& rep = player->GetReputationMgr();
        for (uint32 id : SCOURGE_FACTIONS)
            rep.ApplyForceReaction(id, REP_FRIENDLY, true);
        for (uint32 id : FORCED_FOES)
            rep.ApplyForceReaction(id, REP_HOSTILE, true);
        rep.SendForceReactions();
        // your bots take your side (BotMgr copies the owner's faction to every bot and its pet here)
        if (BotMgr* mgr = player->GetBotMgr())
            mgr->OnOwnerSetGameMaster(player->IsGameMaster());
        // Acherus: the throne's phase (the services) and the knights' own (its Master, its vault)
        if (map && map->GetId() == 609 && player->GetPhaseMask() != PHASE_KNIGHT_HOME)
            player->SetPhaseMask(PHASE_KNIGHT_HOME, true);
    }

    KnightFlight const* KnightFlights(uint32& count)
    {
        count = uint32(sizeof(FLIGHTS) / sizeof(FLIGHTS[0]));
        return FLIGHTS;
    }

    uint32 KnightKillCredit(Player const* killer, Creature const* killed)
    {
        if (!killer || !killed || killed->IsNPCBotOrPet() || killed->GetMapId() != MAP_NORTHREND ||
            killed->GetCreatureType() != CREATURE_TYPE_HUMANOID)
            return 0;
        FactionTemplateEntry const* ft = sFactionTemplateStore.LookupEntry(killed->GetFaction());
        if (!ft)
            return 0;
        for (Hunt const& h : HUNTS)
        {
            if (ft->faction != h.faction && (!h.faction2 || ft->faction != h.faction2))
                continue;
            if (killer->GetQuestStatus(h.quest) != QUEST_STATUS_INCOMPLETE)
                continue;
            if (h.zone && killed->GetZoneId() != h.zone)
                continue;
            if (h.radius > 0.f && killed->GetExactDist2d(h.x, h.y) > h.radius)
                continue;
            return h.credit;
        }
        return 0;
    }
}
