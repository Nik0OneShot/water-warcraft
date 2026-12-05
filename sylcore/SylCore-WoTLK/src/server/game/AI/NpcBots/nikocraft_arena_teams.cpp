/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Persistent bot arena teams, ratings and seasons - see nikocraft_arena_teams.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_arena_teams.h"
#include "nikocraft_botnames.h"
#include "Battleground.h"
#include "botcommon.h"
#include "botdatamgr.h"
#include "CharacterCache.h"
#include "Common.h"
#include "Containers.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Field.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QueryResult.h"
#include "Random.h"
#include "StringFormat.h"
#include "WorldSession.h"
#include "WorldSessionMgr.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace NikoCraftArenaTeams
{
    // ---- config ----------------------------------------------------------------------------------
    static bool _enabled = true;
    static uint32 _perBracket = 8;
    static uint32 _seasonDays = 28;
    static bool _titles = true;
    static uint32 _minGames = 10;
    static uint32 _simMinutes = 30;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.ArenaTeams.Enable", true);
        _perBracket = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.ArenaTeams.PerBracket", 8), 2, 30);
        _simMinutes = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.ArenaTeams.SimulationMinutes", 30);
        _seasonDays = std::max<uint32>(1, sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.ArenaSeason.Days", 28));
        _titles = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.ArenaSeason.Titles", true);
        _minGames = sConfigMgr->GetOption<uint32>("NpcBot.NikoCraft.ArenaSeason.MinGames", 10);
    }

    bool Enabled() { return _enabled; }

    // ---- data ------------------------------------------------------------------------------------
    struct Member
    {
        uint8 slot = 0;
        MemberSpawn spawn;
    };

    struct Team
    {
        uint32 id = 0;
        uint8 bracket = 2;
        uint8 side = 0; // 0 Alliance, 1 Horde
        std::string name;
        float rating = 1500.f;
        uint32 wins = 0, losses = 0, seasonWins = 0, seasonLosses = 0;
        uint32 created = 0;
        std::vector<Member> members;
        bool dirty = false;
    };

    struct PlayerRating
    {
        float rating = 1500.f;
        float best = 1500.f;
        uint32 wins = 0, losses = 0, seasonWins = 0, seasonLosses = 0;
        bool dirty = false;
    };

    struct Record
    {
        uint32 wins = 0, losses = 0;
        bool dirty = false;
    };

    static std::recursive_mutex _lock;
    static std::map<uint32, Team> _teams;
    static std::unordered_map<uint32, uint32> _memberTeam;                 // bot entry -> team id
    static std::map<std::pair<uint32, uint8>, PlayerRating> _players;      // (guid, bracket)
    static std::map<std::pair<uint32, uint32>, Record> _records;           // (guid, team id)
    static std::unordered_map<uint32, uint32> _inMatch;                    // team id -> until (unix time)
    static std::unordered_map<uint32, uint32> _queuedByLeader;             // leader guid -> team id
    static std::vector<uint32> _disbanded;
    static uint32 _season = 1, _seasonStart = 0, _seasonEnd = 0;
    static uint32 _maxTeamId = 0;
    static bool _loaded = false;
    static uint32 _simTimer = 0, _seasonTimer = 0, _flushTimer = 0;

    static uint32 Now() { return uint32(GameTime::GetGameTime().count()); }
    static TeamId SideTeam(uint8 side) { return side == 0 ? TEAM_ALLIANCE : TEAM_HORDE; }
    static char const* SideName(uint8 side) { return side == 0 ? "Alliance" : "Horde"; }
    static char const* SideColor(uint8 side) { return side == 0 ? "3399ff" : "ff3333"; }

    static char const* ClassName(uint8 c)
    {
        switch (c)
        {
            case CLASS_WARRIOR: return "warrior"; case CLASS_PALADIN: return "paladin"; case CLASS_HUNTER: return "hunter";
            case CLASS_ROGUE: return "rogue"; case CLASS_PRIEST: return "priest"; case CLASS_DEATH_KNIGHT: return "death knight";
            case CLASS_SHAMAN: return "shaman"; case CLASS_MAGE: return "mage"; case CLASS_WARLOCK: return "warlock";
            case CLASS_DRUID: return "druid"; default: return "fighter";
        }
    }

    static char const* RaceName(uint8 r)
    {
        switch (r)
        {
            case RACE_HUMAN: return "Human"; case RACE_ORC: return "Orc"; case RACE_DWARF: return "Dwarf";
            case RACE_NIGHTELF: return "Night Elf"; case RACE_UNDEAD_PLAYER: return "Undead"; case RACE_TAUREN: return "Tauren";
            case RACE_GNOME: return "Gnome"; case RACE_TROLL: return "Troll"; case RACE_BLOODELF: return "Blood Elf";
            case RACE_DRAENEI: return "Draenei"; default: return "";
        }
    }

    // skill follows rating: low teams play like casuals, top teams like gladiators
    static uint8 TierForRating(float rating)
    {
        return rating < 1550.f ? 1 : rating < 2000.f ? 2 : 3;
    }

    static float Expected(float a, float b) { return 1.f / (1.f + std::pow(10.f, (b - a) / 400.f)); }

    // ---- team names ------------------------------------------------------------------------------
    static std::array<char const*, 40> const NameFirst = {
        "Bloodfang", "Crimson", "Shadowstep", "Iron", "Storm", "Frostbite", "Ashen", "Silver", "Thunder", "Grim",
        "Burning", "Hollow", "Savage", "Golden", "Venom", "Obsidian", "Howling", "Silent", "Raging", "Ember",
        "Twilight", "Rune", "Stone", "Wild", "Blackwater", "Ghost", "Rusty", "Lucky", "Moonlit", "Dread",
        "Swift", "Broken", "Scarlet", "Arcane", "Feral", "Holy", "Night", "Brutal", "Bright", "Cursed"
    };
    static std::array<char const*, 40> const NameSecond = {
        "Brawlers", "Pact", "Syndicate", "Vanguard", "Reavers", "Wolves", "Owls", "Blades", "Wardens", "Raiders",
        "Fury", "Covenant", "Legion", "Talons", "Serpents", "Ravens", "Order", "Crusade", "Hunters", "Lions",
        "Gladiators", "Dragons", "Phoenixes", "Jackals", "Outlaws", "Sentinels", "Marauders", "Vipers", "Champions", "Titans",
        "Hand", "Circle", "Brotherhood", "Kings", "Bears", "Coyotes", "Storm", "Scorpions", "Executioners", "Rebels"
    };
    static std::array<char const*, 24> const NameJoke = {
        "Pillar Huggers", "Free Trinket Club", "Clicking Is Fine", "Keyboard Turners Anonymous", "We Forgot To Buff",
        "No Healer No Problem", "Line Of Sight", "Mana Burn Enjoyers", "Ask Me About CC", "Rated Rogues",
        "Polymorph Party", "Fear Bomb Squad", "Backpedal Masters", "One More Game", "Interrupted Again",
        "Dampening Fans", "Sheep Happens", "Kite Flyers", "Trinket On Cooldown", "The Last Pillar",
        "Bandage Brothers", "Spirit Healer Regulars", "Not Our Fault", "Gold Team"
    };

    static std::string UniqueTeamName()
    {
        std::set<std::string> taken;
        for (auto const& [id, t] : _teams)
            taken.insert(t.name);
        for (uint32 attempt = 0; attempt < 200; ++attempt)
        {
            std::string name = urand(0, 99) < 15 ? std::string(NameJoke[urand(0, NameJoke.size() - 1)]) :
                std::string(NameFirst[urand(0, NameFirst.size() - 1)]) + " " + NameSecond[urand(0, NameSecond.size() - 1)];
            if (!taken.contains(name))
                return name;
        }
        return Acore::StringFormat("Team {}", _maxTeamId + 1);
    }

    // ---- team creation ---------------------------------------------------------------------------
    static uint8 HealerSpec(uint8 c)
    {
        switch (c)
        {
            case CLASS_PRIEST:  return urand(0, 99) < 60 ? BOT_SPEC_PRIEST_DISCIPLINE : BOT_SPEC_PRIEST_HOLY;
            case CLASS_PALADIN: return BOT_SPEC_PALADIN_HOLY;
            case CLASS_SHAMAN:  return BOT_SPEC_SHAMAN_RESTORATION;
            case CLASS_DRUID:   return BOT_SPEC_DRUID_RESTORATION;
            default:            return 0;
        }
    }

    static uint8 DpsSpec(uint8 c)
    {
        auto any = [](std::initializer_list<uint8> specs) { return *(specs.begin() + urand(0, specs.size() - 1)); };
        switch (c)
        {
            case CLASS_WARRIOR:      return any({ BOT_SPEC_WARRIOR_ARMS, BOT_SPEC_WARRIOR_ARMS, BOT_SPEC_WARRIOR_FURY });
            case CLASS_ROGUE:        return any({ BOT_SPEC_ROGUE_ASSASINATION, BOT_SPEC_ROGUE_COMBAT, BOT_SPEC_ROGUE_SUBTLETY, BOT_SPEC_ROGUE_SUBTLETY });
            case CLASS_MAGE:         return any({ BOT_SPEC_MAGE_FROST, BOT_SPEC_MAGE_FROST, BOT_SPEC_MAGE_FIRE, BOT_SPEC_MAGE_ARCANE });
            case CLASS_WARLOCK:      return any({ BOT_SPEC_WARLOCK_AFFLICTION, BOT_SPEC_WARLOCK_AFFLICTION, BOT_SPEC_WARLOCK_DESTRUCTION, BOT_SPEC_WARLOCK_DEMONOLOGY });
            case CLASS_HUNTER:       return any({ BOT_SPEC_HUNTER_MARKSMANSHIP, BOT_SPEC_HUNTER_SURVIVAL, BOT_SPEC_HUNTER_BEASTMASTERY });
            case CLASS_DEATH_KNIGHT: return any({ BOT_SPEC_DK_UNHOLY, BOT_SPEC_DK_FROST });
            case CLASS_SHAMAN:       return any({ BOT_SPEC_SHAMAN_ELEMENTAL, BOT_SPEC_SHAMAN_ENHANCEMENT });
            case CLASS_DRUID:        return any({ BOT_SPEC_DRUID_BALANCE, BOT_SPEC_DRUID_FERAL });
            case CLASS_PRIEST:       return BOT_SPEC_PRIEST_SHADOW;
            case CLASS_PALADIN:      return BOT_SPEC_PALADIN_RETRIBUTION;
            default:                 return 0;
        }
    }

    static std::vector<bool> Composition(uint8 bracket) // true = healer
    {
        switch (bracket)
        {
            case 2:  return urand(0, 99) < 70 ? std::vector<bool>{ true, false } : std::vector<bool>{ false, false };
            case 3:  return urand(0, 99) < 80 ? std::vector<bool>{ true, false, false } : std::vector<bool>{ false, false, false };
            default: return urand(0, 99) < 50 ? std::vector<bool>{ true, true, false, false, false } : std::vector<bool>{ true, false, false, false, false };
        }
    }

    static bool CreateTeam(uint8 bracket, uint8 side, float rating)
    {
        static std::vector<uint8> const healers = { CLASS_PRIEST, CLASS_PALADIN, CLASS_SHAMAN, CLASS_DRUID };
        static std::vector<uint8> const dps = { CLASS_WARRIOR, CLASS_ROGUE, CLASS_MAGE, CLASS_WARLOCK, CLASS_HUNTER,
            CLASS_DEATH_KNIGHT, CLASS_SHAMAN, CLASS_DRUID, CLASS_PRIEST, CLASS_PALADIN };

        Team team;
        team.bracket = bracket;
        team.side = side;
        team.rating = rating;
        team.name = UniqueTeamName();
        team.created = Now();

        std::set<uint32> usedOrigs;
        std::set<uint8> usedClasses;
        uint8 slot = 0;
        for (bool healer : Composition(bracket))
        {
            std::vector<uint8> classes = healer ? healers : dps;
            Acore::Containers::RandomShuffle(classes);
            std::stable_partition(classes.begin(), classes.end(), [&](uint8 c) { return !usedClasses.contains(c); });

            bool added = false;
            for (uint8 c : classes)
            {
                std::vector<uint32> origs = BotDataMgr::NikoSpareOrigEntries(c, SideTeam(side));
                std::erase_if(origs, [&](uint32 o) { return usedOrigs.contains(o); });
                if (origs.empty())
                    continue;
                uint32 const orig = origs[urand(0, origs.size() - 1)];
                NpcBotExtras const* extras = BotDataMgr::SelectNpcBotExtras(orig);
                CreatureTemplate const* tmpl = sObjectMgr->GetCreatureTemplate(orig);
                if (!extras || !tmpl)
                    continue;
                NpcBotAppearanceData const* look = BotDataMgr::SelectNpcBotAppearance(orig);

                Member m;
                m.slot = slot++;
                m.spawn.origEntry = orig;
                m.spawn.botClass = c;
                m.spawn.race = extras->race;
                m.spawn.name = NikoCraftBotNames::GenerateName(extras->race, look ? look->gender : 0);
                if (m.spawn.name.empty())
                    m.spawn.name = tmpl->Name;
                m.spawn.spec = healer ? HealerSpec(c) : DpsSpec(c);
                m.spawn.entry = BotDataMgr::NikoAllocateBotEntry();
                team.members.push_back(std::move(m));
                usedOrigs.insert(orig);
                usedClasses.insert(c);
                added = true;
                break;
            }
            if (!added)
                return false;
        }

        team.id = ++_maxTeamId;
        team.dirty = true;
        for (Member const& m : team.members)
            _memberTeam[m.spawn.entry] = team.id;
        _teams[team.id] = std::move(team);
        return true;
    }

    static void EnsureTeams()
    {
        uint32 created = 0;
        for (uint8 bracket : { 2, 3, 5 })
        {
            for (uint8 side : { 0, 1 })
            {
                uint32 count = 0;
                for (auto const& [id, t] : _teams)
                    if (t.bracket == bracket && t.side == side)
                        ++count;
                bool const fresh = count == 0;
                for (uint32 i = count; i < _perBracket; ++i)
                {
                    // a fresh ladder spreads from ~1250 to ~2400; replacements start mid-table
                    float const rating = fresh ? 1250.f + 1150.f * float(i) / float(std::max<uint32>(1, _perBracket - 1)) + frand(-50.f, 50.f)
                        : frand(1350.f, 1650.f);
                    if (CreateTeam(bracket, side, rating))
                        ++created;
                }
            }
        }
        if (created)
            LOG_INFO("server.loading", ">> NikoCraft arena: created {} new bot arena teams", created);
    }

    // ---- persistence -----------------------------------------------------------------------------
    void Load()
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        _teams.clear();
        _memberTeam.clear();
        _players.clear();
        _records.clear();

        if (QueryResult r = CharacterDatabase.Query("SELECT team_id, bracket, side, name, rating, wins, losses, season_wins, season_losses, created FROM nikocraft_arena_team"))
        {
            do
            {
                Field* f = r->Fetch();
                Team t;
                t.id = f[0].Get<uint32>();
                t.bracket = f[1].Get<uint8>();
                t.side = f[2].Get<uint8>();
                t.name = f[3].Get<std::string>();
                t.rating = f[4].Get<float>();
                t.wins = f[5].Get<uint32>();
                t.losses = f[6].Get<uint32>();
                t.seasonWins = f[7].Get<uint32>();
                t.seasonLosses = f[8].Get<uint32>();
                t.created = f[9].Get<uint32>();
                _maxTeamId = std::max(_maxTeamId, t.id);
                _teams[t.id] = std::move(t);
            } while (r->NextRow());
        }
        if (QueryResult r = CharacterDatabase.Query("SELECT team_id, slot, entry, orig_entry, class, race, name, spec FROM nikocraft_arena_member ORDER BY team_id, slot"))
        {
            do
            {
                Field* f = r->Fetch();
                auto it = _teams.find(f[0].Get<uint32>());
                if (it == _teams.end())
                    continue;
                Member m;
                m.slot = f[1].Get<uint8>();
                m.spawn.entry = f[2].Get<uint32>();
                m.spawn.origEntry = f[3].Get<uint32>();
                m.spawn.botClass = f[4].Get<uint8>();
                m.spawn.race = f[5].Get<uint8>();
                m.spawn.name = f[6].Get<std::string>();
                m.spawn.spec = f[7].Get<uint8>();
                NikoCraftBotNames::ReserveName(m.spawn.name);
                _memberTeam[m.spawn.entry] = it->first;
                it->second.members.push_back(std::move(m));
            } while (r->NextRow());
        }
        // drop teams that lost members (shouldn't happen)
        for (auto it = _teams.begin(); it != _teams.end();)
        {
            if (it->second.members.size() != it->second.bracket)
            {
                _disbanded.push_back(it->first);
                for (Member const& m : it->second.members)
                    _memberTeam.erase(m.spawn.entry);
                it = _teams.erase(it);
            }
            else
                ++it;
        }

        if (QueryResult r = CharacterDatabase.Query("SELECT guid, bracket, rating, best, wins, losses, season_wins, season_losses FROM nikocraft_arena_player"))
        {
            do
            {
                Field* f = r->Fetch();
                PlayerRating& p = _players[{ f[0].Get<uint32>(), f[1].Get<uint8>() }];
                p.rating = f[2].Get<float>();
                p.best = f[3].Get<float>();
                p.wins = f[4].Get<uint32>();
                p.losses = f[5].Get<uint32>();
                p.seasonWins = f[6].Get<uint32>();
                p.seasonLosses = f[7].Get<uint32>();
            } while (r->NextRow());
        }
        if (QueryResult r = CharacterDatabase.Query("SELECT guid, team_id, wins, losses FROM nikocraft_arena_record"))
        {
            do
            {
                Field* f = r->Fetch();
                Record& rec = _records[{ f[0].Get<uint32>(), f[1].Get<uint32>() }];
                rec.wins = f[2].Get<uint32>();
                rec.losses = f[3].Get<uint32>();
            } while (r->NextRow());
        }
        if (QueryResult r = CharacterDatabase.Query("SELECT season, started, ends FROM nikocraft_arena_season ORDER BY season DESC LIMIT 1"))
        {
            Field* f = r->Fetch();
            _season = f[0].Get<uint32>();
            _seasonStart = f[1].Get<uint32>();
            _seasonEnd = f[2].Get<uint32>();
        }
        else
        {
            _season = 1;
            _seasonStart = Now();
            _seasonEnd = _seasonStart + _seasonDays * DAY;
            CharacterDatabase.DirectExecute("REPLACE INTO nikocraft_arena_season (season, started, ends) VALUES ({}, {}, {})", _season, _seasonStart, _seasonEnd);
        }

        _loaded = true;
        if (_enabled)
            EnsureTeams();
        Flush(true);

        LOG_INFO("server.loading", ">> NikoCraft arena: {} bot teams, {} player ratings, season {} ends in {} days ({})",
            _teams.size(), _players.size(), _season, _seasonEnd > Now() ? (_seasonEnd - Now()) / DAY : 0, _enabled ? "on" : "off");
    }

    void Flush(bool synchronous)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (!_loaded)
            return;
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        bool any = false;

        for (uint32 id : _disbanded)
        {
            trans->Append(Acore::StringFormat("DELETE FROM nikocraft_arena_team WHERE team_id = {}", id));
            trans->Append(Acore::StringFormat("DELETE FROM nikocraft_arena_member WHERE team_id = {}", id));
            any = true;
        }
        _disbanded.clear();

        for (auto& [id, t] : _teams)
        {
            if (!t.dirty)
                continue;
            t.dirty = false;
            any = true;
            std::string name = t.name;
            CharacterDatabase.EscapeString(name);
            trans->Append(Acore::StringFormat("REPLACE INTO nikocraft_arena_team (team_id, bracket, side, name, rating, wins, losses, season_wins, season_losses, created) "
                "VALUES ({}, {}, {}, '{}', {:.1f}, {}, {}, {}, {}, {})", t.id, uint32(t.bracket), uint32(t.side), name, t.rating, t.wins, t.losses,
                t.seasonWins, t.seasonLosses, t.created));
            for (Member const& m : t.members)
            {
                std::string mname = m.spawn.name;
                CharacterDatabase.EscapeString(mname);
                trans->Append(Acore::StringFormat("REPLACE INTO nikocraft_arena_member (team_id, slot, entry, orig_entry, class, race, name, spec) "
                    "VALUES ({}, {}, {}, {}, {}, {}, '{}', {})", t.id, uint32(m.slot), m.spawn.entry, m.spawn.origEntry, uint32(m.spawn.botClass),
                    uint32(m.spawn.race), mname, uint32(m.spawn.spec)));
            }
        }
        for (auto& [key, p] : _players)
        {
            if (!p.dirty)
                continue;
            p.dirty = false;
            any = true;
            trans->Append(Acore::StringFormat("REPLACE INTO nikocraft_arena_player (guid, bracket, rating, best, wins, losses, season_wins, season_losses) "
                "VALUES ({}, {}, {:.1f}, {:.1f}, {}, {}, {}, {})", key.first, uint32(key.second), p.rating, p.best, p.wins, p.losses, p.seasonWins, p.seasonLosses));
        }
        for (auto& [key, rec] : _records)
        {
            if (!rec.dirty)
                continue;
            rec.dirty = false;
            any = true;
            trans->Append(Acore::StringFormat("REPLACE INTO nikocraft_arena_record (guid, team_id, wins, losses) VALUES ({}, {}, {}, {})",
                key.first, key.second, rec.wins, rec.losses));
        }

        if (!any)
            return;
        if (synchronous)
            CharacterDatabase.DirectCommitTransaction(trans);
        else
            CharacterDatabase.CommitTransaction(trans);
    }

    // ---- matchmaking -----------------------------------------------------------------------------
    static PlayerRating& RatingOf(uint32 guid, uint8 bracket)
    {
        return _players[{ guid, bracket }];
    }

    bool PickOpponent(Player const* leader, uint8 arenaType, TeamId enemySide, OpponentInfo& out)
    {
        if (!_enabled || !leader || (arenaType != 2 && arenaType != 3 && arenaType != 5))
            return false;

        std::lock_guard<std::recursive_mutex> lock(_lock);
        uint32 const now = Now();
        std::erase_if(_inMatch, [now](auto const& kv) { return kv.second <= now; });

        float const myRating = RatingOf(leader->GetGUID().GetCounter(), arenaType).rating;
        uint8 const side = enemySide == TEAM_ALLIANCE ? 0 : 1;

        std::vector<Team const*> candidates;
        for (auto const& [id, t] : _teams)
            if (t.bracket == arenaType && t.side == side && !_inMatch.contains(id))
                candidates.push_back(&t);
        if (candidates.empty())
            return false;

        std::ranges::sort(candidates, [myRating](Team const* a, Team const* b) { return std::fabs(a->rating - myRating) < std::fabs(b->rating - myRating); });
        // mostly the closest team, sometimes one of the next two
        uint32 const roll = urand(0, 99);
        std::size_t const index = std::min<std::size_t>(candidates.size() - 1, roll < 60 ? 0 : roll < 85 ? 1 : 2);
        Team const* team = candidates[index];

        out.teamId = team->id;
        out.teamName = team->name;
        out.members.clear();
        for (Member const& m : team->members)
            out.members.push_back(m.spawn);
        _inMatch[team->id] = now + 25 * MINUTE;
        _queuedByLeader[leader->GetGUID().GetCounter()] = team->id;
        return true;
    }

    void OpponentSpawnFailed(Player const* leader)
    {
        if (!leader)
            return;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _queuedByLeader.find(leader->GetGUID().GetCounter());
        if (it != _queuedByLeader.end())
        {
            _inMatch.erase(it->second);
            _queuedByLeader.erase(it);
        }
    }

    uint8 MemberSkillTier(uint32 entry)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _memberTeam.find(entry);
        if (it == _memberTeam.end())
            return 0;
        auto tit = _teams.find(it->second);
        return tit != _teams.end() ? TierForRating(tit->second.rating) : 0;
    }

    // ---- matches ---------------------------------------------------------------------------------
    // the bot team in this arena: (team, a member's guid)
    static Team* TeamIn(Battleground const* bg, ObjectGuid& memberGuid)
    {
        for (auto const& [guid, info] : bg->GetBots())
        {
            auto it = _memberTeam.find(guid.GetEntry());
            if (it == _memberTeam.end())
                continue;
            auto tit = _teams.find(it->second);
            if (tit == _teams.end())
                continue;
            memberGuid = guid;
            return &tit->second;
        }
        return nullptr;
    }

    static std::array<std::vector<char const*>, 4> const StartLines = { {
        {},
        { "We're still learning, go easy on us!", "First time in here... which way is the enemy?", "Good luck, have fun!", "Wait, is this rated?" },
        { "Let's see what you've got.", "Focus the healer, team.", "Another day, another arena.", "Don't forget to use your trinket." },
        { "You're about to lose some rating.", "This won't take long.", "We've seen your kind before.", "Pillars won't save you." }
    } };
    static std::vector<char const*> const WinLines = { "GG. Better luck next time.", "Rating, delicious rating.", "Close one. Not really.", "Thanks for the points!", "Well played... by us." };
    static std::vector<char const*> const LossLines = { "GG, well played.", "We'll get you next time.", "Our healer was AFK, I swear.", "Lag. Definitely lag.", "Rematch? Rematch." };

    static void CaptainSay(Battleground* bg, ObjectGuid memberGuid, char const* line)
    {
        if (Map* map = bg->GetBgMap())
            if (Creature* captain = map->GetCreature(memberGuid))
                captain->Say(line, LANG_UNIVERSAL);
    }

    void OnArenaStart(Battleground* bg)
    {
        if (!_enabled || !bg || !bg->isArena() || bg->isRated())
            return;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        ObjectGuid memberGuid;
        Team* team = TeamIn(bg, memberGuid);
        if (!team)
            return;

        std::string roster;
        for (Member const& m : team->members)
            roster += Acore::StringFormat("{}{} ({} {})", roster.empty() ? "" : ", ", m.spawn.name, RaceName(m.spawn.race), ClassName(m.spawn.botClass));

        for (auto const& [guid, player] : bg->GetPlayers())
        {
            if (!player || !player->GetSession())
                continue;
            Record const& rec = _records[{ guid.GetCounter(), team->id }];
            ChatHandler handler(player->GetSession());
            handler.PSendSysMessage("|cffff8000[Arena]|r Your opponents: |cff{}{}|r ({} rating {}, season {}-{})",
                SideColor(team->side), team->name, SideName(team->side), uint32(team->rating), team->seasonWins, team->seasonLosses);
            handler.PSendSysMessage("|cffff8000[Arena]|r {}", roster);
            if (rec.wins + rec.losses > 0)
                handler.PSendSysMessage("|cffff8000[Arena]|r Your record against them: {} - {}", rec.wins, rec.losses);
        }

        auto const& lines = StartLines[TierForRating(team->rating)];
        CaptainSay(bg, memberGuid, lines[urand(0, lines.size() - 1)]);
    }

    void OnArenaEnd(Battleground* bg, TeamId winner)
    {
        if (!_enabled || !bg || !bg->isArena() || bg->isRated())
            return;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        ObjectGuid memberGuid;
        Team* team = TeamIn(bg, memberGuid);
        if (!team)
            return;

        _inMatch.erase(team->id);
        for (auto it = _queuedByLeader.begin(); it != _queuedByLeader.end();)
            it = it->second == team->id ? _queuedByLeader.erase(it) : std::next(it);

        if (winner != TEAM_ALLIANCE && winner != TEAM_HORDE)
            return; // draw: nothing changes

        TeamId const botSide = bg->GetBotTeamId(memberGuid);
        bool const teamWon = botSide == winner;
        uint8 const bracket = team->bracket;
        float const teamBefore = team->rating;
        float teamDelta = 0.f;
        uint32 humans = 0;

        for (auto const& [guid, player] : bg->GetPlayers())
        {
            if (!player || player->GetBgTeamId() == botSide)
                continue;
            ++humans;
            bool const won = !teamWon;
            PlayerRating& pr = RatingOf(guid.GetCounter(), bracket);
            float const before = pr.rating;
            float const delta = 32.f * ((won ? 1.f : 0.f) - Expected(before, teamBefore));
            pr.rating = std::max(0.f, before + delta);
            pr.best = std::max(pr.best, pr.rating);
            (won ? pr.wins : pr.losses)++;
            (won ? pr.seasonWins : pr.seasonLosses)++;
            pr.dirty = true;
            teamDelta -= delta;

            Record& rec = _records[{ guid.GetCounter(), team->id }];
            (won ? rec.wins : rec.losses)++;
            rec.dirty = true;

            if (WorldSession* session = player->GetSession())
            {
                ChatHandler handler(session);
                handler.PSendSysMessage("|cffff8000[Arena]|r {} Your {}v{} rating: {} -> {} ({}{}). Season: {}-{}.",
                    won ? "|cff00ff00Victory!|r" : "|cffff4040Defeat.|r", uint32(bracket), uint32(bracket), uint32(before), uint32(pr.rating),
                    delta >= 0.f ? "+" : "", int32(std::lround(delta)), pr.seasonWins, pr.seasonLosses);
            }
        }
        if (!humans)
            return;

        team->rating = std::max(0.f, teamBefore + teamDelta / float(humans));
        (teamWon ? team->wins : team->losses)++;
        (teamWon ? team->seasonWins : team->seasonLosses)++;
        team->dirty = true;

        for (auto const& [guid, player] : bg->GetPlayers())
            if (player && player->GetSession() && player->GetBgTeamId() != botSide)
                ChatHandler(player->GetSession()).PSendSysMessage("|cffff8000[Arena]|r |cff{}{}|r: {} -> {}.",
                    SideColor(team->side), team->name, uint32(teamBefore), uint32(team->rating));

        CaptainSay(bg, memberGuid, teamWon ? WinLines[urand(0, WinLines.size() - 1)] : LossLines[urand(0, LossLines.size() - 1)]);
    }

    // ---- ladder simulation -----------------------------------------------------------------------
    static void SimulateLadder()
    {
        for (uint8 bracket : { 2, 3, 5 })
        {
            std::vector<Team*> pool;
            for (auto& [id, t] : _teams)
                if (t.bracket == bracket && !_inMatch.contains(id))
                    pool.push_back(&t);
            if (pool.size() < 2)
                continue;
            uint32 const matches = std::max<uint32>(1, uint32(pool.size()) / 4);
            for (uint32 i = 0; i < matches; ++i)
            {
                Acore::Containers::RandomShuffle(pool);
                Team* a = pool[0];
                Team* b = pool[1];
                float const p = 0.15f + 0.7f * Expected(a->rating, b->rating); // upsets happen
                bool const aWins = frand(0.f, 1.f) < p;
                float const delta = 24.f * ((aWins ? 1.f : 0.f) - Expected(a->rating, b->rating));
                a->rating = std::max(0.f, a->rating + delta);
                b->rating = std::max(0.f, b->rating - delta);
                (aWins ? a->wins : a->losses)++;
                (aWins ? a->seasonWins : a->seasonLosses)++;
                (aWins ? b->losses : b->wins)++;
                (aWins ? b->seasonLosses : b->seasonWins)++;
                a->dirty = b->dirty = true;
            }
        }
    }

    // ---- seasons ---------------------------------------------------------------------------------
    struct LadderRow
    {
        bool player = false;
        uint32 id = 0; // team id / player guid
        float rating = 0.f;
    };

    static std::vector<LadderRow> BuildLadder(uint8 bracket, bool seasonQualifiedOnly)
    {
        std::vector<LadderRow> rows;
        for (auto const& [id, t] : _teams)
            if (t.bracket == bracket)
                rows.push_back({ false, id, t.rating });
        for (auto const& [key, p] : _players)
        {
            if (key.second != bracket)
                continue;
            uint32 const games = p.seasonWins + p.seasonLosses;
            if (games == 0 || (seasonQualifiedOnly && games < _minGames))
                continue;
            rows.push_back({ true, key.first, p.rating });
        }
        std::ranges::sort(rows, [](LadderRow const& a, LadderRow const& b) { return a.rating > b.rating; });
        return rows;
    }

    static uint32 TitleForRank(uint32 rank)
    {
        if (rank == 1) return 42;  // Gladiator
        if (rank <= 3) return 43;  // Duelist
        if (rank <= 6) return 44;  // Rival
        if (rank <= 10) return 45; // Challenger
        return 0;
    }

    static char const* TitleName(uint32 title)
    {
        switch (title)
        {
            case 42: return "Gladiator"; case 43: return "Duelist"; case 44: return "Rival"; case 45: return "Challenger"; default: return "";
        }
    }

    static void AwardTitle(Player* player, uint32 titleId)
    {
        if (!titleId)
            return;
        if (CharTitlesEntry const* title = sCharTitlesStore.LookupEntry(titleId))
            if (!player->HasTitle(title))
                player->SetTitle(title);
    }

    static void AnnounceAll(std::string const& text)
    {
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
            if (session && session->GetPlayer() && session->GetPlayer()->IsInWorld())
                ChatHandler(session).SendSysMessage(text);
    }

    static void EndSeason()
    {
        uint32 const now = Now();
        uint32 const ended = _season;
        AnnounceAll(Acore::StringFormat("|cffff8000[Arena]|r Season {} has ended!", ended));

        for (uint8 bracket : { 2, 3, 5 })
        {
            std::vector<LadderRow> ladder = BuildLadder(bracket, true);
            for (std::size_t i = 0; i < ladder.size(); ++i)
            {
                LadderRow const& row = ladder[i];
                uint32 const rank = uint32(i + 1);
                if (i == 0 && !row.player)
                {
                    Team const& champ = _teams[row.id];
                    AnnounceAll(Acore::StringFormat("|cffff8000[Arena]|r {}v{} champions: |cff{}{}|r ({})", uint32(bracket), uint32(bracket),
                        SideColor(champ.side), champ.name, uint32(champ.rating)));
                }
                if (!row.player)
                    continue;
                uint32 const title = _titles ? TitleForRank(rank) : 0;
                CharacterDatabase.DirectExecute("INSERT INTO nikocraft_arena_history (season, guid, bracket, rating, `rank`, title, awarded) VALUES ({}, {}, {}, {}, {}, {}, 0)",
                    ended, row.id, uint32(bracket), uint32(row.rating), rank, title);
            }

            // the weakest teams of each faction disband; new ones form
            for (uint8 side : { 0, 1 })
            {
                std::vector<Team*> sideTeams;
                for (auto& [id, t] : _teams)
                    if (t.bracket == bracket && t.side == side)
                        sideTeams.push_back(&t);
                std::ranges::sort(sideTeams, [](Team const* a, Team const* b) { return a->rating < b->rating; });
                for (std::size_t k = 0; k < std::min<std::size_t>(2, sideTeams.size() / 4); ++k)
                {
                    uint32 const id = sideTeams[k]->id;
                    for (Member const& m : sideTeams[k]->members)
                        _memberTeam.erase(m.spawn.entry);
                    _disbanded.push_back(id);
                    _teams.erase(id);
                }
            }
        }

        // soft reset
        for (auto& [id, t] : _teams)
        {
            t.rating = 1500.f + (t.rating - 1500.f) * 0.6f;
            t.seasonWins = t.seasonLosses = 0;
            t.dirty = true;
        }
        for (auto& [key, p] : _players)
        {
            p.rating = 1500.f + (p.rating - 1500.f) * 0.5f;
            p.best = p.rating;
            p.seasonWins = p.seasonLosses = 0;
            p.dirty = true;
        }

        _season = ended + 1;
        _seasonStart = now;
        _seasonEnd = now + _seasonDays * DAY;
        CharacterDatabase.DirectExecute("REPLACE INTO nikocraft_arena_season (season, started, ends) VALUES ({}, {}, {})", _season, _seasonStart, _seasonEnd);
        EnsureTeams();
        Flush(true);

        // titles for everyone online right now (the rest get theirs at login)
        for (auto const& [accountId, session] : sWorldSessionMgr->GetAllSessions())
            if (Player* player = session ? session->GetPlayer() : nullptr)
                if (player->IsInWorld())
                    OnLogin(player);

        AnnounceAll(Acore::StringFormat("|cffff8000[Arena]|r Season {} has begun. Good luck!", _season));
        LOG_INFO("server.worldserver", "NikoCraft arena: season {} ended, season {} started", ended, _season);
    }

    void EndSeasonNow()
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        if (_loaded)
            EndSeason();
    }

    void OnLogin(Player* player)
    {
        if (!player)
            return;
        uint32 const guid = player->GetGUID().GetCounter();
        QueryResult r = CharacterDatabase.Query("SELECT season, bracket, rating, `rank`, title FROM nikocraft_arena_history WHERE guid = {} AND awarded = 0", guid);
        if (!r)
            return;
        ChatHandler handler(player->GetSession());
        do
        {
            Field* f = r->Fetch();
            uint32 const season = f[0].Get<uint32>();
            uint32 const bracket = f[1].Get<uint8>();
            uint32 const rating = f[2].Get<uint32>();
            uint32 const rank = f[3].Get<uint32>();
            uint32 const title = f[4].Get<uint32>();
            AwardTitle(player, title);
            if (title)
                handler.PSendSysMessage("|cffff8000[Arena]|r Season {}: you finished #{} in {}v{} ({}) and earned the title |cffa335ee{}|r!",
                    season, rank, bracket, bracket, rating, TitleName(title));
            else
                handler.PSendSysMessage("|cffff8000[Arena]|r Season {}: you finished #{} in {}v{} ({}).", season, rank, bracket, bracket, rating);
        } while (r->NextRow());
        CharacterDatabase.Execute("UPDATE nikocraft_arena_history SET awarded = 1 WHERE guid = {} AND awarded = 0", guid);
    }

    // ---- update ----------------------------------------------------------------------------------
    void Update(uint32 diff)
    {
        if (!_loaded)
            return;
        std::lock_guard<std::recursive_mutex> lock(_lock);

        _seasonTimer += diff;
        if (_seasonTimer >= 60 * IN_MILLISECONDS)
        {
            _seasonTimer = 0;
            if (Now() >= _seasonEnd)
                EndSeason();
        }

        if (_enabled && _simMinutes)
        {
            _simTimer += diff;
            if (_simTimer >= _simMinutes * MINUTE * IN_MILLISECONDS)
            {
                _simTimer = 0;
                SimulateLadder();
            }
        }

        _flushTimer += diff;
        if (_flushTimer >= 2 * MINUTE * IN_MILLISECONDS)
        {
            _flushTimer = 0;
            Flush(false);
        }
    }

    // ---- .ladder ---------------------------------------------------------------------------------
    static uint32 RankOf(uint8 bracket, uint32 guid)
    {
        std::vector<LadderRow> ladder = BuildLadder(bracket, false);
        for (std::size_t i = 0; i < ladder.size(); ++i)
            if (ladder[i].player && ladder[i].id == guid)
                return uint32(i + 1);
        return 0;
    }

    void ShowPlayer(ChatHandler* handler, Player* player)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        uint32 const now = Now();
        uint32 const left = _seasonEnd > now ? _seasonEnd - now : 0;
        handler->PSendSysMessage("|cffff8000[Arena]|r Season {} - {} days {} hours left. Skirmishes are rated against bot teams.",
            _season, left / DAY, (left % DAY) / HOUR);
        uint32 const guid = player->GetGUID().GetCounter();
        for (uint8 bracket : { 2, 3, 5 })
        {
            auto it = _players.find({ guid, bracket });
            if (it == _players.end() || it->second.wins + it->second.losses == 0)
            {
                handler->PSendSysMessage("  {}v{}: 1500 - no games yet", uint32(bracket), uint32(bracket));
                continue;
            }
            PlayerRating const& p = it->second;
            uint32 const games = p.seasonWins + p.seasonLosses;
            uint32 const rank = RankOf(bracket, guid);
            handler->PSendSysMessage("  {}v{}: {} (season best {}) - season {}-{}{} - ladder #{}", uint32(bracket), uint32(bracket),
                uint32(p.rating), uint32(p.best), p.seasonWins, p.seasonLosses,
                games < _minGames ? Acore::StringFormat(" ({} more for a title)", _minGames - games) : std::string(), rank);
        }
        handler->SendSysMessage("  .ladder 2v2 | 3v3 | 5v5 shows the standings.");
    }

    void ShowLadder(ChatHandler* handler, Player* player, uint8 bracket)
    {
        std::lock_guard<std::recursive_mutex> lock(_lock);
        std::vector<LadderRow> ladder = BuildLadder(bracket, false);
        handler->PSendSysMessage("|cffff8000[Arena]|r {}v{} ladder, season {} (top 15):", uint32(bracket), uint32(bracket), _season);
        uint32 const me = player ? player->GetGUID().GetCounter() : 0;
        bool shownMe = false;
        for (std::size_t i = 0; i < ladder.size(); ++i)
        {
            LadderRow const& row = ladder[i];
            bool const isMe = row.player && row.id == me;
            if (i >= 15 && !isMe)
                continue;
            if (row.player)
            {
                std::string name;
                if (!sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(row.id), name))
                    name = "?";
                PlayerRating const& p = _players[{ row.id, bracket }];
                handler->PSendSysMessage("  {}#{} {} {} {}-{}{}", isMe ? "|cffffd200" : "", i + 1, name, uint32(row.rating), p.seasonWins, p.seasonLosses, isMe ? " <- you|r" : "");
                shownMe = shownMe || isMe;
            }
            else
            {
                Team const& t = _teams[row.id];
                handler->PSendSysMessage("  #{} |cff{}{}|r {} {}-{}", i + 1, SideColor(t.side), t.name, uint32(row.rating), t.seasonWins, t.seasonLosses);
            }
        }
        if (!shownMe)
            handler->SendSysMessage("  (play a skirmish to get on the ladder)");
    }
}
