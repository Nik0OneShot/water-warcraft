/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Vehicles for bots - see nikocraft_vehicles.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_vehicles.h"
#include "bot_ai.h"
#include "botdatamgr.h"
#include "Battlefield.h"
#include "BattlefieldMgr.h"
#include "BattlefieldWG.h"
#include "Battleground.h"
#include "BattlegroundIC.h"
#include "BattlegroundSA.h"
#include "CellImpl.h"
#include "Config.h"
#include "Creature.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "GridTerrainData.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Random.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Timer.h"
#include "Vehicle.h"

#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NikoCraftVehicles
{
    static bool _enabled = true;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Vehicles.Enable", true);
    }

    bool Enabled() { return _enabled; }

    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    // ---- which vehicles bots may take --------------------------------------------------------------
    // mobile siege: Strand demolisher; Isle of Conquest demolisher, siege engines, catapult, glaive throwers;
    // Wintergrasp catapult, demolisher, siege engines
    static std::unordered_set<uint32> const MobileSiege = { 28781, 34775, 34776, 35069, 34793, 34802, 35273, 27881, 28094, 28312, 32627 };
    // turrets: Strand antipersonnel cannon, IoC keep cannon and siege engine turrets, Wintergrasp tower cannon and siege turrets
    static std::unordered_set<uint32> const Turrets = { 27894, 34944, 28366, 28319, 32629, 34777, 34778, 35417, 35436, 36355, 36356, 36357, 36358 };

    // abilities that don't fit a bot (throwing passengers, catapulting yourself over a wall, stealth, tar, flame breath)
    static std::unordered_set<uint32> const Skip = { 62324, 66218, 66296, 62286, 50989 };

    static constexpr uint32 SPELL_PURSUED = 62374;        // Flame Leviathan chases this vehicle
    static constexpr uint32 NPC_FLAME_LEVIATHAN = 33113;

    enum class Kind : uint8 { None, Lob, Front, Interrupt, Charge, Cone, SelfAoe, Speed, Heal, Shield, AntiAir };

    struct SpellUse
    {
        Kind kind = Kind::None;
        float range = 0.f;   // lob / charge reach
        float radius = 0.f;  // cone / front / self area size
    };

    static SpellUse Classify(SpellInfo const* si)
    {
        SpellUse u;
        if (!si || si->IsPassive() || Skip.count(si->Id))
            return u;
        if (si->Id == 62359) // Anti-Air Rocket
        {
            u.kind = Kind::AntiAir;
            u.range = 100.f;
            return u;
        }
        bool traj = false, goDamage = false, interrupt = false, charge = false, cone = false, selfArea = false;
        bool speed = false, heal = false, shield = false, summon = false;
        float radius = 0.f;
        for (uint8 i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            SpellEffectInfo const& e = si->Effects[i];
            if (!e.Effect)
                continue;
            radius = std::max(radius, e.HasRadius() ? e.CalcRadius() : 0.f);
            if (e.TargetA.GetTarget() == TARGET_DEST_TRAJ)
                traj = true;
            switch (e.Effect)
            {
                case SPELL_EFFECT_GAMEOBJECT_DAMAGE: goDamage = true; break;
                case SPELL_EFFECT_INTERRUPT_CAST:    interrupt = true; break;
                case SPELL_EFFECT_CHARGE:
                case SPELL_EFFECT_CHARGE_DEST:       charge = true; break;
                case SPELL_EFFECT_SUMMON:            summon = true; break;
                case SPELL_EFFECT_SCHOOL_DAMAGE:
                case SPELL_EFFECT_KNOCK_BACK:
                    if (e.TargetA.GetTarget() == TARGET_UNIT_CONE_ENEMY_104)
                        cone = true;
                    else if (e.TargetA.GetTarget() == TARGET_UNIT_SRC_AREA_ENEMY || e.TargetA.GetTarget() == TARGET_SRC_CASTER)
                        selfArea = true;
                    break;
                case SPELL_EFFECT_APPLY_AURA:
                    if (e.TargetA.GetTarget() == TARGET_UNIT_CASTER || e.TargetA.GetTarget() == TARGET_UNIT_VEHICLE)
                    {
                        switch (e.ApplyAuraName)
                        {
                            case SPELL_AURA_PERIODIC_TRIGGER_SPELL:
                            case SPELL_AURA_PERIODIC_TRIGGER_SPELL_FROM_CLIENT: selfArea = true; break;
                            case SPELL_AURA_MOD_SPEED_NOT_STACK:
                            case SPELL_AURA_MOD_INCREASE_SPEED:                speed = true; break;
                            case SPELL_AURA_OBS_MOD_HEALTH:
                            case SPELL_AURA_PERIODIC_HEAL:                     heal = true; break;
                            case SPELL_AURA_SCHOOL_ABSORB:                     shield = true; break;
                            default: break;
                        }
                    }
                    else if (e.ApplyAuraName == SPELL_AURA_OBS_MOD_HEALTH || e.ApplyAuraName == SPELL_AURA_PERIODIC_HEAL)
                        heal = true;
                    else if (e.ApplyAuraName == SPELL_AURA_SCHOOL_ABSORB)
                        shield = true;
                    break;
                default:
                    break;
            }
        }
        float maxRange = si->GetMaxRange(false);
        if (maxRange > 200.f || maxRange < 1.f)
            maxRange = 80.f;
        if (summon && !traj)
            return u;
        if (traj)
        {
            u.kind = Kind::Lob;
            u.range = maxRange;
            u.radius = std::max(radius, 5.f);
        }
        else if (interrupt)
            u.kind = Kind::Interrupt, u.radius = std::max(radius, 10.f);
        else if (goDamage)
            u.kind = Kind::Front, u.radius = std::max(radius, 5.f);
        else if (charge)
            u.kind = Kind::Charge, u.range = std::max(radius, std::min(maxRange, 35.f));
        else if (cone)
            u.kind = Kind::Cone, u.radius = std::max(radius, 8.f);
        else if (selfArea)
            u.kind = Kind::SelfAoe, u.radius = std::max(radius, 8.f);
        else if (heal)
            u.kind = Kind::Heal;
        else if (shield)
            u.kind = Kind::Shield;
        else if (speed)
            u.kind = Kind::Speed;
        return u;
    }

    static std::mutex _cacheLock;
    static std::unordered_map<uint32, SpellUse> _cache;

    static SpellUse UseOf(uint32 spellId)
    {
        std::lock_guard<std::mutex> lock(_cacheLock);
        auto it = _cache.find(spellId);
        if (it != _cache.end())
            return it->second;
        SpellUse const u = Classify(sSpellMgr->GetSpellInfo(spellId));
        _cache[spellId] = u;
        return u;
    }

    // ---- battleground / Wintergrasp context ---------------------------------------------------------
    enum class FieldKind : uint8 { None, SotA, IoC, WG };

    struct Context
    {
        FieldKind field = FieldKind::None;
        TeamId team = TEAM_NEUTRAL;
        bool attacker = false;
        BattlegroundSA* sa = nullptr;
        BattlegroundIC* ic = nullptr;
        Battlefield* wg = nullptr;
    };

    static Context ContextOf(Creature* me)
    {
        Context c;
        Map* map = me->FindMap();
        if (!map)
            return c;
        if (BattlegroundMap* bgm = map->ToBattlegroundMap())
        {
            Battleground* bg = bgm->GetBG();
            if (!bg || bg->GetStatus() != STATUS_IN_PROGRESS)
                return c;
            c.team = bg->GetBotTeamId(me->GetGUID());
            if (bg->GetBgTypeID() == BATTLEGROUND_SA)
            {
                c.sa = static_cast<BattlegroundSA*>(bg);
                if (!c.sa->NikoRoundInProgress())
                    return c;
                c.field = FieldKind::SotA;
                c.attacker = c.team == c.sa->NikoAttackers();
            }
            else if (bg->GetBgTypeID() == BATTLEGROUND_IC)
            {
                c.ic = static_cast<BattlegroundIC*>(bg);
                c.field = FieldKind::IoC;
                c.attacker = true; // both sides break the other keep
            }
            return c;
        }
        if (me->GetMapId() == 571)
        {
            Battlefield* bf = sBattlefieldMgr->GetBattlefieldToZoneId(me->GetZoneId());
            if (bf && bf->GetBattleId() == BATTLEFIELD_BATTLEID_WG && bf->IsWarTime())
            {
                c.wg = bf;
                c.field = FieldKind::WG;
                c.team = BotDataMgr::GetTeamIdForFaction(me->GetFaction());
                c.attacker = c.team == bf->GetAttackerTeam();
            }
        }
        return c;
    }

    static bool Standing(GameObject const* go)
    {
        return go && go->IsInWorld() && go->IsDestructibleBuilding() && go->GetGOValue()->Building.Health > 0 &&
            go->GetDestructibleState() != GO_DESTRUCTIBLE_DESTROYED;
    }

    // the enemy gate / wall the vehicle should break next
    static GameObject* SiegeTarget(Creature* me, Unit* veh, Context const& c)
    {
        GameObject* best = nullptr;
        float bestDist = 0.f;
        auto consider = [&](GameObject* go) {
            if (!Standing(go))
                return;
            float const d = veh->GetExactDist2d(go);
            if (!best || d < bestDist)
            {
                best = go;
                bestDist = d;
            }
        };
        switch (c.field)
        {
            case FieldKind::SotA:
                if (!c.attacker)
                    return nullptr;
                for (uint8 gate = 0; gate < 6; ++gate)
                    if (!c.sa->NikoGateDestroyed(gate))
                        consider(c.sa->GetBGObject(gate));
                break;
            case FieldKind::IoC:
            {
                bool const alliance = c.team == TEAM_ALLIANCE;
                uint8 const gates[3] = { uint8(alliance ? BG_IC_H_FRONT : BG_IC_A_FRONT), uint8(alliance ? BG_IC_H_WEST : BG_IC_A_WEST),
                                         uint8(alliance ? BG_IC_H_EAST : BG_IC_A_EAST) };
                for (uint8 gate : gates)
                    if (!c.ic->NikoGateDestroyed(gate))
                        consider(c.ic->NikoGate(gate));
                break;
            }
            case FieldKind::WG:
            {
                // the buildings of the other side: fortress walls, gates and towers for the attackers
                FactionTemplateEntry const* mine = sFactionTemplateStore.LookupEntry(me->GetFaction());
                if (!mine)
                    return nullptr;
                auto check = [mine](GameObject* go) {
                    if (!Standing(go))
                        return false;
                    FactionTemplateEntry const* theirs = sFactionTemplateStore.LookupEntry(go->GetUInt32Value(GAMEOBJECT_FACTION));
                    return theirs && mine->IsHostileTo(*theirs);
                };
                std::list<GameObject*> found;
                Acore::GameObjectListSearcher searcher(veh, found, check);
                Cell::VisitAllObjects(veh, searcher, 200.f);
                for (GameObject* go : found)
                    consider(go);
                break;
            }
            default:
                break;
        }
        return best;
    }

    static Unit* NearestEnemy(Creature* me, Unit* veh, float range)
    {
        Unit* best = nullptr;
        float bestScore = 0.f;
        auto check = [me, veh, range](Unit* u) {
            return u->IsAlive() && u->IsVisible() && veh->IsWithinDistInMap(u, range) && me->IsValidAttackTarget(u) &&
                u->isTargetableForAttack(false) && !u->HasUnitState(UNIT_STATE_ISOLATED);
        };
        std::list<Unit*> found;
        Acore::UnitListSearcher searcher(veh, found, check);
        Cell::VisitAllObjects(veh, searcher, range);
        for (Unit* u : found)
        {
            // enemy vehicles first, then whoever is closest
            float const score = veh->GetExactDist(u) - (u->IsVehicle() ? 40.f : 0.f);
            if (!best || score < bestScore)
            {
                best = u;
                bestScore = score;
            }
        }
        return best;
    }

    static int8 FreeControlSeat(Unit const* veh)
    {
        Vehicle const* kit = veh ? veh->GetVehicleKit() : nullptr;
        if (!kit)
            return -1;
        for (auto const& [id, seat] : kit->Seats)
            if (seat.SeatInfo && (seat.SeatInfo->m_flags & VEHICLE_SEAT_FLAG_CAN_CONTROL) && seat.IsEmpty())
                return id;
        return -1;
    }

    // who is walking to which vehicle, so two bots don't race for the same one
    static std::mutex _claimLock;
    static std::unordered_map<ObjectGuid, std::pair<ObjectGuid, uint32>> _claims; // vehicle -> (bot, until)
    static std::unordered_map<uint32, uint32> _buildAt;                           // Wintergrasp team -> next build allowed

    static bool Claim(ObjectGuid veh, ObjectGuid bot, uint32 now)
    {
        std::lock_guard<std::mutex> lock(_claimLock);
        auto it = _claims.find(veh);
        if (it != _claims.end() && it->second.first != bot && !TimeReached(it->second.second, now))
            return false;
        _claims[veh] = { bot, now + 15000 };
        if (_claims.size() > 300)
            std::erase_if(_claims, [now](auto const& kv) { return TimeReached(kv.second.second, now); });
        return true;
    }

    static void Release(ObjectGuid veh, ObjectGuid bot)
    {
        std::lock_guard<std::mutex> lock(_claimLock);
        auto it = _claims.find(veh);
        if (it != _claims.end() && it->second.first == bot)
            _claims.erase(it);
    }

    // a free vehicle of the bot's side worth taking
    static Creature* FindVehicle(Creature* me, Context const& c)
    {
        auto check = [me, &c](Creature* v) {
            uint32 const entry = v->GetEntry();
            bool const mobile = MobileSiege.count(entry) != 0, turret = Turrets.count(entry) != 0;
            if ((!mobile && !turret) || !v->IsAlive() || me->IsHostileTo(v) || FreeControlSeat(v) < 0)
                return false;
            if (mobile && !c.attacker)
                return false;
            return true;
        };
        std::list<Creature*> found;
        Acore::CreatureListSearcher searcher(me, found, check);
        Cell::VisitAllObjects(me, searcher, 45.f);
        Creature* best = nullptr;
        for (Creature* v : found)
        {
            // turrets only when there's something to shoot at
            if (Turrets.count(v->GetEntry()) && !NearestEnemy(me, v, 70.f))
                continue;
            if (!best || me->GetExactDist2d(v) < me->GetExactDist2d(best))
                best = v;
        }
        return best;
    }

    // Wintergrasp: attackers build vehicles at their workshops' engineers, within the vehicle cap
    static constexpr uint32 NPC_GOBLIN_MECHANIC = 30400, NPC_GNOMISH_ENGINEER = 30499;
    static constexpr uint32 SPELL_BUILD_CATAPULT = 56664, SPELL_BUILD_DEMOLISHER = 56659;
    static constexpr uint32 SPELL_BUILD_SIEGE_ALLIANCE = 56662, SPELL_BUILD_SIEGE_HORDE = 61409;

    static Creature* BuildEngineer(Creature* me, Context const& c)
    {
        if (c.field != FieldKind::WG || !c.attacker)
            return nullptr;
        uint32 const vehicles = c.wg->GetData(c.team == TEAM_HORDE ? BATTLEFIELD_WG_DATA_VEHICLE_H : BATTLEFIELD_WG_DATA_VEHICLE_A);
        uint32 const maxVehicles = c.wg->GetData(c.team == TEAM_HORDE ? BATTLEFIELD_WG_DATA_MAX_VEHICLE_H : BATTLEFIELD_WG_DATA_MAX_VEHICLE_A);
        if (vehicles >= maxVehicles)
            return nullptr;
        Creature* eng = me->FindNearestCreature(c.team == TEAM_HORDE ? NPC_GOBLIN_MECHANIC : NPC_GNOMISH_ENGINEER, 40.f);
        if (!eng || me->IsHostileTo(eng))
            return nullptr;
        return eng;
    }

    static bool TakeBuildTurn(TeamId team, uint32 now)
    {
        std::lock_guard<std::mutex> lock(_claimLock);
        uint32& next = _buildAt[uint32(team)];
        if (next && !TimeReached(next, now))
            return false;
        next = now + 20000;
        if (!next)
            next = 1;
        return true;
    }
}

using namespace NikoCraftVehicles;

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

// use the vehicle's abilities on a unit or a building; true if something was cast
bool bot_ai::_nikoVehicleUse(Unit* target, GameObject* building)
{
    Unit* veh = me->GetVehicleBase();
    Creature* vc = veh ? veh->ToCreature() : nullptr;
    if (!vc || !NikoCraftVehicles::Enabled() || veh->HasUnitState(UNIT_STATE_CASTING) || veh->IsNonMeleeSpellCast(false))
        return false;
    VehicleSeatEntry const* seat = me->GetVehicle()->GetSeatForPassenger(me);
    if (!seat || !(seat->m_flags & VEHICLE_SEAT_FLAG_CAN_CONTROL))
        return false;
    uint32 const now = getMSTime();
    if (!TimeReached(_nikoVehCastAt, now))
        return false;

    struct Ready { uint32 id; SpellUse use; };
    std::vector<Ready> ready;
    for (uint32 id : vc->m_spells)
    {
        if (!id || vc->HasSpellCooldown(id))
            continue;
        SpellUse const use = UseOf(id);
        if (use.kind != Kind::None)
            ready.push_back({ id, use });
    }
    if (ready.empty())
        return false;

    auto done = [this, now]() {
        _nikoVehCastAt = now + 1100;
        return true;
    };
    auto castSelf = [veh](uint32 id) { return veh->CastSpell(veh, id, false) == SPELL_CAST_OK; };
    auto castAt = [veh](uint32 id, float x, float y, float z) { return veh->CastSpell(x, y, z, id, false) == SPELL_CAST_OK; };
    auto castOn = [veh](uint32 id, Unit* u) {
        veh->SetFacingToObject(u);
        return veh->CastSpell(u, id, false) == SPELL_CAST_OK;
    };
    float const hp = veh->GetHealthPct();

    for (Ready const& r : ready)
        if (r.use.kind == Kind::Heal && hp < 45.f && castSelf(r.id))
            return done();
    if ((target || building) && hp < 70.f)
        for (Ready const& r : ready)
            if (r.use.kind == Kind::Shield && castSelf(r.id))
                return done();

    if (building)
    {
        float const d = veh->GetExactDist2d(building);
        for (Ready const& r : ready)
        {
            if (r.use.kind == Kind::Front && d <= r.use.radius + 6.f)
            {
                veh->SetFacingToObject(building);
                if (castSelf(r.id))
                    return done();
            }
        }
        for (Ready const& r : ready)
        {
            if (r.use.kind == Kind::Lob && d <= r.use.range && d > 8.f)
            {
                // a little in front of the gate, so the gate's own model doesn't block the line of sight
                float const angle = building->GetAbsoluteAngle(veh);
                float const x = building->GetPositionX() + 3.f * std::cos(angle);
                float const y = building->GetPositionY() + 3.f * std::sin(angle);
                if (castAt(r.id, x, y, building->GetPositionZ() + 1.f))
                    return done();
            }
        }
    }

    if (target && target->IsInWorld() && target->IsAlive())
    {
        float const d = veh->GetExactDist(target);
        bool const inFront = veh->HasInArc(float(M_PI) / 2.f, target);
        for (Ready const& r : ready)
        {
            switch (r.use.kind)
            {
                case Kind::Interrupt:
                    if (target->IsNonMeleeSpellCast(false, false, true) && d <= r.use.radius && castOn(r.id, target))
                        return done();
                    break;
                case Kind::AntiAir:
                    if (target->IsFlying() && d <= r.use.range && castAt(r.id, target->GetPositionX(), target->GetPositionY(), target->GetPositionZ()))
                        return done();
                    break;
                default:
                    break;
            }
        }
        for (Ready const& r : ready)
        {
            switch (r.use.kind)
            {
                case Kind::Front:
                    if (d <= std::max(r.use.radius, 6.f) && castOn(r.id, target))
                        return done();
                    break;
                case Kind::Cone:
                    if (d <= r.use.radius && (inFront || d < 6.f) && castOn(r.id, target))
                        return done();
                    break;
                case Kind::SelfAoe:
                    if (d <= r.use.radius && castSelf(r.id))
                        return done();
                    break;
                case Kind::Lob:
                    if (d <= r.use.range && d > 6.f && castAt(r.id, target->GetPositionX(), target->GetPositionY(), target->GetPositionZ()))
                        return done();
                    break;
                case Kind::Charge:
                    if (d >= 12.f && d <= r.use.range && inFront && castOn(r.id, target))
                        return done();
                    break;
                case Kind::Speed:
                    if (d > 45.f && castSelf(r.id))
                        return done();
                    break;
                default:
                    break;
            }
        }
    }
    return false;
}

// how close a vehicle wants to be: rams go up to the target, shooters stay at range
float bot_ai::_nikoVehicleReach() const
{
    Creature const* vc = me->GetVehicleCreatureBase();
    if (!vc)
        return 5.f;
    float lob = 0.f, close = 0.f;
    for (uint32 id : vc->m_spells)
    {
        if (!id)
            continue;
        SpellUse const use = UseOf(id);
        if (use.kind == Kind::Lob)
            lob = std::max(lob, use.range);
        else if (use.kind == Kind::Front || use.kind == Kind::Cone || use.kind == Kind::Interrupt)
            close = std::max(close, std::max(use.radius, 5.f));
    }
    if (close > 0.f)
        return std::max(4.f, close * 0.6f);
    if (lob > 0.f)
        return std::max(15.f, lob - 15.f);
    return 5.f;
}

// Ulduar, Flame Leviathan: the vehicle it pursues runs away (and boosts) instead of fighting
bool bot_ai::_nikoVehiclePursued()
{
    Unit* veh = me->GetVehicleBase();
    if (!veh || !veh->HasAura(SPELL_PURSUED))
        return false;
    Creature const* lev = veh->FindNearestCreature(NPC_FLAME_LEVIATHAN, 120.f);
    if (!lev)
        return false;
    if (Creature* vc = veh->ToCreature())
        for (uint32 id : vc->m_spells)
            if (id && !vc->HasSpellCooldown(id) && UseOf(id).kind == Kind::Speed && veh->GetExactDist2d(lev) < 30.f)
                veh->CastSpell(veh, id, false);
    if (veh->isMoving() && veh->GetExactDist2d(lev) > 25.f)
        return true;
    float const angle = lev->GetAbsoluteAngle(veh) + frand(-0.6f, 0.6f);
    Position p(veh->GetPositionX() + 30.f * std::cos(angle), veh->GetPositionY() + 30.f * std::sin(angle), veh->GetPositionZ());
    p.m_positionZ = veh->GetMap()->GetHeight(veh->GetPhaseMask(), p.GetPositionX(), p.GetPositionY(), veh->GetPositionZ() + 5.f, true, 20.f);
    if (p.GetPositionZ() > INVALID_HEIGHT)
        veh->GetMotionMaster()->MovePoint(0, p, true);
    return true;
}

// hired bots in vehicles: after the usual target choice (CheckVehicleAttackTarget)
void bot_ai::_nikoVehicleFight(Unit* target)
{
    if (!target || _nikoVehicleUse(target, nullptr))
        return;
    // nothing in reach: close in (rams) or get into range (shooters)
    Unit* veh = me->GetVehicleBase();
    VehicleSeatEntry const* seat = veh ? me->GetVehicle()->GetSeatForPassenger(me) : nullptr;
    if (!veh || !seat || !(seat->m_flags & VEHICLE_SEAT_FLAG_CAN_CONTROL) || veh->GetSpeed(MOVE_RUN) < 0.1f)
        return;
    float const reach = _nikoVehicleReach();
    if (veh->GetExactDist(target) > reach + 2.f && !veh->isMoving())
        veh->GetMotionMaster()->MoveChase(target, reach * 0.8f);
}

// free bots (battlegrounds, Wintergrasp) in a vehicle
void bot_ai::_nikoVehicleFree(uint32 /*diff*/)
{
    Unit* veh = me->GetVehicleBase();
    if (!veh)
        return;
    VehicleSeatEntry const* seat = me->GetVehicle()->GetSeatForPassenger(me);
    if (!seat || !(seat->m_flags & VEHICLE_SEAT_FLAG_CAN_CONTROL))
        return; // a passenger rides along
    uint32 const now = getMSTime();
    if (!TimeReached(_nikoVehCheckAt, now))
        return;
    _nikoVehCheckAt = now + 500;

    Context const c = ContextOf(me);
    if (c.field == FieldKind::None || !NikoCraftVehicles::Enabled())
    {
        me->ExitVehicle();
        return;
    }
    bool const turret = Turrets.count(veh->GetEntry()) != 0;
    GameObject* building = c.attacker ? SiegeTarget(me, veh, c) : nullptr;
    if (turret && building && veh->GetExactDist2d(building) > 75.f)
        building = nullptr;
    Unit* enemy = NearestEnemy(me, veh, turret ? 75.f : 40.f);

    if (building && !turret)
    {
        float const want = _nikoVehicleReach();
        float const d = veh->GetExactDist2d(building);
        if (d > want + 4.f)
        {
            // shoot what gets in the way, keep driving
            if (enemy && veh->GetExactDist(enemy) < 15.f)
                _nikoVehicleUse(enemy, nullptr);
            if (!veh->isMoving() || TimeReached(_nikoVehDriveAt, now))
            {
                _nikoVehDriveAt = now + 4000;
                float const angle = building->GetAbsoluteAngle(veh);
                Position p(building->GetPositionX() + want * std::cos(angle), building->GetPositionY() + want * std::sin(angle), veh->GetPositionZ());
                float const z = veh->GetMap()->GetHeight(veh->GetPhaseMask(), p.GetPositionX(), p.GetPositionY(), veh->GetPositionZ() + 10.f, true, 40.f);
                if (z > INVALID_HEIGHT)
                    p.m_positionZ = z;
                veh->GetMotionMaster()->MovePoint(0, p, true);
            }
            return;
        }
        if (veh->isMoving())
            veh->StopMoving();
        if (!_nikoVehicleUse(nullptr, building) && enemy)
            _nikoVehicleUse(enemy, nullptr);
        _nikoVehIdle = 0;
        return;
    }
    if (building && turret && _nikoVehicleUse(nullptr, building))
    {
        _nikoVehIdle = 0;
        return;
    }
    if (enemy)
    {
        _nikoVehIdle = 0;
        if (!_nikoVehicleUse(enemy, nullptr) && !turret && veh->GetSpeed(MOVE_RUN) > 0.1f && veh->GetExactDist(enemy) > _nikoVehicleReach() + 2.f &&
            !veh->isMoving())
            veh->GetMotionMaster()->MoveChase(enemy, _nikoVehicleReach() * 0.8f);
        return;
    }
    // nothing to do here: turrets wait a while, siege vehicles with no wall left get out and fight on foot
    if (++_nikoVehIdle > (turret ? 30u : 6u))
    {
        _nikoVehIdle = 0;
        me->ExitVehicle();
    }
}

// free bots looking for a vehicle to take (battlegrounds, Wintergrasp)
void bot_ai::_nikoVehicleCrew()
{
    if (!NikoCraftVehicles::Enabled() || !IAmFree())
        return;
    uint32 const now = getMSTime();
    if (me->GetVehicle() || !me->IsAlive() || !me->IsInWorld())
    {
        if (_nikoVehClaim)
        {
            Release(_nikoVehClaim, me->GetGUID());
            _nikoVehClaim.Clear();
        }
        _nikoVehWalkUntil = 0;
        return;
    }
    if (!TimeReached(_nikoVehCheckAt, now))
        return;
    _nikoVehCheckAt = now + 1500;

    Context const c = ContextOf(me);
    if (c.field == FieldKind::None)
    {
        _nikoVehWalkUntil = 0;
        return;
    }

    // walking to a claimed vehicle
    if (_nikoVehClaim)
    {
        Creature* veh = ObjectAccessor::GetCreature(*me, _nikoVehClaim);
        int8 const seat = veh ? FreeControlSeat(veh) : -1;
        if (!veh || !veh->IsAlive() || seat < 0 || me->GetExactDist2d(veh) > 70.f || CCed(me, true))
        {
            Release(_nikoVehClaim, me->GetGUID());
            _nikoVehClaim.Clear();
            _nikoVehWalkUntil = 0;
            return;
        }
        if (me->GetExactDist2d(veh) < 6.f)
        {
            Release(_nikoVehClaim, me->GetGUID());
            _nikoVehClaim.Clear();
            _nikoVehWalkUntil = 0;
            me->BotStopMovement();
            if (me->IsMounted())
                DismountBot();
            removeShapeshiftForm();
            me->EnterVehicle(veh, seat);
            return;
        }
        _nikoVehWalkUntil = now + 3500;
        me->GetMotionMaster()->MovePoint(0, veh->GetPosition(), true);
        return;
    }

    if (me->GetVictim() && me->GetDistance(me->GetVictim()) < 10.f)
        return; // busy fighting

    // Wintergrasp attackers build one at a workshop when the side has room for more
    if (Creature* eng = BuildEngineer(me, c))
    {
        if (me->GetExactDist2d(eng) > 8.f)
        {
            if (!FindVehicle(me, c) && TimeReached(_nikoVehBuildAt, now))
            {
                _nikoVehWalkUntil = now + 3500;
                me->GetMotionMaster()->MovePoint(0, eng->GetPosition(), true);
                return;
            }
        }
        else if (TakeBuildTurn(c.team, now))
        {
            _nikoVehBuildAt = now + 60000;
            static uint32 const choice[] = { SPELL_BUILD_DEMOLISHER, SPELL_BUILD_CATAPULT, 0 };
            uint32 spell = choice[urand(0, 2)];
            if (!spell)
                spell = c.team == TEAM_ALLIANCE ? SPELL_BUILD_SIEGE_ALLIANCE : SPELL_BUILD_SIEGE_HORDE;
            eng->CastSpell(me, spell, true);
            _nikoVehWalkUntil = 0;
            return;
        }
    }

    if (Creature* veh = FindVehicle(me, c))
    {
        if (Claim(veh->GetGUID(), me->GetGUID(), now))
        {
            _nikoVehClaim = veh->GetGUID();
            _nikoVehWalkUntil = now + 3500;
            me->GetMotionMaster()->MovePoint(0, veh->GetPosition(), true);
        }
    }
}

bool bot_ai::_nikoVehicleBusy() const
{
    return (IAmFree() && me->GetVehicle()) || (_nikoVehWalkUntil && !TimeReached(_nikoVehWalkUntil, getMSTime()));
}
