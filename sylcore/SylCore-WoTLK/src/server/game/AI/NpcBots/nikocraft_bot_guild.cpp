/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The bot guild - see nikocraft_bot_guild.h.
 *
 * Threads: hooks and commands only record things under _lock (requests, membership); everything that
 * touches guilds, packets or bot templates happens in Update() (world thread) without holding _lock.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_bot_guild.h"
#include "nikocraft_auction.h"
#include "nikocraft_botnames.h"
#include "nikocraft_routines.h"
#include "nikocraft_wintergrasp.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "botmgr.h"
#include "botwanderful.h"
#include "Chat.h"
#include "Config.h"
#include "Containers.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Field.h"
#include "GameTime.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "GuildPackets.h"
#include "Log.h"
#include "Player.h"
#include "QueryResult.h"
#include "Random.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"

#include <algorithm>
#include <cctype>
#include <ctime>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NikoCraftBotGuild
{
    static bool _enabled = true;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.BotGuild.Enable", true);
    }

    bool Enabled() { return _enabled; }

    enum : uint8
    {
        RANK_OFFICER = 1,
        RANK_VETERAN = 2,
        RANK_MEMBER  = 3,
        RANK_INITIATE = 4,
    };

    struct Member
    {
        uint32 guildId = 0;
        uint8 rank = RANK_MEMBER;
        uint32 joined = 0;
    };

    enum class Kind : uint8
    {
        Greet,        // a player logged in
        Gz,           // a player levelled up
        GzAchievement,
        BotDing,      // a member levelled up (subject = the bot)
        BotJoined,    // a member joined (subject = the bot)
        ReplyGreet,
        ReplyHelp,
        ReplyThanks,
        ReplyGz,
        ReplyBye,
        ReplyLaugh,
        ReplyGeneric,
    };

    struct Request
    {
        uint32 guildId;
        Kind kind;
        std::string player;
        uint32 subject = 0;   // bot entry
        uint32 value = 0;     // level
        uint32 at = 0;
    };

    struct GuildState
    {
        bool initialized = false;
        uint32 lastRun = 0;
        uint32 nextChatter = 0;
        uint32 nextEvent = 0;
        uint8 eventPhase = 0;
        uint32 eventAt = 0;
        uint32 eventTown = 0;
        uint32 eventMap = 0;
        std::unordered_map<uint32, bool> online;
    };

    static std::mutex _lock;
    static std::unordered_map<uint32, Member> _members;     // by bot entry
    static std::vector<Request> _requests;
    static std::unordered_set<uint32> _clearTags;           // bot entries that left: drop their tag
    static std::unordered_map<uint32, uint32> _meetRequests; // guild -> lead minutes
    static std::unordered_map<uint32, GuildState> _states;  // world thread only
    static uint32 _tick = 0, _slowTick = 0;

    static uint32 Now() { return getMSTime(); }
    static bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }
    static uint32 Minutes(uint32 m) { return m * MINUTE * IN_MILLISECONDS; }

    static std::string Lower(std::string s)
    {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        return s;
    }

    static void SaveMember(uint32 entry, Member const& m)
    {
        CharacterDatabase.Execute("REPLACE INTO nikocraft_bot_guild_member (bot, guild, `rank`, joined) VALUES ({}, {}, {}, {})", entry, m.guildId, uint32(m.rank), m.joined);
    }

    static bool IsRegular(Creature const* bot)
    {
        return bot && bot->IsNPCBot() && bot->IsWandererBot() && bot->IsFreeBot() && BotMgr::IsWanderingWorldBot(bot) && bot->FindMap() &&
            !bot->GetMap()->IsBattlegroundOrArena() && !NikoCraftWintergrasp::IsTemporaryBot(bot->GetEntry());
    }

    static TeamId TeamOf(Creature const* bot) { return BotDataMgr::GetTeamIdForFaction(bot->GetFaction()); }

    // like players: busy evenings, quiet nights; each bot's "hour" starts at its own minute
    static bool OnlineBySchedule(uint32 entry)
    {
        uint32 chance;
        switch (NikoCraftRoutines::CurrentDayPart())
        {
            case NikoCraftRoutines::DAYPART_EVENING: chance = 85; break;
            case NikoCraftRoutines::DAYPART_NIGHT:   chance = 35; break;
            default:                                 chance = 55; break;
        }
        uint32 const slot = uint32((uint64(time(nullptr)) + entry % 3600) / 3600);
        uint32 h = entry * 2654435761u ^ slot * 40503u;
        h = (h ^ (h >> 13)) * 2246822519u;
        return (h >> 8) % 100 < chance;
    }

    static bool IsOnline(uint32 entry, Creature const*& bot)
    {
        bot = BotDataMgr::FindBot(entry);
        return bot && bot->IsInWorld() && bot->IsAlive() && OnlineBySchedule(entry);
    }

    static std::string ZoneName(uint32 zoneId)
    {
        AreaTableEntry const* area = sAreaTableStore.LookupEntry(zoneId);
        return area ? std::string(area->area_name[sWorld->GetDefaultDbcLocale()]) : std::string("somewhere");
    }

    static char const* DungeonFor(uint8 level)
    {
        struct D { uint8 lo, hi; char const* name; };
        static D const list[] = {
            { 13, 18, "Ragefire Chasm" }, { 15, 25, "Wailing Caverns" }, { 17, 24, "the Deadmines" }, { 22, 30, "Shadowfang Keep" },
            { 24, 32, "Blackfathom Deeps" }, { 29, 38, "Gnomeregan" }, { 30, 40, "Razorfen Kraul" }, { 30, 45, "Scarlet Monastery" },
            { 40, 50, "Razorfen Downs" }, { 42, 52, "Uldaman" }, { 44, 54, "Zul'Farrak" }, { 46, 55, "Maraudon" }, { 50, 60, "the Sunken Temple" },
            { 52, 60, "Blackrock Depths" }, { 55, 60, "Dire Maul" }, { 58, 60, "Stratholme" }, { 58, 60, "Scholomance" },
            { 60, 63, "Hellfire Ramparts" }, { 61, 64, "the Blood Furnace" }, { 62, 65, "the Slave Pens" }, { 64, 67, "Mana-Tombs" },
            { 66, 69, "Old Hillsbrad" }, { 68, 70, "the Steamvault" }, { 70, 72, "Utgarde Keep" }, { 71, 73, "the Nexus" },
            { 73, 75, "Ahn'kahet" }, { 74, 76, "Drak'Tharon Keep" }, { 75, 77, "the Violet Hold" }, { 76, 78, "Gundrak" },
            { 77, 79, "Halls of Stone" }, { 79, 80, "Halls of Lightning" }, { 80, 80, "the Culling of Stratholme" }, { 80, 80, "Utgarde Pinnacle" },
            { 80, 80, "the Trial of the Champion" }, { 80, 80, "the Forge of Souls" } };
        std::vector<char const*> fits;
        for (D const& d : list)
            if (level >= d.lo && level <= d.hi)
                fits.push_back(d.name);
        if (fits.empty())
            return level < 13 ? "the Deadmines" : "Utgarde Pinnacle";
        return Acore::Containers::SelectRandomContainerElement(fits);
    }

    static std::string Fill(std::string text, std::string const& player, Creature const* bot, uint32 value, std::string const& town = "")
    {
        auto replace = [&text](std::string const& key, std::string const& with) {
            for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + with.size()))
                text.replace(pos, key.size(), with);
        };
        replace("{player}", player);
        replace("{level}", std::to_string(value));
        if (bot)
        {
            replace("{bot}", bot->GetName());
            replace("{zone}", ZoneName(bot->GetZoneId()));
            replace("{dungeon}", DungeonFor(bot->GetLevel()));
        }
        replace("{town}", town);
        return text;
    }

    static std::vector<char const*> const& Lines(Kind kind)
    {
        static std::vector<char const*> const greet = { "hey {player}", "o/", "welcome back {player}!", "yo {player}", "hi {player} :)", "{player}! just in time" };
        static std::vector<char const*> const gz = { "gz {player}!", "grats!", "ding! nice one {player}", "gz :)", "{level} already? gz", "grats {player}" };
        static std::vector<char const*> const gzAch = { "gz on the achievement!", "nice one {player}", "grats", "achievement hunter {player}" };
        static std::vector<char const*> const ding = { "ding {level}!", "finally {level}", "{level} :D", "ding! {level}" };
        static std::vector<char const*> const joined = { "welcome {bot}!", "hi {bot} o/", "welcome :)", "welcome aboard {bot}" };
        static std::vector<char const*> const rGreet = { "hi {player}", "hey!", "o/", "hey {player}" };
        static std::vector<char const*> const rHelp = { "I'm in", "what level?", "can come, where?", "sure, give me 5 min", "need a healer?", "I can tank" };
        static std::vector<char const*> const rThanks = { "np", "anytime", "np :)", "no worries" };
        static std::vector<char const*> const rGz = { "ty!", "thanks :D", "ty ty" };
        static std::vector<char const*> const rBye = { "gn {player}", "cya", "night!", "later {player}" };
        static std::vector<char const*> const rLaugh = { "lol", "haha", "xD" };
        static std::vector<char const*> const rGeneric = { "true", "haha", "nice", "same", "fair", "^", "yeah" };
        switch (kind)
        {
            case Kind::Greet:         return greet;
            case Kind::Gz:            return gz;
            case Kind::GzAchievement: return gzAch;
            case Kind::BotDing:       return ding;
            case Kind::BotJoined:     return joined;
            case Kind::ReplyGreet:    return rGreet;
            case Kind::ReplyHelp:     return rHelp;
            case Kind::ReplyThanks:   return rThanks;
            case Kind::ReplyGz:       return rGz;
            case Kind::ReplyBye:      return rBye;
            case Kind::ReplyLaugh:    return rLaugh;
            default:                  return rGeneric;
        }
    }

    static std::vector<char const*> const& ChatterLines()
    {
        static std::vector<char const*> const chatter = {
            "anyone around {zone}? this elite won't die", "who's up for {dungeon} later?", "{zone} looks so nice tonight",
            "just repaired, there goes my gold", "anyone got a spare bag?", "brb food", "back", "the AH is crazy today",
            "{player} what spec are you running?", "lol the mobs in {zone} hit hard", "guild meet-up soon?",
            "who needs mats? got a bunch", "still questing in {zone}, send help", "need one more for {dungeon}",
            "finally got my mount", "anyone know a good spot to farm cloth?", "{zone} again... so many quests" };
        return chatter;
    }

    // ---- packets (world thread) ------------------------------------------------------------------
    static void Say(Guild* guild, Creature const* bot, std::string const& text)
    {
        if (!guild || !bot || text.empty())
            return;
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_GUILD, LANG_UNIVERSAL, NikoCraftAuction::BotPlayerGuid(bot), ObjectGuid::Empty, text, 0, bot->GetName());
        guild->BroadcastPacket(&data);
    }

    static void SendEvent(Guild* guild, uint8 type, Creature const* bot)
    {
        if (!guild || !bot)
            return;
        std::string const name = bot->GetName();
        WorldPackets::Guild::GuildEvent ev;
        ev.Type = type;
        ev.Params.push_back(name);
        ev.Guid = NikoCraftAuction::BotPlayerGuid(bot);
        guild->BroadcastPacket(ev.Write());
    }

    // ---- loading ---------------------------------------------------------------------------------
    void Load()
    {
        std::lock_guard<std::mutex> lock(_lock);
        _members.clear();
        std::vector<uint32> gone;
        if (QueryResult result = CharacterDatabase.Query("SELECT bot, guild, `rank`, joined FROM nikocraft_bot_guild_member"))
        {
            do
            {
                Field* f = result->Fetch();
                uint32 const entry = f[0].Get<uint32>();
                Member m;
                m.guildId = f[1].Get<uint32>();
                m.rank = f[2].Get<uint8>();
                m.joined = f[3].Get<uint32>();
                if (!sGuildMgr->GetGuildById(m.guildId))
                {
                    gone.push_back(entry); // the guild was disbanded
                    continue;
                }
                _members[entry] = m;
            } while (result->NextRow());
        }
        for (uint32 entry : gone)
            CharacterDatabase.Execute("DELETE FROM nikocraft_bot_guild_member WHERE bot = {}", entry);
        LOG_INFO("server.loading", ">> NikoCraft bot guild: {} regulars in players' guilds ({})", _members.size(), _enabled ? "on" : "off");
    }

    // ---- roster ----------------------------------------------------------------------------------
    void AddRosterMembers(uint32 guildId, std::vector<WorldPackets::Guild::GuildRosterMemberData>& out)
    {
        if (!_enabled)
            return;
        std::vector<std::pair<uint32, Member>> list;
        {
            std::lock_guard<std::mutex> lock(_lock);
            for (auto const& [entry, m] : _members)
                if (m.guildId == guildId)
                    list.emplace_back(entry, m);
        }
        uint32 const now = uint32(GameTime::GetGameTime().count());
        for (auto const& [entry, m] : list)
        {
            Creature const* bot = nullptr;
            bool const online = IsOnline(entry, bot);
            if (!bot)
                continue; // retired / not around
            WorldPackets::Guild::GuildRosterMemberData& d = out.emplace_back();
            d.Guid = NikoCraftAuction::BotPlayerGuid(bot);
            d.RankID = m.rank;
            d.AreaID = int32(bot->GetZoneId());
            d.Status = online ? GUILDMEMBER_STATUS_ONLINE : 0;
            // offline: seen a few hours ago (stable per bot and hour)
            d.LastSave = online ? 0.f : float((entry * 7u + now / 3600u) % 20u + 1u) / 24.f;
            d.Level = bot->GetLevel();
            d.ClassID = BotMgr::GetBotPlayerClass(bot);
            d.Gender = bot->GetGender();
            d.Name = bot->GetName();
            if (bot_ai const* ai = bot->GetBotAI())
            {
                static char const* const tiers[] = { "", "Casual", "Veteran", "Gladiator" };
                uint8 const tier = ai->GetSkillTier();
                d.Note = tier < 4 ? tiers[tier] : "";
            }
            d.OfficerNote = Acore::StringFormat("joined {}", m.joined ? Acore::Time::TimeToTimestampStr(Seconds(m.joined), "%Y-%m-%d") : std::string("long ago"));
        }
    }

    // ---- hooks: record requests ------------------------------------------------------------------
    static void Queue(uint32 guildId, Kind kind, std::string const& player, uint32 delayMin, uint32 delayMax, uint32 subject = 0, uint32 value = 0)
    {
        _requests.push_back({ guildId, kind, player, subject, value, Now() + urand(delayMin, delayMax) });
    }

    static bool GuildHasBots(uint32 guildId)
    {
        for (auto const& [entry, m] : _members)
            if (m.guildId == guildId)
                return true;
        return false;
    }

    void OnPlayerLogin(Player* player)
    {
        if (!_enabled || !player->GetGuildId())
            return;
        std::lock_guard<std::mutex> lock(_lock);
        if (!GuildHasBots(player->GetGuildId()))
            return;
        uint32 const n = urand(1, 3);
        for (uint32 i = 0; i < n; ++i)
            Queue(player->GetGuildId(), Kind::Greet, player->GetName(), 8000 + i * 6000, 20000 + i * 9000);
    }

    void OnPlayerLevelUp(Player* player)
    {
        if (!_enabled || !player->GetGuildId())
            return;
        std::lock_guard<std::mutex> lock(_lock);
        if (!GuildHasBots(player->GetGuildId()))
            return;
        uint32 const n = urand(1, 3);
        for (uint32 i = 0; i < n; ++i)
            Queue(player->GetGuildId(), Kind::Gz, player->GetName(), 2000 + i * 2500, 6000 + i * 4000, 0, player->GetLevel());
    }

    void OnPlayerAchievement(Player* player)
    {
        if (!_enabled || !player->GetGuildId())
            return;
        std::lock_guard<std::mutex> lock(_lock);
        if (!GuildHasBots(player->GetGuildId()))
            return;
        if (urand(0, 1))
            Queue(player->GetGuildId(), Kind::GzAchievement, player->GetName(), 3000, 9000);
    }

    void OnPlayerGuildChat(Player* player, std::string const& msg)
    {
        if (!_enabled || !player->GetGuildId())
            return;
        std::string const m = " " + Lower(msg) + " ";
        auto has = [&m](std::initializer_list<char const*> words) {
            for (char const* w : words)
                if (m.find(w) != std::string::npos)
                    return true;
            return false;
        };
        Kind kind;
        uint32 count = 1;
        if (has({ " hi ", " hello", " hey", " yo ", " sup", " o/", "morning", "evening" }))
        {
            kind = Kind::ReplyGreet;
            count = urand(1, 2);
        }
        else if (has({ "lfg", "lf1", "lf2", "lfm", "anyone", "dungeon", " run", "group", "help", "need a", "who wants" }))
        {
            kind = Kind::ReplyHelp;
            count = urand(1, 2);
        }
        else if (has({ "thank", " ty ", " thx", "cheers" }))
            kind = Kind::ReplyThanks;
        else if (has({ " gz", "grats", "congrat" }))
            kind = Kind::ReplyGz;
        else if (has({ " bye", " gn ", "good night", " cya", " later" }))
        {
            kind = Kind::ReplyBye;
            count = urand(1, 2);
        }
        else if (has({ "lol", "haha", "lmao", "xd" }))
        {
            if (urand(0, 99) >= 30)
                return;
            kind = Kind::ReplyLaugh;
        }
        else
        {
            if (urand(0, 99) >= 15)
                return;
            kind = Kind::ReplyGeneric;
        }
        std::lock_guard<std::mutex> lock(_lock);
        if (!GuildHasBots(player->GetGuildId()))
            return;
        for (uint32 i = 0; i < count; ++i)
            Queue(player->GetGuildId(), kind, player->GetName(), 2000 + i * 2500, 6000 + i * 3500);
    }

    void OnBotLevelUp(Creature* bot, uint8 newLevel)
    {
        if (!_enabled || !bot)
            return;
        std::lock_guard<std::mutex> lock(_lock);
        auto it = _members.find(bot->GetEntry());
        if (it == _members.end())
            return;
        Queue(it->second.guildId, Kind::BotDing, "", 1000, 3000, bot->GetEntry(), newLevel);
    }

    // ---- world thread ----------------------------------------------------------------------------
    static std::vector<uint32> MembersOf(uint32 guildId, std::unordered_map<uint32, Member> const& members)
    {
        std::vector<uint32> out;
        for (auto const& [entry, m] : members)
            if (m.guildId == guildId)
                out.push_back(entry);
        return out;
    }

    static Creature const* RandomOnline(std::vector<uint32> const& entries, uint32 except = 0)
    {
        std::vector<Creature const*> online;
        for (uint32 entry : entries)
        {
            Creature const* bot;
            if (entry != except && IsOnline(entry, bot))
                online.push_back(bot);
        }
        return online.empty() ? nullptr : Acore::Containers::SelectRandomContainerElement(online);
    }

    static void ProcessRequests(std::unordered_map<uint32, Member> const& members)
    {
        std::vector<Request> due;
        {
            std::lock_guard<std::mutex> lock(_lock);
            uint32 const now = Now();
            for (auto it = _requests.begin(); it != _requests.end();)
            {
                if (TimeReached(it->at, now))
                {
                    due.push_back(*it);
                    it = _requests.erase(it);
                }
                else
                    ++it;
            }
        }
        std::vector<Request> followUps;
        for (Request const& r : due)
        {
            Guild* guild = sGuildMgr->GetGuildById(r.guildId);
            if (!guild)
                continue;
            std::vector<uint32> const entries = MembersOf(r.guildId, members);
            if (r.kind == Kind::BotDing || r.kind == Kind::BotJoined)
            {
                Creature const* subject = BotDataMgr::FindBot(r.subject);
                if (!subject)
                    continue;
                if (r.kind == Kind::BotDing)
                {
                    Creature const* online;
                    if (!IsOnline(r.subject, online))
                        continue; // levelled while "offline": nobody saw it
                    Say(guild, subject, Fill(Acore::Containers::SelectRandomContainerElement(Lines(Kind::BotDing)), "", subject, r.value));
                    // the others cheer a moment later
                    uint32 const n = urand(0, 2);
                    for (uint32 i = 0; i < n; ++i)
                        followUps.push_back({ r.guildId, Kind::Gz, subject->GetName(), r.subject, r.value, Now() + urand(2000 + i * 2500, 5000 + i * 3500) });
                }
                else if (Creature const* other = RandomOnline(entries, r.subject))
                    Say(guild, other, Fill(Acore::Containers::SelectRandomContainerElement(Lines(Kind::BotJoined)), "", subject, 0));
                continue;
            }
            // r.subject set on a Gz: a member's ding - it doesn't cheer itself
            if (Creature const* bot = RandomOnline(entries, r.kind == Kind::Gz ? r.subject : 0))
                Say(guild, bot, Fill(Acore::Containers::SelectRandomContainerElement(Lines(r.kind)), r.player, bot, r.value));
        }
        if (!followUps.empty())
        {
            std::lock_guard<std::mutex> lock(_lock);
            _requests.insert(_requests.end(), followUps.begin(), followUps.end());
        }
    }

    // a player of this guild in the world, for the meet-up place and the chatter's {player}
    static Player* OnlineMemberPlayer(uint32 guildId)
    {
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
            if (Player* p = session ? session->GetPlayer() : nullptr)
                if (p->IsInWorld() && p->GetGuildId() == guildId)
                    return p;
        return nullptr;
    }

    static void HandleGuild(uint32 guildId, std::vector<uint32> const& entries, GuildState& st, Player* player)
    {
        Guild* guild = sGuildMgr->GetGuildById(guildId);
        if (!guild)
            return;
        uint32 const now = Now();
        if (st.initialized && TimeReached(st.lastRun + Minutes(2), now))
        {
            st.initialized = false; // nobody was on for a while: start over quietly, no flood of "has come online"
            st.online.clear();
        }
        st.lastRun = now;

        // comings and goings
        for (uint32 entry : entries)
        {
            Creature const* bot;
            bool const online = IsOnline(entry, bot);
            auto it = st.online.find(entry);
            if (it == st.online.end())
                st.online[entry] = online;
            else if (it->second != online)
            {
                it->second = online;
                if (bot && st.initialized)
                {
                    SendEvent(guild, online ? GE_SIGNED_ON : GE_SIGNED_OFF, bot);
                    if (online && urand(0, 99) < 20)
                        Say(guild, bot, "o/");
                }
            }
        }
        if (!st.initialized)
        {
            st.initialized = true;
            st.nextChatter = now + Minutes(urand(2, 5));
            st.nextEvent = now + Minutes(urand(30, 60));
        }

        // small talk
        if (TimeReached(st.nextChatter, now))
        {
            st.nextChatter = now + Minutes(urand(3, 8));
            if (Creature const* bot = RandomOnline(entries))
                Say(guild, bot, Fill(Acore::Containers::SelectRandomContainerElement(ChatterLines()), player->GetName(), bot, 0));
        }

        // meet-ups
        uint32 lead = 0;
        {
            std::lock_guard<std::mutex> lock(_lock);
            auto req = _meetRequests.find(guildId);
            if (req != _meetRequests.end())
            {
                lead = req->second;
                _meetRequests.erase(req);
            }
        }
        if (st.eventPhase == 0 && (lead || TimeReached(st.nextEvent, now)))
        {
            st.nextEvent = now + Minutes(urand(60, 120));
            uint32 const town = NikoCraftRoutines::NearestTown(player->GetMapId(), player->GetTeamId(), player->GetPositionX(), player->GetPositionY(), true);
            WanderNode const* node = town ? WanderNode::FindInMapWPs(player->GetMapId(), town) : nullptr;
            Creature const* caller = RandomOnline(entries);
            if (node && caller)
            {
                st.eventPhase = 1;
                st.eventTown = town;
                st.eventMap = player->GetMapId();
                st.eventAt = now + Minutes(lead ? lead : 10);
                Say(guild, caller, Acore::StringFormat("Guild meet-up at {} in {} minutes! Come say hi.", ZoneName(node->GetZoneId()), lead ? lead : 10));
            }
        }
        else if (st.eventPhase == 1 && TimeReached(st.eventAt, now))
        {
            WanderNode const* node = WanderNode::FindInMapWPs(st.eventMap, st.eventTown);
            uint32 going = 0;
            for (uint32 entry : entries)
            {
                Creature const* bot;
                if (node && IsOnline(entry, bot) && bot->GetMapId() == st.eventMap && bot->GetBotAI())
                    if (const_cast<Creature*>(bot)->GetBotAI()->NikoRoutineMeetUp(st.eventTown, 15 * MINUTE))
                        ++going;
            }
            st.eventPhase = 2;
            st.eventAt = now + Minutes(15);
            if (Creature const* bot = RandomOnline(entries))
                Say(guild, bot, node ? Acore::StringFormat("Meet-up at {} now - {} of us are on the way!", ZoneName(node->GetZoneId()), going) :
                    std::string("Meet-up's off, sorry"));
        }
        else if (st.eventPhase == 2 && TimeReached(st.eventAt, now))
        {
            st.eventPhase = 0;
            WanderNode const* node = WanderNode::FindInMapWPs(st.eventMap, st.eventTown);
            uint32 there = 0;
            uint64 gold = 0;
            for (uint32 entry : entries)
            {
                Creature const* bot = BotDataMgr::FindBot(entry);
                if (node && bot && bot->IsInWorld() && bot->GetMapId() == st.eventMap && bot->GetExactDist2d(node) < 80.f)
                {
                    ++there;
                    gold += uint64(bot->GetLevel()) * 25u;
                }
            }
            if (gold)
            {
                CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
                if (guild->ModifyBankMoney(trans, gold, true))
                    CharacterDatabase.CommitTransaction(trans);
            }
            if (Creature const* bot = RandomOnline(entries))
            {
                if (there)
                    Say(guild, bot, Acore::StringFormat("Thanks for coming everyone! {} of us made it - {}g {}s {}c for the guild bank.", there,
                        gold / GOLD, (gold % GOLD) / SILVER, gold % SILVER));
                else
                    Say(guild, bot, "Nobody made it to the meet-up... next time!");
            }
        }
    }

    // guild tags on the bots' name plates follow their membership
    static void ApplyTags(std::unordered_map<uint32, Member> const& members)
    {
        std::unordered_set<uint32> clear;
        {
            std::lock_guard<std::mutex> lock(_lock);
            clear.swap(_clearTags);
        }
        for (uint32 entry : clear)
            if (Creature const* bot = BotDataMgr::FindBot(entry))
                if (!members.count(entry))
                {
                    CreatureTemplate* t = const_cast<CreatureTemplate*>(bot->GetCreatureTemplate());
                    t->SubName.clear();
                    t->InitializeQueryData(); //NikoCraft: or clients keep seeing the old tag
                }
        for (auto const& [entry, m] : members)
        {
            Guild* guild = sGuildMgr->GetGuildById(m.guildId);
            Creature const* bot = BotDataMgr::FindBot(entry);
            if (guild && bot && bot->GetCreatureTemplate()->SubName != guild->GetName())
            {
                CreatureTemplate* t = const_cast<CreatureTemplate*>(bot->GetCreatureTemplate());
                t->SubName = guild->GetName();
                t->InitializeQueryData(); //NikoCraft: or clients keep seeing the old tag
            }
        }
    }

    void Update(uint32 diff)
    {
        if (!_enabled)
            return;
        _tick += diff;
        if (_tick < 5000)
            return;
        _tick = 0;

        std::unordered_map<uint32, Member> members;
        {
            std::lock_guard<std::mutex> lock(_lock);
            members = _members;
        }
        ProcessRequests(members);

        _slowTick += 5000;
        if (_slowTick < 30000)
            return;
        _slowTick = 0;

        std::unordered_set<uint32> guilds;
        for (auto const& [entry, m] : members)
            guilds.insert(m.guildId);
        for (uint32 guildId : guilds)
        {
            Player* player = OnlineMemberPlayer(guildId);
            if (!player)
                continue; // nobody to talk to
            HandleGuild(guildId, MembersOf(guildId, members), _states[guildId], player);
        }
        ApplyTags(members);
    }

    // ---- commands --------------------------------------------------------------------------------
    static uint32 CountTag(std::string const& tag, TeamId team)
    {
        uint32 n = 0;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
            if (IsRegular(bot) && TeamOf(bot) == team && bot->GetCreatureTemplate()->SubName == tag)
                ++n;
        return n;
    }

    void Show(ChatHandler* handler, Player* player)
    {
        if (!_enabled)
        {
            handler->SendSysMessage("The bot guild is turned off (NpcBot.NikoCraft.BotGuild.Enable).");
            return;
        }
        if (Guild* guild = sGuildMgr->GetGuildById(player->GetGuildId()))
        {
            std::vector<uint32> entries;
            {
                std::lock_guard<std::mutex> lock(_lock);
                entries = MembersOf(guild->GetId(), _members);
            }
            uint32 online = 0, around = 0;
            for (uint32 entry : entries)
            {
                Creature const* bot;
                if (IsOnline(entry, bot))
                    ++online;
                if (bot)
                    ++around;
            }
            handler->PSendSysMessage("|cff40ff40[Guild]|r <{}>: {} regulars in the guild, {} online now. .botguild invite (target a regular) recruits, .botguild kick <name> removes, .botguild meetup calls a meet-up.",
                guild->GetName(), around, online);
            return;
        }
        std::string list;
        for (std::string const& g : NikoCraftBotNames::GuildList(player->GetTeamId()))
        {
            uint32 const n = CountTag(g, player->GetTeamId());
            if (!list.empty())
                list += ", ";
            list += n ? Acore::StringFormat("{} ({})", g, n) : g;
        }
        handler->PSendSysMessage("|cff40ff40[Guild]|r Bot guilds of your side (regulars wearing the tag): {}. .botguild join <name> creates it with you as Guild Master.", list);
    }

    static std::vector<Creature const*> Recruits(Player* player, std::string const& tag, size_t want)
    {
        std::vector<Creature const*> taggedBots, guildless;
        for (Creature const* bot : BotDataMgr::GetExistingNPCBots())
        {
            if (!IsRegular(bot) || TeamOf(bot) != player->GetTeamId())
                continue;
            std::string const& sub = bot->GetCreatureTemplate()->SubName;
            if (sub == tag)
                taggedBots.push_back(bot);
            else if (sub.empty())
                guildless.push_back(bot);
        }
        // guildless top-up: closest to the player's level first
        std::sort(guildless.begin(), guildless.end(), [player](Creature const* a, Creature const* b) {
            return std::abs(int32(a->GetLevel()) - int32(player->GetLevel())) < std::abs(int32(b->GetLevel()) - int32(player->GetLevel()));
        });
        for (Creature const* bot : guildless)
            if (taggedBots.size() < want)
                taggedBots.push_back(bot);
        return taggedBots;
    }

    void Join(ChatHandler* handler, Player* player, std::string const& name)
    {
        if (!_enabled)
        {
            handler->SendSysMessage("The bot guild is turned off (NpcBot.NikoCraft.BotGuild.Enable).");
            return;
        }
        if (player->GetGuildId())
        {
            handler->SendSysMessage("You're in a guild already - leave it first, or recruit regulars into it with .botguild invite.");
            return;
        }
        std::string canonical;
        for (std::string const& g : NikoCraftBotNames::GuildList(player->GetTeamId()))
            if (Lower(g) == Lower(name))
                canonical = g;
        if (canonical.empty())
        {
            handler->SendSysMessage("No bot guild of your side has that name (.botguild lists them).");
            return;
        }
        Guild* guild = sGuildMgr->GetGuildByName(canonical);
        if (guild)
        {
            if (!guild->AddMember(player->GetGUID(), RANK_MEMBER))
            {
                handler->SendSysMessage("Couldn't join that guild.");
                return;
            }
        }
        else
        {
            guild = new Guild;
            if (!guild->Create(player, canonical))
            {
                delete guild;
                handler->SendSysMessage("Couldn't create the guild (is the name taken?).");
                return;
            }
            sGuildMgr->AddGuild(guild);
            guild->HandleSetMOTD(player->GetSession(), "Welcome! Meet-ups every hour or two - watch guild chat.");
        }

        std::vector<Creature const*> recruits = Recruits(player, canonical, 12);
        std::sort(recruits.begin(), recruits.end(), [](Creature const* a, Creature const* b) { return a->GetLevel() > b->GetLevel(); });
        uint32 const now = uint32(GameTime::GetGameTime().count());
        {
            std::lock_guard<std::mutex> lock(_lock);
            for (size_t i = 0; i < recruits.size(); ++i)
            {
                Member m;
                m.guildId = guild->GetId();
                m.rank = i == 0 ? RANK_OFFICER : i < 3 ? RANK_VETERAN : RANK_MEMBER;
                m.joined = now;
                _members[recruits[i]->GetEntry()] = m;
                SaveMember(recruits[i]->GetEntry(), m);
            }
            for (uint32 i = 0; i < 3; ++i)
                Queue(guild->GetId(), Kind::Greet, player->GetName(), 4000 + i * 5000, 9000 + i * 7000);
        }
        handler->PSendSysMessage("|cff40ff40[Guild]|r Welcome to <{}>! {} regulars are in the guild with you - open the guild window to see them.",
            canonical, uint32(recruits.size()));
    }

    void Invite(ChatHandler* handler, Player* player, Creature* bot)
    {
        Guild* guild = sGuildMgr->GetGuildById(player->GetGuildId());
        if (!guild)
        {
            handler->SendSysMessage("You need a guild first (.botguild join <name>).");
            return;
        }
        if (!IsRegular(bot) || TeamOf(bot) != player->GetTeamId())
        {
            handler->SendSysMessage("Target a roaming regular of your side.");
            return;
        }
        std::string const current = bot->GetCreatureTemplate()->SubName;
        {
            std::lock_guard<std::mutex> lock(_lock);
            auto it = _members.find(bot->GetEntry());
            if (it != _members.end() && it->second.guildId == guild->GetId())
            {
                handler->PSendSysMessage("{} is in your guild already.", bot->GetName());
                return;
            }
        }
        uint32 const chance = current.empty() ? 75 : 35;
        if (urand(1, 100) > chance)
        {
            handler->PSendSysMessage("|cff40ff40[{}]|r Thanks, but I'm happy {}.", bot->GetName(),
                current.empty() ? "on my own for now" : Acore::StringFormat("in <{}>", current));
            return;
        }
        Member m;
        m.guildId = guild->GetId();
        m.rank = RANK_INITIATE;
        m.joined = uint32(GameTime::GetGameTime().count());
        {
            std::lock_guard<std::mutex> lock(_lock);
            _members[bot->GetEntry()] = m;
            SaveMember(bot->GetEntry(), m);
            Queue(guild->GetId(), Kind::BotJoined, player->GetName(), 2000, 5000, bot->GetEntry());
        }
        handler->PSendSysMessage("|cff40ff40[Guild]|r {} has joined <{}>!", bot->GetName(), guild->GetName());
    }

    void Kick(ChatHandler* handler, Player* player, std::string const& name)
    {
        Guild* guild = sGuildMgr->GetGuildById(player->GetGuildId());
        if (!guild)
        {
            handler->SendSysMessage("You're not in a guild.");
            return;
        }
        uint32 found = 0;
        {
            std::lock_guard<std::mutex> lock(_lock);
            for (auto const& [entry, m] : _members)
            {
                if (m.guildId != guild->GetId())
                    continue;
                Creature const* bot = BotDataMgr::FindBot(entry);
                if (bot && Lower(bot->GetName()) == Lower(name))
                    found = entry;
            }
            if (found)
            {
                _members.erase(found);
                _clearTags.insert(found);
                CharacterDatabase.Execute("DELETE FROM nikocraft_bot_guild_member WHERE bot = {}", found);
            }
        }
        if (found)
            handler->PSendSysMessage("|cff40ff40[Guild]|r {} has left <{}>.", name, guild->GetName());
        else
            handler->PSendSysMessage("No regular called {} in your guild.", name);
    }

    void MeetUpNow(ChatHandler* handler, Player* player)
    {
        if (!player->GetGuildId())
        {
            handler->SendSysMessage("You're not in a guild.");
            return;
        }
        std::lock_guard<std::mutex> lock(_lock);
        _meetRequests[player->GetGuildId()] = 2;
        handler->SendSysMessage("|cff40ff40[Guild]|r An officer will call a meet-up shortly (in 2 minutes, at the nearest capital).");
    }
}
