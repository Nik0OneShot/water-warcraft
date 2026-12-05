/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The roguelike - see nikocraft_roguelike.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_roguelike.h"
#include "nikocraft_portal.h"
#include "nikocraft_challenge.h"
#include "botmgr.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "GameTime.h"
#include "GossipDef.h"
#include "Group.h"
#include "InstanceSaveMgr.h"
#include "Log.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Tokenize.h"
#include "WorldSession.h"
#include <algorithm>
#include <mutex>
#include <random>
#include <unordered_map>

namespace
{
    bool s_enabled = true;

    struct Run
    {
        uint32 seed = 0;
        uint32 floor = 1;                   // the floor you're on (cleared: floor - 1)
        std::vector<uint32> boons;
        uint32 map = 0;                     // this floor's dungeon
        uint32 retMap = 0;
        float retX = 0.f, retY = 0.f, retZ = 0.f, retO = 0.f;
        uint8 difficulty = 0;               // your dungeon difficulty before the run
        std::vector<uint32> offered;        // the boons on offer (empty: none)
    };
    std::mutex s_lock;
    std::unordered_map<uint32, Run> s_runs;         // by character

    struct Meta
    {
        uint32 marks = 0, best = 0, bestSeed = 0, runs = 0;
    };
    std::unordered_map<uint32, Meta> s_meta;

    struct Boon
    {
        uint32 spell = 0;
        std::string name, from;
    };
    std::vector<Boon> s_boons;

    // the boon pool: talents whose every effect is a plain aura of these kinds, for any spell (no class mask), without a
    // form, a weapon or a proc - they work on their own for anyone
    bool SafeAura(uint32 aura)
    {
        static uint32 const safe[] = {
            31,     // MOD_INCREASE_SPEED
            47,     // MOD_PARRY_PERCENT
            49,     // MOD_DODGE_PERCENT
            52,     // MOD_WEAPON_CRIT_PERCENT
            54,     // MOD_HIT_CHANCE
            55,     // MOD_SPELL_HIT_CHANCE
            57,     // MOD_SPELL_CRIT_CHANCE
            65,     // MOD_CASTING_SPEED_NOT_STACK
            71,     // MOD_SPELL_CRIT_CHANCE_SCHOOL
            79,     // MOD_DAMAGE_PERCENT_DONE
            87,     // MOD_DAMAGE_PERCENT_TAKEN
            101,    // MOD_RESISTANCE_PCT
            110,    // MOD_POWER_REGEN_PERCENT
            118,    // MOD_HEALING_PCT
            129,    // MOD_SPEED_ALWAYS
            132,    // MOD_INCREASE_ENERGY_PERCENT
            133,    // MOD_INCREASE_HEALTH_PERCENT
            134,    // MOD_MANA_REGEN_INTERRUPT
            136,    // MOD_HEALING_DONE_PERCENT
            137,    // MOD_TOTAL_STAT_PERCENTAGE
            138,    // MOD_MELEE_HASTE
            166,    // MOD_ATTACK_POWER_PCT
            167,    // MOD_RANGED_ATTACK_POWER_PCT
            174,    // MOD_SPELL_DAMAGE_OF_STAT_PERCENT
            175,    // MOD_SPELL_HEALING_OF_STAT_PERCENT
            189,    // MOD_RATING
            192,    // MOD_MELEE_RANGED_HASTE
            212,    // MOD_ATTACK_POWER_OF_STAT_PERCENT
            240,    // MOD_EXPERTISE
        };
        return std::find(std::begin(safe), std::end(safe), aura) != std::end(safe);
    }

    std::mt19937 Rng(uint32 seed, uint32 floor, uint32 salt)
    {
        return std::mt19937(seed * 2654435761u ^ (floor * 40503u + salt * 977u));
    }

    void Tell(Player* player, std::string const& text)
    {
        if (player && player->GetSession())
            ChatHandler(player->GetSession()).SendSysMessage("|cff9b59ff[Roguelike]|r " + text);
    }

    std::string BoonName(uint32 spell)
    {
        for (Boon const& b : s_boons)
            if (b.spell == spell)
                return b.name + " (" + b.from + ")";
        SpellInfo const* info = sSpellMgr->GetSpellInfo(spell);
        return info ? std::string(info->SpellName[0]) : Acore::StringFormat("spell {}", spell);
    }

    std::string Join(std::vector<uint32> const& list)
    {
        std::string out;
        for (uint32 v : list)
            out += (out.empty() ? "" : " ") + std::to_string(v);
        return out;
    }

    void SaveRun(uint32 guid, Run const& r)
    {
        CharacterDatabase.Execute(Acore::StringFormat("REPLACE INTO `nikocraft_rogue_runs` (`guid`, `seed`, `floor`, `boons`, `map`, `ret_map`, "
            "`ret_x`, `ret_y`, `ret_z`, `ret_o`, `difficulty`) VALUES ({}, {}, {}, '{}', {}, {}, {}, {}, {}, {}, {})", guid, r.seed, r.floor,
            Join(r.boons), r.map, r.retMap, r.retX, r.retY, r.retZ, r.retO, uint32(r.difficulty)));
    }

    void SaveMeta(uint32 guid, Meta const& m)
    {
        CharacterDatabase.Execute(Acore::StringFormat("REPLACE INTO `nikocraft_rogue_meta` (`guid`, `marks`, `best_floor`, `best_seed`, `runs`) "
            "VALUES ({}, {}, {}, {}, {})", guid, m.marks, m.best, m.bestSeed, m.runs));
    }

    // what the marks earned so far unlock: boons to start a run with, and one more boon on offer
    uint32 StartBoons(Meta const& m) { return m.marks >= 60 ? 2 : m.marks >= 15 ? 1 : 0; }
    uint32 Choices(Meta const& m) { return m.marks >= 35 ? 4 : 3; }

    std::vector<uint32> PickBoons(Run const& r, uint32 count, Player const* player)
    {
        std::vector<uint32> pool;
        for (Boon const& b : s_boons)
            if (std::find(r.boons.begin(), r.boons.end(), b.spell) == r.boons.end() && !player->HasAura(b.spell))
                pool.push_back(b.spell);
        std::mt19937 rng = Rng(r.seed, r.floor, 7);
        std::shuffle(pool.begin(), pool.end(), rng);
        if (pool.size() > count)
            pool.resize(count);
        return pool;
    }

    void ShowOffer(Player* player, Run const& r)
    {
        if (r.offered.empty())
            return;
        std::vector<uint32> cards;
        for (uint32 spell : r.offered)
            if (spell)
                cards.push_back(spell);
        NikoCraftPortal::SendBoons(player, cards);         // the boon cards (addon/NikoCraftChallenge)
    }

    // the run panel: floor, seed, marks, boons
    void ShowRun(Player* player, Run const& r)
    {
        uint32 marks = 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            marks = s_meta[player->GetGUID().GetCounter()].marks;
        }
        NikoCraftPortal::SendRun(player, r.floor, r.seed, marks, r.boons);
    }

    // the floor's affixes: from floor 3 Fortified or Tyrannical (turn about), from 5 one more, from 8 another (seeded)
    uint32 FloorAffixes(uint32 seed, uint32 floor)
    {
        using namespace NikoCraftChallenge;
        uint32 affixes = 0;
        if (floor >= 3)
            affixes |= (floor % 2) ? AFFIX_FORTIFIED : AFFIX_TYRANNICAL;
        std::mt19937 rng = Rng(seed, floor, 3);
        if (floor >= 5)
        {
            static uint32 const second[] = { AFFIX_RAGING, AFFIX_BOLSTERING };
            affixes |= second[rng() % 2];
        }
        if (floor >= 8)
        {
            static uint32 const third[] = { AFFIX_VOLCANIC, AFFIX_QUAKING };
            affixes |= third[rng() % 2];
        }
        return affixes;
    }

    bool GoFloor(Player* player, Run& r, uint32 forced = 0)
    {
        uint32 const mapId = forced ? forced : NikoCraftRoguelike::DungeonFor(r.seed, r.floor, r.map);
        AreaTriggerTeleport const* at = mapId ? sObjectMgr->GetMapEntranceTrigger(mapId) : nullptr;
        if (!at)
            return false;
        r.map = mapId;
        r.offered.clear();
        // a fresh instance each floor, at Heroic: scaled to you
        sInstanceSaveMgr->PlayerUnbindInstance(player->GetGUID(), mapId, DUNGEON_DIFFICULTY_NORMAL, true, player);
        sInstanceSaveMgr->PlayerUnbindInstance(player->GetGUID(), mapId, DUNGEON_DIFFICULTY_HEROIC, true, player);
        player->SetDungeonDifficulty(DUNGEON_DIFFICULTY_HEROIC);
        if (Group* group = player->GetGroup())
        {
            if (group->IsLeader(player->GetGUID()))
                group->SetDungeonDifficulty(DUNGEON_DIFFICULTY_HEROIC);
        }
        else
            player->SendDungeonDifficulty(false);
        Tell(player, Acore::StringFormat("Floor {}: {}.", r.floor, NikoCraftChallenge::NameOf(mapId)));
        player->TeleportTo(at->target_mapId, at->target_X, at->target_Y, at->target_Z, at->target_Orientation);
        return true;
    }

    // the run ends (death, quitting): marks, records, boons off, back where you started, your bots back
    void EndRun(Player* player, char const* why)
    {
        uint32 const guid = player->GetGUID().GetCounter();
        Run r;
        Meta m;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(guid);
            if (it == s_runs.end())
                return;
            r = it->second;
            s_runs.erase(it);
            Meta& stored = s_meta[guid];
            uint32 const cleared = r.floor - 1;
            stored.marks += cleared;
            ++stored.runs;
            if (cleared > stored.best)
            {
                stored.best = cleared;
                stored.bestSeed = r.seed;
            }
            m = stored;
        }
        CharacterDatabase.Execute(Acore::StringFormat("DELETE FROM `nikocraft_rogue_runs` WHERE `guid` = {}", guid));
        CharacterDatabase.Execute(Acore::StringFormat("INSERT INTO `nikocraft_rogue_history` (`guid`, `seed`, `floors`, `boons`, `ended`) VALUES "
            "({}, {}, {}, '{}', {})", guid, r.seed, r.floor - 1, Join(r.boons), uint64(GameTime::GetGameTime().count())));
        SaveMeta(guid, m);
        for (uint32 spell : r.boons)
            player->RemoveAurasDueToSpell(spell);
        player->PlayerTalkClass->SendCloseGossip();
        Tell(player, Acore::StringFormat("{} - {} floors cleared (seed {}). Marks: {} (best {} floors).", why, r.floor - 1, r.seed, m.marks, m.best));
        NikoCraftPortal::SendRunEnd(player, r.floor - 1, r.seed, m.marks, m.best);
        player->SetDungeonDifficulty(Difficulty(r.difficulty));
        if (!player->GetGroup())
            player->SendDungeonDifficulty(false);
        if (BotMgr* mgr = player->GetBotMgr())
            if (mgr->GetBotsHidden())
                mgr->SetBotsHidden(false);
        if (r.retMap || r.retX)
            player->TeleportTo(r.retMap, r.retX, r.retY, r.retZ, r.retO);
    }
}

namespace NikoCraftRoguelike
{
    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Roguelike.Enable", true);
    }

    void OnStartup()
    {
        s_boons.clear();
        for (TalentEntry const* t : sTalentStore)
        {
            if (!t)
                continue;
            TalentTabEntry const* tab = sTalentTabStore.LookupEntry(t->TalentTab);
            if (!tab || !tab->ClassMask)
                continue;           // a pet's
            uint32 spell = 0;
            for (uint32 rank : t->RankID)
                if (rank)
                    spell = rank;
            SpellInfo const* info = spell ? sSpellMgr->GetSpellInfo(spell) : nullptr;
            if (!info || info->Stances || info->ProcFlags || info->EquippedItemClass != -1 || !info->IsPassive())
                continue;
            bool ok = true, any = false;
            for (SpellEffectInfo const& eff : info->Effects)
            {
                if (!eff.Effect)
                    continue;
                if (eff.Effect != SPELL_EFFECT_APPLY_AURA || !SafeAura(eff.ApplyAuraName) || eff.SpellClassMask[0] || eff.SpellClassMask[1] ||
                    eff.SpellClassMask[2] || eff.CalcValue() == 0)
                {
                    ok = false;
                    break;
                }
                any = true;
            }
            if (!ok || !any)
                continue;
            std::string from = "?";
            for (uint32 cls = 1; cls < MAX_CLASSES; ++cls)
                if (tab->ClassMask & (1 << (cls - 1)))
                    if (ChrClassesEntry const* c = sChrClassesStore.LookupEntry(cls))
                        from = c->name[0];
            s_boons.push_back({ spell, info->SpellName[0], from });
        }

        s_runs.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `seed`, `floor`, `boons`, `map`, `ret_map`, `ret_x`, `ret_y`, `ret_z`, "
            "`ret_o`, `difficulty` FROM `nikocraft_rogue_runs`"))
        {
            do
            {
                Field* f = result->Fetch();
                Run r;
                r.seed = f[1].Get<uint32>();
                r.floor = f[2].Get<uint32>();
                std::string const boons = f[3].Get<std::string>();
                for (std::string_view v : Acore::Tokenize(boons, ' ', false))
                    if (uint32 id = uint32(std::strtoul(std::string(v).c_str(), nullptr, 10)))
                        r.boons.push_back(id);
                r.map = f[4].Get<uint32>();
                r.retMap = f[5].Get<uint32>();
                r.retX = f[6].Get<float>();
                r.retY = f[7].Get<float>();
                r.retZ = f[8].Get<float>();
                r.retO = f[9].Get<float>();
                r.difficulty = uint8(f[10].Get<uint32>());
                s_runs[f[0].Get<uint32>()] = r;
            } while (result->NextRow());
        }
        s_meta.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT `guid`, `marks`, `best_floor`, `best_seed`, `runs` FROM `nikocraft_rogue_meta`"))
        {
            do
            {
                Field* f = result->Fetch();
                s_meta[f[0].Get<uint32>()] = { f[1].Get<uint32>(), f[2].Get<uint32>(), f[3].Get<uint32>(), f[4].Get<uint32>() };
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft roguelike: {} boons, {} runs under way", s_boons.size(), s_runs.size());
    }

    bool InRun(Player const* player)
    {
        if (!player)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        return s_runs.count(player->GetGUID().GetCounter()) != 0;
    }

    bool OnNewInstance(Map* map, Player* player, uint8& keyLevel, uint32& affixes)
    {
        if (!map || !player)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_runs.find(player->GetGUID().GetCounter());
        if (it == s_runs.end() || it->second.map != map->GetId())
            return false;
        keyLevel = uint8(std::min<uint32>(it->second.floor + 1, 60));
        affixes = FloorAffixes(it->second.seed, it->second.floor);
        return true;
    }

    void OnFloorCleared(Map* map)
    {
        Map::PlayerList const& players = map->GetPlayers();
        for (Map::PlayerList::const_iterator i = players.begin(); i != players.end(); ++i)
        {
            Player* player = i->GetSource();
            if (!player)
                continue;
            uint32 const guid = player->GetGUID().GetCounter();
            Run copy;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const it = s_runs.find(guid);
                if (it == s_runs.end() || it->second.map != map->GetId() || !it->second.offered.empty())
                    continue;
                it->second.offered = PickBoons(it->second, Choices(s_meta[guid]), player);
                copy = it->second;
            }
            Tell(player, Acore::StringFormat("Floor {} cleared! Loot what you like, then pick a boon (.rogue next shows them again).", copy.floor));
            if (copy.offered.empty())
            {
                // no boon left to give: straight on
                std::lock_guard<std::mutex> guard(s_lock);
                auto const it = s_runs.find(guid);
                if (it != s_runs.end())
                    it->second.offered.push_back(0);
                copy.offered.push_back(0);
            }
            ShowOffer(player, copy);
        }
    }

    bool OnGossip(Player* player, uint32 menuId, uint32 action)
    {
        if (menuId != MENU_BOONS || !player)
            return false;
        uint32 spell = 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(player->GetGUID().GetCounter());
            if (it == s_runs.end() || !action || action > it->second.offered.size())
                return true;
            spell = it->second.offered[action - 1];
        }
        PickBoon(player, spell);
        return true;
    }

    bool PickBoon(Player* player, uint32 spell)
    {
        if (!player)
            return false;
        uint32 const guid = player->GetGUID().GetCounter();
        uint32 action = 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(guid);
            if (it == s_runs.end())
                return false;
            auto const pos = std::find(it->second.offered.begin(), it->second.offered.end(), spell);
            if (pos == it->second.offered.end())
                return false;
            action = uint32(pos - it->second.offered.begin()) + 1;
        }
        Run copy;
        uint32 boon = 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(guid);
            if (it == s_runs.end() || it->second.offered.empty() || !action || action > it->second.offered.size())
                return true;
            boon = it->second.offered[action - 1];
            if (boon)
                it->second.boons.push_back(boon);
            it->second.offered.clear();
            ++it->second.floor;
            copy = it->second;
        }
        NikoCraftPortal::SendBoons(player, {});             // the cards go away
        player->PlayerTalkClass->SendCloseGossip();
        if (boon)
        {
            player->AddAura(boon, player);
            Tell(player, "You take " + BoonName(boon) + ".");
        }
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(guid);
            if (it == s_runs.end())
                return true;
            GoFloor(player, it->second);
            copy = it->second;
        }
        SaveRun(guid, copy);
        ShowRun(player, copy);
        return true;
    }

    void Quit(Player* player)
    {
        if (InRun(player))
            EndRun(player, "You end the run");
    }

    void SendPanel(Player* player)
    {
        if (!player)
            return;
        Run copy;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(player->GetGUID().GetCounter());
            if (it == s_runs.end())
                return;
            copy = it->second;
        }
        ShowRun(player, copy);
        ShowOffer(player, copy);
    }

    bool Start(Player* player, uint32 firstMap, uint32 seed, std::string& error)
    {
        if (!s_enabled)
        {
            error = "The roguelike is off (NikoCraft.Roguelike.Enable).";
            return false;
        }
        if (!player || InRun(player))
        {
            error = "A run is under way already.";
            return false;
        }
        if (!player->IsAlive() || player->IsInCombat() || player->GetMap()->Instanceable())
        {
            error = "Start a run alive, out of a fight, in the open world.";
            return false;
        }
        if (Group* group = player->GetGroup())
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                if (Player* other = ref->GetSource())
                    if (other != player)
                    {
                        error = "A run is alone: leave your group first.";
                        return false;
                    }
        uint32 const guid = player->GetGUID().GetCounter();
        Run r;
        r.seed = seed ? seed : urand(1, 999999);
        r.retMap = player->GetMapId();
        r.retX = player->GetPositionX();
        r.retY = player->GetPositionY();
        r.retZ = player->GetPositionZ();
        r.retO = player->GetOrientation();
        r.difficulty = uint8(player->GetDungeonDifficulty());
        Meta m;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            m = s_meta[guid];
        }
        // the marks' head start: boons to begin with (seeded too)
        for (uint32 n = 0, extra = StartBoons(m); n < extra; ++n)
        {
            std::vector<uint32> pick = PickBoons(r, 1, player);
            r.floor = 100 + n;              // its own seed slot
            if (!pick.empty())
                r.boons.push_back(pick[0]);
        }
        r.floor = 1;
        // the first floor: the dungeon whose portal you stand at, when it's one of the floors
        std::vector<uint32> const floors = NikoCraftChallenge::ScaledDungeons();
        uint32 const first = std::find(floors.begin(), floors.end(), firstMap) != floors.end() ? firstMap : 0;
        if (BotMgr* mgr = player->GetBotMgr())
            if (mgr->HaveBot() && !mgr->GetBotsHidden())
                mgr->SetBotsHidden(true);
        for (uint32 spell : r.boons)
            player->AddAura(spell, player);
        Tell(player, Acore::StringFormat("A run begins (seed {}). Your bots wait for you.", r.seed));
        {
            std::lock_guard<std::mutex> guard(s_lock);
            Run& stored = s_runs[guid];
            stored = r;
            if (!GoFloor(player, stored, first))
            {
                s_runs.erase(guid);
                error = "No dungeon to go to.";
                return false;
            }
            r = stored;
        }
        SaveRun(guid, r);
        ShowRun(player, r);
        return true;
    }

    void OnDeath(Player* player)
    {
        if (!InRun(player))
            return;
        EndRun(player, "You fell");
        // back on your feet where the run began (EndRun sent you there)
        player->m_Events.AddEventAtOffset([player]() {
            if (!player->IsAlive())
            {
                player->ResurrectPlayer(1.f);
                player->SpawnCorpseBones();
            }
        }, 2s);
    }

    void OnLogin(Player* player)
    {
        uint32 const guid = player->GetGUID().GetCounter();
        std::vector<uint32> boons;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_runs.find(guid);
            if (it == s_runs.end())
                return;
            boons = it->second.boons;
        }
        for (uint32 spell : boons)
            if (!player->HasAura(spell))
                player->AddAura(spell, player);
        SendPanel(player);
        if (BotMgr* mgr = player->GetBotMgr())
            if (mgr->HaveBot() && !mgr->GetBotsHidden())
                mgr->SetBotsHidden(true);
        Tell(player, "Your run goes on (.rogue).");
    }

    void HandleCommand(ChatHandler* handler, Player* player, std::string const& sub, std::string const& arg)
    {
        uint32 const guid = player->GetGUID().GetCounter();
        if (sub.empty() || sub == "status")
        {
            Meta m;
            Run r;
            bool running;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                m = s_meta[guid];
                auto const it = s_runs.find(guid);
                running = it != s_runs.end();
                if (running)
                    r = it->second;
            }
            if (running)
            {
                std::string boons;
                for (uint32 b : r.boons)
                    boons += (boons.empty() ? "" : ", ") + BoonName(b);
                handler->SendSysMessage(Acore::StringFormat("Run (seed {}): floor {} - {}. Boons: {}.", r.seed, r.floor,
                    NikoCraftChallenge::NameOf(r.map), boons.empty() ? "none" : boons));
            }
            else
                handler->SendSysMessage("No run under way. .rogue start [seed] - alone (your bots wait), dungeon after dungeon until you fall.");
            handler->SendSysMessage(Acore::StringFormat("Marks {}, runs {}, best {} floors (seed {}); a run starts with {} boon(s), {} on offer each floor.",
                m.marks, m.runs, m.best, m.bestSeed, StartBoons(m), Choices(m)));
            handler->SendSysMessage("Commands: .rogue start [seed] | next | quit");
            return;
        }
        if (sub == "start")
        {
            std::string error;
            if (!Start(player, 0, arg.empty() ? 0 : uint32(std::strtoul(arg.c_str(), nullptr, 10)), error))
                handler->SendSysMessage(error);
            return;
        }
        if (sub == "next")
        {
            Run r;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                auto const it = s_runs.find(guid);
                if (it == s_runs.end())
                {
                    handler->SendSysMessage("No run under way.");
                    return;
                }
                r = it->second;
            }
            if (r.offered.empty())
                handler->SendSysMessage(Acore::StringFormat("Clear floor {} first: {}'s last boss.", r.floor, NikoCraftChallenge::NameOf(r.map)));
            else
                ShowOffer(player, r);
            return;
        }
        if (sub == "quit")
        {
            if (!InRun(player))
            {
                handler->SendSysMessage("No run under way.");
                return;
            }
            EndRun(player, "You end the run");
            return;
        }
        handler->SendSysMessage("Commands: .rogue [status] | start [seed] | next | quit");
    }

    uint32 DungeonFor(uint32 seed, uint32 floor, uint32 notMap)
    {
        std::vector<uint32> maps = NikoCraftChallenge::ScaledDungeons();
        if (maps.size() > 1)
            maps.erase(std::remove(maps.begin(), maps.end(), notMap), maps.end());
        if (maps.empty())
            return 0;
        std::mt19937 rng = Rng(seed, floor, 1);
        return maps[rng() % maps.size()];
    }
}
