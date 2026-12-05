/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Formations & tactics presets for hired bots - see nikocraft_tactics.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_tactics.h"
#include "bot_ai.h"
#include "botconfig.h"
#include "botmgr.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "Field.h"
#include "GridTerrainData.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PointMovementGenerator.h"
#include "QueryResult.h"
#include "StringFormat.h"
#include "Timer.h"

#include <algorithm>
#include <cmath>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

namespace NikoCraftTactics
{
    static bool _enabled = true;
    static std::shared_mutex _lock;
    static std::unordered_map<uint32, Settings> _settings;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Tactics.Enable", true);
    }

    bool Enabled() { return _enabled; }

    void Load()
    {
        std::unique_lock lock(_lock);
        _settings.clear();
        if (QueryResult result = CharacterDatabase.Query("SELECT guid, formation, tactic, flags FROM nikocraft_bot_tactics"))
        {
            do
            {
                Field* f = result->Fetch();
                Settings s;
                s.formation = std::min<uint8>(f[1].Get<uint8>(), MAX_FORMATIONS - 1);
                s.tactic = std::min<uint8>(f[2].Get<uint8>(), MAX_TACTICS - 1);
                s.flags = f[3].Get<uint8>();
                _settings[f[0].Get<uint32>()] = s;
            } while (result->NextRow());
        }
        LOG_INFO("server.loading", ">> NikoCraft tactics: {} players with formation / tactics presets ({})", _settings.size(), _enabled ? "on" : "off");
    }

    static Settings Stored(uint32 playerGuidLow) // what the player set, even while the feature is off
    {
        std::shared_lock lock(_lock);
        auto it = _settings.find(playerGuidLow);
        return it != _settings.end() ? it->second : Settings();
    }

    Settings Get(uint32 playerGuidLow)
    {
        if (!_enabled)
            return Settings();
        std::shared_lock lock(_lock);
        auto it = _settings.find(playerGuidLow);
        return it != _settings.end() ? it->second : Settings();
    }

    static void Store(uint32 playerGuidLow, Settings const& s)
    {
        {
            std::unique_lock lock(_lock);
            _settings[playerGuidLow] = s;
        }
        CharacterDatabase.Execute("REPLACE INTO nikocraft_bot_tactics (guid, formation, tactic, flags) VALUES ({}, {}, {}, {})",
            playerGuidLow, uint32(s.formation), uint32(s.tactic), uint32(s.flags));
    }

    static char const* const FormationNames[MAX_FORMATIONS] = { "default", "line", "column", "wedge", "circle", "spread" };
    static char const* const FormationHelp[MAX_FORMATIONS] = {
        "tanks ahead, melee at the sides, ranged and healers behind",
        "side by side with you",
        "single file behind you",
        "a V behind you, you at the tip",
        "a ring around you",
        "the default layout, but loose - against area damage" };
    static char const* const TacticNames[MAX_TACTICS] = { "balanced", "focus", "protect", "passive" };
    static char const* const TacticHelp[MAX_TACTICS] = {
        "your target, their own, the group's, then whatever is close",
        "everyone on one target: yours, else the tank's, else the weakest enemy in the fight",
        "peel first: enemies on you, then on the healers, then on anyone squishy",
        "never pull: only your target and whatever attacks the group" };

    static void ShowSettings(ChatHandler* handler, Settings const& s)
    {
        handler->PSendSysMessage("|cff66ccff[Bots]|r Formation: |cffffffff{}|r ({}). Tactics: |cffffffff{}|r ({}). Spread: {}, kite: {}.",
            FormationNames[s.formation], FormationHelp[s.formation], TacticNames[s.tactic], TacticHelp[s.tactic],
            (s.flags & TACTIC_FLAG_SPREAD) ? "on" : "off", (s.flags & TACTIC_FLAG_KITE) ? "on" : "off");
    }

    void HandleFormation(ChatHandler* handler, Player* player, std::string const& arg)
    {
        Settings s = Stored(player->GetGUID().GetCounter()); //NikoCraft: not the defaults while off
        if (!arg.empty())
        {
            uint8 i = 0;
            for (; i < MAX_FORMATIONS; ++i)
                if (arg == FormationNames[i])
                    break;
            if (i == MAX_FORMATIONS)
            {
                handler->SendSysMessage("Formations: default, line, column, wedge, circle, spread.");
                return;
            }
            s.formation = i;
            Store(player->GetGUID().GetCounter(), s);
        }
        if (!_enabled)
            handler->SendSysMessage("(Formations & tactics are turned off: NpcBot.NikoCraft.Tactics.Enable)");
        ShowSettings(handler, s);
    }

    void HandleTactics(ChatHandler* handler, Player* player, std::string const& arg, std::string const& value)
    {
        Settings s = Stored(player->GetGUID().GetCounter()); //NikoCraft: not the defaults while off
        if (!arg.empty())
        {
            if (arg == "spread" || arg == "kite")
            {
                uint8 const flag = arg == "spread" ? TACTIC_FLAG_SPREAD : TACTIC_FLAG_KITE;
                bool on = !(s.flags & flag);
                if (value == "on")
                    on = true;
                else if (value == "off")
                    on = false;
                s.flags = on ? (s.flags | flag) : (s.flags & ~flag);
            }
            else
            {
                uint8 i = 0;
                for (; i < MAX_TACTICS; ++i)
                    if (arg == TacticNames[i])
                        break;
                if (i == MAX_TACTICS)
                {
                    handler->SendSysMessage("Tactics: balanced, focus, protect, passive - options: spread [on|off], kite [on|off].");
                    return;
                }
                s.tactic = i;
            }
            Store(player->GetGUID().GetCounter(), s);
        }
        if (!_enabled)
            handler->SendSysMessage("(Formations & tactics are turned off: NpcBot.NikoCraft.Tactics.Enable)");
        ShowSettings(handler, s);
    }

    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    // tanks, melee, healers, ranged - then by guid
    static uint8 SlotRank(bot_ai const* ai)
    {
        if (ai->IsTank())
            return 0;
        if (ai->HasRole(BOT_ROLE_HEAL))
            return 2;
        if (ai->HasRole(BOT_ROLE_RANGED))
            return 3;
        return 1;
    }
}

using namespace NikoCraftTactics;

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

// this bot's place in the formation: index and count of the master's bots (rangedOnly: ranged bots and healers only)
static void FormationSlot(Player* master, Creature const* me, bool rangedOnly, uint32& index, uint32& count)
{
    struct Entry { uint8 rank; uint32 guid; Creature const* bot; };
    std::vector<Entry> list;
    for (auto const& [guid, bot] : *master->GetBotMgr()->GetBotMap())
    {
        if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->GetMap() != me->GetMap() || !bot->GetBotAI())
            continue;
        bot_ai const* ai = bot->GetBotAI();
        if (rangedOnly && !ai->HasRole(BOT_ROLE_RANGED) && !ai->HasRole(BOT_ROLE_HEAL))
            continue;
        list.push_back({ SlotRank(ai), guid.GetCounter(), bot });
    }
    std::sort(list.begin(), list.end(), [](Entry const& a, Entry const& b) { return a.rank != b.rank ? a.rank < b.rank : a.guid < b.guid; });
    count = uint32(list.size());
    index = 0;
    for (uint32 i = 0; i < list.size(); ++i)
        if (list[i].bot == me)
            index = i;
}

bool bot_ai::_nikoFormationPos(Unit const* followUnit, uint8 followdist, float& angle, float& mydist, bool& loose) const
{
    loose = false;
    if (IAmFree() || followUnit != master || !master->IsPlayer())
        return false;
    Settings const s = Get(master->GetGUID().GetCounter());
    if (s.formation == FORMATION_DEFAULT)
        return false;
    if (s.formation == FORMATION_SPREAD)
    {
        loose = true;
        return false; // the stock layout, made loose by the caller
    }

    uint32 index, count;
    FormationSlot(master, me, false, index, count);
    if (!count)
        return false;

    float const spacing = std::clamp(2.f + float(followdist) / 15.f, 2.f, 8.f);
    float const side = (index % 2) ? -1.f : 1.f;
    float const rank = float(index / 2 + 1);
    switch (s.formation)
    {
        case FORMATION_LINE:
            angle = side * float(M_PI) / 2.f;
            mydist = rank * spacing;
            break;
        case FORMATION_COLUMN:
            angle = float(M_PI);
            mydist = float(index + 1) * spacing;
            break;
        case FORMATION_WEDGE:
            angle = float(M_PI) + side * 0.6f;
            mydist = rank * spacing * 1.2f;
            break;
        case FORMATION_CIRCLE:
            angle = 2.f * float(M_PI) * float(index) / float(count);
            mydist = std::max(3.f, spacing * float(count) / (2.f * float(M_PI)) * 1.2f);
            break;
        default:
            return false;
    }
    return true;
}

bool bot_ai::_nikoTacticSpreadAngle(Unit const* target, float& angle) const
{
    if (IAmFree() || !master->IsPlayer() || (!HasRole(BOT_ROLE_RANGED) && !HasRole(BOT_ROLE_HEAL)))
        return false;
    Settings const s = Get(master->GetGUID().GetCounter());
    if (!(s.flags & TACTIC_FLAG_SPREAD))
        return false;
    uint32 index, count;
    FormationSlot(master, me, true, index, count);
    if (count < 2)
        return false;
    float const arc = float(M_PI) * 0.9f;
    angle = target->GetAbsoluteAngle(master) - arc / 2.f + arc * (float(index) + 0.5f) / float(count);
    return true;
}

bool bot_ai::_nikoTacticTargets(bool byspell, Unit* mytar, bool& reset, Unit*& out) const
{
    out = nullptr;
    if (IAmFree() || !master->IsPlayer())
        return false;
    Settings const s = Get(master->GetGUID().GetCounter());
    if (s.tactic == TACTIC_BALANCED)
        return false;

    auto usable = [this, byspell](Unit* u) {
        return u && u->IsAlive() && !IsInBotParty(u) && CanBotAttack(u, byspell) && (BotCfg::IsPvPEnabled() || !u->IsControlledByPlayer());
    };
    auto pick = [&reset, mytar, &out](Unit* u) {
        out = u;
        if (mytar && u != mytar)
            reset = true;
        return true;
    };

    // everyone on our side: the master and the master's bots
    std::vector<Unit*> side;
    side.push_back(master);
    for (auto const& [guid, bot] : *master->GetBotMgr()->GetBotMap())
        if (bot && bot->IsInWorld() && bot->IsAlive() && bot->GetMap() == me->GetMap())
            side.push_back(bot);

    Unit* masterTarget = master->GetVictim();
    bool const masterFighting = masterTarget && (master->IsInCombat() || masterTarget->IsInCombat()) && usable(masterTarget);

    switch (s.tactic)
    {
        case TACTIC_FOCUS:
        {
            if (masterFighting)
                return pick(masterTarget);
            // the main tank's target
            for (Unit* u : side)
            {
                if (u == master || u == me || !u->ToCreature()->GetBotAI()->IsTank())
                    continue;
                Unit* v = u->GetVictim();
                if (v && u->IsInCombat() && usable(v))
                    return pick(v);
            }
            if (mytar && mytar->IsInCombat() && usable(mytar))
                return pick(mytar);
            // the weakest enemy fighting us
            Unit* weakest = nullptr;
            for (Unit* u : side)
                for (Unit* a : u->getAttackers())
                    if (usable(a) && (!weakest || a->GetHealthPct() < weakest->GetHealthPct()))
                        weakest = a;
            return weakest ? pick(weakest) : false;
        }
        case TACTIC_PROTECT:
        {
            // whoever is on the master, then on the healers, then on the most hurt squishy
            for (Unit* a : master->getAttackers())
                if (usable(a))
                    return pick(a);
            Unit* threat = nullptr;
            float worst = 101.f;
            for (int pass = 0; pass < 2 && !threat; ++pass)
            {
                for (Unit* u : side)
                {
                    if (u == master)
                        continue;
                    bot_ai const* ai = u->ToCreature()->GetBotAI();
                    if (ai->IsTank() || (pass == 0 && !ai->HasRole(BOT_ROLE_HEAL)))
                        continue;
                    if (u->GetHealthPct() >= worst)
                        continue;
                    for (Unit* a : u->getAttackers())
                    {
                        if (usable(a))
                        {
                            threat = a;
                            worst = u->GetHealthPct();
                            break;
                        }
                    }
                }
            }
            return threat ? pick(threat) : false;
        }
        case TACTIC_PASSIVE:
        {
            if (masterFighting)
                return pick(masterTarget);
            auto onUs = [&side](Unit const* enemy) {
                for (Unit const* u : side)
                    if (enemy->GetVictim() == u || u->getAttackers().contains(const_cast<Unit*>(enemy)))
                        return true;
                return false;
            };
            if (mytar && usable(mytar) && onUs(mytar))
                return pick(mytar);
            Unit* nearest = nullptr;
            for (Unit* u : side)
                for (Unit* a : u->getAttackers())
                    if (usable(a) && (!nearest || me->GetDistance(a) < me->GetDistance(nearest)))
                        nearest = a;
            if (nearest)
                return pick(nearest);
            return true; // nothing is attacking us: don't pull anything
        }
        default:
            return false;
    }
}

void bot_ai::_nikoTacticUpdate()
{
    if (IAmFree() || !master->IsPlayer() || me->GetMap()->IsBattleArena())
        return;
    uint32 const now = getMSTime();

    // a kite step in progress
    if (_nikoArenaRetreatUntil)
    {
        if (TimeReached(_nikoArenaRetreatUntil, now) || CCed(me, true) || me->GetExactDist2d(&_nikoArenaRetreatPos) < 2.5f)
        {
            _nikoArenaRetreatUntil = 0;
            _nikoArenaKiting = false;
        }
        return;
    }

    Settings const s = Get(master->GetGUID().GetCounter());
    if (!(s.flags & TACTIC_FLAG_KITE) || !TimeReached(_nikoArenaKiteReadyAt, now))
        return;
    _nikoArenaKiteReadyAt = now + 1000;
    if (IsTank() || (!HasRole(BOT_ROLE_RANGED) && !HasRole(BOT_ROLE_HEAL)))
        return;
    if (HasBotCommandState(BOT_COMMAND_STAY) || me->GetVehicle() || CCed(me, true) || JumpingOrFalling() ||
        !master->GetBotMgr()->GetBotAllowCombatPositioning())
        return;

    Unit const* melee = nullptr;
    for (Unit const* a : me->getAttackers())
        if (a->GetVictim() == me && me->GetDistance(a) < 6.f && !CCed(a))
            melee = a;
    if (!melee)
        return;

    // step away from it, but stay with the group
    Map const* map = me->GetMap();
    uint32 const phase = me->GetPhaseMask();
    float const myZ = me->GetPositionZ();
    float const away = melee->GetAbsoluteAngle(me);
    float const leash = std::max(20.f, float(master->GetBotMgr()->GetBotFollowDist()));
    for (float radius : { 10.f, 14.f })
    {
        for (float offset : { 0.f, -0.6f, 0.6f, -1.2f, 1.2f })
        {
            float const angle = away + offset;
            float const x = me->GetPositionX() + radius * std::cos(angle);
            float const y = me->GetPositionY() + radius * std::sin(angle);
            float const z = map->GetHeight(phase, x, y, myZ + 4.f, true, 12.f);
            if (z <= INVALID_HEIGHT || std::fabs(z - myZ) > 4.f || master->GetExactDist2d(x, y) > leash)
                continue;
            PathGenerator path(me);
            path.SetPathLengthLimit(30.f);
            path.CalculatePath(x, y, z, false);
            if (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT | PATHFIND_NOT_USING_PATH | PATHFIND_SHORT | PATHFIND_FARFROMPOLY))
                continue;
            if (path.getPathLength() > radius * 1.7f + 4.f)
                continue;

            _nikoArenaRetreatPos.Relocate(x, y, z);
            _nikoArenaRetreatUntil = now + 1800;
            _nikoArenaKiting = true;
            _nikoArenaKiteReadyAt = now + uint32(9000.f - GetSkillValue() * 4000.f); // gladiators kite more often
            if (IsCasting())
                me->InterruptNonMeleeSpells(false);
            me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, x, y, z, 0.0f, 0.0f, nullptr, true));
            return;
        }
    }
    _nikoArenaKiteReadyAt = now + 2000; // nowhere to go right now
}
