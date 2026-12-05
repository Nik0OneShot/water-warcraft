/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The window at the portal - see nikocraft_portal.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_portal.h"
#include "nikocraft_challenge.h"
#include "nikocraft_roguelike.h"
#include "nikocraft_scale.h"
#include "Chat.h"
#include "Config.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "Group.h"
#include "InstanceSaveMgr.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Player.h"
#include "StringFormat.h"
#include "Tokenize.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <map>
#include <mutex>
#include <unordered_map>

namespace
{
    bool s_enabled = true;
    std::string const PREFIX = "NCChal";
    constexpr uint64 CHOICE_MS = 60000;         // a choice made in the window holds this long for the way in
    constexpr float WINDOW_REACH = 40.f;        // Enter works this far from the portal (you may have stepped back out)

    struct Pending
    {
        uint32 trigger = 0;         // the window is open for this trigger
        uint32 confirmed = 0;       // ... and Enter was pressed for this one
        uint32 map = 0;
        uint8 mode = 0;
        uint64 at = 0;
    };
    std::mutex s_lock;
    std::unordered_map<uint32, Pending> s_pending;                         // by character
    std::unordered_map<uint32, std::map<char, std::string>> s_last;      // the self test

    uint64 NowMs() { return uint64(GameTime::GetGameTimeMS().count()); }

    std::string Field(std::string text)
    {
        for (char& c : text)
            if (c == '\t' || c == '\n')
                c = ' ';
        return text;
    }

    std::string Join(std::vector<uint32> const& list)
    {
        std::string out;
        for (uint32 v : list)
            out += (out.empty() ? "" : ",") + std::to_string(v);
        return out;
    }

    // a dungeon or raid's way in: its difficulty set for the mode (and size) - the player's, the group's when leading
    void SetDifficulty(Player* player, MapEntry const* entry, uint8 mode, uint8 size)
    {
        bool const heroic = mode == NikoCraftPortal::MODE_HEROIC;
        Group* group = player->GetGroup();
        bool const leads = !group || group->IsLeader(player->GetGUID());
        if (!leads)
            return;                                     // the leader's difficulty holds
        if (entry->IsRaid())
        {
            Difficulty diff = size == 25 ? (heroic ? RAID_DIFFICULTY_25MAN_HEROIC : RAID_DIFFICULTY_25MAN_NORMAL)
                                         : (heroic ? RAID_DIFFICULTY_10MAN_HEROIC : RAID_DIFFICULTY_10MAN_NORMAL);
            if (!GetMapDifficultyData(entry->MapID, diff))
                diff = RAID_DIFFICULTY_10MAN_NORMAL;    // a raid of one size (the old world's)
            player->SetRaidDifficulty(diff);
            if (group)
                group->SetRaidDifficulty(diff);
            else
                player->SendRaidDifficulty(false);
        }
        else
        {
            Difficulty const diff = heroic ? DUNGEON_DIFFICULTY_HEROIC : DUNGEON_DIFFICULTY_NORMAL;
            player->SetDungeonDifficulty(diff);
            if (group)
                group->SetDungeonDifficulty(diff);
            else
                player->SendDungeonDifficulty(false);
        }
    }

    // already bound to an instance of the map at the difficulty it would use: straight in (you were inside, you died)
    bool Bound(Player* player, MapEntry const* entry)
    {
        Difficulty const diff = player->GetDifficulty(entry->IsRaid());
        if (sInstanceSaveMgr->PlayerGetBoundInstance(player->GetGUID(), entry->MapID, diff))
            return true;
        if (Group* group = player->GetGroup())
            if (!group->isBGGroup() && !group->isLFGGroup())
                if (Player* leader = ObjectAccessor::FindConnectedPlayer(group->GetLeaderGUID()))
                    if (leader != player && sInstanceSaveMgr->PlayerGetBoundInstance(leader->GetGUID(), entry->MapID, leader->GetDifficulty(entry->IsRaid())))
                        return true;
        return false;
    }

    void OpenWindow(Player* player, uint32 triggerId, uint32 mapId)
    {
        NikoCraftChallenge::PortalInfo info;
        NikoCraftChallenge::InfoFor(player, mapId, info);
        NikoCraftPortal::Send(player, Acore::StringFormat("O\t{}\t{}\t{}\t{}\t{}-{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}\t{}", triggerId, mapId,
            Field(info.name), info.raid ? 1 : 0, info.levelMin, info.levelMax, info.heroic ? 1 : 0, info.heroicLevel, info.sizes,
            uint32(info.scaledLevel), NikoCraftScale::Scaled(player) ? 1 : 0, uint32(info.keyLevel), Field(info.affixes), info.bestMs,
            info.rogue ? 1 : 0));
    }

    // Enter: the mode applied, then the trigger again - the game's own way in, with its checks
    bool Enter(Player* player, uint32 triggerId, uint8 mode, uint8 size)
    {
        AreaTriggerTeleport const* at = sObjectMgr->GetAreaTriggerTeleport(triggerId);
        AreaTrigger const* trigger = sObjectMgr->GetAreaTrigger(triggerId);
        MapEntry const* entry = at ? sMapStore.LookupEntry(at->target_mapId) : nullptr;
        if (!at || !trigger || !entry || !entry->IsDungeon())
            return false;
        if (trigger->map != player->GetMapId() || player->GetDistance(trigger->x, trigger->y, trigger->z) > WINDOW_REACH)
        {
            NikoCraftPortal::Send(player, "X");
            ChatHandler(player->GetSession()).SendSysMessage("You walked away from the portal.");
            return false;
        }
        if (mode == NikoCraftPortal::MODE_ROGUE)
        {
            std::string error;
            NikoCraftPortal::Send(player, "X");
            if (!NikoCraftRoguelike::Start(player, at->target_mapId, 0, error))
            {
                ChatHandler(player->GetSession()).SendSysMessage(error);
                return false;
            }
            return true;
        }
        if (mode == NikoCraftPortal::MODE_MYTHIC)
        {
            NikoCraftChallenge::PortalInfo info;
            NikoCraftChallenge::InfoFor(player, at->target_mapId, info);
            if (!info.keyLevel)
            {
                ChatHandler(player->GetSession()).SendSysMessage("Your keystone isn't for this place.");
                return false;
            }
        }
        if (mode == NikoCraftPortal::MODE_HEROIC && !entry->IsRaid() && !GetMapDifficultyData(entry->MapID, DUNGEON_DIFFICULTY_HEROIC))
            mode = NikoCraftPortal::MODE_NORMAL;
        if (mode < NikoCraftPortal::MODE_NORMAL || mode > NikoCraftPortal::MODE_MYTHIC)
            return false;
        SetDifficulty(player, entry, mode, size);
        {
            std::lock_guard<std::mutex> guard(s_lock);
            Pending& p = s_pending[player->GetGUID().GetCounter()];
            p.trigger = 0;
            p.confirmed = triggerId;
            p.map = at->target_mapId;
            p.mode = mode;
            p.at = NowMs();
        }
        NikoCraftPortal::Send(player, "X");
        WorldPacket data(CMSG_AREATRIGGER, 4);
        data << uint32(triggerId);
        player->GetSession()->HandleAreaTriggerOpcode(data);
        {
            // the way in is done (or refused): the trigger isn't let through again
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_pending.find(player->GetGUID().GetCounter());
            if (it != s_pending.end())
                it->second.confirmed = 0;
        }
        return true;
    }
}

namespace NikoCraftPortal
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Portal.Enable", true);
    }

    bool Enabled() { return s_enabled; }

    bool Intercept(Player* player, uint32 triggerId, uint32 mapId)
    {
        if (!s_enabled || !player || !player->IsAlive() || player->IsGameMaster() || player->GetMapId() == mapId)
            return false;
        MapEntry const* entry = sMapStore.LookupEntry(mapId);
        if (!entry || !entry->IsDungeon())
            return false;
        uint32 const guid = player->GetGUID().GetCounter();
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_pending.find(guid);
            if (it != s_pending.end() && it->second.confirmed == triggerId)
                return false;                           // Enter was pressed: in you go
            if (it != s_pending.end() && it->second.trigger == triggerId && NowMs() < it->second.at + 3000)
                return true;                            // the window is up: the trigger fires again as you stand in it
        }
        if (NikoCraftRoguelike::InRun(player) || Bound(player, entry))
            return false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            Pending& p = s_pending[guid];
            p.trigger = triggerId;
            p.confirmed = 0;
            p.map = mapId;
            p.mode = MODE_NONE;
            p.at = NowMs();
        }
        OpenWindow(player, triggerId, mapId);
        return true;
    }

    bool Confirmed(Player const* player, uint32 triggerId)
    {
        if (!player)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_pending.find(player->GetGUID().GetCounter());
        return it != s_pending.end() && it->second.confirmed == triggerId && triggerId;
    }

    uint8 TakeMode(Player* player, uint32 mapId)
    {
        if (!player)
            return MODE_NONE;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_pending.find(player->GetGUID().GetCounter());
        if (it == s_pending.end() || it->second.map != mapId || !it->second.mode || NowMs() > it->second.at + CHOICE_MS)
            return MODE_NONE;
        uint8 const mode = it->second.mode;
        it->second.mode = MODE_NONE;
        return mode;
    }

    void Send(Player* player, std::string const& body)
    {
        if (!player || !player->GetSession() || body.empty())
            return;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_last[player->GetGUID().GetCounter()][body[0]] = body;
        }
        std::string msg = PREFIX + "\t" + body;
        if (msg.size() > 254)
            msg.resize(254);
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }

    void SendBoons(Player* player, std::vector<uint32> const& spells)
    {
        Send(player, "B\t" + (spells.empty() ? std::string("0") : Join(spells)));
    }

    void SendRun(Player* player, uint32 floor, uint32 seed, uint32 marks, std::vector<uint32> const& boons)
    {
        Send(player, Acore::StringFormat("F\t{}\t{}\t{}\t{}", floor, seed, marks, Join(boons)));
    }

    void SendRunEnd(Player* player, uint32 cleared, uint32 seed, uint32 marks, uint32 best)
    {
        Send(player, Acore::StringFormat("E\t{}\t{}\t{}\t{}", cleared, seed, marks, best));
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.compare(0, PREFIX.size() + 1, PREFIX + "\t") != 0)
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld())
            return true;
        std::string const body = msg.substr(PREFIX.size() + 1);
        std::vector<std::string_view> f = Acore::Tokenize(body, '\t', true);
        if (f.empty() || f[0].empty())
            return true;
        auto num = [&f](size_t i) -> uint32 { return i < f.size() ? uint32(std::strtoul(std::string(f[i]).c_str(), nullptr, 10)) : 0; };
        switch (f[0][0])
        {
            case 'E':
                Enter(player, num(1), uint8(num(2)), uint8(num(3)));
                break;
            case 'C':
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const it = s_pending.find(player->GetGUID().GetCounter());
                if (it != s_pending.end() && it->second.trigger == num(1))
                    it->second.trigger = 0;
                break;
            }
            case 'P':
                NikoCraftRoguelike::PickBoon(player, num(1));
                break;
            case 'Q':
                NikoCraftRoguelike::Quit(player);
                break;
            case 'L':
                NikoCraftChallenge::SendLeaderboard(player);
                break;
            case 'S':
                NikoCraftChallenge::SendPanels(player);
                NikoCraftRoguelike::SendPanel(player);
                break;
            default:
                break;
        }
        return true;
    }

}
