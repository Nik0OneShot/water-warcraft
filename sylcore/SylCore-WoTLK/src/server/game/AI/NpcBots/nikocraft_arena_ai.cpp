/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Arena AI for NPCBots (phase 1) - see nikocraft_arena_ai.h for what it does.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_arena_ai.h"
#include "nikocraft_bot_skill.h"
#include "nikocraft_telegraph.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "Battleground.h"
#include "Chat.h"
#include "WorldPacket.h"
#include "Config.h"
#include "GridTerrainData.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PointMovementGenerator.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "Timer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NikoCraftArena
{
    static bool _enabled = true;
    static bool _lineOfSight = true;
    static bool _teamplay = true;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.ArenaAI.Enable", true);
        _lineOfSight = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.ArenaAI.LineOfSight", true);
        _teamplay = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.ArenaAI.Teamplay", true);
    }

    bool Enabled() { return _enabled; }
    bool LineOfSightEnabled() { return _enabled && _lineOfSight; }
    bool TeamplayEnabled() { return _enabled && _teamplay; }
}

namespace
{
    constexpr uint32 FOCUS_EVAL_INTERVAL    = 1200;     // ms between kill target re-evaluations per team
    constexpr uint32 FOCUS_STICKY_TIME      = 12000;    // ms a fresh kill target gets the full "keep it" bonus
    constexpr uint32 BRAIN_STALE_TIME       = 120000;   // ms after which an unused team brain is dropped
    constexpr uint32 RETREAT_MAX_TIME       = 6500;     // ms a line-of-sight retreat may last
    constexpr float  RETREAT_THREAT_RANGE   = 45.f;     // yd: enemy casters further away are ignored
    constexpr float  EYE_HEIGHT             = 2.f;

    // auras the PvP trinket is worth using against (loss of control)
    constexpr uint32 LOSS_OF_CONTROL_MECHANICS =
        (1u << MECHANIC_CHARM) | (1u << MECHANIC_DISORIENTED) | (1u << MECHANIC_FEAR) | (1u << MECHANIC_SLEEP) |
        (1u << MECHANIC_STUN) | (1u << MECHANIC_FREEZE) | (1u << MECHANIC_KNOCKOUT) | (1u << MECHANIC_POLYMORPH) |
        (1u << MECHANIC_HORROR) | (1u << MECHANIC_SAPPED) | (1u << MECHANIC_SHACKLE);

    struct TeamBrain
    {
        ObjectGuid focus;
        uint32 focusSince = 0;
        uint32 nextEval = 0;
        uint32 lastUse = 0;
        // phase 2
        bool burstOpen = false;    // the enemy healer is locked down / there is none / the kill target is low
        uint32 burstUntil = 0;     // a teammate popped cooldowns: everyone joins until then
        uint32 nextFocusCall = 0, nextBurstCall = 0, nextLowCall = 0;
    };

    std::mutex BrainLock;
    std::unordered_map<uint64, TeamBrain> Brains;

    inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    inline uint64 BrainKey(Battleground const* bg, TeamId team)
    {
        return (uint64(bg->GetInstanceID()) << 1) | uint64(team == TEAM_HORDE ? 1 : 0);
    }

    struct ArenaUnits
    {
        std::vector<Unit*> allies;  // alive, includes the asking bot
        std::vector<Unit*> enemies; // alive
    };

    void CollectUnits(Battleground const* bg, Creature const* me, TeamId myTeam, ArenaUnits& out)
    {
        auto consider = [&](ObjectGuid guid, TeamId team) {
            if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
                return;
            Unit* u = ObjectAccessor::GetUnit(*me, guid);
            if (!u || !u->IsInWorld() || u->GetMap() != me->GetMap() || !u->IsAlive())
                return;
            (team == myTeam ? out.allies : out.enemies).push_back(u);
        };

        for (auto const& [guid, player] : bg->GetPlayers())
            if (player)
                consider(guid, player->GetBgTeamId());
        for (auto const& [guid, botInfo] : bg->GetBots())
            consider(guid, botInfo.Team);
    }

    bot_ai const* BotAIOf(Unit const* u)
    {
        Creature const* c = u->ToCreature();
        return c ? c->GetBotAI() : nullptr;
    }

    bool IsHealerUnit(Unit const* u)
    {
        if (bot_ai const* ai = BotAIOf(u))
            return ai->HasRole(BOT_ROLE_HEAL);
        if (Player const* p = u->ToPlayer())
            return const_cast<Player*>(p)->HasHealSpec();
        return false;
    }

    bool IsRangedUnit(Unit const* u)
    {
        if (bot_ai const* ai = BotAIOf(u))
            return ai->HasRole(BOT_ROLE_RANGED) || ai->HasRole(BOT_ROLE_HEAL);
        if (Player const* p = u->ToPlayer())
        {
            Player* pl = const_cast<Player*>(p);
            return p->getClass() == CLASS_HUNTER || pl->HasCasterSpec() || pl->HasHealSpec();
        }
        return false;
    }

    uint8 ClassOf(Unit const* u)
    {
        if (bot_ai const* ai = BotAIOf(u))
            return ai->GetPlayerClass();
        return u->getClass();
    }

    // crowd control that damage would break (we never hit those targets) - roots excluded on purpose
    bool HasBreakableCC(Unit const* u)
    {
        return u->HasBreakableByDamageAuraType(SPELL_AURA_MOD_CONFUSE) ||
            u->HasBreakableByDamageAuraType(SPELL_AURA_MOD_FEAR) ||
            u->HasBreakableByDamageAuraType(SPELL_AURA_MOD_STUN) ||
            u->HasBreakableByDamageAuraType(SPELL_AURA_TRANSFORM);
    }

    bool IsLockedDown(Unit const* u)
    {
        return bot_ai::CCed(u) || HasBreakableCC(u) || u->HasUnitFlag(UNIT_FLAG_SILENCED) || u->IsPolymorphed();
    }

    // can this enemy be the team's kill target at all
    bool IsKillCandidate(Unit const* e)
    {
        if (!e || !e->IsAlive() || !e->IsInWorld())
            return false;
        if (!e->IsVisible() || !e->isTargetableForAttack(false))
            return false;
        if (e->HasStealthAura() || e->HasInvisibilityAura())
            return false;
        if (e->HasUnitState(UNIT_STATE_EVADE | UNIT_STATE_IN_FLIGHT))
            return false;
        if (e->IsImmunedToDamage(SPELL_SCHOOL_MASK_ALL)) // Divine Shield, Ice Block, Cyclone
            return false;
        if (HasBreakableCC(e)) // our own polymorph / sap / blind / fear...
            return false;
        return true;
    }

    // remaining duration (ms) of the longest loss-of-control effect on the unit, 0 if none
    int32 LongestLossOfControl(Unit const* u)
    {
        int32 longest = 0;
        for (auto const& [auraId, app] : u->GetAppliedAuras())
        {
            if (app->IsPositive())
                continue;
            Aura const* aura = app->GetBase();
            if (!(aura->GetSpellInfo()->GetAllEffectsMechanicMask() & LOSS_OF_CONTROL_MECHANICS))
                continue;
            int32 duration = aura->GetDuration();
            if (duration < 0) // permanent until removed
                duration = 30000;
            longest = std::max(longest, duration);
        }
        return longest;
    }

    ObjectGuid EvaluateKillTarget(ArenaUnits const& units, ObjectGuid currentFocus, uint32 focusAge)
    {
        bool enemyHealerLocked = false;
        for (Unit const* e : units.enemies)
            if (IsHealerUnit(e) && IsLockedDown(e))
                enemyHealerLocked = true;

        Unit const* best = nullptr;
        float bestScore = -100000.f;
        for (Unit const* e : units.enemies)
        {
            if (!IsKillCandidate(e))
                continue;

            float const hp = e->GetHealthPct();
            float score = (100.f - hp) * 1.2f;
            if (hp < 35.f)
                score += 35.f; // go for the kill

            bool const healer = IsHealerUnit(e);
            if (healer)
                score += 12.f;
            else if (enemyHealerLocked)
                score += 15.f; // their healer can't heal right now: free damage window

            switch (ClassOf(e))
            {
                case CLASS_MAGE: case CLASS_PRIEST: case CLASS_WARLOCK:
                    score += 12.f; break; // cloth
                case CLASS_ROGUE: case CLASS_DRUID: case CLASS_HUNTER: case CLASS_SHAMAN:
                    score += 5.f; break;
                case CLASS_WARRIOR: case CLASS_PALADIN: case CLASS_DEATH_KNIGHT:
                    score -= 6.f; break; // plate
                default:
                    break;
            }

            // defensive cooldowns: Pain Suppression, Shield Wall, Divine Protection, Barkskin, Icebound...
            float const taken = e->GetTotalAuraMultiplier(SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN);
            if (taken < 0.9f)
                score -= (1.f - taken) * 60.f;
            if (e->IsImmunedToDamage(SPELL_SCHOOL_MASK_NORMAL)) // Hand of Protection
                score -= 40.f;
            if (e->HasAuraType(SPELL_AURA_SCHOOL_ABSORB)) // shields
                score -= 6.f;

            if (e->GetGUID() == currentFocus)
                score += focusAge < FOCUS_STICKY_TIME ? 25.f : 10.f;

            uint32 inSight = 0;
            float distSum = 0.f;
            for (Unit const* a : units.allies)
            {
                if (a->GetVictim() == e)
                    score += a->IsPlayer() ? 40.f : 5.f; // assist real players first
                distSum += a->GetDistance(e);
                if (a->IsWithinLOSInMap(e))
                    ++inSight;
            }
            if (!units.allies.empty())
            {
                float const avgDist = distSum / float(units.allies.size());
                if (avgDist > 25.f)
                    score -= (avgDist - 25.f) * 0.6f;
            }
            if (!inSight)
                score -= 40.f;

            if (score > bestScore)
            {
                bestScore = score;
                best = e;
            }
        }
        return best ? best->GetGUID() : ObjectGuid::Empty;
    }

    // 0 closed, 1 healer locked down, 2 no healer, 3 kill target low
    uint8 EvaluateBurst(ArenaUnits const& units, Unit const* focus)
    {
        bool anyHealer = false, healerLocked = false;
        for (Unit const* e : units.enemies)
        {
            if (!IsHealerUnit(e))
                continue;
            anyHealer = true;
            if (IsLockedDown(e))
                healerLocked = true;
        }
        if (anyHealer && healerLocked)
            return 1;
        if (!anyHealer)
            return 2;
        if (focus && focus->GetHealthPct() < 50.f)
            return 3;
        return 0;
    }

    bool TeamHasPlayers(Battleground const* bg, TeamId team)
    {
        for (auto const& [guid, player] : bg->GetPlayers())
            if (player && player->GetBgTeamId() == team)
                return true;
        return false;
    }

    void TeamCall(Battleground* bg, TeamId team, Creature* speaker, std::string const& text)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_MONSTER_PARTY, LANG_UNIVERSAL, speaker, nullptr, text);
        bg->SendPacketToTeam(team, &data);
    }

    ObjectGuid PeekFocus(Battleground const* bg, TeamId team)
    {
        std::lock_guard<std::mutex> lock(BrainLock);
        auto it = Brains.find(BrainKey(bg, team));
        return it != Brains.end() ? it->second.focus : ObjectGuid::Empty;
    }

    Battleground* ArenaOf(bot_ai const* ai, Creature const* me)
    {
        if (!me->IsInWorld() || !me->GetMap()->IsBattleArena())
            return nullptr;
        Battleground* bg = ai->GetBG();
        if (!bg)
            if (BattlegroundMap* bgMap = me->GetMap()->ToBattlegroundMap())
                bg = bgMap->GetBG();
        if (!bg || !bg->isArena() || bg->GetStatus() != STATUS_IN_PROGRESS)
            return nullptr;
        return bg;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

TeamId bot_ai::_nikoArenaTeam(Battleground const* bg) const
{
    TeamId team = bg->GetBotTeamId(me->GetGUID());
    if (team == TEAM_NEUTRAL && !IAmFree())
        team = master->GetBgTeamId();
    return team;
}

bool bot_ai::_nikoArenaHoldsPosition() const
{
    if (NikoCraftTelegraph::BotHolds(me)) //NikoCraft: telegraphs - stepping out of an enemy's attack
        return true;
    if (_nikoProfStep) //NikoCraft: professions - gathering a node / corpse for the master
        return true;
    if (_nikoMechHolds()) //NikoCraft: boss mechanics - dodging, running out, staying put
        return true;
    return _nikoArenaRetreatUntil != 0 && !TimeReached(_nikoArenaRetreatUntil, getMSTime());
}

bool bot_ai::_nikoArenaRetreatMoving() const
{
    return _nikoArenaRetreatUntil != 0 && !TimeReached(_nikoArenaRetreatUntil, getMSTime()) && me->GetExactDist2d(&_nikoArenaRetreatPos) > 2.5f;
}

Unit* bot_ai::_nikoArenaGetKillTarget(int8 byspell) const
{
    Battleground* bg = ArenaOf(this, me);
    if (!bg)
        return nullptr;
    TeamId const team = _nikoArenaTeam(bg);
    if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
        return nullptr;

    uint32 const now = getMSTime();
    uint64 const key = BrainKey(bg, team);

    TeamBrain brain;
    {
        std::lock_guard<std::mutex> lock(BrainLock);
        TeamBrain& stored = Brains[key];
        stored.lastUse = now;
        brain = stored;
    }

    Unit* focus = brain.focus ? ObjectAccessor::GetUnit(*me, brain.focus) : nullptr;
    bool const focusGone = brain.focus && (!focus || focus->GetMap() != me->GetMap() || !IsKillCandidate(focus));
    if (TimeReached(brain.nextEval, now) || focusGone)
    {
        ArenaUnits units;
        CollectUnits(bg, me, team, units);
        ObjectGuid const newFocus = EvaluateKillTarget(units, brain.focus, brain.focus ? getMSTimeDiff(brain.focusSince, now) : 0);
        Unit const* newFocusUnit = newFocus ? ObjectAccessor::GetUnit(*me, newFocus) : nullptr;
        uint8 const burst = EvaluateBurst(units, newFocusUnit);
        bool const callsAllowed = NikoCraftArena::TeamplayEnabled() && _nikoSkillArenaSmart() && me->IsAlive() && TeamHasPlayers(bg, team);
        std::string call;

        std::lock_guard<std::mutex> lock(BrainLock);
        TeamBrain& stored = Brains[key];
        bool const focusChanged = stored.focus != newFocus;
        bool const hadFocus = !stored.focus.IsEmpty();
        if (focusChanged)
        {
            stored.focus = newFocus;
            stored.focusSince = now;
        }
        stored.nextEval = now + FOCUS_EVAL_INTERVAL;
        stored.lastUse = now;

        // phase 2: burst window and focus calls (heard by the players on this team)
        bool const wasOpen = stored.burstOpen || (stored.burstUntil && !TimeReached(stored.burstUntil, now));
        stored.burstOpen = burst != 0;
        if (callsAllowed && newFocusUnit)
        {
            if (focusChanged && TimeReached(stored.nextFocusCall, now))
            {
                call = Acore::StringFormat(hadFocus ? "Switch to {}!" : "Focus {}!", newFocusUnit->GetName());
                stored.nextFocusCall = now + 6000;
            }
            else if (burst && !wasOpen && TimeReached(stored.nextBurstCall, now))
            {
                call = burst == 1 ? std::string("Their healer is locked - burst now!") :
                    burst == 3 ? Acore::StringFormat("{} is going down - all in!", newFocusUnit->GetName()) : std::string("Burst now!");
                stored.nextBurstCall = now + 15000;
            }
            else if (newFocusUnit->GetHealthPct() < 30.f && TimeReached(stored.nextLowCall, now))
            {
                call = Acore::StringFormat("{} is low - finish them!", newFocusUnit->GetName());
                stored.nextLowCall = now + 20000;
            }
        }
        if (!call.empty())
            TeamCall(bg, team, me, call);

        for (auto it = Brains.begin(); it != Brains.end();)
        {
            if (getMSTimeDiff(it->second.lastUse, now) > BRAIN_STALE_TIME)
                it = Brains.erase(it);
            else
                ++it;
        }

        focus = newFocus ? ObjectAccessor::GetUnit(*me, newFocus) : nullptr;
    }

    if (!focus || focus->GetMap() != me->GetMap() || !IsKillCandidate(focus) || !CanBotAttack(focus, byspell))
        return nullptr;
    return focus;
}

Unit* bot_ai::_nikoArenaFindCCTarget(float dist, uint8 kind) const
{
    Battleground* bg = ArenaOf(this, me);
    if (!bg)
        return nullptr;
    TeamId const team = _nikoArenaTeam(bg);
    if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
        return nullptr;

    ArenaUnits units;
    CollectUnits(bg, me, team, units);
    if (units.enemies.size() < 2) // nobody to peel off: just kill the last one
        return nullptr;

    ObjectGuid const focusGuid = PeekFocus(bg, team);
    Unit const* myVictim = me->GetVictim();

    // representative spell (immunity check) and diminishing returns groups per class / CC kind
    uint32 spellId = 0;
    std::array<DiminishingGroup, 3> drGroups = { DIMINISHING_NONE, DIMINISHING_NONE, DIMINISHING_NONE };
    switch (kind)
    {
        case NikoCraftArena::CC_POLY:
            spellId = _botclass == BOT_CLASS_SHAMAN ? 51514 : 118; // Hex : Polymorph
            drGroups[0] = DIMINISHING_DISORIENT;
            break;
        case NikoCraftArena::CC_FEAR:
            spellId = _botclass == BOT_CLASS_HUNTER ? 1513 : 5782; // Scare Beast : Fear
            drGroups[0] = DIMINISHING_FEAR;
            break;
        default:
            switch (_botclass)
            {
                case BOT_CLASS_PALADIN: spellId = 20066; drGroups[0] = DIMINISHING_DISORIENT; break; // Repentance
                case BOT_CLASS_DRUID:   spellId = 2637;  drGroups[0] = DIMINISHING_SLEEP; break;     // Hibernate
                case BOT_CLASS_ROGUE:   spellId = 2094;  drGroups[0] = DIMINISHING_FEAR; drGroups[1] = DIMINISHING_DISORIENT; break; // Blind
                case BOT_CLASS_HUNTER:  spellId = 19503; // Scatter Shot / Wyvern Sting / Freezing Arrow
                    drGroups = { DIMINISHING_SCATTER_SHOT, DIMINISHING_SLEEP, DIMINISHING_DISORIENT }; break;
                case BOT_CLASS_DREADLORD: drGroups[0] = DIMINISHING_SLEEP; break;
                default: drGroups[0] = DIMINISHING_DISORIENT; break;
            }
            break;
    }
    SpellInfo const* spellInfo = spellId ? sSpellMgr->GetSpellInfo(spellId) : nullptr;

    Unit* best = nullptr;
    float bestScore = -100000.f;
    for (Unit* e : units.enemies)
    {
        if (e->GetGUID() == focusGuid || e == myVictim)
            continue; // never crowd-control what the team is killing
        if (!me->IsWithinDistInMap(e, dist) || !me->IsWithinLOSInMap(e, VMAP::ModelIgnoreFlags::M2, LINEOFSIGHT_ALL_CHECKS))
            continue;
        if (!e->IsVisible() || !e->isTargetableForAttack(false) || !me->CanSeeOrDetect(e) || !e->InSamePhase(me))
            continue;
        if (e->IsImmunedToDamage(SPELL_SCHOOL_MASK_ALL))
            continue;
        if (CCed(e) || e->IsPolymorphed() || HasBreakableCC(e) || e->HasFearAura() ||
            e->HasAuraType(SPELL_AURA_MOD_PACIFY) || e->HasAuraType(SPELL_AURA_MOD_PACIFY_SILENCE))
            continue;
        // all of these break on damage
        if (_botclass != BOT_CLASS_DREADLORD && e->HasAuraType(SPELL_AURA_PERIODIC_DAMAGE))
            continue;
        if (std::ranges::any_of(units.allies, [e](Unit const* a) { return a->GetVictim() == e; }))
            continue;
        if (_botclass == BOT_CLASS_HUNTER && me->GetTarget() == e->GetGUID()) // auto shot
            continue;

        uint32 const ctype = e->GetCreatureType();
        switch (kind)
        {
            case NikoCraftArena::CC_POLY:
                if (ctype != CREATURE_TYPE_HUMANOID && ctype != CREATURE_TYPE_BEAST)
                    continue;
                break;
            case NikoCraftArena::CC_FEAR:
                if (ctype == CREATURE_TYPE_UNDEAD || (_botclass == BOT_CLASS_HUNTER && ctype != CREATURE_TYPE_BEAST))
                    continue;
                break;
            default:
                if (_botclass == BOT_CLASS_PALADIN && ctype != CREATURE_TYPE_HUMANOID && ctype != CREATURE_TYPE_DEMON &&
                    ctype != CREATURE_TYPE_DRAGONKIN && ctype != CREATURE_TYPE_GIANT && ctype != CREATURE_TYPE_UNDEAD)
                    continue;
                if (_botclass == BOT_CLASS_DRUID && ctype != CREATURE_TYPE_BEAST && ctype != CREATURE_TYPE_DRAGONKIN)
                    continue;
                break;
        }
        if (spellInfo && e->IsImmunedToSpell(spellInfo))
            continue;

        float score = 0.f;
        bool drImmune = false;
        for (DiminishingGroup group : drGroups)
        {
            if (group == DIMINISHING_NONE)
                continue;
            DiminishingLevels const level = e->GetDiminishing(group);
            if (level >= DIMINISHING_LEVEL_IMMUNE)
                drImmune = true;
            else if (level == DIMINISHING_LEVEL_3)
                score -= 30.f; // quarter duration
            else if (level == DIMINISHING_LEVEL_2)
                score -= 10.f;
        }
        if (drImmune)
            continue;

        if (IsHealerUnit(e))
            score += 50.f;
        if (e->HasUnitState(UNIT_STATE_CASTING))
            score += 15.f;
        if (Unit const* ev = e->GetVictim())
        {
            if (std::ranges::find(units.allies, ev) != units.allies.cend())
            {
                bool const onHealer = IsHealerUnit(ev);
                if (NikoCraftArena::TeamplayEnabled() && (onHealer || ev->GetHealthPct() < 50.f))
                {
                    score += onHealer ? 45.f : 30.f; // peel it off
                    if (!IsRangedUnit(e) && e->GetDistance(ev) < 8.f)
                        score += 15.f;
                }
                else if (ev->GetHealthPct() < 40.f)
                    score += 25.f; // it's about to kill one of us
            }
        }
        score -= me->GetDistance(e) * 0.3f;

        if (score > bestScore)
        {
            bestScore = score;
            best = e;
        }
    }
    return best;
}

bool bot_ai::_nikoArenaWantsTrinket()
{
    int32 const remaining = LongestLossOfControl(me);
    if (remaining <= 0)
    {
        _nikoArenaCCSeenAt = 0;
        return false;
    }

    uint32 const now = getMSTime();
    if (!_nikoArenaCCSeenAt)
    {
        _nikoArenaCCSeenAt = now;
        _nikoArenaTrinketReaction = _nikoSkillTrinketReaction(); // human reaction time (NikoCraft skill)
        return false;
    }
    if (getMSTimeDiff(_nikoArenaCCSeenAt, now) < _nikoArenaTrinketReaction)
        return false;
    if (remaining < 2500) // over before it matters
        return false;

    Battleground* bg = ArenaOf(this, me);
    if (!bg)
        return false;
    TeamId const team = _nikoArenaTeam(bg);

    float const myHp = me->GetHealthPct();
    bool const attacked = !me->getAttackers().empty();
    bool const healer = HasRole(BOT_ROLE_HEAL);

    // casual players trinket in a panic or not at all
    if (!_nikoSkillArenaSmart())
        return (attacked && myHp < 35.f) || (remaining >= 7000 && myHp < 60.f);

    if (attacked && myHp < 50.f)
        return true;

    ArenaUnits units;
    CollectUnits(bg, me, team, units);

    if (healer)
    {
        for (Unit const* a : units.allies)
            if (a != me && a->GetHealthPct() < 45.f)
                return true; // a teammate is dying and I'm the healer
    }
    else if (ObjectGuid const focusGuid = PeekFocus(bg, team))
    {
        Unit const* focus = ObjectAccessor::GetUnit(*me, focusGuid);
        if (focus && focus->IsAlive() && focus->GetHealthPct() < 25.f && remaining >= 3000)
            return true; // the kill is right there
    }

    if (remaining >= 6000 && (healer || (attacked && myHp < 80.f)))
        return true;

    return false;
}

void bot_ai::_nikoArenaUpdate()
{
    uint32 const now = getMSTime();

    if (_nikoArenaRetreatUntil)
    {
        bool const expired = TimeReached(_nikoArenaRetreatUntil, now);
        bool const arrived = me->GetExactDist2d(&_nikoArenaRetreatPos) < 2.5f;
        if (expired || CCed(me, true) || (arrived && (_nikoArenaKiting || me->GetHealthPct() >= 70.f)))
        {
            _nikoArenaRetreatUntil = 0;
            if (!_nikoArenaKiting)
                _nikoArenaRetreatReadyAt = now + urand(9000, 14000);
            _nikoArenaKiting = false;
        }
        return;
    }

    // NikoCraft skill: casual players don't play pillars, less skilled ones do it later and slower
    if (!_nikoSkillArenaSmart())
        return;

    // phase 2: step away from melee
    if (NikoCraftArena::TeamplayEnabled() && TimeReached(_nikoArenaKiteReadyAt, now) && _nikoArenaKite(now))
        return;

    if (!NikoCraftArena::LineOfSightEnabled())
        return;

    if (!TimeReached(_nikoArenaNextCheck, now))
        return;
    _nikoArenaNextCheck = now + _nikoSkillArenaCheckInterval();

    if (_nikoArenaRetreatReadyAt && !TimeReached(_nikoArenaRetreatReadyAt, now))
        return;
    bool const healer = HasRole(BOT_ROLE_HEAL);
    if (!healer && !HasRole(BOT_ROLE_RANGED)) // casters, hunters and healers
        return;
    if (me->GetHealthPct() > _nikoSkillArenaRetreatHealth(healer))
        return;
    if (me->GetVehicle() || HasBotCommandState(BOT_COMMAND_STAY) || CCed(me, true) || JumpingOrFalling())
        return;
    if (!IAmFree() && !master->GetBotMgr()->GetBotAllowCombatPositioning()) // the owner turned bot positioning off
        return;
    if (healer && IsCasting()) // let the heal land first
        return;

    Battleground* bg = ArenaOf(this, me);
    if (!bg)
        return;
    TeamId const team = _nikoArenaTeam(bg);
    ArenaUnits units;
    CollectUnits(bg, me, team, units);

    // enemy casters / hunters that can shoot me right now
    std::vector<Unit*> threats;
    bool targeted = false;
    for (Unit* e : units.enemies)
    {
        if (!IsRangedUnit(e) || CCed(e) || me->GetDistance(e) > RETREAT_THREAT_RANGE)
            continue;
        if (!e->IsWithinLOSInMap(me, VMAP::ModelIgnoreFlags::M2, LINEOFSIGHT_ALL_CHECKS))
            continue;
        threats.push_back(e);
        if (e->GetVictim() == me || e->GetTarget() == me->GetGUID())
            targeted = true;
    }
    if (threats.empty() || !targeted)
        return;

    // the closest friendly healer: worth staying in sight of
    Unit const* myHealer = nullptr;
    if (!healer)
    {
        for (Unit const* a : units.allies)
            if (a != me && IsHealerUnit(a) && (!myHealer || me->GetDistance(a) < me->GetDistance(myHealer)))
                myHealer = a;
    }

    Map const* map = me->GetMap();
    uint32 const phase = me->GetPhaseMask();
    float const myZ = me->GetPositionZ();

    struct Spot { float x, y, z, score; };
    std::vector<Spot> spots;
    spots.reserve(64);
    float const baseAngle = frand(0.f, float(M_PI) / 8.f);
    for (float radius : { 7.f, 11.f, 15.f, 20.f })
    {
        for (uint8 i = 0; i < 16; ++i)
        {
            float const angle = baseAngle + float(i) * float(M_PI) / 8.f;
            float const x = me->GetPositionX() + radius * std::cos(angle);
            float const y = me->GetPositionY() + radius * std::sin(angle);
            float const z = map->GetHeight(phase, x, y, myZ + 4.f, true, 12.f);
            if (z <= INVALID_HEIGHT || std::fabs(z - myZ) > 4.f) // no ledges, no jumping off bridges
                continue;

            bool hidden = true;
            for (Unit const* t : threats)
            {
                if (map->isInLineOfSight(x, y, z + EYE_HEIGHT, t->GetPositionX(), t->GetPositionY(), t->GetPositionZ() + EYE_HEIGHT,
                    phase, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                {
                    hidden = false;
                    break;
                }
            }
            if (!hidden)
                continue;

            float score = -radius; // closer cover is better
            if (myHealer && myHealer->GetExactDist2d(x, y) < 35.f &&
                map->isInLineOfSight(x, y, z + EYE_HEIGHT, myHealer->GetPositionX(), myHealer->GetPositionY(),
                    myHealer->GetPositionZ() + EYE_HEIGHT, phase, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                score += 15.f;
            for (Unit const* e : units.enemies)
                if (!IsRangedUnit(e) && e->GetExactDist2d(x, y) < 8.f)
                    score -= 10.f; // don't run into their melee
            spots.push_back({ x, y, z, score });
        }
    }
    if (spots.empty())
        return;

    std::ranges::sort(spots, [](Spot const& a, Spot const& b) { return a.score > b.score; });

    uint8 tries = 0;
    for (Spot const& s : spots)
    {
        if (++tries > 4)
            break;

        PathGenerator path(me);
        path.SetPathLengthLimit(50.f);
        path.CalculatePath(s.x, s.y, s.z, false);
        if (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT | PATHFIND_NOT_USING_PATH | PATHFIND_SHORT | PATHFIND_FARFROMPOLY))
            continue;
        if (path.getPathLength() > me->GetExactDist2d(s.x, s.y) * 1.8f + 4.f)
            continue;

        _nikoArenaRetreatPos.Relocate(s.x, s.y, s.z);
        _nikoArenaRetreatUntil = now + RETREAT_MAX_TIME;
        if (_nikoArenaRetreatUntil == 0)
            _nikoArenaRetreatUntil = 1;
        if (IsCasting()) // stop-cast and run, like a player would
            me->InterruptNonMeleeSpells(false);
        me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, s.x, s.y, s.z, 0.0f, 0.0f, nullptr, true));
        return;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// phase 2: burst windows, defensive trading, kiting
//////////////////////////////////////////////////////////////////////////////////////////////////////

namespace
{
    // big offensive cooldowns (first ranks) - saved for burst windows
    std::unordered_set<uint32> const OffensiveCooldowns = {
        12042, 12472, 11129, 12043, 55342,         // Arcane Power, Icy Veins, Combustion, Presence of Mind, Mirror Image
        1719, 12292, 46924,                        // Recklessness, Death Wish, Bladestorm
        13750, 51690, 51713, 14177,                // Adrenaline Rush, Killing Spree, Shadow Dance, Cold Blood
        19574, 3045,                               // Bestial Wrath, Rapid Fire
        47241,                                     // Metamorphosis
        31884,                                     // Avenging Wrath
        10060,                                     // Power Infusion
        16166, 51533, 2825, 32182,                 // Elemental Mastery, Feral Spirit, Bloodlust, Heroism
        49206, 49016, 47568, 49028,                // Summon Gargoyle, Hysteria, Empower Rune Weapon, Dancing Rune Weapon
        50334, 33831, 48505,                       // Berserk, Force of Nature, Starfall
        26297, 20572                               // Berserking, Blood Fury
    };

    // big defensive cooldowns - never stacked on a target that is already protected
    std::unordered_set<uint32> const DefensiveCooldowns = {
        33206, 47788, 1022, 6940,                  // Pain Suppression, Guardian Spirit, Hand of Protection, Hand of Sacrifice
        642, 498, 45438, 5277, 31224, 871,         // Divine Shield, Divine Protection, Ice Block, Evasion, Cloak of Shadows, Shield Wall
        22812, 61336, 48792, 48707, 19263,         // Barkskin, Survival Instincts, Icebound Fortitude, Anti-Magic Shell, Deterrence
        47585, 30823                               // Dispersion, Shamanistic Rage
    };

    bool BurstOpen(Battleground const* bg, TeamId team)
    {
        std::lock_guard<std::mutex> lock(BrainLock);
        auto it = Brains.find(BrainKey(bg, team));
        if (it == Brains.end())
            return false;
        return it->second.burstOpen || (it->second.burstUntil && !TimeReached(it->second.burstUntil, getMSTime()));
    }

    void NoteBurst(Battleground const* bg, TeamId team)
    {
        std::lock_guard<std::mutex> lock(BrainLock);
        TeamBrain& brain = Brains[BrainKey(bg, team)];
        uint32 const now = getMSTime();
        if (!brain.burstUntil || TimeReached(brain.burstUntil, now))
            brain.burstUntil = now + 10000; // the others pile in
    }
}

// cooldown discipline: offensive cooldowns wait for a burst window, defensives are not stacked
bool bot_ai::_nikoArenaAllowCast(Unit const* victim, SpellInfo const* info) const
{
    if (!info || !NikoCraftArena::TeamplayEnabled() || !_nikoSkillArenaSmart())
        return true; // casual players hit every button when it lights up
    Battleground* bg = ArenaOf(this, me);
    if (!bg)
        return true;
    uint32 const first = sSpellMgr->GetFirstSpellInChain(info->Id);

    if (OffensiveCooldowns.contains(first))
    {
        TeamId const team = _nikoArenaTeam(bg);
        if (BurstOpen(bg, team))
        {
            NoteBurst(bg, team);
            return true;
        }
        if (GetSkillValue() < 0.75f) // veterans only hold for the opener
        {
            ObjectGuid const focusGuid = PeekFocus(bg, team);
            Unit const* focus = focusGuid ? ObjectAccessor::GetUnit(*me, focusGuid) : nullptr;
            if (!focus || focus->GetHealthPct() <= 85.f)
            {
                NoteBurst(bg, team);
                return true;
            }
        }
        return false;
    }

    if (victim && DefensiveCooldowns.contains(first))
    {
        if (victim->IsImmunedToDamage(SPELL_SCHOOL_MASK_ALL))
            return false;
        if (victim->GetTotalAuraMultiplier(SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN) < 0.85f)
            return false;
    }
    return true;
}

// casters, hunters and healers step away from a melee attacker
bool bot_ai::_nikoArenaKite(uint32 now)
{
    bool const healer = HasRole(BOT_ROLE_HEAL);
    if (!healer && !HasRole(BOT_ROLE_RANGED))
        return false;
    if (me->GetHealthPct() > (healer ? 90.f : 85.f))
        return false;
    if (me->GetVehicle() || HasBotCommandState(BOT_COMMAND_STAY) || CCed(me, true) || JumpingOrFalling())
        return false;
    if (!IAmFree() && !master->GetBotMgr()->GetBotAllowCombatPositioning())
        return false;
    if (IsCasting() && me->GetHealthPct() > 50.f)
        return false;

    Battleground* bg = ArenaOf(this, me);
    if (!bg)
        return false;
    TeamId const team = _nikoArenaTeam(bg);
    ArenaUnits units;
    CollectUnits(bg, me, team, units);

    Unit const* melee = nullptr;
    for (Unit const* e : units.enemies)
        if (!IsRangedUnit(e) && !CCed(e) && e->GetVictim() == me && me->GetDistance(e) < 6.f)
            melee = e;
    if (!melee)
        return false;

    Unit const* myHealer = nullptr;
    if (!healer)
        for (Unit const* a : units.allies)
            if (a != me && IsHealerUnit(a) && (!myHealer || me->GetDistance(a) < me->GetDistance(myHealer)))
                myHealer = a;

    Map const* map = me->GetMap();
    uint32 const phase = me->GetPhaseMask();
    float const myZ = me->GetPositionZ();
    float const away = melee->GetAbsoluteAngle(me);

    struct Spot { float x, y, z, score; };
    std::vector<Spot> spots;
    for (float radius : { 12.f, 16.f })
    {
        for (float offset : { 0.f, -0.6f, 0.6f, -1.2f, 1.2f })
        {
            float const angle = away + offset;
            float const x = me->GetPositionX() + radius * std::cos(angle);
            float const y = me->GetPositionY() + radius * std::sin(angle);
            float const z = map->GetHeight(phase, x, y, myZ + 4.f, true, 12.f);
            if (z <= INVALID_HEIGHT || std::fabs(z - myZ) > 4.f)
                continue;
            float score = -std::fabs(offset) * 2.f;
            bool blocked = false;
            for (Unit const* e : units.enemies)
                if (e != melee && !IsRangedUnit(e) && e->GetExactDist2d(x, y) < 8.f)
                    blocked = true; // don't run into another melee
            if (blocked)
                continue;
            if (myHealer && myHealer->GetExactDist2d(x, y) < 35.f &&
                map->isInLineOfSight(x, y, z + EYE_HEIGHT, myHealer->GetPositionX(), myHealer->GetPositionY(), myHealer->GetPositionZ() + EYE_HEIGHT,
                    phase, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                score += 3.f;
            spots.push_back({ x, y, z, score });
        }
    }
    std::ranges::sort(spots, [](Spot const& a, Spot const& b) { return a.score > b.score; });

    uint8 tries = 0;
    for (Spot const& s : spots)
    {
        if (++tries > 3)
            break;
        PathGenerator path(me);
        path.SetPathLengthLimit(30.f);
        path.CalculatePath(s.x, s.y, s.z, false);
        if (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT | PATHFIND_NOT_USING_PATH | PATHFIND_SHORT | PATHFIND_FARFROMPOLY))
            continue;
        if (path.getPathLength() > me->GetExactDist2d(s.x, s.y) * 1.7f + 4.f)
            continue;

        _nikoArenaRetreatPos.Relocate(s.x, s.y, s.z);
        _nikoArenaRetreatUntil = now + 1800;
        if (!_nikoArenaRetreatUntil)
            _nikoArenaRetreatUntil = 1;
        _nikoArenaKiting = true;
        _nikoArenaKiteReadyAt = now + (GetSkillValue() >= 0.75f ? 5000 : 8000);
        if (IsCasting())
            me->InterruptNonMeleeSpells(false);
        me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, s.x, s.y, s.z, 0.0f, 0.0f, nullptr, true));
        return true;
    }
    _nikoArenaKiteReadyAt = now + 2000; // nowhere to go right now
    return false;
}
