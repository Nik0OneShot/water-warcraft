/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Rivals - see nikocraft_rivals.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_rivals.h"
#include "nikocraft_bot_bond.h"
#include "bot_ai.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Field.h"
#include "GameTime.h"
#include "Log.h"
#include "Player.h"
#include "QueryResult.h"
#include "StringFormat.h"

#include <algorithm>
#include <map>
#include <mutex>

namespace NikoCraftRivals
{
    static bool _enabled = true;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Rivals.Enable", true);
    }

    bool Enabled() { return _enabled; }

    using Key = std::pair<uint32 /*botEntry*/, uint32 /*playerGuid*/>;
    static std::mutex _lock;
    static std::map<Key, Rivalry> _rivalries;

    uint8 LevelFor(Rivalry const& r)
    {
        uint32 const encounters = r.botKills + r.playerKills;
        if (encounters >= 8)
            return LEVEL_NEMESIS;
        if (encounters >= 3)
            return LEVEL_RIVAL;
        if (encounters >= 1)
            return LEVEL_GRUDGE;
        return LEVEL_NONE;
    }

    char const* LevelName(uint8 level)
    {
        switch (level)
        {
            case LEVEL_GRUDGE:  return "Grudge";
            case LEVEL_RIVAL:   return "Rival";
            case LEVEL_NEMESIS: return "Nemesis";
            default:            return "None";
        }
    }

    void Load()
    {
        std::lock_guard<std::mutex> lock(_lock);
        _rivalries.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT bot_entry, player_guid, bot_name, bot_kills, player_kills, last_kill, last_winner FROM nikocraft_rivalry"))
        {
            do
            {
                Field* f = result->Fetch();
                Rivalry r;
                r.botEntry = f[0].Get<uint32>();
                r.playerGuid = f[1].Get<uint32>();
                r.botName = f[2].Get<std::string>();
                r.botKills = f[3].Get<uint32>();
                r.playerKills = f[4].Get<uint32>();
                r.lastKill = f[5].Get<uint32>();
                r.lastWinner = f[6].Get<uint8>();
                _rivalries[{ r.botEntry, r.playerGuid }] = std::move(r);
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft rivals: {} rivalries between players and regulars ({})", _rivalries.size(), _enabled ? "on" : "off");
    }

    void Flush(bool synchronous)
    {
        std::lock_guard<std::mutex> lock(_lock);
        for (auto& [key, r] : _rivalries)
        {
            if (!r.dirty)
                continue;
            r.dirty = false;
            std::string name = r.botName;
            CharacterDatabase.EscapeString(name);
            std::string const sql = Acore::StringFormat("REPLACE INTO nikocraft_rivalry (bot_entry, player_guid, bot_name, bot_kills, player_kills, last_kill, last_winner) "
                "VALUES ({}, {}, '{}', {}, {}, {}, {})", r.botEntry, r.playerGuid, name, r.botKills, r.playerKills, r.lastKill, uint32(r.lastWinner));
            if (synchronous)
                CharacterDatabase.DirectExecute(sql);
            else
                CharacterDatabase.Execute(sql);
        }
    }

    void ForgetBot(uint32 botEntry)
    {
        {
            std::lock_guard<std::mutex> lock(_lock);
            for (auto it = _rivalries.begin(); it != _rivalries.end();)
                it = it->first.first == botEntry ? _rivalries.erase(it) : std::next(it);
        }
        CharacterDatabase.DirectExecute("DELETE FROM nikocraft_rivalry WHERE bot_entry = {}", botEntry);
    }

    Rivalry RecordKill(uint32 botEntry, std::string const& botName, uint32 playerGuid, bool botWon, uint8& levelBefore)
    {
        std::lock_guard<std::mutex> lock(_lock);
        Rivalry& r = _rivalries[{ botEntry, playerGuid }];
        levelBefore = LevelFor(r);
        r.botEntry = botEntry;
        r.playerGuid = playerGuid;
        if (!botName.empty())
            r.botName = botName.substr(0, 32);
        if (botWon)
            ++r.botKills;
        else
            ++r.playerKills;
        r.lastKill = uint32(GameTime::GetGameTime().count());
        r.lastWinner = botWon ? 1 : 2;
        r.dirty = true;
        return r;
    }

    bool Get(uint32 botEntry, uint32 playerGuid, Rivalry& out)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _rivalries.find({ botEntry, playerGuid });
        if (it == _rivalries.end())
            return false;
        out = it->second;
        return true;
    }

    uint8 GetLevel(uint32 botEntry, uint32 playerGuid)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _rivalries.find({ botEntry, playerGuid });
        return it != _rivalries.end() ? LevelFor(it->second) : LEVEL_NONE;
    }

    std::vector<Rivalry> ForPlayer(uint32 playerGuid)
    {
        std::vector<Rivalry> out;
        {
            std::lock_guard<std::mutex> lock(_lock);
            for (auto const& [key, r] : _rivalries)
                if (key.second == playerGuid)
                    out.push_back(r);
        }
        std::ranges::sort(out, [](Rivalry const& a, Rivalry const& b) {
            uint32 const ea = a.botKills + a.playerKills, eb = b.botKills + b.playerKills;
            return ea != eb ? ea > eb : a.lastKill > b.lastKill;
        });
        return out;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai member: which rival player to go for (free roaming bots, see _getTargets)
//////////////////////////////////////////////////////////////////////////////////////////////////////

Unit* bot_ai::_nikoPickRival(std::list<Unit*> const& closeList, std::list<Unit*> const& farList) const
{
    if (!NikoCraftRivals::Enabled())
        return nullptr;

    // courage decides how badly it wants the rematch
    uint8 minLevel = NikoCraftRivals::LEVEL_RIVAL;
    if (NikoCraftBond::PersonalityEnabled())
    {
        switch (NikoCraftBond::GetPersonality(me->GetEntry()).courage)
        {
            case NikoCraftBond::COURAGE_BRAVE:    minLevel = NikoCraftRivals::LEVEL_GRUDGE; break;
            case NikoCraftBond::COURAGE_CAUTIOUS: minLevel = NikoCraftRivals::LEVEL_NEMESIS; break;
            default: break;
        }
    }

    Unit* best = nullptr;
    uint8 bestLevel = 0;
    float bestDist = 0.f;
    auto consider = [&](std::list<Unit*> const& list) {
        for (Unit* u : list)
        {
            Player const* player = u->ToPlayer();
            if (!player)
                continue;
            uint8 const level = NikoCraftRivals::GetLevel(me->GetEntry(), player->GetGUID().GetCounter());
            if (level < minLevel)
                continue;
            float const dist = me->GetDistance(u);
            if (!best || level > bestLevel || (level == bestLevel && dist < bestDist))
            {
                best = u;
                bestLevel = level;
                bestDist = dist;
            }
        }
    };
    consider(closeList);
    consider(farList);
    return best;
}
