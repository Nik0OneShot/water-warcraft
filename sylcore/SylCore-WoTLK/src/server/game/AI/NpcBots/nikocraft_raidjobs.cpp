/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Raid jobs for hired bots - see nikocraft_raidjobs.h.
 *
 * Many of these jobs go through a door the scripts keep for players (gossip on a gameobject, area triggers,
 * GetHitPlayer, player-only selectors). Where that is the case the job does what the script does in that spot,
 * with the same spells and instance data, and says so next to the code.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_raidjobs.h"
#include "nikocraft_mechanics.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "GameObject.h"
#include "GameObjectAI.h"
#include "GridTerrainData.h"
#include "InstanceScript.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MovementTypedefs.h"
#include "ObjectAccessor.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PointMovementGenerator.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "TemporarySummon.h"
#include "Vehicle.h"
#include "Timer.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <list>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace NikoCraftRaidJobs
{
    static bool _enabled = true;

    static constexpr uint8 R_TANK = NikoCraftMechanics::ROLE_TANK;
    static constexpr uint8 R_HEAL = NikoCraftMechanics::ROLE_HEALER;
    static constexpr uint8 R_MELEE = NikoCraftMechanics::ROLE_MELEE;
    static constexpr uint8 R_RANGED = NikoCraftMechanics::ROLE_RANGED;
    static constexpr uint8 R_DPS = R_MELEE | R_RANGED;

    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Mechanics.RaidJobs", true);
    }

    bool Enabled() { return _enabled && NikoCraftMechanics::Enabled(); }

    bool HasJobs(uint32 mapId)
    {
        switch (mapId)
        {
            case 469: // Blackwing Lair
            case 540: // The Shattered Halls
            case 509: // Ruins of Ahn'Qiraj
            case 531: // Temple of Ahn'Qiraj
            case 533: // Naxxramas
            case 544: // Magtheridon's Lair
            case 548: // Serpentshrine Cavern
            case 564: // Black Temple
            case 575: // Utgarde Pinnacle
            case 580: // Sunwell Plateau
            case 600: // Drak'Tharon Keep
            case 603: // Ulduar
            case 631: // Icecrown Citadel
            case 724: // Ruby Sanctum
                return true;
            default:
                return false;
        }
    }

    // ---- state ---------------------------------------------------------------------------------------
    enum Job : uint8
    {
        JOB_RAZOR_EGGS = 1,
        JOB_RAZOR_ORB,
        JOB_OSSIRIAN,
        JOB_CTHUN,
        JOB_SKADI,
        JOB_YOGG,
        JOB_YOGG_HEAL,
        JOB_GUNSHIP,
        JOB_VALITHRIA,
        JOB_HORSEMEN,
        JOB_MAGTHERIDON,
        JOB_KJ,
        JOB_RAZORSCALE,
    };

    struct BotState
    {
        uint8 step = 0;
        uint32 t[6] = {};
        uint32 count = 0;
        ObjectGuid obj, obj2;
        Position pos;
        char const* job = nullptr;  // for .botmech jobs: which job ...
        char const* what = nullptr; // ... and what it is doing
        uint32 seen = 0;
    };

    struct MasterState
    {
        uint32 mapId = 0, instanceId = 0;
        std::unordered_map<ObjectGuid, BotState> bots;                                     // what each bot is doing (readouts)
        std::unordered_map<char const*, std::unordered_map<ObjectGuid, BotState>> jobBots; // each job's own state per bot
        std::unordered_map<uint8, std::vector<ObjectGuid>> crews; // sticky job crews
        std::unordered_map<ObjectGuid, uint8> side;               // Halion realm, Horsemen corner
        ObjectGuid obj;                                           // the stunned Razorgore, Ossirian's crystal, KJ's drake
        uint32 t[4] = {};
        uint8 flags = 0;
    };

    static std::recursive_mutex _lock;
    static std::unordered_map<ObjectGuid, MasterState> _masters;
    static std::unordered_map<ObjectGuid, uint32> _pins; // bots kept in their own phase (Halion's realms), until

    struct Ctx
    {
        Creature* bot;
        Player* master;
        uint8 roles;
        uint32 now;
        Map* map;
        InstanceScript* inst;
        MasterState& ms;
        BotState& bs;
        Order& out;
        std::unordered_map<ObjectGuid, BotState>* peers = nullptr; // this job's state of every bot (crews look at each other)
    };

    // ---- helpers -------------------------------------------------------------------------------------
    static uint8 RolesOf(Creature const* b) // same as bot_ai::_nikoMechRoles
    {
        bot_ai const* ai = b->GetBotAI();
        if (!ai)
            return 0;
        uint8 r = 0;
        if (ai->IsTank())
            r |= R_TANK;
        if (ai->HasRole(BOT_ROLE_HEAL))
            r |= R_HEAL;
        if (ai->HasRole(BOT_ROLE_DPS) && !ai->IsTank())
            r |= ai->HasRole(BOT_ROLE_RANGED) ? R_RANGED : R_MELEE;
        if (!r)
            r = ai->HasRole(BOT_ROLE_RANGED) ? R_RANGED : R_MELEE;
        return r;
    }

    static bool IsCaster(uint8 roles) { return (roles & (R_RANGED | R_HEAL)) && !(roles & (R_MELEE | R_TANK)); }

    // the master's bots here that can take a job, in a stable order
    static std::vector<Creature*> Team(Ctx const& c)
    {
        std::vector<Creature*> team;
        BotMgr const* mgr = c.master->GetBotMgr();
        if (!mgr)
            return team;
        for (auto const& [guid, b] : *mgr->GetBotMap())
            if (b && b->IsInWorld() && b->IsAlive() && b->FindMap() == c.map && b->GetBotAI() && !b->GetBotAI()->IAmFree() && !b->GetVehicle() && !b->IsCharmed())
                team.push_back(b);
        std::sort(team.begin(), team.end(), [](Creature const* a, Creature const* b) { return a->GetGUID() < b->GetGUID(); });
        return team;
    }

    // a job crew: members stay while they live (and pass `ok`); free bots fill up, by role preference
    static std::vector<ObjectGuid> const& Crew(Ctx& c, uint8 job, size_t want, std::initializer_list<uint8> prefs, std::function<bool(Creature*)> const& ok = {})
    {
        std::vector<Creature*> const team = Team(c);
        auto find = [&team](ObjectGuid g) -> Creature* {
            for (Creature* b : team)
                if (b->GetGUID() == g)
                    return b;
            return nullptr;
        };
        auto busy = [&c, job](ObjectGuid g) {
            for (auto const& [j, members] : c.ms.crews)
                if (j != job && std::find(members.begin(), members.end(), g) != members.end())
                    return true;
            return false;
        };
        std::vector<ObjectGuid>& crew = c.ms.crews[job];
        std::erase_if(crew, [&](ObjectGuid g) { Creature* b = find(g); return !b || (ok && !ok(b)); });
        for (uint8 pref : prefs)
            for (Creature* b : team)
            {
                if (crew.size() >= want)
                    break;
                if ((RolesOf(b) & pref) && std::find(crew.begin(), crew.end(), b->GetGUID()) == crew.end() && !busy(b->GetGUID()) && (!ok || ok(b)))
                    crew.push_back(b->GetGUID());
            }
        if (crew.size() > want)
            crew.resize(want);
        return crew;
    }

    static int CrewIndex(std::vector<ObjectGuid> const& crew, Creature const* bot)
    {
        auto it = std::find(crew.begin(), crew.end(), bot->GetGUID());
        return it == crew.end() ? -1 : int(it - crew.begin());
    }

    static bool ClaimedByOther(Ctx const& c, ObjectGuid obj)
    {
        for (auto const& [g, s] : *c.peers)
            if (g != c.bot->GetGUID() && s.obj == obj)
                return true;
        return false;
    }

    // FindNearestCreature(.., false) finds dead ones only - this finds the nearest alive one, else a dead one
    static Creature* FindAny(WorldObject const* from, uint32 entry, float range)
    {
        if (Creature* c = from->FindNearestCreature(entry, range, true))
            return c;
        return from->FindNearestCreature(entry, range, false);
    }

    static float Ground(WorldObject const* ref, float x, float y, float z)
    {
        float const g = ref->GetMapHeight(x, y, z + 3.f);
        return g > INVALID_HEIGHT + 1.f ? g : z;
    }

    // `dist` yd from `from` towards `to`, on the ground
    static Position Toward(WorldObject const* from, WorldObject const* to, float dist)
    {
        float const a = from->GetAbsoluteAngle(to);
        float const x = from->GetPositionX() + dist * std::cos(a), y = from->GetPositionY() + dist * std::sin(a);
        return { x, y, Ground(from, x, y, from->GetPositionZ()) };
    }

    static void MoveTo(Order& o, float x, float y, float z, float reach)
    {
        o.active = o.move = true;
        o.dest.Relocate(x, y, z);
        o.reach = reach;
    }
    static void MoveTo(Order& o, Position const& p, float reach) { MoveTo(o, p.GetPositionX(), p.GetPositionY(), p.GetPositionZ(), reach); }
    static void MoveTo(Order& o, WorldObject const* w, float reach) { MoveTo(o, w->GetPositionX(), w->GetPositionY(), w->GetPositionZ(), reach); }
    static void Hold(Order& o) { o.active = o.hold = true; }

    // stand where this bot can hit `t` (in melee, or 18 yd off for casters) and hit it
    static void GoFight(Ctx& c, Unit* t)
    {
        c.out.active = true;
        c.out.attack = t->GetGUID();
        if (IsCaster(c.roles))
        {
            if (c.bot->GetExactDist(t) > 28.f || !c.bot->IsWithinLOSInMap(t))
                MoveTo(c.out, Toward(t, c.bot, 18.f), 3.f);
            else
                Hold(c.out);
        }
        else if (!c.bot->IsWithinMeleeRange(t))
            MoveTo(c.out, Toward(t, c.bot, std::max(0.5f, t->GetCombatReach())), 1.2f);
        else
            Hold(c.out);
    }

    static bool Reachable(Creature* bot, float x, float y, float z)
    {
        PathGenerator path(bot);
        return path.CalculatePath(x, y, z, false) && !(path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE));
    }

    // a reachable spot `dist` yd from (cx, cy), trying the direction towards `prefer` first
    static bool SpotAround(Creature* bot, float cx, float cy, float cz, float dist, WorldObject const* prefer, Position& out)
    {
        float const start = std::atan2(prefer->GetPositionY() - cy, prefer->GetPositionX() - cx);
        for (int i = 0; i < 12; ++i)
        {
            float const a = start + float(M_PI) / 6.f * float((i + 1) / 2) * ((i % 2) ? 1.f : -1.f);
            float const x = cx + dist * std::cos(a), y = cy + dist * std::sin(a);
            float const z = Ground(bot, x, y, cz);
            if (std::fabs(z - cz) < 8.f && Reachable(bot, x, y, z))
            {
                out.Relocate(x, y, z);
                return true;
            }
        }
        return false;
    }

    static void Note(Ctx& c, char const* what) { c.bs.what = what; }

    static void Tell(Ctx& c, uint32& stamp, uint32 every, char const* text)
    {
        if (!TimeReached(stamp, c.now))
            return;
        stamp = c.now + every;
        c.bot->Whisper(text, LANG_UNIVERSAL, c.master);
    }

    // ==== Blackwing Lair - Razorgore the Untamed ======================================================
    // Players take control of Razorgore with the Orb of Domination (gossip - players only) and break the 30 eggs
    // with his Destroy Egg. Here one bot stands at the orb with the orb's lockout and beam while he is stunned (as
    // when possessed: no attacks, no casts), and one or two bots break the eggs as Destroy Egg would.
    static constexpr uint32 NPC_RAZORGORE = 12435, GO_BLACK_DRAGON_EGG = 177807;
    static constexpr uint32 SPELL_MIND_EXHAUSTION = 23958, SPELL_ORB_BEAM = 45537;
    static constexpr uint32 DATA_RAZORGORE = 0, DATA_EGG_EVENT = 2, ACTION_EGG_TALK = 3;
    static Position const OrbOfDomination = { -7614.83f, -1026.62f, 413.38f };

    static void ReleaseRazorgore(Ctx& c)
    {
        if (c.ms.obj.IsEmpty())
            return;
        if (Creature* razor = c.map->GetCreature(c.ms.obj))
            razor->SetControlled(false, UNIT_STATE_STUNNED);
        c.ms.obj.Clear();
        c.ms.t[0] = 0;
    }

    static void Razorgore(Ctx& c)
    {
        if (!c.inst)
            return;
        Creature* razor = c.map->GetCreature(c.inst->GetGuidData(DATA_RAZORGORE));
        // eggs only count once he is engaged (his JustEngagedWith resets the count)
        if (!razor || !razor->IsAlive() || !razor->IsInCombat() || c.inst->GetData(DATA_EGG_EVENT) != IN_PROGRESS)
        {
            ReleaseRazorgore(c);
            c.ms.crews.erase(JOB_RAZOR_EGGS);
            c.ms.crews.erase(JOB_RAZOR_ORB);
            return;
        }
        size_t const teamSize = Team(c).size();
        if (teamSize >= 4)
        {
            auto const& orb = Crew(c, JOB_RAZOR_ORB, 1, { R_RANGED, R_MELEE });
            Creature* controller = orb.empty() ? nullptr : c.map->GetCreature(orb[0]);
            if (!c.ms.obj.IsEmpty() && (TimeReached(c.ms.t[0], c.now) || !controller || controller->GetExactDist2d(&OrbOfDomination) > 6.f))
                ReleaseRazorgore(c);
            if (controller == c.bot)
            {
                if (c.bot->GetExactDist2d(&OrbOfDomination) > 3.f)
                {
                    Note(c, "going to the Orb of Domination");
                    MoveTo(c.out, OrbOfDomination, 2.f);
                    return;
                }
                Note(c, "at the orb: Razorgore is stunned (possessed)");
                if (c.ms.obj.IsEmpty() && !c.bot->HasAura(SPELL_MIND_EXHAUSTION))
                {
                    c.bot->InterruptNonMeleeSpells(false);
                    c.bot->CastSpell(c.bot, SPELL_MIND_EXHAUSTION, true);
                    c.bot->CastSpell(razor, SPELL_ORB_BEAM, true);
                    razor->SetControlled(true, UNIT_STATE_STUNNED);
                    c.ms.obj = razor->GetGUID();
                    c.ms.t[0] = c.now + 90000; // Possess lasts 90 s
                }
                Hold(c.out);
                c.out.noCast = !c.ms.obj.IsEmpty();
                return;
            }
        }
        else
            ReleaseRazorgore(c);

        auto const& breakers = Crew(c, JOB_RAZOR_EGGS, teamSize >= 4 ? 2 : 1, { R_MELEE, R_RANGED, R_TANK });
        if (CrewIndex(breakers, c.bot) < 0)
            return;
        GameObject* egg = c.bs.obj.IsEmpty() ? nullptr : c.map->GetGameObject(c.bs.obj);
        if (egg && (!egg->isSpawned() || egg->getLootState() != GO_READY))
        {
            egg = nullptr;
            c.bs.obj.Clear();
            c.bs.t[0] = 0;
        }
        if (!egg)
        {
            std::list<GameObject*> eggs;
            c.bot->GetGameObjectListWithEntryInGrid(eggs, GO_BLACK_DRAGON_EGG, 120.f);
            float best = 0.f;
            for (GameObject* go : eggs)
            {
                if (!go->isSpawned() || go->getLootState() != GO_READY || ClaimedByOther(c, go->GetGUID()))
                    continue;
                float const d = c.bot->GetExactDist2d(go);
                if (!egg || d < best)
                {
                    egg = go;
                    best = d;
                }
            }
            if (!egg)
                return;
            c.bs.obj = egg->GetGUID();
            c.bs.t[0] = 0;
        }
        if (c.bot->GetExactDist2d(egg) > 2.5f)
        {
            Note(c, "going to the next egg");
            MoveTo(c.out, egg, 2.f);
            return;
        }
        Note(c, "breaking an egg");
        Hold(c.out);
        c.out.noCast = true;
        if (!c.bs.t[0])
        {
            c.bs.t[0] = c.now + 3000; // Destroy Egg's cast time
            c.bot->SetFacingToObject(egg);
            return;
        }
        if (!TimeReached(c.bs.t[0], c.now))
            return;
        // spell_egg_event (boss_razorgore.cpp), as if Razorgore had cast Destroy Egg on it
        c.inst->SetData(DATA_EGG_EVENT, SPECIAL);
        razor->AI()->DoAction(ACTION_EGG_TALK);
        egg->SetLootState(GO_READY);
        egg->UseDoorOrButton(10000);
        egg->SetRespawnTime(WEEK);
        c.bs.obj.Clear();
        c.bs.t[0] = 0;
    }

    // ==== Ruins of Ahn'Qiraj - Buru the Gorger ========================================================
    // Buru fixates someone; an egg killed next to him (Egg Explosion, 25 yd) takes 7 % of his health.
    static constexpr uint32 NPC_BURU = 15370, NPC_BURU_EGG = 15514, SPELL_BURU_THORNS = 25640;

    static void Buru(Ctx& c)
    {
        Creature* buru = c.bot->FindNearestCreature(NPC_BURU, 150.f);
        if (!buru || !buru->IsInCombat() || !buru->HasAura(SPELL_BURU_THORNS))
            return;
        if (buru->GetVictim() == c.bot)
        {
            // fixated: lead him to an egg and stand just past it
            std::list<Creature*> eggs;
            c.bot->GetCreatureListWithEntryInGrid(eggs, NPC_BURU_EGG, 100.f);
            Creature* egg = nullptr;
            float best = 0.f;
            for (Creature* e : eggs)
            {
                if (!e->IsAlive())
                    continue;
                float const d = c.bot->GetExactDist2d(e) + (buru->GetExactDist2d(e) < 8.f ? 60.f : 0.f);
                if (!egg || d < best)
                {
                    egg = e;
                    best = d;
                }
            }
            if (!egg)
                return;
            Note(c, "fixated: leading Buru to an egg");
            float const a = buru->GetAbsoluteAngle(egg);
            float const x = egg->GetPositionX() + 3.f * std::cos(a), y = egg->GetPositionY() + 3.f * std::sin(a);
            MoveTo(c.out, x, y, Ground(egg, x, y, egg->GetPositionZ()), 1.5f);
            return;
        }
        if (!(c.roles & R_DPS))
            return;
        if (Creature* egg = buru->FindNearestCreature(NPC_BURU_EGG, 20.f))
        {
            Note(c, "killing the egg next to Buru");
            c.out.active = true;
            c.out.attack = egg->GetGUID();
        }
    }

    // ==== Ruins of Ahn'Qiraj - Ossirian the Unscarred =================================================
    // A crystal used next to him takes his Strength of Ossirian away for 45 s (go_ossirian_crystal, whose AI acts on
    // the client's "report use" - players only). The clicker bot does Use() and the AI's GossipHello(reportUse).
    static constexpr uint32 NPC_OSSIRIAN = 15339, NPC_OSSIRIAN_TRIGGER = 15590, GO_OSSIRIAN_CRYSTAL = 180619;
    static constexpr uint32 SPELL_STRENGTH_OF_OSSIRIAN = 25176;
    static constexpr uint32 OssirianWeakness[5] = { 25177, 25178, 25180, 25181, 25183 };

    static void Ossirian(Ctx& c)
    {
        Creature* oss = c.bot->FindNearestCreature(NPC_OSSIRIAN, 150.f);
        if (!oss || !oss->IsInCombat())
        {
            c.ms.crews.erase(JOB_OSSIRIAN);
            c.ms.obj.Clear();
            return;
        }
        int32 left = oss->HasAura(SPELL_STRENGTH_OF_OSSIRIAN) ? 0 : 1000000;
        if (left)
        {
            left = 0;
            for (uint32 id : OssirianWeakness)
                if (Aura const* a = oss->GetAura(id))
                    left = std::max(left, a->GetDuration());
        }
        bool const due = left < 15000;
        GameObject* crystal = c.ms.obj.IsEmpty() ? nullptr : c.map->GetGameObject(c.ms.obj);
        if (crystal && (!crystal->isSpawned() || crystal->getLootState() != GO_READY))
            crystal = nullptr;
        if (!crystal)
        {
            std::list<GameObject*> list;
            c.bot->GetGameObjectListWithEntryInGrid(list, GO_OSSIRIAN_CRYSTAL, 300.f); // the crystals spawn all over his room
            for (GameObject* go : list)
                if (go->isSpawned() && go->getLootState() == GO_READY && (!crystal || oss->GetExactDist2d(go) < oss->GetExactDist2d(crystal)))
                    crystal = go;
            c.ms.obj = crystal ? crystal->GetGUID() : ObjectGuid::Empty;
        }
        if (!crystal || !due)
            return;
        Creature* trigger = crystal->FindNearestCreature(NPC_OSSIRIAN_TRIGGER, 5.f);
        auto const& crew = Crew(c, JOB_OSSIRIAN, 1, { R_RANGED, R_HEAL, R_MELEE });
        if (CrewIndex(crew, c.bot) == 0)
        {
            if (c.bot->GetExactDist2d(crystal) > 3.f)
            {
                Note(c, "going to the next crystal");
                MoveTo(c.out, crystal, 2.5f);
                return;
            }
            Note(c, "at the crystal, waiting for Ossirian to come close");
            Hold(c.out);
            if (trigger && !trigger->HasUnitState(UNIT_STATE_CASTING) && oss->GetExactDist2d(trigger) <= 25.f && TimeReached(c.bs.t[0], c.now))
            {
                c.bot->InterruptNonMeleeSpells(false);
                crystal->Use(c.bot);
                if (crystal->AI())
                    crystal->AI()->GossipHello(c.master, true); // its Player* is not used
                c.bs.t[0] = c.now + 6000;
                c.ms.obj.Clear();
            }
            return;
        }
        // a bot tanking him walks him over to the crystal
        if (oss->GetVictim() == c.bot && trigger && oss->GetExactDist2d(trigger) > 18.f)
        {
            Note(c, "bringing Ossirian to the crystal");
            MoveTo(c.out, Toward(trigger, c.bot, 10.f), 3.f);
        }
    }

    // ==== Temple of Ahn'Qiraj - Viscidus ==============================================================
    // Frost spell hits freeze him (the script counts them), white melee hits shatter him. Bots without frost throw
    // a rank 1 Frostbolt now and then (a frost wand's worth); while he is frozen everyone but the healers swings.
    // The counters are scaled to the group size in boss_viscidus.cpp, so a small group can do it too.
    static constexpr uint32 NPC_VISCIDUS = 15299, SPELL_VISCIDUS_FREEZE = 25937, SPELL_FROSTBOLT_RANK1 = 116;

    static void Viscidus(Ctx& c)
    {
        Creature* v = c.bot->FindNearestCreature(NPC_VISCIDUS, 120.f);
        if (!v || !v->IsInCombat() || !v->IsVisible())
            return;
        if (v->HasAura(SPELL_VISCIDUS_FREEZE))
        {
            if ((c.roles & R_HEAL) && !(c.roles & (R_MELEE | R_TANK)))
                return;
            Note(c, "Viscidus is frozen: white hits");
            c.out.active = true;
            c.out.attack = v->GetGUID();
            c.out.noCast = !(c.roles & (R_MELEE | R_TANK)); // only white hits count
            if (!c.bot->IsWithinMeleeRange(v))
                MoveTo(c.out, Toward(v, c.bot, std::max(0.5f, v->GetCombatReach())), 1.2f);
            else
            {
                Hold(c.out);
                // every bot swings now - casters don't on their own, and damage dealers may still be waiting for the
                // tank's threat on a raid boss (the freeze comes early); only white hits count anyway
                if (c.bot->isAttackReady(BASE_ATTACK))
                {
                    c.bot->AttackerStateUpdate(v);
                    c.bot->resetAttackTimer(BASE_ATTACK);
                }
            }
            return;
        }
        if (!(c.roles & R_HEAL) && TimeReached(c.bs.t[0], c.now) && c.bot->IsWithinDist(v, 30.f) && c.bot->IsWithinLOSInMap(v))
        {
            c.bs.t[0] = c.now + 1500;
            c.bot->CastSpell(v, SPELL_FROSTBOLT_RANK1, true);
        }
    }

    // ==== Temple of Ahn'Qiraj - Twin Emperors ========================================================
    // Within 60 yd of each other they heal each other (Heal Brother, 30000 every few seconds). A bot tanking either
    // walks it away from its brother.
    static constexpr uint32 NPC_VEKLOR = 15276, NPC_VEKNILASH = 15275;

    static void TwinEmperors(Ctx& c)
    {
        Creature* lor = c.bot->FindNearestCreature(NPC_VEKLOR, 150.f);
        Creature* nil = c.bot->FindNearestCreature(NPC_VEKNILASH, 150.f);
        if (!lor || !nil || !lor->IsInCombat())
            return;
        Creature* mine = lor->GetVictim() == c.bot ? lor : nil->GetVictim() == c.bot ? nil : nullptr;
        if (!mine)
            return;
        Creature* other = mine == lor ? nil : lor;
        if (mine->GetExactDist2d(other) >= 65.f && TimeReached(c.bs.t[0], c.now))
            return;
        if (TimeReached(c.bs.t[0], c.now)) // pick a spot once, walk there for a while
        {
            if (!SpotAround(c.bot, other->GetPositionX(), other->GetPositionY(), other->GetPositionZ(), 70.f, c.bot, c.bs.pos))
                return;
            c.bs.t[0] = c.now + 6000;
        }
        Note(c, "keeping the emperors apart (Heal Brother)");
        MoveTo(c.out, c.bs.pos, 3.f);
        c.out.attack = mine->GetGUID();
    }

    // ==== The Shattered Halls - Warchief Kargath Bladefist ============================================
    // Blade Dance: he hops around and each landing hurts everyone within 15 yd - with no time to react. While he dances
    // (passive), ranged bots and healers keep out of his reach (16 yd hop + 15 yd).
    static constexpr uint32 NPC_KARGATH = 16808;

    static void Kargath(Ctx& c)
    {
        if (c.roles & (R_TANK | R_MELEE))
            return;
        Creature* k = c.bot->FindNearestCreature(NPC_KARGATH, 80.f);
        if (!k || !k->IsInCombat() || !k->HasReactState(REACT_PASSIVE))
            return;
        Note(c, "out of the Blade Dance");
        if (c.bot->GetExactDist2d(k) >= 33.f)
        {
            Hold(c.out); // casting from out here is fine
            return;
        }
        Position spot;
        if (SpotAround(c.bot, k->GetPositionX(), k->GetPositionY(), k->GetPositionZ(), 36.f, c.bot, spot))
            MoveTo(c.out, spot, 2.f);
    }

    // ==== Temple of Ahn'Qiraj - C'Thun's stomach ======================================================
    // Only players are swallowed (a custom selector) and only players leave (area trigger 4033). Two bots volunteer:
    // swallowed with the same spells, they kill the Flesh Tentacles (C'Thun is weakened for 45 s) and leave the way
    // the exit trigger throws players out.
    static constexpr uint32 NPC_CTHUN = 15727, NPC_FLESH_TENTACLE = 15802, NPC_OLD_WORLD_TRIGGER = 15384;
    static constexpr uint32 SPELL_MOUTH_TENTACLE = 26332, SPELL_MIND_FLAY_CTHUN = 26143, SPELL_DIGESTIVE_ACID = 26476;
    static constexpr uint32 SPELL_EXIT_STOMACH = 26221, SPELL_SPIT_OUT = 25383;
    static Position const StomachPos = { -8562.0f, 2037.0f, -70.0f, 5.05f };
    static Position const StomachExit = { -8546.23f, 1987.65f, -96.52f };

    static void CThun(Ctx& c)
    {
        Creature* cthun = c.bot->FindNearestCreature(NPC_CTHUN, 300.f);
        bool const body = cthun && cthun->IsInCombat() && !cthun->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE);
        bool const inside = c.bot->GetPositionZ() < 0.f && c.bot->GetExactDist2d(&StomachPos) < 90.f;
        if (!body)
        {
            if (inside)
            {
                c.bot->RemoveAurasDueToSpell(SPELL_DIGESTIVE_ACID);
                c.bot->NearTeleportTo(c.master->GetPositionX(), c.master->GetPositionY(), c.master->GetPositionZ(), c.master->GetOrientation());
            }
            c.ms.crews.erase(JOB_CTHUN);
            c.bs.step = 0;
            return;
        }
        auto const& crew = Crew(c, JOB_CTHUN, 2, { R_MELEE, R_RANGED });
        switch (c.bs.step)
        {
            case 0:
            {
                if (inside)
                {
                    c.bs.step = 3;
                    return;
                }
                if (CrewIndex(crew, c.bot) < 0 || !TimeReached(c.bs.t[1], c.now) || !c.bot->FindNearestCreature(NPC_FLESH_TENTACLE, 300.f))
                    return;
                for (ObjectGuid g : crew)
                    if (g != c.bot->GetGUID() && (*c.peers)[g].step >= 3)
                        return; // the other one is still inside
                c.bot->InterruptNonMeleeSpells(false);
                c.bot->CastSpell(c.bot, SPELL_MOUTH_TENTACLE, true);
                c.bs.t[0] = c.now + 3800;
                c.bs.step = 1;
                Note(c, "volunteering for the stomach");
                Hold(c.out);
                return;
            }
            case 1:
            {
                Note(c, "being swallowed");
                Hold(c.out);
                if (!TimeReached(c.bs.t[0], c.now))
                    return;
                float z = c.bot->GetMapHeight(StomachPos.GetPositionX(), StomachPos.GetPositionY(), StomachPos.GetPositionZ());
                if (z <= INVALID_HEIGHT + 1.f)
                    z = -97.f;
                c.bot->RemoveAurasDueToSpell(SPELL_MIND_FLAY_CTHUN);
                c.bot->NearTeleportTo(StomachPos.GetPositionX(), StomachPos.GetPositionY(), z + 0.5f, StomachPos.GetOrientation());
                c.bs.t[0] = c.now + 2000;
                c.bs.step = 2;
                return;
            }
            case 2:
                Hold(c.out);
                if (!TimeReached(c.bs.t[0], c.now))
                    return;
                cthun->CastSpell(c.bot, SPELL_DIGESTIVE_ACID, true);
                c.bs.step = 3;
                [[fallthrough]];
            case 3:
            {
                Aura const* acid = c.bot->GetAura(SPELL_DIGESTIVE_ACID);
                Creature* tentacle = c.bot->FindNearestCreature(NPC_FLESH_TENTACLE, 90.f);
                if (tentacle && (!acid || acid->GetStackAmount() < 10) && c.bot->GetHealthPct() > 30.f)
                {
                    Note(c, "in the stomach: killing a Flesh Tentacle");
                    GoFight(c, tentacle);
                    return;
                }
                c.bs.step = 4;
                [[fallthrough]];
            }
            case 4:
                Note(c, "leaving the stomach");
                if (c.bot->GetExactDist2d(&StomachExit) > 2.5f)
                {
                    MoveTo(c.out, StomachExit, 2.f);
                    return;
                }
                // at_cthun_stomach_exit
                if (Creature* t = c.bot->FindNearestCreature(NPC_OLD_WORLD_TRIGGER, 15.f))
                    t->CastSpell(c.bot, SPELL_EXIT_STOMACH, true);
                c.bs.t[0] = c.now + 3000;
                c.bs.step = 5;
                Hold(c.out);
                return;
            case 5:
                Note(c, "leaving the stomach");
                Hold(c.out);
                if (!TimeReached(c.bs.t[0], c.now))
                    return;
                c.bot->JumpTo(0.f, 30.f, false);
                c.bs.t[0] = c.now + 1000;
                c.bs.step = 6;
                return;
            default:
            {
                Note(c, "leaving the stomach");
                Hold(c.out);
                if (!TimeReached(c.bs.t[0], c.now))
                    return;
                Position const p = Toward(cthun, c.master, 25.f);
                c.bot->RemoveAurasDueToSpell(SPELL_DIGESTIVE_ACID);
                c.bot->NearTeleportTo(p.GetPositionX(), p.GetPositionY(), p.GetPositionZ() + 1.f, p.GetAbsoluteAngle(cthun));
                cthun->CastSpell(c.bot, SPELL_SPIT_OUT, true);
                c.bs.step = 0;
                c.bs.t[1] = c.now + 20000;
                return;
            }
        }
    }

    // ==== Utgarde Pinnacle - Skadi the Ruthless =======================================================
    // Harpoons dropped by the Ymirjar Harpooners, fired from the launchers while Grauf hovers by them; three hits
    // bring Skadi down. go_harpoon_canon is gossip (players only), so the gunner bot runs its body.
    static constexpr uint32 GO_HARPOON = 192539, SPELL_LAUNCH_HARPOON = 48642;
    static constexpr uint32 HarpoonLaunchers[3] = { 192175, 192176, 192177 };
    static constexpr uint32 DATA_SKADI = 2, DATA_GRAUF = 4, SKADI_HITS = 30, SKADI_IN_RANGE = 31;
    static constexpr int32 ACTION_REMOVE_SKADI = 2, ACTION_MYGIRL_ACHIEVEMENT = 4;

    static void Skadi(Ctx& c)
    {
        if (!c.inst || c.inst->GetData(DATA_SKADI) != IN_PROGRESS)
        {
            c.ms.crews.erase(JOB_SKADI);
            c.bs.count = 0;
            return;
        }
        auto const& crew = Crew(c, JOB_SKADI, 1, { R_RANGED, R_MELEE, R_HEAL });
        if (CrewIndex(crew, c.bot) < 0)
            return;
        if (c.bs.count && c.inst->GetData(SKADI_IN_RANGE) == 1)
        {
            GameObject* launcher = nullptr;
            for (uint32 entry : HarpoonLaunchers)
                if (GameObject* go = c.bot->FindNearestGameObject(entry, 100.f))
                    if (!launcher || c.bot->GetExactDist2d(go) < c.bot->GetExactDist2d(launcher))
                        launcher = go;
            if (launcher)
            {
                Note(c, "firing a harpoon at Grauf");
                if (c.bot->GetExactDist2d(launcher) > 4.f)
                {
                    MoveTo(c.out, launcher, 3.f);
                    return;
                }
                Hold(c.out);
                if (TimeReached(c.bs.t[0], c.now))
                {
                    c.bs.t[0] = c.now + 1200;
                    --c.bs.count;
                    uint32 const hits = c.inst->GetData(SKADI_HITS) + 1;
                    c.inst->SetData(SKADI_HITS, hits);
                    if (Creature* grauf = c.map->GetCreature(c.inst->GetGuidData(DATA_GRAUF)))
                    {
                        if (hits >= 3)
                        {
                            c.inst->SetData(SKADI_IN_RANGE, 0);
                            grauf->AI()->DoAction(ACTION_REMOVE_SKADI);
                        }
                        grauf->AI()->DoAction(ACTION_MYGIRL_ACHIEVEMENT);
                    }
                    launcher->CastSpell((Unit*)nullptr, SPELL_LAUNCH_HARPOON);
                }
                return;
            }
        }
        if (c.bs.count < 3)
            if (GameObject* harpoon = c.bot->FindNearestGameObject(GO_HARPOON, 40.f))
                if (harpoon->isSpawned() && harpoon->getLootState() == GO_READY && !harpoon->HasGameObjectFlag(GO_FLAG_IN_USE))
                {
                    if (c.bot->GetExactDist2d(harpoon) > 3.f)
                    {
                        Note(c, "picking up a harpoon");
                        MoveTo(c.out, harpoon, 2.5f);
                        return;
                    }
                    harpoon->Use(c.bot);
                    ++c.bs.count;
                }
    }

    // ==== Drak'Tharon Keep - The Prophet Tharon'ja ====================================================
    // Gift of Tharon'ja turns everyone into a skeleton with four skeleton spells only. Bots use them, and drop the
    // form when he does (Clear Gift only reaches players).
    static constexpr uint32 NPC_THARONJA = 26632, SPELL_GIFT_OF_THARONJA = 52509, SPELL_THARONJA_FLESH = 49551;
    static constexpr uint32 SPELL_SLAYING_STRIKE = 50799, SPELL_SKELETON_TAUNT = 49613, SPELL_BONE_ARMOR = 49609, SPELL_TOUCH_OF_LIFE = 49617;

    static void Tharonja(Ctx& c)
    {
        if (!c.bot->HasAura(SPELL_GIFT_OF_THARONJA))
        {
            c.bs.t[5] = 0;
            return;
        }
        Creature* boss = c.bot->FindNearestCreature(NPC_THARONJA, 100.f);
        if (!boss || !boss->IsInCombat())
        {
            c.bot->RemoveAurasDueToSpell(SPELL_GIFT_OF_THARONJA);
            return;
        }
        if (!boss->HasAura(SPELL_THARONJA_FLESH))
        {
            if (!c.bs.t[5])
                c.bs.t[5] = c.now + 3000;
            else if (TimeReached(c.bs.t[5], c.now))
            {
                c.bot->RemoveAurasDueToSpell(SPELL_GIFT_OF_THARONJA);
                c.bs.t[5] = 0;
                return;
            }
        }
        Note(c, "skeleton form: skeleton spells");
        c.out.active = true;
        c.out.noCast = true; // class spells don't work in this form
        c.out.attack = boss->GetGUID();
        float const dist = c.bot->GetExactDist2d(boss);
        if (dist > boss->GetCombatReach() + 5.f)
            MoveTo(c.out, Toward(boss, c.bot, std::max(0.5f, boss->GetCombatReach())), 1.5f);
        else
            Hold(c.out);
        if (c.bot->HasUnitState(UNIT_STATE_CASTING))
            return;
        if ((c.roles & R_TANK) && boss->GetVictim() != c.bot && dist <= 10.f && TimeReached(c.bs.t[0], c.now))
        {
            c.bs.t[0] = c.now + 4000;
            c.bot->CastSpell(boss, SPELL_SKELETON_TAUNT, true);
        }
        else if (TimeReached(c.bs.t[1], c.now))
        {
            c.bs.t[1] = c.now + 12000;
            c.bot->CastSpell(c.bot, SPELL_BONE_ARMOR, true);
        }
        else if (c.bot->GetHealthPct() < 80.f && dist <= 20.f && TimeReached(c.bs.t[2], c.now))
        {
            c.bs.t[2] = c.now + 6000;
            c.bot->CastSpell(boss, SPELL_TOUCH_OF_LIFE, true);
        }
        else if (dist <= boss->GetCombatReach() + 8.f && TimeReached(c.bs.t[3], c.now))
        {
            c.bs.t[3] = c.now + 1500;
            c.bot->CastSpell(boss, SPELL_SLAYING_STRIKE, true);
        }
    }

    // ==== Naxxramas - The Four Horsemen ===============================================================
    // Lady Blaumeux and Sir Zeliek punish everyone when nobody is within 45 yd of them. Two bots hold the back
    // corners and swap across when both carry three marks (by the time they're back, the old marks are gone).
    // Rows keep everyone else out of the back marks; the front tanks swap with TANK_SWAP rows.
    static constexpr uint32 NPC_LADY = 16065, NPC_SIR = 16063, SPELL_MARK_LADY = 28833, SPELL_MARK_SIR = 28835;
    static Position const HorsemenBack[2] = { { 2487.5f, -2964.8f, 0.f }, { 2534.3f, -2915.4f, 0.f } }; // 25 yd off Lady / Sir, out of the other marks

    static void Horsemen(Ctx& c)
    {
        Creature* lady = FindAny(c.bot, NPC_LADY, 150.f);
        Creature* sir = FindAny(c.bot, NPC_SIR, 150.f);
        bool const fight = (lady && lady->IsAlive() && lady->IsInCombat()) || (sir && sir->IsAlive() && sir->IsInCombat());
        if (!lady || !sir || !fight)
        {
            c.ms.crews.erase(JOB_HORSEMEN);
            c.ms.side.clear();
            return;
        }
        auto const& crew = Crew(c, JOB_HORSEMEN, 2, { R_RANGED, R_HEAL });
        int const idx = CrewIndex(crew, c.bot);
        if (crew.size() < 2 || idx < 0)
            return;
        if (!c.ms.side.count(crew[0]) || !c.ms.side.count(crew[1]) || c.ms.side[crew[0]] == c.ms.side[crew[1]])
        {
            c.ms.side[crew[0]] = 0;
            c.ms.side[crew[1]] = 1;
        }
        auto stacks = [](Creature const* b, uint8 side) -> uint32 {
            Aura const* a = b ? b->GetAura(side ? SPELL_MARK_SIR : SPELL_MARK_LADY) : nullptr;
            return a ? a->GetStackAmount() : 0;
        };
        Creature* b0 = c.map->GetCreature(crew[0]);
        Creature* b1 = c.map->GetCreature(crew[1]);
        if (b0 && b1 && TimeReached(c.ms.t[2], c.now) && stacks(b0, c.ms.side[crew[0]]) >= 3 && stacks(b1, c.ms.side[crew[1]]) >= 3)
        {
            std::swap(c.ms.side[crew[0]], c.ms.side[crew[1]]);
            c.ms.t[2] = c.now + 20000;
        }
        uint8 const side = c.ms.side[c.bot->GetGUID()];
        Creature* mine = side ? sir : lady;
        Note(c, side ? "holding Sir Zeliek's corner" : "holding Lady Blaumeux's corner");
        Position const& spot = HorsemenBack[side];
        MoveTo(c.out, spot.GetPositionX(), spot.GetPositionY(), Ground(mine, spot.GetPositionX(), spot.GetPositionY(), mine->GetPositionZ()), 2.5f);
        if (!(c.roles & R_HEAL) && mine->IsAlive())
            c.out.attack = mine->GetGUID();
    }

    // ==== Ulduar - Thorim: Lightning Charge ===========================================================
    // A charged Thunder Orb warns 5 s ahead; then Thorim turns to it and fires a 90 degree cone across the arena.
    static constexpr uint32 NPC_THORIM = 32865, NPC_THUNDER_ORB = 33378, SPELL_ORB_CHARGED = 62186;

    static void Thorim(Ctx& c)
    {
        Creature* thorim = c.bot->FindNearestCreature(NPC_THORIM, 120.f);
        if (!thorim || !thorim->IsInCombat())
            return;
        std::list<Creature*> orbs;
        thorim->GetCreatureListWithEntryInGrid(orbs, NPC_THUNDER_ORB, 100.f);
        Creature* orb = nullptr;
        for (Creature* o : orbs)
            if (o->HasAura(SPELL_ORB_CHARGED))
                orb = o;
        if (!orb)
            return;
        float const axis = thorim->GetAbsoluteAngle(orb);
        float diff = Position::NormalizeOrientation(thorim->GetAbsoluteAngle(c.bot) - axis);
        if (diff > float(M_PI))
            diff -= 2.f * float(M_PI);
        float const half = float(M_PI) / 4.f + 0.3f;
        if (std::fabs(diff) >= half)
            return;
        float const d = std::clamp(thorim->GetExactDist2d(c.bot), 6.f, 35.f);
        Note(c, "out of Lightning Charge");
        float const to = axis + (diff >= 0.f ? half + 0.25f : -(half + 0.25f));
        float const x = thorim->GetPositionX() + d * std::cos(to), y = thorim->GetPositionY() + d * std::sin(to);
        MoveTo(c.out, x, y, Ground(thorim, x, y, thorim->GetPositionZ()), 2.f);
    }

    // ==== Ulduar - Mimiron: Laser Barrage =============================================================
    // VX-001 spins up for 4 s facing its target, then sweeps a beam 120 degrees clockwise over 10 s.
    static constexpr uint32 NPC_VX001 = 33651, NPC_VX001_25 = 34108, SPELL_SPINNING_UP = 63414, SPELL_LASER_BARRAGE = 63274;

    static void Mimiron(Ctx& c)
    {
        Creature* vx = c.bot->FindNearestCreature(NPC_VX001, 120.f);
        if (!vx)
            vx = c.bot->FindNearestCreature(NPC_VX001_25, 120.f);
        if (!vx)
            return;
        float sweep;
        if (vx->HasAura(SPELL_SPINNING_UP))
            sweep = 125.f;
        else if (Aura const* a = vx->GetAura(SPELL_LASER_BARRAGE))
            sweep = 120.f * float(a->GetDuration()) / 10000.f + 8.f;
        else
            return;
        float const lo = -sweep * float(M_PI) / 180.f, hi = 0.17f;
        float const o = vx->GetOrientation();
        float rel = Position::NormalizeOrientation(vx->GetAbsoluteAngle(c.bot) - o);
        if (rel > float(M_PI))
            rel -= 2.f * float(M_PI);
        if (rel < lo || rel > hi)
            return;
        // ahead of the beam (it turns away) or past where it stops, whichever is closer
        Note(c, "out of Laser Barrage");
        float const to = (hi - rel) < (rel - lo) ? o + hi + 0.35f : o + lo - 0.35f;
        float const d = std::clamp(vx->GetExactDist2d(c.bot), 8.f, 30.f);
        float const x = vx->GetPositionX() + d * std::cos(to), y = vx->GetPositionY() + d * std::sin(to);
        MoveTo(c.out, x, y, Ground(vx, x, y, c.bot->GetPositionZ()), 2.f);
    }

    // ==== Ulduar - Yogg-Saron: the brain room =========================================================
    // Portals open into an illusion under the floor: kill the seven tentacles, then hit the Brain until Induce
    // Madness is about to finish, and get out. Sara wipes the raid when no *player* is within 90 yd of her - so
    // bots take the portals and you stay up top.
    static constexpr uint32 NPC_DESCEND_INTO_MADNESS = 34072, NPC_BRAIN_OF_YOGG = 33890, NPC_SARA = 33134;
    static constexpr uint32 SPELL_SHATTERED_ILLUSION = 64173, SPELL_INDUCE_MADNESS = 64059, SPELL_ILLUSION_ROOM = 63988, SPELL_FLEE_TO_SURFACE = 63992;
    static constexpr uint32 BrainTentacles[8] = { 33943, 33716, 33717, 33718, 33719, 33720, 33567, 33433 };

    static void Yogg(Ctx& c)
    {
        bool const below = c.bot->HasAura(SPELL_ILLUSION_ROOM) && c.bot->GetPositionZ() < 300.f;
        Creature* brain = c.bot->FindNearestCreature(NPC_BRAIN_OF_YOGG, 250.f);
        Creature* sara = c.bot->FindNearestCreature(NPC_SARA, 250.f);
        if (below)
        {
            Spell* madness = brain ? brain->GetCurrentSpell(CURRENT_GENERIC_SPELL) : nullptr;
            bool const casting = madness && madness->m_spellInfo->Id == SPELL_INDUCE_MADNESS;
            if (!sara || !sara->IsInCombat() || !casting || madness->GetCastTimeRemaining() < 6000 || c.bot->GetHealthPct() < 25.f)
            {
                c.bot->RemoveAurasDueToSpell(SPELL_ILLUSION_ROOM);
                c.bot->CastSpell(c.bot, SPELL_FLEE_TO_SURFACE, true);
                c.bs.t[0] = c.now + 30000;
                return;
            }
            if (sara->HasAura(SPELL_SHATTERED_ILLUSION))
            {
                Note(c, "brain room: hitting the Brain");
                GoFight(c, brain);
                return;
            }
            Note(c, "brain room: killing the tentacles");
            Creature* tentacle = nullptr;
            for (uint32 entry : BrainTentacles)
                if (Creature* t = c.bot->FindNearestCreature(entry, 80.f))
                    if (t->isTargetableForAttack(false) && (!tentacle || c.bot->GetExactDist(t) < c.bot->GetExactDist(tentacle)))
                        tentacle = t;
            if (tentacle)
                GoFight(c, tentacle);
            else
                Hold(c.out);
            return;
        }
        if (!sara || !sara->IsInCombat() || !TimeReached(c.bs.t[0], c.now) || c.bot->GetPositionZ() < 300.f)
            return;
        Creature* portal = c.bot->FindNearestCreature(NPC_DESCEND_INTO_MADNESS, 120.f);
        if (!portal)
            return;
        bool const big = Team(c).size() >= 6;
        auto const& dps = Crew(c, JOB_YOGG, 3, { R_MELEE, R_RANGED });
        bool member = CrewIndex(dps, c.bot) >= 0;
        if (!member && big)
            member = CrewIndex(Crew(c, JOB_YOGG_HEAL, 1, { R_HEAL }), c.bot) >= 0;
        if (!member)
            return;
        Tell(c, c.ms.t[1], 60000, "We'll take the brain room - stay up here, the portals are death for you (Sara wipes us if no player is crowd her).");
        if (c.bot->GetExactDist2d(portal) > 3.f)
        {
            Note(c, "going to a brain room portal");
            MoveTo(c.out, portal, 2.5f);
            return;
        }
        // npc_descend_into_madness::OnSpellClick: the illusion is in the portal's armor field
        uint32 const illusion = portal->GetArmor();
        uint32 const teleport = illusion == 2 ? 63998 : illusion == 3 ? 63989 : 63997;
        c.bot->InterruptNonMeleeSpells(false);
        c.bot->CastSpell(c.bot, teleport, true);
    }

    // ==== Icecrown Citadel - Blood-Queen Lana'thel =====================================================
    // Vampiric Bite: a bitten one (Essence of the Blood Queen) later gets Frenzied Bloodthirst and has 15 s to bite
    // someone who isn't a vampire yet - or she mind controls it. Pact of the Darkfallen links 2-3 people who hurt
    // everyone near them until they stand together (the others keep away: an AVOID_HOLDER rule).
    static constexpr uint32 NPC_LANATHEL = 37955;
    static constexpr uint32 SPELL_LT_ESSENCE = 70867, SPELL_LT_ESSENCE_PLR = 70879, SPELL_LT_FRENZIED = 70877, SPELL_LT_PACT = 71340,
        SPELL_LT_BITE_PLR = 70946, SPELL_LT_FRENZY_MC = 70923, SPELL_LT_MIRROR = 70821;

    static bool HasModeAura(Unit const* u, uint32 base) // the 10 / 25 / heroic versions
    {
        return u->HasAura(base) || u->HasAura(sSpellMgr->GetSpellIdForDifficulty(base, u));
    }

    static void BloodQueen(Ctx& c)
    {
        Creature* q = c.bot->FindNearestCreature(NPC_LANATHEL, 120.f);
        if (!q || !q->IsInCombat())
            return;
        std::vector<Unit*> group = { c.master };
        for (Creature* b : Team(c))
            group.push_back(b);
        if (HasModeAura(c.bot, SPELL_LT_PACT))
        {
            Unit* mate = nullptr;
            for (Unit* u : group)
                if (u != c.bot && u->IsAlive() && HasModeAura(u, SPELL_LT_PACT) && (!mate || c.bot->GetExactDist2d(u) < c.bot->GetExactDist2d(mate)))
                    mate = u;
            if (mate)
            {
                Note(c, "Pact of the Darkfallen: going to the other one");
                if (c.bot->GetExactDist2d(mate) > 2.f)
                    MoveTo(c.out, mate, 1.f);
                else
                    Hold(c.out);
                return;
            }
        }
        if (!HasModeAura(c.bot, SPELL_LT_FRENZIED))
            return;
        // who to bite: damage-dealing bots first (it makes them hit harder), then healers, you, a tank last; then the nearest
        Unit* prey = nullptr;
        int best = 99;
        for (Unit* u : group)
        {
            if (u == c.bot || !u->IsAlive() || u == q->GetVictim() || u->HasAura(SPELL_LT_FRENZY_MC) || HasModeAura(u, SPELL_LT_ESSENCE) ||
                HasModeAura(u, SPELL_LT_ESSENCE_PLR) || HasModeAura(u, SPELL_LT_FRENZIED) || HasModeAura(u, SPELL_LT_MIRROR))
                continue;
            uint8 const r = u->IsPlayer() ? 0 : RolesOf(u->ToCreature());
            int const rank = u->IsPlayer() ? 2 : (r & R_TANK) ? 3 : (r & R_HEAL) ? 1 : 0;
            if (rank < best || (rank == best && prey && c.bot->GetExactDist(u) < c.bot->GetExactDist(prey)))
            {
                best = rank;
                prey = u;
            }
        }
        if (!prey)
            return;
        Note(c, "Frenzied Bloodthirst: biting someone");
        c.out.noCast = true;
        if (c.bot->GetExactDist(prey) > 3.5f)
        {
            MoveTo(c.out, prey, 2.f);
            return;
        }
        c.bot->InterruptNonMeleeSpells(false);
        c.bot->CastSpell(prey, SPELL_LT_BITE_PLR, true);
    }

    // ==== Ulduar - Kologarn ============================================================================
    // Stone Grip holds someone (you or a bot) in the right arm until the arm takes enough damage (80k / 380k). Damage
    // dealers - and a tank he isn't hitting - hit the arm while it holds someone.
    static constexpr uint32 NPC_KOLOGARN = 32930, NPC_KOLOGARN_RIGHT_ARM = 32934;

    static void Kologarn(Ctx& c)
    {
        if (!(c.roles & (R_MELEE | R_RANGED | R_TANK)) || c.bot->GetVehicle())
            return;
        if (c.roles & R_TANK)
            if (Creature* k = c.bot->FindNearestCreature(NPC_KOLOGARN, 100.f); !k || k->GetVictim() == c.bot)
                return;
        Creature* arm = c.bot->FindNearestCreature(NPC_KOLOGARN_RIGHT_ARM, 100.f);
        Vehicle* grip = arm ? arm->GetVehicleKit() : nullptr;
        // (Vehicle::IsVehicleInUse counts only players)
        if (!grip || !arm->isTargetableForAttack(false) ||
            std::none_of(grip->Seats.begin(), grip->Seats.end(), [](auto const& seat) { return !seat.second.IsEmpty(); }))
            return;
        Note(c, "Stone Grip: hitting the right arm");
        GoFight(c, arm);
    }

    // ==== Ulduar - Razorscale ==========================================================================
    // The engineers repair the harpoon guns while she flies; a working gun fires a chain at her when someone uses it - the
    // script only lets players (go_ulduar_working_harpoon::OnGossipHello). Two chains (four in 25-man) pull her down. One
    // bot per working gun walks over and fires it the way the script does.
    static constexpr uint32 RS_GUNS[4] = { 194519, 194541, 194542, 194543 };
    static constexpr uint32 RS_CHAINS[4] = { 49679, 49682, 49683, 49684 };
    static constexpr uint32 DATA_RS_BOSS = 2, DATA_RS_FIRE_STATE_1 = 200; // ulduar.h: TYPE_RAZORSCALE, DATA_HARPOON_FIRE_STATE_1..4

    static void Razorscale(Ctx& c)
    {
        if (!c.inst || c.bot->GetVehicle())
            return;
        Creature* rs = ObjectAccessor::GetCreature(*c.bot, c.inst->GetGuidData(DATA_RS_BOSS));
        if (!rs || !rs->IsAlive() || !rs->IsInCombat() || rs->GetPositionZ() <= 440.f || c.bot->GetExactDist2d(rs) > 200.f)
            return;
        std::vector<std::pair<GameObject*, uint8>> guns;
        for (uint8 i = 0; i < 4; ++i)
            if (GameObject* g = c.bot->FindNearestGameObject(RS_GUNS[i], 200.f))
                if (g->isSpawned() && g->getLootState() == GO_READY && !rs->HasAura(RS_CHAINS[i]))
                    guns.push_back({ g, i });
        if (guns.empty())
            return;
        auto const& crew = Crew(c, JOB_RAZORSCALE, guns.size(), { R_RANGED, R_HEAL, R_MELEE });
        int const idx = CrewIndex(crew, c.bot);
        if (idx < 0 || idx >= int(guns.size()))
            return;
        GameObject* gun = guns[idx].first;
        uint8 const i = guns[idx].second;
        if (c.bot->GetExactDist2d(gun) > 4.f)
        {
            Note(c, "going to a harpoon gun");
            MoveTo(c.out, gun, 3.f);
            return;
        }
        Note(c, "firing a harpoon gun");
        Hold(c.out);
        if (Creature* hfs = ObjectAccessor::GetCreature(*c.bot, c.inst->GetGuidData(DATA_RS_FIRE_STATE_1 + i)))
            if (hfs->AI())
                hfs->AI()->SetData(3, RS_CHAINS[i]); // the gun's fire state shoots the chain
        gun->SetLootState(GO_JUST_DEACTIVATED);
    }

    // ==== Icecrown Citadel - Professor Putricide: Unbound Plague (heroic) ==============================
    // It grows on its carrier and jumps to anyone within 3 yd after a second, leaving Plague Sickness on the one it left
    // (taking it back soon hurts more). The carrier keeps it away from everyone for 8 s, then takes it to someone who
    // hasn't had it - bots first, you last, never his tank - and that bot stands still for it. The others keep 5 yd off
    // (an AVOID_HOLDER row).
    static constexpr uint32 NPC_PUTRICIDE = 36678, SPELL_UNBOUND_PLAGUE = 70911, SPELL_PLAGUE_SICKNESS = 70953, SPELL_UNBOUND_PROTECTION = 70955;

    static void Putricide(Ctx& c)
    {
        Creature* pp = c.bot->FindNearestCreature(NPC_PUTRICIDE, 150.f);
        if (!pp || !pp->IsInCombat() || c.bot->GetVehicle())
        {
            c.bs.step = 0;
            return;
        }
        if (!HasModeAura(c.bot, SPELL_UNBOUND_PLAGUE))
        {
            c.bs.step = 0;
            c.bs.obj.Clear();
            for (auto const& [guid, st] : *c.peers) // the one a carrier picked stands still for it
                if (st.step && st.obj == c.bot->GetGUID())
                    if (Creature* carrier = ObjectAccessor::GetCreature(*c.bot, guid); carrier && carrier->IsAlive() && HasModeAura(carrier, SPELL_UNBOUND_PLAGUE))
                    {
                        Note(c, "Unbound Plague: taking it over");
                        Hold(c.out);
                        return;
                    }
            return;
        }
        if (!c.bs.step)
        {
            c.bs.step = 1;
            c.bs.t[0] = c.now;
        }
        std::vector<Unit*> group = { c.master };
        for (Creature* b : Team(c))
            group.push_back(b);
        if (!TimeReached(c.bs.t[0] + 8000, c.now))
        {
            Unit* nearest = nullptr;
            for (Unit* u : group)
                if (u != c.bot && u->IsAlive() && (!nearest || c.bot->GetExactDist2d(u) < c.bot->GetExactDist2d(nearest)))
                    nearest = u;
            Note(c, "Unbound Plague: keeping it away");
            if (nearest && c.bot->GetExactDist2d(nearest) < 7.f)
                MoveTo(c.out, Toward(nearest, c.bot, 10.f), 1.5f);
            else
                Hold(c.out);
            return;
        }
        auto const takes = [&c, pp](Unit* u) {
            return u && u != c.bot && u->IsAlive() && u != pp->GetVictim() && !HasModeAura(u, SPELL_UNBOUND_PLAGUE) && !u->HasAura(SPELL_UNBOUND_PROTECTION);
        };
        Unit* mate = c.bs.obj ? ObjectAccessor::GetUnit(*c.bot, c.bs.obj) : nullptr;
        if (!takes(mate))
        {
            mate = nullptr;
            int best = 99;
            for (Unit* u : group)
            {
                if (!takes(u))
                    continue;
                int const rank = (u->HasAura(SPELL_PLAGUE_SICKNESS) ? 2 : 0) + (u->IsPlayer() ? 1 : 0);
                if (rank < best || (rank == best && mate && c.bot->GetExactDist2d(u) < c.bot->GetExactDist2d(mate)))
                {
                    best = rank;
                    mate = u;
                }
            }
            c.bs.obj = mate ? mate->GetGUID() : ObjectGuid::Empty;
        }
        if (!mate)
            return;
        Note(c, "Unbound Plague: passing it on");
        if (c.bot->GetExactDist2d(mate) > 1.5f)
            MoveTo(c.out, mate, 1.f);
        else
            Hold(c.out);
    }

    // ==== Icecrown Citadel - The Lich King: Necrotic Plague ===========================================
    // The plague jumps to the nearest unit when it runs out or is dispelled. A bot that carries it takes it to a Shambling
    // Horror or Drudge Ghoul, so it jumps there; everyone else keeps away from the carrier (AVOID_HOLDER rows).
    static constexpr uint32 NPC_SHAMBLING_HORROR = 37698, NPC_DRUDGE_GHOUL = 37695, SPELL_LK_PLAGUE = 70337, SPELL_LK_PLAGUE_JUMPED = 70338;

    static void LichKing(Ctx& c)
    {
        if (c.bot->GetVehicle() || (!HasModeAura(c.bot, SPELL_LK_PLAGUE) && !HasModeAura(c.bot, SPELL_LK_PLAGUE_JUMPED)))
            return;
        Creature* add = nullptr;
        for (uint32 entry : { NPC_SHAMBLING_HORROR, NPC_DRUDGE_GHOUL })
            if (Creature* a = c.bot->FindNearestCreature(entry, 40.f))
                if (!add || c.bot->GetExactDist2d(a) < c.bot->GetExactDist2d(add))
                    add = a;
        if (!add)
            return;
        Note(c, "Necrotic Plague: taking it to an add");
        if (c.bot->GetExactDist2d(add) > 3.f)
            MoveTo(c.out, add, 2.f);
        else
            Hold(c.out);
    }

    // ==== Icecrown Citadel - Gunship Battle ===========================================================
    // The enemy's mage freezes your cannons with Below Zero. Up to four damage dealers jump over (like the script's own boarding
    // parties: they stay passengers of their own ship), kill it and jump back.
    static constexpr uint32 NPC_SKYBREAKER_SORCERER = 37116, NPC_KORKRON_BATTLE_MAGE = 37117, SPELL_BELOW_ZERO = 69705;

    static void Jump(Creature* bot, float x, float y, float z)
    {
        float const speedXY = 13.5f; // Rocket Pack
        float const speedZ = std::max(6.f, float(bot->GetExactDist2d(x, y) / speedXY * 0.5 * Movement::gravity));
        bot->InterruptNonMeleeSpells(false);
        bot->GetMotionMaster()->MoveJump(x, y, z, speedXY, speedZ);
    }

    static void Gunship(Ctx& c)
    {
        // the one casting Below Zero - your own ship has mages of the other entry (and the enemy's portal mages are 37117 too)
        Creature* mage = nullptr;
        for (uint32 entry : { NPC_KORKRON_BATTLE_MAGE, NPC_SKYBREAKER_SORCERER })
        {
            std::list<Creature*> mages;
            c.bot->GetCreatureListWithEntryInGrid(mages, entry, 200.f);
            for (Creature* m : mages)
                if (m->IsAlive() && m->FindCurrentSpellBySpellId(SPELL_BELOW_ZERO))
                    mage = m;
            if (mage)
                break;
        }
        bool const freezing = mage != nullptr;
        switch (c.bs.step)
        {
            case 0:
            {
                if (!freezing || !c.master->GetTransport() || !c.bot->GetTransport() || !TimeReached(c.bs.t[1], c.now))
                    return;
                auto const& crew = Crew(c, JOB_GUNSHIP, 4, { R_MELEE, R_RANGED }); // the mage has a lot of health: four damage dealers
                if (CrewIndex(crew, c.bot) < 0)
                    return;
                float const a = mage->GetAbsoluteAngle(c.bot);
                Jump(c.bot, mage->GetPositionX() + 3.f * std::cos(a), mage->GetPositionY() + 3.f * std::sin(a), mage->GetPositionZ());
                c.bs.obj = mage->GetGUID();
                c.bs.t[0] = c.now + 5000;
                c.bs.step = 1;
                Note(c, "jumping to the enemy ship");
                Hold(c.out);
                return;
            }
            case 1:
            {
                Creature* m = c.map->GetCreature(c.bs.obj);
                if (m && m->IsAlive())
                {
                    if (c.bot->GetExactDist(m) < 15.f || !TimeReached(c.bs.t[0], c.now))
                    {
                        Note(c, "on the enemy ship: killing the freeze mage");
                        Hold(c.out);
                        c.out.attack = m->GetGUID();
                        return;
                    }
                    // missed the deck: the ship's Check for Players brings fallers back
                    c.bs.step = 0;
                    c.bs.t[1] = c.now + 5000;
                    return;
                }
                Jump(c.bot, c.master->GetPositionX() + frand(-3.f, 3.f), c.master->GetPositionY() + frand(-3.f, 3.f), c.master->GetPositionZ());
                c.bs.t[0] = c.now + 5000;
                c.bs.step = 2;
                Hold(c.out);
                return;
            }
            default:
                Note(c, "jumping back to our ship");
                Hold(c.out);
                if (TimeReached(c.bs.t[0], c.now))
                {
                    c.bs.step = 0;
                    c.bs.t[1] = c.now + 3000;
                }
                return;
        }
    }

    // ==== Icecrown Citadel - Valithria Dreamwalker ====================================================
    // Healer bots take the dream portals (spell click works for any unit) and fly through the clouds, which only
    // burst for players - the bot bursts them the way the script does (Emerald Vigor from Valithria).
    static constexpr uint32 NPC_VALITHRIA = 36789, NPC_DREAM_PORTAL_PRE = 38186, NPC_NIGHTMARE_PORTAL_PRE = 38429;
    static constexpr uint32 NPC_DREAM_PORTAL = 37945, NPC_NIGHTMARE_PORTAL = 38430, NPC_DREAM_CLOUD = 37985, NPC_NIGHTMARE_CLOUD = 38421;
    static constexpr uint32 SPELL_DREAM_STATE = 70766, SPELL_EMERALD_VIGOR = 70873, SPELL_TWISTED_NIGHTMARES = 71941;

    static void Valithria(Ctx& c)
    {
        if (c.bot->HasAura(SPELL_DREAM_STATE))
        {
            Creature* cloud = nullptr;
            for (uint32 entry : { NPC_DREAM_CLOUD, NPC_NIGHTMARE_CLOUD })
            {
                std::list<Creature*> clouds;
                c.bot->GetCreatureListWithEntryInGrid(clouds, entry, 80.f);
                for (Creature* cl : clouds)
                    if (cl->IsAlive() && cl->GetGUID() != c.bs.obj && (!cloud || c.bot->GetExactDist(cl) < c.bot->GetExactDist(cloud)))
                        cloud = cl;
            }
            Note(c, "Dream State: flying through the clouds");
            if (!cloud)
            {
                Hold(c.out);
                return;
            }
            if (c.bot->GetExactDist(cloud) > 5.f)
            {
                MoveTo(c.out, cloud, 2.f);
                c.out.direct = true;
                return;
            }
            // npc_valithria_cloud: burst with Valithria as the original caster
            cloud->CastSpell(cloud, cloud->GetEntry() == NPC_NIGHTMARE_CLOUD ? SPELL_TWISTED_NIGHTMARES : SPELL_EMERALD_VIGOR, false, nullptr, nullptr, c.bs.obj2);
            cloud->DespawnOrUnsummon(1000);
            c.bs.obj = cloud->GetGUID();
            return;
        }
        if (!(c.roles & R_HEAL))
            return;
        if (Creature* val = c.bot->FindNearestCreature(NPC_VALITHRIA, 120.f))
            c.bs.obj2 = val->GetGUID();
        auto const& crew = Crew(c, JOB_VALITHRIA, 2, { R_HEAL });
        if (CrewIndex(crew, c.bot) < 0)
            return;
        // a portal (or where one is opening) that the other healer hasn't taken
        auto takenByOther = [&c, &crew](Creature const* p) {
            for (ObjectGuid g : crew)
                if (g != c.bot->GetGUID() && (*c.peers)[g].step == 1 && (*c.peers)[g].pos.GetExactDist2d(p) < 3.f)
                    return true;
            return false;
        };
        Creature* portal = nullptr;
        for (uint32 entry : { NPC_DREAM_PORTAL, NPC_NIGHTMARE_PORTAL, NPC_DREAM_PORTAL_PRE, NPC_NIGHTMARE_PORTAL_PRE })
        {
            std::list<Creature*> list;
            c.bot->GetCreatureListWithEntryInGrid(list, entry, 70.f);
            for (Creature* p : list)
                if (p->IsAlive() && !takenByOther(p) && (!portal || c.bot->GetExactDist2d(p) < c.bot->GetExactDist2d(portal)))
                    portal = p;
            if (portal)
                break;
        }
        if (!portal)
        {
            c.bs.step = 0;
            return;
        }
        c.bs.step = 1;
        c.bs.pos.Relocate(portal);
        Note(c, "taking a dream portal");
        if (c.bot->GetExactDist2d(portal) > 2.5f)
        {
            MoveTo(c.out, portal, 2.f);
            return;
        }
        if (portal->GetEntry() == NPC_DREAM_PORTAL || portal->GetEntry() == NPC_NIGHTMARE_PORTAL)
        {
            c.bot->InterruptNonMeleeSpells(false);
            portal->HandleSpellClick(c.bot);
            if (!c.bot->HasAura(SPELL_DREAM_STATE))
            {
                c.bot->CastSpell(c.bot, SPELL_DREAM_STATE, true);
                portal->DespawnOrUnsummon();
            }
            c.bs.step = 0;
            c.bs.obj.Clear();
        }
        else
            Hold(c.out); // waiting for it to open; healing from here
    }

    // ==== Ruby Sanctum - Halion =======================================================================
    // Phase 3 fights in both realms at once and the damage must stay even (corporeality). Bots split between the
    // realms through the portals, one damage dealer at a time moves over when one side falls behind, and NPCBots'
    // own phase sync leaves them where they are (KeepsOwnPhase). Clear Debuffs only reaches players, so the realm
    // aura is taken off bots after the fight here.
    static constexpr uint32 NPC_HALION = 39863, NPC_TWILIGHT_HALION = 40142, GO_TWILIGHT_PORTAL_IN = 202795, GO_TWILIGHT_PORTAL_OUT = 202796;
    static constexpr uint32 SPELL_TWILIGHT_REALM = 74807, SPELL_LEAVE_TWILIGHT_REALM = 74812, DATA_HALION = 6, PHASE_TWILIGHT = 0x20;
    static constexpr uint32 HalionCorporeality[11] = { 74836, 74835, 74834, 74833, 74832, 74826, 74827, 74828, 74829, 74830, 74831 };

    static int Corporeality(Creature const* h)
    {
        for (int i = 0; i < 11; ++i)
            if (h->HasAura(HalionCorporeality[i]))
                return i;
        return -1;
    }

    static void SplitHalionRealms(Ctx& c)
    {
        uint8 const yours = (c.master->GetPhaseMask() & PHASE_TWILIGHT) ? 1 : 0, other = 1 - yours;
        uint8 tanks = 0, healers = 0, dps = 0;
        for (Creature* b : Team(c))
        {
            if (c.ms.side.count(b->GetGUID()))
                continue;
            uint8 const r = RolesOf(b);
            uint8& n = (r & R_TANK) ? tanks : (r & R_HEAL) ? healers : dps;
            c.ms.side[b->GetGUID()] = (n++ % 2 == 0) ? other : yours;
        }
    }

    static void BalanceHalion(Ctx& c, uint8 from)
    {
        uint8 const to = 1 - from;
        uint8 const yours = (c.master->GetPhaseMask() & PHASE_TWILIGHT) ? 1 : 0;
        Creature* move = nullptr;
        uint32 left = yours == from ? 1 : 0; // you deal damage there too
        for (Creature* b : Team(c))
        {
            auto it = c.ms.side.find(b->GetGUID());
            if (it == c.ms.side.end() || it->second != from || !(RolesOf(b) & R_DPS) || (RolesOf(b) & (R_TANK | R_HEAL)))
                continue;
            ++left;
            move = b;
        }
        if (move && left > 1)
            c.ms.side[move->GetGUID()] = to;
    }

    static void Halion(Ctx& c)
    {
        bool const fight = c.inst && c.inst->GetBossState(DATA_HALION) == IN_PROGRESS;
        if (!fight)
        {
            if (c.bot->HasAura(SPELL_TWILIGHT_REALM))
                c.bot->RemoveAurasDueToSpell(SPELL_TWILIGHT_REALM);
            _pins.erase(c.bot->GetGUID());
            c.ms.side.clear();
            c.ms.flags = 0;
            return;
        }
        int corp = -1;
        if (Creature* phys = c.bot->FindNearestCreature(NPC_HALION, 150.f))
            corp = Corporeality(phys);
        if (corp < 0)
            if (Creature* twi = c.bot->FindNearestCreature(NPC_TWILIGHT_HALION, 150.f))
                if (int const t = Corporeality(twi); t >= 0)
                    corp = 10 - t;
        if (corp < 0 && !(c.ms.flags & 1))
        {
            _pins.erase(c.bot->GetGUID()); // phases 1-2: bots follow you through the portal as always
            return;
        }
        c.ms.flags |= 1;
        _pins[c.bot->GetGUID()] = c.now + 5000;
        if (!c.ms.side.count(c.bot->GetGUID()))
            SplitHalionRealms(c);
        // above 5 the physical side does less damage than the twilight side
        if (corp >= 0 && TimeReached(c.ms.t[0], c.now))
        {
            c.ms.t[0] = c.now + 10000;
            if (corp >= 7)
                BalanceHalion(c, 1);
            else if (corp <= 3)
                BalanceHalion(c, 0);
        }
        bool const twilight = (c.bot->GetPhaseMask() & PHASE_TWILIGHT) != 0;
        c.out.active = true; // shown in .botmech jobs; it only moves the bot when it changes realm
        Note(c, c.ms.side[c.bot->GetGUID()] == 1 ? "twilight realm" : "physical realm");
        if (c.ms.side[c.bot->GetGUID()] == 1)
        {
            if (c.bot->HasAura(SPELL_TWILIGHT_REALM))
                return;
            if (!twilight)
            {
                GameObject* portal = c.bot->FindNearestGameObject(GO_TWILIGHT_PORTAL_IN, 100.f);
                if (portal && c.bot->GetExactDist2d(portal) > 3.f)
                {
                    MoveTo(c.out, portal, 2.5f);
                    return;
                }
                c.bot->InterruptNonMeleeSpells(false);
            }
            c.bot->CastSpell(c.bot, SPELL_TWILIGHT_REALM, true); // the portal's spell (or own the realm it followed you into)
        }
        else if (twilight)
        {
            GameObject* portal = c.bot->FindNearestGameObject(GO_TWILIGHT_PORTAL_OUT, 100.f);
            if (portal && c.bot->GetExactDist2d(portal) > 3.f)
            {
                MoveTo(c.out, portal, 2.5f);
                return;
            }
            c.bot->InterruptNonMeleeSpells(false);
            if (c.bot->HasAura(SPELL_TWILIGHT_REALM))
            {
                if (!c.bot->HasAura(SPELL_LEAVE_TWILIGHT_REALM))
                    c.bot->CastSpell(c.bot, SPELL_LEAVE_TWILIGHT_REALM, true);
            }
            else
                c.bot->SetPhaseMask(PHASEMASK_NORMAL, true);
        }
    }

    // ==== Magtheridon's Lair - Manticron Cubes ========================================================
    // Five cubes clicked at once (each the nearest to a different trigger) cage Magtheridon and stop Blast Nova.
    // The cube's gossip is for players; bots cast Shadow Grasp as the script does and must not move, cast or swing
    // for the 10 s. With four bots, the cube nearest to you is left for you.
    static constexpr uint32 NPC_MAGTHERIDON = 17257, GO_MANTICRON_CUBE = 181713;
    static constexpr uint32 SPELL_SHADOW_CAGE_START = 30205, SPELL_BLAST_NOVA = 30616, SPELL_SHADOW_GRASP = 30410, SPELL_MIND_EXHAUSTION_CUBE = 44032;

    static void Magtheridon(Ctx& c)
    {
        Creature* mag = c.bot->FindNearestCreature(NPC_MAGTHERIDON, 150.f);
        if (!mag || !mag->IsInCombat() || mag->HasAura(SPELL_SHADOW_CAGE_START))
        {
            c.ms.crews.erase(JOB_MAGTHERIDON);
            return;
        }
        if (c.bot->HasAura(SPELL_SHADOW_GRASP))
        {
            Note(c, "Shadow Grasp: holding a cube");
            Hold(c.out);
            c.out.noCast = true;
            if (c.bot->GetVictim())
                c.bot->AttackStop();
            return;
        }
        std::list<GameObject*> list;
        c.bot->GetGameObjectListWithEntryInGrid(list, GO_MANTICRON_CUBE, 150.f);
        std::vector<GameObject*> cubes;
        for (GameObject* go : list)
            if (!go->HasGameObjectFlag(GO_FLAG_NOT_SELECTABLE))
                cubes.push_back(go);
        if (cubes.size() < 5)
            return;
        auto const& crew = Crew(c, JOB_MAGTHERIDON, 5, { R_RANGED, R_HEAL, R_MELEE });
        int const idx = CrewIndex(crew, c.bot);
        if (crew.size() < 4 || idx < 0)
            return;
        std::sort(cubes.begin(), cubes.end(), [](GameObject const* a, GameObject const* b) { return a->GetGUID() < b->GetGUID(); });
        if (crew.size() == 4)
        {
            auto yours = std::min_element(cubes.begin(), cubes.end(), [&c](GameObject const* a, GameObject const* b) { return c.master->GetExactDist2d(a) < c.master->GetExactDist2d(b); });
            cubes.erase(yours);
        }
        if (size_t(idx) >= cubes.size())
            return;
        GameObject* cube = cubes[idx];
        if (c.bot->GetExactDist2d(cube) > 3.f)
        {
            Note(c, "going to a cube");
            MoveTo(c.out, cube, 2.5f);
            return;
        }
        Note(c, "at a cube, waiting for Blast Nova");
        Hold(c.out); // parked at the cube; Magtheridon is in range of spells from here
        Spell const* nova = mag->FindCurrentSpellBySpellId(SPELL_BLAST_NOVA);
        if (nova && !c.bot->HasAnyAuras(SPELL_MIND_EXHAUSTION_CUBE, SPELL_SHADOW_GRASP))
        {
            // all together or not at all: the cage needs every channel at once, and a click alone only earns the
            // 30 s lockout. Wait for the whole crew to stand ready - unless the cast is about to finish
            bool everyone = true;
            for (ObjectGuid g : crew)
            {
                Creature const* other = c.map->GetCreature(g);
                if (!other || !other->IsAlive() || other->HasAnyAuras(SPELL_MIND_EXHAUSTION_CUBE) ||
                    other->HasUnitState(UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING))
                    continue; // can't take part anyway
                bool atCube = false;
                for (GameObject const* cb : cubes)
                    if (other->GetExactDist2d(cb) <= 4.f)
                        atCube = true;
                if (!atCube)
                    everyone = false;
            }
            int32 const left = const_cast<Spell*>(nova)->GetCastTimeRemaining();
            if (!everyone && left > 800)
                return;
            c.bot->InterruptNonMeleeSpells(false);
            c.bot->AttackStop();
            c.bot->CastSpell((Unit*)nullptr, SPELL_SHADOW_GRASP, true); // go_manticron_cube::OnGossipHello
            c.out.noCast = true;
        }
    }

    // ==== Serpentshrine Cavern - Hydross the Unstable / Leotheras the Blind ===========================
    // Hydross: his marks stack up on everyone until he changes form (in / out of the Cleansing Field). A bot
    // tanking him takes him across after the third mark.
    // Leotheras: a bot that failed its Inner Demon is charmed by him, and the reset only clears players.
    static constexpr uint32 NPC_HYDROSS = 21216, SPELL_HYDROSS_BLUE_BEAM = 38015, SPELL_MARK_OF_HYDROSS_3 = 38217, SPELL_MARK_OF_CORRUPTION_3 = 38221;
    static constexpr uint32 NPC_LEOTHERAS = 21215, SPELL_CONSUMING_MADNESS = 37749;
    static Position const CleansingField = { -239.43f, -363.48f, -0.74f };

    static void Hydross(Ctx& c)
    {
        Creature* h = c.bot->FindNearestCreature(NPC_HYDROSS, 120.f);
        if (!h || !h->IsInCombat() || h->GetVictim() != c.bot)
        {
            c.bs.step = 0;
            return;
        }
        bool const frost = h->HasAura(SPELL_HYDROSS_BLUE_BEAM);
        if (!c.bs.step && c.bot->HasAura(frost ? SPELL_MARK_OF_HYDROSS_3 : SPELL_MARK_OF_CORRUPTION_3))
        {
            float const z = Ground(c.bot, CleansingField.GetPositionX(), CleansingField.GetPositionY(), CleansingField.GetPositionZ());
            if (!frost)
                c.bs.pos.Relocate(CleansingField.GetPositionX(), CleansingField.GetPositionY(), z);
            else if (!SpotAround(c.bot, CleansingField.GetPositionX(), CleansingField.GetPositionY(), z, 40.f, c.master, c.bs.pos)) // the field reaches ~22 yd for his big body
                return;
            c.bs.step = frost ? 1 : 2;
        }
        if (!c.bs.step)
            return;
        if ((c.bs.step == 1) != frost)
        {
            c.bs.step = 0; // he changed form
            return;
        }
        Note(c, c.bs.step == 2 ? "taking Hydross into the Cleansing Field" : "taking Hydross out of the Cleansing Field");
        MoveTo(c.out, c.bs.pos, c.bs.step == 2 ? 6.f : 2.f);
        c.out.attack = h->GetGUID();
    }

    static void Leotheras(Ctx& c)
    {
        Creature* leo = FindAny(c.bot, NPC_LEOTHERAS, 200.f);
        if (!leo || (leo->IsAlive() && leo->IsInCombat()) || !TimeReached(c.ms.t[3], c.now))
            return;
        c.ms.t[3] = c.now + 2000;
        if (BotMgr const* mgr = c.master->GetBotMgr())
            for (auto const& [guid, b] : *mgr->GetBotMap())
                if (b && b->IsInWorld() && b->FindMap() == c.map && b->HasAura(SPELL_CONSUMING_MADNESS))
                    b->RemoveAurasDueToSpell(SPELL_CONSUMING_MADNESS);
    }

    // ==== Black Temple - Teron Gorefiend: Shadow of Death =============================================
    // When Shadow of Death runs out the victim becomes a Vengeful Spirit for 60 s and must kill the Shadowy
    // Constructs. For a bot the spirit would just stand there; the bot drives it with the spirit's spells.
    static constexpr uint32 NPC_VENGEFUL_SPIRIT = 23109, NPC_SHADOWY_CONSTRUCT = 23111, SPELL_SPIRITUAL_VENGEANCE = 40268;
    static constexpr uint32 SPELL_SPIRIT_STRIKE = 40325, SPELL_SPIRIT_LANCE = 40157, SPELL_SPIRIT_CHAINS = 40175, SPELL_SPIRIT_VOLLEY = 40314;

    static void Teron(Ctx& c)
    {
        if (!c.bot->HasAura(SPELL_SPIRITUAL_VENGEANCE))
            return;
        Note(c, "Vengeful Spirit: killing the constructs");
        Hold(c.out);
        c.out.noCast = true; // the body stays behind
        std::list<Creature*> spirits;
        c.bot->GetCreatureListWithEntryInGrid(spirits, NPC_VENGEFUL_SPIRIT, 100.f);
        Creature* spirit = nullptr;
        for (Creature* s : spirits)
        {
            TempSummon const* summon = s->ToTempSummon();
            if (s->IsAlive() && (s->GetCharmerGUID() == c.bot->GetGUID() || (summon && summon->GetSummonerGUID() == c.bot->GetGUID())))
                spirit = s;
        }
        if (!spirit || spirit->HasUnitState(UNIT_STATE_CASTING))
            return;
        std::list<Creature*> constructs;
        spirit->GetCreatureListWithEntryInGrid(constructs, NPC_SHADOWY_CONSTRUCT, 60.f);
        Creature* target = nullptr;
        uint32 crowd = 0;
        for (Creature* k : constructs)
        {
            if (!k->IsAlive())
                continue;
            if (spirit->GetExactDist2d(k) <= 12.f)
                ++crowd;
            if (!target || spirit->GetExactDist2d(k) < spirit->GetExactDist2d(target))
                target = k;
        }
        if (!target)
        {
            if (spirit->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
                spirit->GetMotionMaster()->MoveFollow(c.master, 3.f, float(M_PI));
            return;
        }
        if (spirit->GetVictim() != target)
        {
            spirit->Attack(target, true);
            spirit->GetMotionMaster()->MoveChase(target);
        }
        float const d = spirit->GetExactDist2d(target);
        if (crowd >= 2 && TimeReached(c.bs.t[0], c.now))
        {
            c.bs.t[0] = c.now + 15000;
            spirit->CastSpell(spirit, SPELL_SPIRIT_VOLLEY, false);
        }
        else if (crowd >= 1 && TimeReached(c.bs.t[1], c.now))
        {
            c.bs.t[1] = c.now + 15000;
            spirit->CastSpell(spirit, SPELL_SPIRIT_CHAINS, false);
        }
        else if (spirit->IsWithinMeleeRange(target) && TimeReached(c.bs.t[2], c.now))
        {
            c.bs.t[2] = c.now + 2000;
            spirit->CastSpell(target, SPELL_SPIRIT_STRIKE, false);
        }
        else if (d <= 30.f && TimeReached(c.bs.t[3], c.now))
        {
            c.bs.t[3] = c.now + 3000;
            spirit->CastSpell(target, SPELL_SPIRIT_LANCE, false);
        }
    }

    // ==== Sunwell Plateau - Kalecgos / Kil'jaeden =====================================================
    // Kalecgos: Spectral Blast sends people (bots too) to the spectral realm for 60 s, where Sathrovarr must die and
    // Kalec be healed. Bots there fight Sathrovarr and heal Kalec; while fewer than three of yours are down, a fresh
    // bot (a healer first) takes the Spectral Rift.
    // Kil'jaeden: an empowered Orb of the Blue Flight gives a player a blue dragon (GetHitPlayer); a bot summons it
    // with the same spell and drives it: Shield of the Blue as Darkness of a Thousand Souls is about to land.
    static constexpr uint32 NPC_KALECGOS = 24850, NPC_KALEC = 24891, NPC_SATHROVARR = 24892, GO_SPECTRAL_RIFT = 187055;
    static constexpr uint32 SPELL_SPECTRAL_REALM = 46021, SPELL_SPECTRAL_EXHAUSTION = 44867, SPELL_TELEPORT_SPECTRAL = 46019;
    static constexpr uint32 NPC_KILJAEDEN = 25315, NPC_RING_OF_BLUE_FLAME = 12999, NPC_BLUE_DRAKE = 25653;
    static constexpr uint32 SPELL_SUMMON_BLUE_DRAKE = 45836, SPELL_SHIELD_OF_THE_BLUE = 45848, SPELL_DARKNESS = 46605;
    static constexpr uint32 OrbsOfTheBlueFlight[4] = { 187869, 188114, 188115, 188116 };

    static void Kalecgos(Ctx& c)
    {
        if (c.bot->HasAura(SPELL_SPECTRAL_REALM))
        {
            Note(c, "spectral realm");
            if (c.roles & R_HEAL)
            {
                if (Creature* kalec = c.bot->FindNearestCreature(NPC_KALEC, 80.f))
                    MoveTo(c.out, Toward(kalec, c.bot, 15.f), 6.f);
                return;
            }
            if (Creature* sath = c.bot->FindNearestCreature(NPC_SATHROVARR, 80.f))
                GoFight(c, sath);
            else
                Hold(c.out);
            return;
        }
        GameObject* rift = c.bot->FindNearestGameObject(GO_SPECTRAL_RIFT, 60.f);
        Creature* kalecgos = c.bot->FindNearestCreature(NPC_KALECGOS, 120.f);
        if (!rift || !kalecgos || !kalecgos->IsInCombat() || !TimeReached(c.ms.t[3], c.now))
            return;
        std::vector<Creature*> const team = Team(c);
        uint32 down = 0;
        bool healerDown = false;
        for (Creature* b : team)
            if (b->HasAura(SPELL_SPECTRAL_REALM))
            {
                ++down;
                healerDown |= (RolesOf(b) & R_HEAL) != 0;
            }
        if (down >= 3)
            return;
        Creature* pick = nullptr;
        for (bool healer : { !healerDown, false })
        {
            for (Creature* b : team)
                if (!b->HasAura(SPELL_SPECTRAL_REALM) && !b->HasAura(SPELL_SPECTRAL_EXHAUSTION) && kalecgos->GetVictim() != b &&
                    (healer ? (RolesOf(b) & R_HEAL) != 0 : (RolesOf(b) & R_DPS) != 0))
                {
                    pick = b;
                    break;
                }
            if (pick)
                break;
        }
        if (pick != c.bot)
            return;
        Note(c, "taking the Spectral Rift");
        if (c.bot->GetExactDist2d(rift) > 3.f)
        {
            MoveTo(c.out, rift, 2.5f);
            return;
        }
        c.bot->InterruptNonMeleeSpells(false);
        c.bot->CastSpell(c.bot, SPELL_TELEPORT_SPECTRAL, true); // what the rift's Spectral Realm dummy casts
        c.ms.t[3] = c.now + 2000;
    }

    static void Kiljaeden(Ctx& c)
    {
        Creature* kj = c.bot->FindNearestCreature(NPC_KILJAEDEN, 150.f);
        if (!kj || !kj->IsInCombat())
        {
            c.ms.crews.erase(JOB_KJ);
            c.ms.obj.Clear();
            return;
        }
        Creature* drake = c.ms.obj.IsEmpty() ? nullptr : c.map->GetCreature(c.ms.obj);
        if (drake && !drake->IsAlive())
            drake = nullptr;
        if (!drake)
            c.ms.obj.Clear();
        Aura const* dark = kj->GetAura(SPELL_DARKNESS);
        if (drake && (dark || kj->FindCurrentSpellBySpellId(SPELL_DARKNESS)))
        {
            if (dark && dark->GetDuration() <= 4000 && TimeReached(c.ms.t[0], c.now))
            {
                c.ms.t[0] = c.now + 20000;
                drake->CastSpell(drake, SPELL_SHIELD_OF_THE_BLUE, true);
            }
            Note(c, "Darkness: under the blue dragon's shield");
            Tell(c, c.ms.t[1], 20000, "Darkness is coming - get under the blue dragon's shield!");
            MoveTo(c.out, Toward(drake, c.bot, 2.f), 3.f);
            return;
        }
        if (drake)
        {
            if (drake->GetMotionMaster()->GetCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
                drake->GetMotionMaster()->MoveFollow(c.master, 3.f, float(M_PI));
            return;
        }
        GameObject* orb = nullptr;
        for (uint32 entry : OrbsOfTheBlueFlight)
            if (GameObject* go = c.bot->FindNearestGameObject(entry, 150.f))
                if (!go->HasGameObjectFlag(GO_FLAG_NOT_SELECTABLE))
                {
                    orb = go;
                    break;
                }
        if (!orb)
            return;
        auto const& crew = Crew(c, JOB_KJ, 1, { R_HEAL, R_RANGED, R_MELEE });
        if (CrewIndex(crew, c.bot) != 0)
            return;
        Note(c, "taking an Orb of the Blue Flight");
        if (c.bot->GetExactDist2d(orb) > 3.f)
        {
            MoveTo(c.out, orb, 2.5f);
            return;
        }
        // the orb's SmartAI on use: unselectable again, the ring of blue flame goes away
        orb->SetGameObjectFlag(GO_FLAG_NOT_SELECTABLE);
        if (Creature* ring = orb->FindNearestCreature(NPC_RING_OF_BLUE_FLAME, 10.f))
            ring->DespawnOrUnsummon();
        c.bot->InterruptNonMeleeSpells(false);
        c.bot->CastSpell(c.bot, SPELL_SUMMON_BLUE_DRAKE, true);
        if (Creature* d = c.bot->FindNearestCreature(NPC_BLUE_DRAKE, 20.f))
        {
            d->SetFaction(c.bot->GetFaction()); // its shield covers its allies
            d->GetMotionMaster()->MoveFollow(c.master, 3.f, float(M_PI));
            c.ms.obj = d->GetGUID();
        }
    }

    // ---- entry points --------------------------------------------------------------------------------
    void Update(Creature* bot, Player* master, uint8 roles, uint32 now, Order& out)
    {
        if (!Enabled() || !master || !bot->IsInWorld())
            return;
        Map* map = bot->GetMap();
        std::lock_guard<std::recursive_mutex> lock(_lock);
        MasterState& ms = _masters[master->GetGUID()];
        if (ms.mapId != map->GetId() || ms.instanceId != map->GetInstanceId())
        {
            ms = MasterState();
            ms.mapId = map->GetId();
            ms.instanceId = map->GetInstanceId();
        }
        BotState& bs = ms.bots[bot->GetGUID()];
        Ctx c{ bot, master, roles, now, map, bot->GetInstanceScript(), ms, bs, out };
        // each job keeps its own steps / timers / objects per bot: jobs on one map used to read each other's step counter
        // (the Gunship job held Valithria's healers "jumping back")
        auto run = [&c](char const* job, void (*fn)(Ctx&)) {
            if (c.out.active)
                return;
            auto& peers = c.ms.jobBots[job];
            BotState& own = peers[c.bot->GetGUID()];
            Ctx jc{ c.bot, c.master, c.roles, c.now, c.map, c.inst, c.ms, own, c.out, &peers };
            own.what = nullptr;
            fn(jc);
            if (c.out.active)
            {
                c.bs.job = job;
                c.bs.what = own.what;
                c.bs.seen = c.now;
            }
        };
        switch (map->GetId())
        {
            case 469: run("Razorgore", Razorgore); break;
            case 509: run("Buru", Buru); run("Ossirian", Ossirian); break;
            case 531: run("Viscidus", Viscidus); run("C'Thun", CThun); run("Twin Emperors", TwinEmperors); break;
            case 540: run("Kargath", Kargath); break;
            case 533: run("Four Horsemen", Horsemen); break;
            case 544: run("Magtheridon", Magtheridon); break;
            case 548: run("Hydross", Hydross); run("Leotheras", Leotheras); break;
            case 564: run("Teron Gorefiend", Teron); break;
            case 575: run("Skadi", Skadi); break;
            case 580: run("Kalecgos", Kalecgos); run("Kil'jaeden", Kiljaeden); break;
            case 600: run("Tharon'ja", Tharonja); break;
            case 603: run("Yogg-Saron", Yogg); run("Thorim", Thorim); run("Mimiron", Mimiron); run("Kologarn", Kologarn); run("Razorscale", Razorscale); break;
            case 631: run("Gunship", Gunship); run("Valithria", Valithria); run("Blood-Queen", BloodQueen); run("Lich King", LichKing); run("Putricide", Putricide); break;
            case 724: run("Halion", Halion); break;
            default: break;
        }
    }

    static char const* CrewName(uint8 job)
    {
        switch (job)
        {
            case JOB_RAZOR_EGGS: return "Razorgore's eggs";
            case JOB_RAZOR_ORB: return "Orb of Domination";
            case JOB_OSSIRIAN: return "Ossirian's crystals";
            case JOB_CTHUN: return "C'Thun's stomach";
            case JOB_SKADI: return "harpoons";
            case JOB_YOGG: case JOB_YOGG_HEAL: return "brain room";
            case JOB_GUNSHIP: return "boarding party";
            case JOB_VALITHRIA: return "dream portals";
            case JOB_HORSEMEN: return "back corners";
            case JOB_MAGTHERIDON: return "cubes";
            case JOB_KJ: return "blue dragon";
            default: return "job";
        }
    }

    void Describe(ChatHandler* handler, Player* player)
    {
        Map* map = player->GetMap();
        if (!Enabled())
        {
            handler->SendSysMessage("|cff66ccff[Raid jobs]|r Off (NpcBot.NikoCraft.Mechanics.RaidJobs / Mechanics.Enable).");
            return;
        }
        if (!HasJobs(map->GetId()))
        {
            handler->SendSysMessage("|cff66ccff[Raid jobs]|r None here. They are in Blackwing Lair, both Ahn'Qirajs, Naxxramas, Magtheridon's Lair, "
                "Serpentshrine Cavern, Black Temple, Sunwell Plateau, Utgarde Pinnacle, Drak'Tharon Keep, Ulduar, Icecrown Citadel and the Ruby Sanctum.");
            return;
        }
        BotMgr const* mgr = player->GetBotMgr();
        std::vector<Creature*> bots;
        if (mgr)
            for (auto const& [guid, b] : *mgr->GetBotMap())
                if (b && b->IsInWorld() && b->FindMap() == map)
                    bots.push_back(b);
        std::sort(bots.begin(), bots.end(), [](Creature const* a, Creature const* b) { return a->GetGUID() < b->GetGUID(); });
        handler->PSendSysMessage("|cff66ccff[Raid jobs]|r {} - your {} bot(s) here:", map->GetMapName(), uint32(bots.size()));

        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _masters.find(player->GetGUID());
        MasterState const* ms = (it != _masters.end() && it->second.mapId == map->GetId() && it->second.instanceId == map->GetInstanceId()) ? &it->second : nullptr;
        uint32 const now = getMSTime();
        for (Creature* b : bots)
        {
            uint8 const r = RolesOf(b);
            std::string line = Acore::StringFormat("  |cffffd100{}|r ({}): ", b->GetName(),
                (r & R_TANK) ? "tank" : (r & R_HEAL) ? "healer" : (r & R_MELEE) ? "melee" : "ranged");
            BotState const* bs = nullptr;
            if (ms)
                if (auto bi = ms->bots.find(b->GetGUID()); bi != ms->bots.end())
                    bs = &bi->second;
            if (!b->IsAlive())
                line += "dead";
            else if (bs && bs->job && now - bs->seen < 3000)
            {
                line += Acore::StringFormat("|cff40c040{}|r", bs->job);
                if (bs->what)
                    line += Acore::StringFormat(" - {}", bs->what);
                if (Unit* t = b->GetVictim())
                    line += Acore::StringFormat(" (on {})", t->GetName());
            }
            else
                line += "-";
            if (ms)
                for (auto const& [job, members] : ms->crews)
                    if (std::find(members.begin(), members.end(), b->GetGUID()) != members.end())
                        line += Acore::StringFormat(" |cff808080[{}]|r", CrewName(job));
            handler->SendSysMessage(line);
        }
        if (!ms || ms->crews.empty())
            handler->SendSysMessage("  No crews picked yet - they are chosen when a fight needs them.");
    }

    bool BlocksAttack(Creature const* bot, Unit const* target)
    {
        if (!_enabled || !target->IsCreature())
            return false;
        switch (target->GetEntry())
        {
            case NPC_RAZORGORE: // killing him before the eggs are gone fails the event (and his orb explosion kills you)
                if (InstanceScript const* inst = target->GetInstanceScript())
                    return inst->GetData(DATA_EGG_EVENT) != DONE;
                return false;
            case NPC_BURU_EGG: // an egg only helps right next to Buru
            {
                Creature const* buru = target->FindNearestCreature(NPC_BURU, 30.f);
                return !buru || !buru->IsInCombat() || !buru->HasAura(SPELL_BURU_THORNS) || buru->GetExactDist2d(target) > 20.f;
            }
            case 21857: // Inner Demon: only its owner can hurt it
            {
                TempSummon const* summon = target->ToTempSummon();
                return !summon || summon->GetSummonerGUID() != bot->GetGUID();
            }
            case NPC_BRAIN_OF_YOGG: // hitting it before the tentacles are dead kills the attacker
            {
                Creature const* sara = target->FindNearestCreature(NPC_SARA, 250.f);
                return !sara || !sara->HasAura(SPELL_SHATTERED_ILLUSION);
            }
            default:
                return false;
        }
    }

    bool KeepsOwnPhase(Creature const* bot)
    {
        if (!_enabled)
            return false;
        if (bot->HasAura(SPELL_TWILIGHT_REALM) || bot->HasAura(SPELL_DREAM_STATE))
            return true;
        std::lock_guard<std::recursive_mutex> lock(_lock);
        auto it = _pins.find(bot->GetGUID());
        if (it == _pins.end())
            return false;
        if (TimeReached(it->second, getMSTime()))
        {
            _pins.erase(it);
            return false;
        }
        return true;
    }
}

// ---- the bot side ----------------------------------------------------------------------------------
bool bot_ai::_nikoJobUpdate(uint32 now)
{
    if (!NikoCraftRaidJobs::Enabled() || !NikoCraftRaidJobs::HasJobs(me->GetMapId()))
    {
        _nikoJobTarget.Clear();
        _nikoJobOwns = false;
        return false;
    }
    if (int32(now - _nikoJobCheckAt) < 0)
        return _nikoJobOwns;
    _nikoJobCheckAt = now + 250;

    NikoCraftRaidJobs::Order o;
    NikoCraftRaidJobs::Update(me, master, _nikoMechRoles(), now, o);
    _nikoJobTarget = o.attack;
    _nikoJobOwns = o.Owns();
    if (!_nikoJobOwns)
        return false;

    _nikoMechHoldCast = o.noCast;
    _nikoMechMoveUntil = 0; // a dodge in progress gives way
    bool const jumping = me->GetMotionMaster()->GetCurrentMovementGeneratorType() == EFFECT_MOTION_TYPE;
    if (o.move && !jumping)
    {
        float const d = o.direct ? me->GetExactDist(&o.dest) : me->GetExactDist2d(&o.dest);
        if (d > o.reach)
        {
            if (!me->isMoving() || _nikoJobPos.GetExactDist(&o.dest) > 1.5f || int32(now - _nikoJobMoveAt) >= 0)
            {
                _nikoJobPos.Relocate(o.dest);
                _nikoJobMoveAt = now + 2500;
                if (IsCasting() && !o.noCast)
                    me->InterruptNonMeleeSpells(false);
                me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, o.dest.GetPositionX(), o.dest.GetPositionY(), o.dest.GetPositionZ(), 0.0f, 0.0f, nullptr, !o.direct));
            }
        }
        else if (me->isMoving())
            me->BotStopMovement();
    }
    else if (!o.move && !jumping && me->isMoving())
        me->BotStopMovement();
    _nikoMechHoldUntil = now + 800;
    return true;
}
