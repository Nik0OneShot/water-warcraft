/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Strand of the Ancients and Isle of Conquest for bots - see nikocraft_siege_bg.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_siege_bg.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "botwanderful.h"
#include "BattlegroundIC.h"
#include "BattlegroundSA.h"
#include "Containers.h"
#include "Creature.h"
#include "GameObject.h"
#include "Map.h"
#include "Random.h"
#include "Timer.h"

#include <cfloat>
#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

namespace NikoCraftSiege
{
    static constexpr uint32 MAP_SA = 607;
    static constexpr uint32 MAP_IC = 628;

    enum class Kind : uint8
    {
        Normal,
        GateOut,
        GateIn,
        PadIn,
        PadOut
    };

    struct NodeInfo
    {
        uint32 id = 0;
        uint8 zone = 0;
        Kind kind = Kind::Normal;
        int8 gate = -1;                  // SotA: BG_SA_*_GATE, IoC: BG_IC_* GateStatus index
        TeamId padTeam = TEAM_NEUTRAL;   // IoC teleporter owner
        float x = 0.f, y = 0.f, z = 0.f;
    };

    struct Plan
    {
        uint32 mapId = 0;
        size_t count = 0;
        std::unordered_map<uint32, NodeInfo> info;
        std::unordered_map<std::string, uint32> named;
        std::vector<NodeInfo> list;

        NodeInfo const* Info(uint32 id) const
        {
            auto it = info.find(id);
            return it != info.end() ? &it->second : nullptr;
        }
        uint32 Named(std::string const& name) const
        {
            auto it = named.find(name);
            return it != named.end() ? it->second : 0;
        }
    };

    static std::mutex _lock;
    static std::shared_ptr<Plan const> _plans[2];

    bool IsSiegeBG(Battleground const* bg)
    {
        if (!bg)
            return false;
        BattlegroundTypeId const type = bg->GetBgTypeID();
        return type == BATTLEGROUND_SA || type == BATTLEGROUND_IC;
    }

    static int8 SAGateFromName(std::string const& n)
    {
        static std::pair<char const*, int8> const gates[] = {
            { "SotA Green Gate", BG_SA_GREEN_GATE }, { "SotA Yellow Gate", BG_SA_YELLOW_GATE }, { "SotA Blue Gate", BG_SA_BLUE_GATE },
            { "SotA Red Gate", BG_SA_RED_GATE }, { "SotA Purple Gate", BG_SA_PURPLE_GATE }, { "SotA Ancient Gate", BG_SA_ANCIENT_GATE } };
        for (auto const& [prefix, gate] : gates)
            if (n.starts_with(prefix))
                return gate;
        return -1;
    }

    static int8 ICGateFromName(std::string const& n)
    {
        static std::pair<char const*, int8> const gates[] = {
            { "IoC Alliance Front Gate", BG_IC_A_FRONT }, { "IoC Alliance West Gate", BG_IC_A_WEST }, { "IoC Alliance East Gate", BG_IC_A_EAST },
            { "IoC Horde Front Gate", BG_IC_H_FRONT }, { "IoC Horde West Gate", BG_IC_H_WEST }, { "IoC Horde East Gate", BG_IC_H_EAST } };
        for (auto const& [prefix, gate] : gates)
            if (n.starts_with(prefix))
                return gate;
        return -1;
    }

    // the node table of a siege map, rebuilt when the node count changes (a reload)
    static std::shared_ptr<Plan const> GetPlan(uint32 mapId)
    {
        if (mapId != MAP_SA && mapId != MAP_IC)
            return nullptr;
        uint8 const slot = mapId == MAP_SA ? 0 : 1;
        size_t const count = WanderNode::GetMapWPsCount(mapId);

        std::lock_guard<std::mutex> lock(_lock);
        if (_plans[slot] && _plans[slot]->count == count)
            return _plans[slot];

        auto plan = std::make_shared<Plan>();
        plan->mapId = mapId;
        plan->count = count;
        uint32 const base = mapId == MAP_SA ? 60000 : 61000;
        uint32 const stride = mapId == MAP_SA ? 100 : 300;
        WanderNode::DoForAllMapWPs(mapId, [&](WanderNode const* wp) {
            NodeInfo ni;
            ni.id = wp->GetWPId();
            ni.zone = (ni.id >= base && ni.id < base + stride * 10) ? uint8((ni.id - base) / stride) : 0;
            ni.x = wp->GetPositionX();
            ni.y = wp->GetPositionY();
            ni.z = wp->GetPositionZ();
            std::string const& name = wp->GetName();
            bool const out = name.ends_with("(outside)");
            bool const in = name.ends_with("(inside)");
            if (name.find(" Gate (") != std::string::npos)
            {
                ni.gate = mapId == MAP_SA ? SAGateFromName(name) : ICGateFromName(name);
                if (ni.gate >= 0)
                    ni.kind = out ? Kind::GateOut : Kind::GateIn;
            }
            else if (name.find(" Teleporter ") != std::string::npos && (in || out))
            {
                ni.kind = out ? Kind::PadOut : Kind::PadIn;
                ni.padTeam = name.starts_with("IoC Alliance") ? TEAM_ALLIANCE : TEAM_HORDE;
            }
            plan->named[name] = ni.id;
            plan->info[ni.id] = ni;
            plan->list.push_back(ni);
        });
        _plans[slot] = plan;
        return plan;
    }

    // ---- battle state ----------------------------------------------------------------------------
    struct State
    {
        Battleground* bg = nullptr;
        BattlegroundSA* sa = nullptr;
        BattlegroundIC* ic = nullptr;

        bool GateDestroyed(int8 gate) const
        {
            if (gate < 0)
                return false;
            return sa ? sa->NikoGateDestroyed(uint8(gate)) : ic ? ic->NikoGateDestroyed(uint8(gate)) : false;
        }
    };

    static State StateOf(Battleground* bg)
    {
        State s;
        s.bg = bg;
        if (bg && bg->GetBgTypeID() == BATTLEGROUND_SA)
            s.sa = static_cast<BattlegroundSA*>(bg);
        else if (bg && bg->GetBgTypeID() == BATTLEGROUND_IC)
            s.ic = static_cast<BattlegroundIC*>(bg);
        return s;
    }

    // can a bot of this team walk the link a -> b
    static bool EdgeOk(Plan const& plan, State const& st, TeamId team, uint32 faction, WanderNode const* a, WanderNode const* b)
    {
        if (!bot_ai::IsWanderNodeAvailableForBotFaction(b, faction, false))
            return false;
        NodeInfo const* ia = plan.Info(a->GetWPId());
        NodeInfo const* ib = plan.Info(b->GetWPId());
        if (!ia || !ib || ia->zone == ib->zone)
            return true;
        bool const gates = (ia->kind == Kind::GateOut || ia->kind == Kind::GateIn) && (ib->kind == Kind::GateOut || ib->kind == Kind::GateIn) && ia->gate == ib->gate;
        if (gates)
            return st.GateDestroyed(ia->gate);
        bool const pads = (ia->kind == Kind::PadIn || ia->kind == Kind::PadOut) && (ib->kind == Kind::PadIn || ib->kind == Kind::PadOut);
        if (pads)
            return ia->padTeam == team;
        return false;
    }

    // first hop of the shortest allowed route from -> target (nullptr: unreachable)
    static WanderNode const* NextHop(Plan const& plan, State const& st, TeamId team, uint32 faction, WanderNode const* from, uint32 targetId)
    {
        if (!from)
            return nullptr;
        if (from->GetWPId() == targetId)
            return from;

        using QE = std::pair<float, WanderNode const*>;
        auto cmp = [](QE const& a, QE const& b) { return a.first > b.first; };
        std::priority_queue<QE, std::vector<QE>, decltype(cmp)> q(cmp);
        std::unordered_map<uint32, float> dist;
        std::unordered_map<uint32, WanderNode const*> first;
        dist[from->GetWPId()] = 0.f;
        q.push({ 0.f, from });
        while (!q.empty())
        {
            QE const top = q.top();
            q.pop();
            WanderNode const* n = top.second;
            if (top.first > dist[n->GetWPId()])
                continue;
            if (n->GetWPId() == targetId)
                return first[n->GetWPId()];
            for (WanderNode::WanderNodeLink const& l : n->GetLinks())
            {
                WanderNode const* m = l.wp;
                if (!m || !EdgeOk(plan, st, team, faction, n, m))
                    continue;
                float const nd = top.first + n->GetExactDist(m);
                auto it = dist.find(m->GetWPId());
                if (it == dist.end() || nd < it->second)
                {
                    dist[m->GetWPId()] = nd;
                    first[m->GetWPId()] = n == from ? m : first[n->GetWPId()];
                    q.push({ nd, m });
                }
            }
        }
        return nullptr;
    }

    // ---- zones of positions (who can fight whom) -------------------------------------------------
    static uint8 ZoneAt(Plan const& plan, Position const& p)
    {
        if (plan.mapId == MAP_IC)
        {
            // the keep walls belong to the gate objects, so the keeps are plain rectangles
            if (p.GetPositionX() >= 200.f && p.GetPositionX() <= 413.5f && p.GetPositionY() >= -903.33f && p.GetPositionY() <= -762.75f)
                return 1;
            if (p.GetPositionX() >= 1150.9f && p.GetPositionX() <= 1400.f && p.GetPositionY() >= -851.16f && p.GetPositionY() <= -676.95f)
                return 2;
            return 0;
        }
        float best = FLT_MAX;
        uint8 zone = 0;
        for (NodeInfo const& n : plan.list)
        {
            float const dx = n.x - p.GetPositionX(), dy = n.y - p.GetPositionY(), dz = (n.z - p.GetPositionZ()) * 2.f;
            float const d = dx * dx + dy * dy + dz * dz;
            if (d < best)
            {
                best = d;
                zone = n.zone;
            }
        }
        return zone;
    }

    static bool ZonesConnected(Plan const& plan, State const& st, uint8 za, uint8 zb)
    {
        if (za == zb)
            return true;
        if (plan.mapId == MAP_IC)
        {
            auto keepOpen = [&st](uint8 keep) {
                return keep == 1 ? (st.GateDestroyed(BG_IC_A_FRONT) || st.GateDestroyed(BG_IC_A_WEST) || st.GateDestroyed(BG_IC_A_EAST)) :
                                   (st.GateDestroyed(BG_IC_H_FRONT) || st.GateDestroyed(BG_IC_H_WEST) || st.GateDestroyed(BG_IC_H_EAST));
            };
            return (za == 0 || keepOpen(za)) && (zb == 0 || keepOpen(zb));
        }
        // SotA: 0 -(green|blue)- 1 -(purple|red)- 2 -(yellow)- 3 -(ancient)- 4
        uint8 const lo = std::min(za, zb), hi = std::max(za, zb);
        for (uint8 z = lo; z < hi; ++z)
        {
            bool open = false;
            switch (z)
            {
                case 0: open = st.GateDestroyed(BG_SA_GREEN_GATE) || st.GateDestroyed(BG_SA_BLUE_GATE); break;
                case 1: open = st.GateDestroyed(BG_SA_PURPLE_GATE) || st.GateDestroyed(BG_SA_RED_GATE); break;
                case 2: open = st.GateDestroyed(BG_SA_YELLOW_GATE); break;
                case 3: open = st.GateDestroyed(BG_SA_ANCIENT_GATE); break;
                default: break;
            }
            if (!open)
                return false;
        }
        return true;
    }

    static WanderNode const* NodeById(uint32 mapId, uint32 id)
    {
        return id ? WanderNode::FindInMapWPs(mapId, id) : nullptr;
    }

    // ---- objectives ------------------------------------------------------------------------------
    static std::string SAGateName(uint8 gate, bool outside)
    {
        static char const* const names[] = { "Green", "Yellow", "Blue", "Red", "Purple", "Ancient" };
        return std::string("SotA ") + names[gate] + " Gate (" + (outside ? "outside)" : "inside)");
    }

    static std::string SATarget(State const& st, TeamId team, uint32 entry)
    {
        BattlegroundSA* sa = st.sa;
        bool const d[6] = { sa->NikoGateDestroyed(0), sa->NikoGateDestroyed(1), sa->NikoGateDestroyed(2),
                            sa->NikoGateDestroyed(3), sa->NikoGateDestroyed(4), sa->NikoGateDestroyed(5) };
        if (team == sa->NikoAttackers())
        {
            uint8 const lane = entry % 2;
            bool const capper = entry % 3 == 0;
            if (d[BG_SA_ANCIENT_GATE])
                return "SotA Titan Relic";
            if (d[BG_SA_YELLOW_GATE])
                return SAGateName(BG_SA_ANCIENT_GATE, true);
            if (d[BG_SA_PURPLE_GATE] || d[BG_SA_RED_GATE])
            {
                if (capper && sa->NikoGraveyardOwner(BG_SA_CENTRAL_CAPTURABLE_GY) != team)
                    return "SotA Central Graveyard Flag";
                return SAGateName(BG_SA_YELLOW_GATE, true);
            }
            if (d[BG_SA_GREEN_GATE] || d[BG_SA_BLUE_GATE])
            {
                uint8 const open = lane == 0 ? (d[BG_SA_GREEN_GATE] ? BG_SA_GREEN_GATE : BG_SA_BLUE_GATE) :
                                               (d[BG_SA_BLUE_GATE] ? BG_SA_BLUE_GATE : BG_SA_GREEN_GATE);
                if (capper)
                {
                    uint8 const gy = open == BG_SA_GREEN_GATE ? BG_SA_LEFT_CAPTURABLE_GY : BG_SA_RIGHT_CAPTURABLE_GY;
                    if (sa->NikoGraveyardOwner(gy) != team)
                        return open == BG_SA_GREEN_GATE ? "SotA West Graveyard Flag" : "SotA East Graveyard Flag";
                }
                return SAGateName(lane == 0 ? BG_SA_PURPLE_GATE : BG_SA_RED_GATE, true);
            }
            return SAGateName(lane == 0 ? BG_SA_GREEN_GATE : BG_SA_BLUE_GATE, true);
        }

        // defenders: in front of the gates the attackers can reach
        std::vector<uint8> frontier;
        bool reach1 = d[BG_SA_GREEN_GATE] || d[BG_SA_BLUE_GATE];
        bool reach2 = reach1 && (d[BG_SA_PURPLE_GATE] || d[BG_SA_RED_GATE]);
        bool reach3 = reach2 && d[BG_SA_YELLOW_GATE];
        for (uint8 g : { uint8(BG_SA_GREEN_GATE), uint8(BG_SA_BLUE_GATE) })
            if (!d[g])
                frontier.push_back(g);
        if (reach1)
            for (uint8 g : { uint8(BG_SA_PURPLE_GATE), uint8(BG_SA_RED_GATE) })
                if (!d[g])
                    frontier.push_back(g);
        if (reach2 && !d[BG_SA_YELLOW_GATE])
            frontier.push_back(BG_SA_YELLOW_GATE);
        if (reach3 && !d[BG_SA_ANCIENT_GATE])
            frontier.push_back(BG_SA_ANCIENT_GATE);
        if (frontier.empty())
            return "SotA Titan Relic";
        return SAGateName(frontier[entry % frontier.size()], true);
    }

    static char const* const ICBanners[5] = { "IoC Refinery Banner", "IoC Quarry Banner", "IoC Docks Banner", "IoC Hangar Banner", "IoC Workshop Banner" };

    static std::string ICTarget(Plan const& plan, State const& st, TeamId team, uint32 entry, Position const& me)
    {
        BattlegroundIC* ic = st.ic;
        TeamId const enemy = team == TEAM_ALLIANCE ? TEAM_HORDE : TEAM_ALLIANCE;
        if (entry % 10 < 4)
        {
            // base team: the nearest base we don't hold (and aren't already taking), else guard one
            std::string best;
            float bestDist = FLT_MAX;
            for (uint8 i = NODE_TYPE_REFINERY; i <= NODE_TYPE_WORKSHOP; ++i)
            {
                if (ic->NikoNodeClaimant(i) == team)
                    continue;
                NodeInfo const* n = plan.Info(plan.Named(ICBanners[i]));
                if (!n)
                    continue;
                float const dist = me.GetExactDist2d(n->x, n->y);
                if (dist < bestDist)
                {
                    bestDist = dist;
                    best = ICBanners[i];
                }
            }
            return best.empty() ? std::string(ICBanners[entry % 5]) : best;
        }

        // siege team: the enemy front gate, then the keep banner and the enemy leader
        bool const keepOpen = enemy == TEAM_ALLIANCE ?
            (st.GateDestroyed(BG_IC_A_FRONT) || st.GateDestroyed(BG_IC_A_WEST) || st.GateDestroyed(BG_IC_A_EAST)) :
            (st.GateDestroyed(BG_IC_H_FRONT) || st.GateDestroyed(BG_IC_H_WEST) || st.GateDestroyed(BG_IC_H_EAST));
        if (keepOpen)
        {
            uint8 const keepNode = enemy == TEAM_ALLIANCE ? NODE_TYPE_GRAVEYARD_A : NODE_TYPE_GRAVEYARD_H;
            if (entry % 3 == 0 && ic->NikoNodeClaimant(keepNode) != team)
                return enemy == TEAM_ALLIANCE ? "IoC Alliance Keep Banner" : "IoC Horde Keep Banner";
            return enemy == TEAM_ALLIANCE ? "IoC High Commander Halford Wyrmbane" : "IoC Overlord Agmar";
        }
        return enemy == TEAM_ALLIANCE ? "IoC Alliance Front Gate (outside)" : "IoC Horde Front Gate (outside)";
    }
}

using namespace NikoCraftSiege;

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

WanderNode const* bot_ai::_nikoSiegeTarget() const
{
    Battleground* bg = GetBG();
    if (!bg || bg->GetStatus() != STATUS_IN_PROGRESS || !_travel_node_cur)
        return nullptr;
    std::shared_ptr<Plan const> plan = GetPlan(me->GetMapId());
    if (!plan)
        return nullptr;
    State const st = StateOf(bg);
    TeamId const team = bg->GetBotTeamId(me->GetGUID());
    std::string name;
    if (st.sa)
    {
        if (!st.sa->NikoRoundInProgress())
            return nullptr;
        name = SATarget(st, team, me->GetEntry());
    }
    else if (st.ic)
        name = ICTarget(*plan, st, team, me->GetEntry(), *me);
    return NodeById(me->GetMapId(), plan->Named(name));
}

WanderNode const* bot_ai::_nikoSiegeNextNode() const
{
    WanderNode const* cur = _travel_node_cur;
    WanderNode const* target = _nikoSiegeTarget();
    if (!target || target == cur)
        return cur; // hold

    std::shared_ptr<Plan const> plan = GetPlan(me->GetMapId());
    Battleground* bg = GetBG();
    if (!plan || !bg)
        return cur;
    State const st = StateOf(bg);
    TeamId const team = bg->GetBotTeamId(me->GetGUID());
    if (WanderNode const* hop = NextHop(*plan, st, team, me->GetFaction(), cur, target->GetWPId()))
        return hop;

    // can't get there (yet): move around where we are
    std::vector<WanderNode const*> options;
    for (WanderNode::WanderNodeLink const& l : cur->GetLinks())
        if (l.wp && EdgeOk(*plan, st, team, me->GetFaction(), cur, l.wp))
            options.push_back(l.wp);
    return options.empty() ? cur : Bcore::Containers::SelectRandomContainerElement(options);
}

bool bot_ai::_nikoSiegeBlocked(Unit const* target) const
{
    if (!target || !me->GetMap()->IsBattleground())
        return false;
    Battleground* bg = GetBG();
    if (!IsSiegeBG(bg))
        return false;
    std::shared_ptr<Plan const> plan = GetPlan(me->GetMapId());
    if (!plan || plan->list.empty())
        return false;
    State const st = StateOf(bg);
    return !ZonesConnected(*plan, st, ZoneAt(*plan, *me), ZoneAt(*plan, *target));
}

void bot_ai::_nikoSiegeNodeReached()
{
    Battleground* bg = GetBG();
    if (!bg || !_travel_node_cur || bg->GetStatus() != STATUS_IN_PROGRESS)
        return;
    std::shared_ptr<Plan const> plan = GetPlan(me->GetMapId());
    if (!plan)
        return;
    State const st = StateOf(bg);
    TeamId const team = bg->GetBotTeamId(me->GetGUID());
    WanderNode const* cur = _travel_node_cur;
    NodeInfo const* ci = plan->Info(cur->GetWPId());
    WanderNode const* target = _nikoSiegeTarget();
    uint32 const now = getMSTime();

    auto moveTo = [this, cur](WanderNode const* node) {
        me->NearTeleportTo(node->GetPositionX(), node->GetPositionY(), node->GetPositionZ(), me->GetOrientation());
        _travel_node_last = cur;
        _travel_node_cur = node;
        homepos.Relocate(node->GetPositionX(), node->GetPositionY(), node->GetPositionZ(), node->GetOrientation());
        _nikoSiegeActionNode = 0;
    };

    // IoC keep teleporters
    if (ci && (ci->kind == Kind::PadIn || ci->kind == Kind::PadOut) && target)
    {
        WanderNode const* hop = NextHop(*plan, st, team, me->GetFaction(), cur, target->GetWPId());
        NodeInfo const* hi = hop ? plan->Info(hop->GetWPId()) : nullptr;
        if (hi && hi->zone != ci->zone && (hi->kind == Kind::PadIn || hi->kind == Kind::PadOut))
        {
            moveTo(hop);
            return;
        }
    }

    // SotA defenders use the defender portals to get in front of a gate they can't walk to
    if (st.sa && team != st.sa->NikoAttackers() && target && target != cur &&
        !NextHop(*plan, st, team, me->GetFaction(), cur, target->GetWPId()))
    {
        moveTo(target);
        return;
    }

    if (!target || target != cur)
    {
        _nikoSiegeActionNode = 0;
        return;
    }

    // at the objective: first arrival starts the timer (3 seconds to use a banner, then a charge every 5)
    if (_nikoSiegeActionNode != cur->GetWPId())
    {
        _nikoSiegeActionNode = cur->GetWPId();
        _nikoSiegeActionAt = now + 3000;
        return;
    }
    if (int32(now - _nikoSiegeActionAt) < 0)
        return;
    _nikoSiegeActionAt = now + 5000;

    std::string const& name = cur->GetName();
    auto useObject = [this, bg](GameObject* go) {
        if (!go || !go->IsInWorld())
            return;
        if (me->IsMounted())
            DismountBot();
        me->SetFacingToObject(go);
        me->HandleEmoteCommand(EMOTE_ONESHOT_KNEEL);
        bg->EventBotClickedOnFlag(me, go);
    };
    auto plant = [this](GameObject* gate, float pct) {
        if (!gate || !gate->IsInWorld() || !gate->IsDestructibleBuilding())
            return;
        uint32 const maxHealth = gate->GetGOValue()->Building.MaxHealth;
        if (!maxHealth || !gate->GetGOValue()->Building.Health)
            return;
        if (me->IsMounted())
            DismountBot();
        me->SetFacingToObject(gate);
        me->HandleEmoteCommand(EMOTE_ONESHOT_ATTACK1H);
        gate->ModifyHealth(-int32(std::max<uint32>(1u, uint32(maxHealth * pct))), me);
    };

    if (st.sa)
    {
        if (team != st.sa->NikoAttackers())
            return;
        if (ci && ci->kind == Kind::GateOut && !st.GateDestroyed(ci->gate))
            plant(st.sa->GetBGObject(uint32(ci->gate)), 0.01f);
        else if (name == "SotA West Graveyard Flag")
            useObject(st.sa->GetBGObject(BG_SA_LEFT_FLAG));
        else if (name == "SotA East Graveyard Flag")
            useObject(st.sa->GetBGObject(BG_SA_RIGHT_FLAG));
        else if (name == "SotA Central Graveyard Flag")
            useObject(st.sa->GetBGObject(BG_SA_CENTRAL_FLAG));
        else if (name == "SotA Titan Relic")
            useObject(st.sa->GetBGObject(BG_SA_TITAN_RELIC));
    }
    else if (st.ic)
    {
        if (ci && ci->kind == Kind::GateOut && !st.GateDestroyed(ci->gate))
        {
            bool const enemyGate = team == TEAM_ALLIANCE ? (ci->gate == BG_IC_H_FRONT || ci->gate == BG_IC_H_WEST || ci->gate == BG_IC_H_EAST) :
                                                          (ci->gate == BG_IC_A_FRONT || ci->gate == BG_IC_A_WEST || ci->gate == BG_IC_A_EAST);
            if (enemyGate)
                plant(st.ic->NikoGate(uint8(ci->gate)), 0.004f);
            return;
        }
        for (uint8 i = NODE_TYPE_REFINERY; i <= NODE_TYPE_WORKSHOP; ++i)
            if (name == ICBanners[i] && st.ic->NikoNodeClaimant(i) != team)
                useObject(st.ic->NikoNodeBanner(i));
        if (name == "IoC Alliance Keep Banner" && st.ic->NikoNodeClaimant(NODE_TYPE_GRAVEYARD_A) != team)
            useObject(st.ic->NikoNodeBanner(NODE_TYPE_GRAVEYARD_A));
        else if (name == "IoC Horde Keep Banner" && st.ic->NikoNodeClaimant(NODE_TYPE_GRAVEYARD_H) != team)
            useObject(st.ic->NikoNodeBanner(NODE_TYPE_GRAVEYARD_H));
    }
}

void bot_ai::NikoSiegeRelocate(Position const& pos, bool hold)
{
    me->NearTeleportTo(pos.GetPositionX(), pos.GetPositionY(), pos.GetPositionZ(), pos.GetOrientation());
    WanderNode const* best = nullptr;
    float bestDist = FLT_MAX;
    WanderNode::DoForAllMapWPs(me->GetMapId(), [&pos, &best, &bestDist](WanderNode const* wp) {
        float const d = pos.GetExactDist(wp);
        if (d < bestDist)
        {
            bestDist = d;
            best = wp;
        }
    });
    if (best)
    {
        _travel_node_last = nullptr;
        _travel_node_cur = best;
        homepos.Relocate(best->GetPositionX(), best->GetPositionY(), best->GetPositionZ(), best->GetOrientation());
    }
    evadeDelayTimer = 0;
    _nikoSiegeActionNode = 0;
    if (hold)
        SetBotCommandState(BOT_COMMAND_STAY);
}
