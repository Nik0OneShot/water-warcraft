/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The way into the 40-player Naxxramas (docs/NAXX40.md). The floating necropolis of vanilla isn't in the 3.3.5 world,
 * so the way in is where vanilla's attunement was: Archmage Angela Dosantos at Light's Hope Chapel has a line for it
 * ("Take me to the necropolis of Naxxramas."), and the Necromantic Runestone in Plaguewood, under where the necropolis
 * floated (mod-individual-progression's teleporter, the same id), does the same. Either one:
 * - sets the raid's difficulty to the 10-player heroic one - map 533's vanilla version, 40 players (yours, and your
 *   group's when you lead it - a raid led by someone else goes where its leader takes it);
 * - takes you to the necropolis's entrance hall; your bots follow as everywhere.
 * The exit portals in the entrance hall bring you back out to Light's Hope; leaving the necropolis by any way gives you
 * back the raid difficulty you had before (so the Wrath raids are as you left them). Dragonblight's Naxxramas always
 * leads to the Wrath one: a 10-player heroic difficulty is set back to normal as you step in. Who dies inside is sent to
 * the Pestilent Scar graveyard near Light's Hope (the Wrath one's graveyard is in Dragonblight).
 *
 * Vanilla's attunement (The Dread Citadel - Naxxramas: Honored with the Argent Dawn and 60 gold, Revered 30 gold, Exalted
 * free - Angela's own quests) is asked for only with NikoCraft.Naxx40.Attunement = 1.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "AllCreatureScript.h"
#include "AreaTriggerScript.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectScript.h"
#include "Group.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "PlayerScript.h"
#include "ScriptMgr.h"
#include "ScriptedGossip.h"
#include "WorldScript.h"
#include "nikocraft_naxx40.h"
#include <atomic>
#include <mutex>
#include <unordered_map>

namespace NikoCraftNaxx40
{
    // the gossip line's sender and action (the self test picks the line with them too)
    constexpr uint32 GOSSIP_SENDER_NAXX40 = 930600;
    constexpr uint32 GOSSIP_ACTION_NAXX40 = 1;

namespace
{
    constexpr uint32 NPC_ANGELA_DOSANTOS = 16116;              // Light's Hope Chapel
    constexpr uint32 GRAVEYARD_PESTILENT_SCAR = 510;           // Eastern Plaguelands, the graveyard by Light's Hope

    // the entrance hall, where vanilla's teleporter put you (upstream's spot, on the hub portal's platform)
    WorldLocation const INSIDE{ NaxxramasMapId, 3005.51f, -3434.64f, 304.195f, 6.2831f };
    // out again: before Archmage Angela Dosantos, in Light's Hope Chapel
    WorldLocation const OUTSIDE{ 0, 2286.0f, -5338.5f, 91.5f, 0.0f };

    std::atomic<bool> s_enabled{ true };
    std::atomic<bool> s_attunement{ false };

    // the raid difficulty a character had before it went in (given back when it leaves the necropolis)
    std::mutex s_lock;
    std::unordered_map<ObjectGuid, Difficulty> s_previous;

    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Naxx40.Enable", true);
        s_attunement = sConfigMgr->GetOption<bool>("NikoCraft.Naxx40.Attunement", false);
    }

    bool Attuned(Player const* player)
    {
        return player->GetQuestStatus(NAXX40_ATTUNEMENT_1) == QUEST_STATUS_REWARDED ||
            player->GetQuestStatus(NAXX40_ATTUNEMENT_2) == QUEST_STATUS_REWARDED ||
            player->GetQuestStatus(NAXX40_ATTUNEMENT_3) == QUEST_STATUS_REWARDED;
    }

    // the raid's difficulty: the player's, and the group's when it leads it (sent to the client either way)
    void SetRaidDifficulty(Player* player, Difficulty difficulty)
    {
        player->SetRaidDifficulty(difficulty);
        Group* group = player->GetGroup();
        if (group && group->IsLeader(player->GetGUID()) && !group->isBGGroup() && !group->isBFGroup())
            group->SetRaidDifficulty(difficulty);
        else
            player->SendRaidDifficulty(group != nullptr);
    }

    void Tell(Player* player, std::string const& text)
    {
        ChatHandler(player->GetSession()).SendSysMessage(text);
    }
}

    // the way in (Angela's line, the runestone): false and why when it can't be taken
    bool Enter(Player* player, std::string& why)
    {
        if (!player || !player->IsInWorld())
            return false;
        if (!s_enabled)
        {
            why = "The way into the necropolis is closed (NikoCraft.Naxx40.Enable).";
            return false;
        }
        if (!player->IsAlive())
        {
            why = "You can't go in like this.";
            return false;
        }
        if (s_attunement && !player->IsGameMaster() && !Attuned(player))
        {
            why = "You aren't attuned to Naxxramas - Archmage Angela Dosantos at Light's Hope Chapel can see to that (The Dread Citadel - Naxxramas).";
            return false;
        }
        Group* group = player->GetGroup();
        if (group && !group->IsLeader(player->GetGUID()) && group->GetDifficulty(true) != VANILLA_DIFFICULTY)
        {
            why = "Your raid's leader decides where the raid goes - ask them to take it into the necropolis.";
            return false;
        }

        Difficulty const before = player->GetRaidDifficulty();
        SetRaidDifficulty(player, VANILLA_DIFFICULTY);
        if (!player->TeleportTo(INSIDE))
        {
            SetRaidDifficulty(player, before);
            why = "The necropolis won't let you in right now.";
            return false;
        }
        std::lock_guard<std::mutex> guard(s_lock);
        if (!s_previous.count(player->GetGUID()) && before != VANILLA_DIFFICULTY)
            s_previous[player->GetGUID()] = before;
        return true;
    }

namespace
{
    // Archmage Angela Dosantos: her own lines and quests, and one more (her ScriptName and SmartAI stay as they are)
    class NikoCraft_Naxx40Angela : public AllCreatureScript
    {
    public:
        NikoCraft_Naxx40Angela() : AllCreatureScript("NikoCraft_Naxx40Angela") { }

        bool CanCreatureGossipHello(Player* player, Creature* creature) override
        {
            if (creature->GetEntry() != NPC_ANGELA_DOSANTOS || !s_enabled)
                return false;
            player->PrepareGossipMenu(creature, creature->GetCreatureTemplate()->GossipMenuId, true);
            AddGossipItemFor(player, GOSSIP_ICON_TAXI, "Take me to the necropolis of Naxxramas.", GOSSIP_SENDER_NAXX40, GOSSIP_ACTION_NAXX40,
                "The level 60 Naxxramas, for 40 - your bots come with you. Go in?", 0, false);
            player->SendPreparedGossip(creature);
            return true;
        }

        bool CanCreatureGossipSelect(Player* player, Creature* creature, uint32 sender, uint32 action) override
        {
            if (creature->GetEntry() != NPC_ANGELA_DOSANTOS || sender != GOSSIP_SENDER_NAXX40 || action != GOSSIP_ACTION_NAXX40)
                return false;
            CloseGossipMenuFor(player);
            std::string why;
            if (!Enter(player, why) && !why.empty())
                Tell(player, why);
            return true;
        }
    };

    // the Necromantic Runestone in Plaguewood (gameobject 361001)
    class go_nikocraft_naxx40_runestone : public GameObjectScript
    {
    public:
        go_nikocraft_naxx40_runestone() : GameObjectScript("gobject_naxx40_tele") { }

        bool OnGossipHello(Player* player, GameObject* /*go*/) override
        {
            std::string why;
            if (!Enter(player, why) && !why.empty())
                Tell(player, why);
            return true;
        }
    };

    // the exit portals in the entrance hall (area triggers 5196-5199): out to Light's Hope from the vanilla necropolis,
    // to Dragonblight (their own teleport) from the Wrath one
    class at_nikocraft_naxx40_exit : public AreaTriggerScript
    {
    public:
        at_nikocraft_naxx40_exit() : AreaTriggerScript("at_nikocraft_naxx40_exit") { }

        bool OnTrigger(Player* player, AreaTrigger const* /*trigger*/) override
        {
            if (!IsVanilla(player->GetMap()))
                return false;
            player->TeleportTo(OUTSIDE);
            return true;
        }
    };

    // Dragonblight's Naxxramas (area triggers 5191-5194) leads to the Wrath one: a 10-player heroic difficulty - what
    // takes you to the vanilla necropolis - is set back to normal first; the trigger's own teleport goes on
    class at_nikocraft_naxx40_northrend : public AreaTriggerScript
    {
    public:
        at_nikocraft_naxx40_northrend() : AreaTriggerScript("at_nikocraft_naxx40_northrend") { }

        bool OnTrigger(Player* player, AreaTrigger const* /*trigger*/) override
        {
            Group* group = player->GetGroup();
            bool const leads = !group || group->IsLeader(player->GetGUID());
            if (leads && (group ? group->GetDifficulty(true) : player->GetRaidDifficulty()) == VANILLA_DIFFICULTY)
                SetRaidDifficulty(player, RAID_DIFFICULTY_10MAN_NORMAL);
            return false;
        }
    };

    class NikoCraft_Naxx40Player : public PlayerScript
    {
    public:
        NikoCraft_Naxx40Player() : PlayerScript("NikoCraft_Naxx40Player", { PLAYERHOOK_ON_MAP_CHANGED, PLAYERHOOK_ON_BEFORE_CHOOSE_GRAVEYARD, PLAYERHOOK_ON_LOGOUT }) { }

        // out of the necropolis by any way (the portals, a hearthstone, released as a ghost): the raid difficulty back
        void OnPlayerMapChanged(Player* player) override
        {
            if (player->GetMapId() == NaxxramasMapId)
                return;
            Difficulty previous;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const it = s_previous.find(player->GetGUID());
                if (it == s_previous.end())
                    return;
                previous = it->second;
                s_previous.erase(it);
            }
            if (player->GetRaidDifficulty() == VANILLA_DIFFICULTY)
                SetRaidDifficulty(player, previous);
        }

        // died inside: the graveyard by Light's Hope (the Wrath necropolis's is in Dragonblight)
        void OnPlayerBeforeChooseGraveyard(Player* player, TeamId /*teamId*/, bool /*nearCorpse*/, uint32& graveyardOverride) override
        {
            if (IsVanilla(player->FindMap()))
                graveyardOverride = GRAVEYARD_PESTILENT_SCAR;
        }

        void OnPlayerLogout(Player* player) override
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_previous.erase(player->GetGUID());
        }
    };

    class NikoCraft_Naxx40World : public WorldScript
    {
    public:
        NikoCraft_Naxx40World() : WorldScript("NikoCraft_Naxx40World", { WORLDHOOK_ON_AFTER_CONFIG_LOAD }) { }

        void OnAfterConfigLoad(bool /*reload*/) override { LoadConfig(); }
    };
}
}

// the bosses and the rest (their files in this folder)
void AddSC_nikocraft_naxx40_patchwerk();
void AddSC_nikocraft_naxx40_grobbulus();
void AddSC_nikocraft_naxx40_gluth();
void AddSC_nikocraft_naxx40_thaddius();
void AddSC_nikocraft_naxx40_anubrekhan();
void AddSC_nikocraft_naxx40_faerlina();
void AddSC_nikocraft_naxx40_maexxna();
void AddSC_nikocraft_naxx40_noth();
void AddSC_nikocraft_naxx40_heigan();
void AddSC_nikocraft_naxx40_loatheb();
void AddSC_nikocraft_naxx40_razuvious();
void AddSC_nikocraft_naxx40_gothik();
void AddSC_nikocraft_naxx40_four_horsemen();
void AddSC_nikocraft_naxx40_sapphiron();
void AddSC_nikocraft_naxx40_kelthuzad();
void AddSC_nikocraft_naxx40_creatures();
void AddSC_nikocraft_naxx40_spells();
void AddSC_nikocraft_naxx40_omarion();

// custom_script_loader.cpp: the whole 40-player Naxxramas
void AddSC_nikocraft_naxx40()
{
    using namespace NikoCraftNaxx40;
    new NikoCraft_Naxx40World();
    new NikoCraft_Naxx40Angela();
    new go_nikocraft_naxx40_runestone();
    new at_nikocraft_naxx40_exit();
    new at_nikocraft_naxx40_northrend();
    new NikoCraft_Naxx40Player();

    AddSC_nikocraft_naxx40_patchwerk();
    AddSC_nikocraft_naxx40_grobbulus();
    AddSC_nikocraft_naxx40_gluth();
    AddSC_nikocraft_naxx40_thaddius();
    AddSC_nikocraft_naxx40_anubrekhan();
    AddSC_nikocraft_naxx40_faerlina();
    AddSC_nikocraft_naxx40_maexxna();
    AddSC_nikocraft_naxx40_noth();
    AddSC_nikocraft_naxx40_heigan();
    AddSC_nikocraft_naxx40_loatheb();
    AddSC_nikocraft_naxx40_razuvious();
    AddSC_nikocraft_naxx40_gothik();
    AddSC_nikocraft_naxx40_four_horsemen();
    AddSC_nikocraft_naxx40_sapphiron();
    AddSC_nikocraft_naxx40_kelthuzad();
    AddSC_nikocraft_naxx40_creatures();
    AddSC_nikocraft_naxx40_spells();
    AddSC_nikocraft_naxx40_omarion();
}
