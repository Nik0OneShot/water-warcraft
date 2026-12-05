/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Persistent roaming bots - see nikocraft_roster.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_roster.h"
#include "nikocraft_rivals.h"
#include "nikocraft_wintergrasp.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "botwanderful.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "Field.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "QueryResult.h"
#include "Random.h"
#include "StringFormat.h"

#include <algorithm>
#include <mutex>
#include <sstream>
#include <unordered_map>

static_assert(NikoCraftRoster::GEAR_SLOTS == BOT_INVENTORY_SIZE, "NikoCraftRoster::GEAR_SLOTS must match BOT_INVENTORY_SIZE");

namespace NikoCraftRoster
{
    static bool _enabled = true;
    static uint32 _turnoverPct = 5;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Roster.Enable", true);
        _turnoverPct = std::min<uint32>(sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.Roster.Turnover", 5), 100);
    }

    bool Enabled() { return _enabled; }

    struct Pending
    {
        RosterEntry data;
        bool levelTaken = false;
    };

    static std::mutex _lock;
    static std::unordered_map<uint32, Pending> _pending;       // regulars waiting for / using their saved state
    static std::unordered_map<uint32, uint32> _firstSeen;      // entry -> unix time
    static std::unordered_map<uint32, uint8> _gearLevel;       // entry -> level the current gear was made for

    static uint32 Now() { return uint32(GameTime::GetGameTime().count()); }

    static std::string GearToString(std::array<uint32, GEAR_SLOTS> const& gear)
    {
        std::ostringstream ss;
        for (uint8 i = 0; i < GEAR_SLOTS; ++i)
            ss << (i ? " " : "") << gear[i];
        return ss.str();
    }

    static std::array<uint32, GEAR_SLOTS> GearFromString(std::string const& text)
    {
        std::array<uint32, GEAR_SLOTS> gear{};
        std::istringstream ss(text);
        for (uint8 i = 0; i < GEAR_SLOTS && (ss >> gear[i]); ++i) {}
        return gear;
    }

    std::vector<RosterEntry> LoadForRestore(uint32 desired)
    {
        std::vector<RosterEntry> rows;
        std::vector<uint32> retired;

        QueryResult result = CharacterDatabase.Query("SELECT entry, orig_entry, class, race, name, guild, spec, base_level, level, kills, pvp_kills, "
            "player_kills, deaths, skill_tier, node_id, gear, gear_level, first_seen, last_seen FROM nikocraft_wanderer_roster ORDER BY last_seen DESC, entry");
        if (result)
        {
            do
            {
                Field* f = result->Fetch();
                RosterEntry r;
                r.entry = f[0].Get<uint32>();
                r.origEntry = f[1].Get<uint32>();
                r.botClass = f[2].Get<uint8>();
                r.race = f[3].Get<uint8>();
                r.name = f[4].Get<std::string>();
                r.guild = f[5].Get<std::string>();
                r.spec = f[6].Get<uint8>();
                r.baseLevel = f[7].Get<uint8>();
                r.level = f[8].Get<uint8>();
                r.kills = f[9].Get<uint32>();
                r.pvpKills = f[10].Get<uint32>();
                r.playerKills = f[11].Get<uint32>();
                r.deaths = f[12].Get<uint32>();
                r.skillTier = f[13].Get<uint8>();
                r.nodeId = f[14].Get<uint32>();
                r.gear = GearFromString(f[15].Get<std::string>());
                r.gearLevel = f[16].Get<uint8>();
                r.firstSeen = f[17].Get<uint32>();
                r.lastSeen = f[18].Get<uint32>();

                // turnover: some regulars quit, newcomers will take their place
                if (_turnoverPct && urand(1, 100) <= _turnoverPct)
                    retired.push_back(r.entry);
                else if (rows.size() < desired)
                    rows.push_back(std::move(r));
            } while (result->NextRow());
        }

        for (uint32 entry : retired)
        {
            CharacterDatabase.DirectExecute("DELETE FROM nikocraft_wanderer_roster WHERE entry = {}", entry);
            NikoCraftRivals::ForgetBot(entry);
        }

        LOG_INFO("server.loading", ">> NikoCraft roster: {} regulars to bring back, {} retired this restart (turnover {}%)",
            rows.size(), retired.size(), _turnoverPct);
        return rows;
    }

    void QueueRestore(RosterEntry const& entry)
    {
        std::lock_guard<std::mutex> lock(_lock);
        _pending[entry.entry] = { entry, false };
        _firstSeen[entry.entry] = entry.firstSeen ? entry.firstSeen : Now();
    }

    bool TakeLevelState(uint32 entry, uint8& baseLevel, uint8& level, uint32& kills, uint32& pvpKills, uint32& playerKills, uint32& deaths)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _pending.find(entry);
        if (it == _pending.end() || it->second.levelTaken || !it->second.data.baseLevel)
            return false;
        it->second.levelTaken = true;
        RosterEntry const& r = it->second.data;
        baseLevel = r.baseLevel;
        level = std::max(r.level, r.baseLevel);
        kills = r.kills;
        pvpKills = r.pvpKills;
        playerKills = r.playerKills;
        deaths = r.deaths;
        return true;
    }

    bool UseSavedGear(uint32 entry, uint8 currentLevel, uint8& gearLevel)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _pending.find(entry);
        if (it == _pending.end())
            return false;
        RosterEntry const& r = it->second.data;
        if (std::ranges::none_of(r.gear, [](uint32 item) { return item != 0; }))
            return false;
        if (!r.gearLevel || currentLevel >= r.gearLevel + 5) // outgrown: time for new gear
            return false;
        gearLevel = r.gearLevel;
        return true;
    }

    uint32 SavedGearItem(uint32 entry, uint8 slot)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _pending.find(entry);
        return (it != _pending.end() && slot < GEAR_SLOTS) ? it->second.data.gear[slot] : 0;
    }

    void NoteGearLevel(uint32 entry, uint8 level)
    {
        std::lock_guard<std::mutex> lock(_lock);
        _gearLevel[entry] = level;
    }

    uint8 SavedSkillTier(uint32 entry)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _pending.find(entry);
        return it != _pending.end() ? it->second.data.skillTier : 0;
    }

    uint32 FirstSeen(uint32 entry)
    {
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _firstSeen.find(entry);
        return it != _firstSeen.end() ? it->second : 0;
    }

    void SaveAll(bool synchronous)
    {
        if (!_enabled)
            return;

        uint32 const now = Now();
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        uint32 saved = 0;

        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
        {
            if (!bot || !bot->IsWandererBot() || !BotMgr::IsWanderingWorldBot(bot))
                continue;
            if (NikoCraftWintergrasp::IsTemporaryBot(bot->GetEntry())) //NikoCraft: Wintergrasp war bots leave after the battle
                continue;
            bot_ai const* ai = bot->GetBotAI();
            CreatureTemplate const* tmpl = bot->GetCreatureTemplate();
            if (!ai || !tmpl || !tmpl->KillCredit[0])
                continue;

            LiveState st;
            ai->GetNikoRosterState(st);
            if (!st.baseLevel)
                continue; // not set up yet

            uint32 const entry = bot->GetEntry();
            uint32 firstSeen;
            uint8 gearLevel;
            {
                std::lock_guard<std::mutex> lock(_lock);
                auto [it, inserted] = _firstSeen.try_emplace(entry, now);
                firstSeen = it->second;
                auto git = _gearLevel.find(entry);
                gearLevel = git != _gearLevel.end() ? git->second : st.level;
            }

            std::string name = bot->GetName();
            std::string guild = tmpl->SubName;
            CharacterDatabase.EscapeString(name);
            CharacterDatabase.EscapeString(guild);

            trans->Append(Acore::StringFormat("REPLACE INTO nikocraft_wanderer_roster (entry, orig_entry, class, race, name, guild, spec, base_level, level, "
                "kills, pvp_kills, player_kills, deaths, skill_tier, node_id, gear, gear_level, first_seen, last_seen) VALUES "
                "({}, {}, {}, {}, '{}', '{}', {}, {}, {}, {}, {}, {}, {}, {}, {}, '{}', {}, {}, {})",
                entry, tmpl->KillCredit[0], uint32(bot->GetBotClass()), uint32(bot->GetRace()), name, guild, uint32(st.spec),
                uint32(st.baseLevel), uint32(st.level), st.kills, st.pvpKills, st.playerKills, st.deaths, uint32(st.skillTier),
                st.nodeId, GearToString(st.gear), uint32(gearLevel), firstSeen, now));
            ++saved;
        }

        if (!saved)
            return;
        if (synchronous)
            CharacterDatabase.DirectCommitTransaction(trans);
        else
            CharacterDatabase.CommitTransaction(trans);
        LOG_DEBUG("server.loading", "NikoCraft roster: saved {} regulars", saved);
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai member
//////////////////////////////////////////////////////////////////////////////////////////////////////

void bot_ai::GetNikoRosterState(NikoCraftRoster::LiveState& out) const
{
    out.spec = GetSpec();
    out.baseLevel = _baseLevel;
    out.level = me->GetLevel();
    out.kills = _killsCount;
    out.pvpKills = _pvpKillsCount;
    out.playerKills = _playerKillsCount;
    out.deaths = _deathsCount;
    out.skillTier = GetSkillTier(); //NikoCraft: _nikoSkillTier is 0 until first asked - the regular re-rolled on restart
    out.nodeId = _travel_node_cur ? _travel_node_cur->GetWPId() : 0;
    for (uint8 i = 0; i < NikoCraftRoster::GEAR_SLOTS; ++i)
        out.gear[i] = _equips[i] ? _equips[i]->GetEntry() : 0;
}
