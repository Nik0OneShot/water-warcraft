/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Battleground roles and adaptive strategy - see nikocraft_bg_brain.h.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_bg_brain.h"
#include "nikocraft_bot_bond.h"
#include "bot_ai.h"
#include "botwanderful.h"
#include "Battleground.h"
#include "BattlegroundAB.h"
#include "BattlegroundEY.h"
#include "BattlegroundWS.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "Random.h"
#include "StringFormat.h"
#include "Timer.h"
#include "WorldPacket.h"

#include <algorithm>
#include <functional>
#include <map>
#include <mutex>
#include <unordered_map>

namespace NikoCraftBGBrain
{
    static bool _enabled = true;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.BGRoles.Enable", true);
    }

    bool Enabled() { return _enabled; }
}

namespace
{
    enum Role : uint8
    {
        ROLE_NONE = 0,
        ROLE_RUNNER,    // WSG: goes for the enemy flag
        ROLE_ESCORT,    // WSG: stays with our flag carrier
        ROLE_DEFENDER,  // WSG: guards our flag room
        ROLE_HUNTER,    // WSG: chases their flag carrier / helps ours
        ROLE_ATTACKER,  // AB/EY: takes bases (stock logic)
        ROLE_GUARD      // AB/EY: defends an owned base
    };

    enum Mode : uint8
    {
        MODE_BALANCED = 0,
        MODE_HOLD,      // AB/EY: we own most bases / WSG: ahead
        MODE_ALL_IN     // AB/EY: we own 0-1 bases / WSG: behind
    };

    char const* RoleName(uint8 role)
    {
        switch (role)
        {
            case ROLE_RUNNER:   return "Runner";
            case ROLE_ESCORT:   return "Escort";
            case ROLE_DEFENDER: return "Defender";
            case ROLE_HUNTER:   return "Hunter";
            case ROLE_ATTACKER: return "Attacker";
            case ROLE_GUARD:    return "Guard";
            default:            return "-";
        }
    }

    char const* ModeName(uint8 mode)
    {
        switch (mode)
        {
            case MODE_HOLD:   return "hold";
            case MODE_ALL_IN: return "all-in";
            default:          return "balanced";
        }
    }

    struct Order
    {
        uint8 role = ROLE_NONE;
        int8 base = -1;          // guarded base (AB/EY)
        int8 reinforce = -1;     // base it was sent to help
        uint32 reinforceUntil = 0;
    };

    struct Brain
    {
        std::map<ObjectGuid, Order> orders;
        uint32 nextEval = 0;
        uint32 lastUse = 0;
        uint32 calloutAt = 0;
        uint8 mode = MODE_BALANCED;
        bool enemyHadFlag = false;
    };

    std::recursive_mutex BrainLock;
    std::unordered_map<uint64, Brain> Brains;
    std::map<std::pair<uint32, int32>, WanderNode const*> NodeCache; // (map, base or -1/-2 for WSG flag rooms) -> node

    inline bool TimeReached(uint32 stamp, uint32 now) { return !stamp || int32(now - stamp) >= 0; }
    inline uint64 Key(Battleground const* bg, TeamId team) { return (uint64(bg->GetInstanceID()) << 1) | uint64(team == TEAM_HORDE ? 1 : 0); }

    // ---- battleground layout ---------------------------------------------------------------------
    uint8 BaseCount(Battleground const* bg)
    {
        switch (bg->GetBgTypeID())
        {
            case BATTLEGROUND_AB: return BG_AB_DYNAMIC_NODES_COUNT;
            case BATTLEGROUND_EY: return EY_POINTS_MAX;
            default:              return 0;
        }
    }

    char const* BaseName(Battleground const* bg, uint8 base)
    {
        static char const* const ab[] = { "Stables", "Blacksmith", "Farm", "Lumber Mill", "Gold Mine" };
        static char const* const ey[] = { "Fel Reaver Ruins", "Blood Elf Tower", "Draenei Ruins", "Mage Tower" };
        if (bg->GetBgTypeID() == BATTLEGROUND_AB && base < BG_AB_DYNAMIC_NODES_COUNT)
            return ab[base];
        if (bg->GetBgTypeID() == BATTLEGROUND_EY && base < EY_POINTS_MAX)
            return ey[base];
        return "the base";
    }

    Position BasePos(Battleground const* bg, uint8 base)
    {
        if (bg->GetBgTypeID() == BATTLEGROUND_AB)
            return Position(BG_AB_NodePositions[base][0], BG_AB_NodePositions[base][1], BG_AB_NodePositions[base][2]);
        return Position(BG_EY_TriggerPositions[base][0], BG_EY_TriggerPositions[base][1], BG_EY_TriggerPositions[base][2]);
    }

    bool BaseOwned(Battleground* bg, uint8 base, TeamId team)
    {
        if (BattlegroundAB* ab = bg->GetBgTypeID() == BATTLEGROUND_AB ? dynamic_cast<BattlegroundAB*>(bg) : nullptr)
            return ab->IsNodeOccupied(base, team);
        if (BattlegroundEY* ey = bg->GetBgTypeID() == BATTLEGROUND_EY ? dynamic_cast<BattlegroundEY*>(bg) : nullptr)
            return ey->GetPointOwner(base) == team;
        return false;
    }

    // the wander node at a base (AB/EY) or at a team's flag room (WSG, key -1 Alliance / -2 Horde)
    WanderNode const* CachedNode(uint32 mapId, int32 key, std::function<WanderNode const*()> const& find)
    {
        auto it = NodeCache.find({ mapId, key });
        if (it != NodeCache.end())
            return it->second;
        WanderNode const* node = find();
        NodeCache[{ mapId, key }] = node;
        return node;
    }

    WanderNode const* BaseNode(Battleground const* bg, uint8 base)
    {
        return CachedNode(bg->GetMapId(), base, [bg, base]() -> WanderNode const* {
            Position const pos = BasePos(bg, base);
            WanderNode const* best = nullptr;
            float bestDist = 40.f;
            WanderNode::DoForAllMapWPs(bg->GetMapId(), [&](WanderNode const* wp) {
                float const d = wp->GetExactDist2d(pos.m_positionX, pos.m_positionY) - (wp->HasFlag(BotWPFlags::BOTWP_FLAG_BG_FLAG_PICKUP_TARGET) ? 10.f : 0.f);
                if (d < bestDist)
                {
                    bestDist = d;
                    best = wp;
                }
            });
            return best;
        });
    }

    WanderNode const* FlagRoomNode(Battleground const* bg, TeamId team)
    {
        return CachedNode(bg->GetMapId(), team == TEAM_ALLIANCE ? -1 : -2, [bg, team]() -> WanderNode const* {
            return WanderNode::FindInMapWPs(bg->GetMapId(), [team](WanderNode const* wp) {
                return wp->HasFlag(BotWPFlags::BOTWP_FLAG_BG_FLAG_PICKUP_TARGET) &&
                    wp->HasAllFlags(team == TEAM_ALLIANCE ? BotWPFlags::BOTWP_FLAG_ALLIANCE_FLAG_PICKUP_TARGET : BotWPFlags::BOTWP_FLAG_HORDE_FLAG_PICKUP_TARGET);
            });
        });
    }

    // ---- team ------------------------------------------------------------------------------------
    std::vector<Creature*> TeamBots(Battleground* bg, TeamId team)
    {
        std::vector<Creature*> out;
        Map* map = bg->GetBgMap();
        if (!map)
            return out;
        for (auto const& [guid, info] : bg->GetBots())
            if (info.Team == team)
                if (Creature* c = map->GetCreature(guid))
                    if (c->IsInWorld() && c->IsWandererBot() && c->IsFreeBot() && c->GetBotAI())
                        out.push_back(c);
        return out;
    }

    std::vector<Unit*> Enemies(Battleground* bg, TeamId team)
    {
        std::vector<Unit*> out;
        Map* map = bg->GetBgMap();
        if (!map)
            return out;
        for (auto const& [guid, player] : bg->GetPlayers())
            if (player && player->IsInWorld() && player->IsAlive() && player->GetBgTeamId() != team)
                out.push_back(player);
        for (auto const& [guid, info] : bg->GetBots())
            if (info.Team != team)
                if (Creature* c = map->GetCreature(guid))
                    if (c->IsInWorld() && c->IsAlive())
                        out.push_back(c);
        return out;
    }

    float Suit(Creature const* c, uint8 role)
    {
        bot_ai const* ai = c->GetBotAI();
        uint8 const cls = c->GetBotClass();
        bool const healer = ai->HasRole(BOT_ROLE_HEAL);
        uint8 const courage = NikoCraftBond::GetPersonality(c->GetEntry()).courage;
        float s = 0.f;
        switch (role)
        {
            case ROLE_RUNNER:
                if (healer)
                    s = -5.f;
                else
                    switch (cls)
                    {
                        case BOT_CLASS_DRUID: s = 10.f; break;
                        case BOT_CLASS_ROGUE: s = 8.f; break;
                        case BOT_CLASS_WARRIOR: case BOT_CLASS_PALADIN: s = 7.f; break;
                        case BOT_CLASS_DEATH_KNIGHT: case BOT_CLASS_SHAMAN: s = 6.f; break;
                        default: s = 3.f; break;
                    }
                s += courage == NikoCraftBond::COURAGE_BRAVE ? 2.f : courage == NikoCraftBond::COURAGE_CAUTIOUS ? -2.f : 0.f;
                s += ai->GetSkillValue() * 3.f;
                break;
            case ROLE_DEFENDER:
            case ROLE_GUARD:
                if (healer)
                    s = 8.f;
                else
                    switch (cls)
                    {
                        case BOT_CLASS_PALADIN: case BOT_CLASS_WARRIOR: case BOT_CLASS_DEATH_KNIGHT: s = 6.f; break;
                        case BOT_CLASS_HUNTER: case BOT_CLASS_MAGE: s = 5.f; break;
                        default: s = 3.f; break;
                    }
                s += courage == NikoCraftBond::COURAGE_CAUTIOUS ? 2.f : courage == NikoCraftBond::COURAGE_BRAVE ? -1.f : 0.f;
                break;
            case ROLE_ESCORT:
                s = healer ? 9.f : 4.f;
                break;
            default:
                break;
        }
        return s + frand(0.f, 0.5f);
    }

    void Callout(Battleground* bg, TeamId team, Creature* bot, std::string const& text)
    {
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_MONSTER_PARTY, LANG_UNIVERSAL, bot, nullptr, text);
        bg->SendPacketToTeam(team, &data);
    }

    // keep `want` bots in `role`: demote extras to `fallback`, promote the best fitting from the pool roles
    void AssignRole(Brain& brain, std::vector<Creature*> const& bots, uint8 role, uint32 want, uint8 fallback, std::initializer_list<uint8> pool)
    {
        std::vector<Creature*> have;
        for (Creature* b : bots)
            if (brain.orders[b->GetGUID()].role == role)
                have.push_back(b);
        std::ranges::sort(have, [role](Creature const* a, Creature const* b) { return Suit(a, role) < Suit(b, role); });
        while (have.size() > want)
        {
            brain.orders[have.front()->GetGUID()].role = fallback;
            have.erase(have.begin());
        }
        while (have.size() < want)
        {
            Creature* best = nullptr;
            float bestSuit = -1000.f;
            for (Creature* b : bots)
            {
                uint8 const r = brain.orders[b->GetGUID()].role;
                if (std::find(pool.begin(), pool.end(), r) == pool.end())
                    continue;
                float const s = Suit(b, role);
                if (s > bestSuit)
                {
                    bestSuit = s;
                    best = b;
                }
            }
            if (!best)
                break;
            brain.orders[best->GetGUID()].role = role;
            have.push_back(best);
        }
    }

    void EvaluateWS(Battleground* bg, TeamId team, Brain& brain, std::vector<Creature*> const& bots)
    {
        uint32 const n = uint32(bots.size());
        if (!n)
            return;

        int32 const diff = int32(bg->GetTeamScore(team)) - int32(bg->GetTeamScore(Battleground::GetOtherTeamId(team)));
        uint32 runners = n >= 8 ? 2 : 1;
        uint32 defenders = n >= 3 ? std::max<uint32>(1, n / 5) : 0;
        uint32 escorts = n >= 4 ? std::max<uint32>(1, n / 5) : 0;
        brain.mode = MODE_BALANCED;
        if (diff >= 2)
        {
            brain.mode = MODE_HOLD; // protect the lead
            ++defenders;
        }
        else if (diff <= -2)
        {
            brain.mode = MODE_ALL_IN; // need captures
            defenders = std::min<uint32>(defenders, 1);
            ++runners;
        }
        runners = std::min(runners, n);
        defenders = std::min(defenders, n - runners);
        escorts = std::min(escorts, n - runners - defenders);

        for (Creature* b : bots)
            if (brain.orders[b->GetGUID()].role == ROLE_NONE || brain.orders[b->GetGUID()].role >= ROLE_ATTACKER)
                brain.orders[b->GetGUID()].role = ROLE_HUNTER;

        AssignRole(brain, bots, ROLE_RUNNER, runners, ROLE_HUNTER, { ROLE_HUNTER });
        AssignRole(brain, bots, ROLE_DEFENDER, defenders, ROLE_HUNTER, { ROLE_HUNTER });
        AssignRole(brain, bots, ROLE_ESCORT, escorts, ROLE_HUNTER, { ROLE_HUNTER });

        // our flag was just taken: someone shouts about it
        BattlegroundWS* ws = dynamic_cast<BattlegroundWS*>(bg);
        ObjectGuid const theirCarrier = ws ? ws->GetFlagPickerGUID(team) : ObjectGuid::Empty;
        bool const enemyHasFlag = !theirCarrier.IsEmpty();
        if (enemyHasFlag && !brain.enemyHadFlag && TimeReached(brain.calloutAt, getMSTime()))
        {
            Unit const* carrier = ObjectAccessor::GetUnit(*bots.front(), theirCarrier);
            for (Creature* b : bots)
            {
                uint8 const r = brain.orders[b->GetGUID()].role;
                if ((r == ROLE_DEFENDER || r == ROLE_HUNTER) && b->IsAlive())
                {
                    Callout(bg, team, b, carrier ? Acore::StringFormat("They have our flag! {} has it - after them!", carrier->GetName()) :
                        std::string("They have our flag! After them!"));
                    brain.calloutAt = getMSTime() + 20000;
                    break;
                }
            }
        }
        brain.enemyHadFlag = enemyHasFlag;
    }

    void EvaluateBases(Battleground* bg, TeamId team, Brain& brain, std::vector<Creature*> const& bots)
    {
        uint8 const bases = BaseCount(bg);
        uint32 const n = uint32(bots.size());
        if (!bases || !n)
            return;

        std::vector<uint8> owned;
        for (uint8 b = 0; b < bases; ++b)
            if (BaseOwned(bg, b, team))
                owned.push_back(b);

        uint8 const holdAt = 3;
        brain.mode = owned.size() >= holdAt ? MODE_HOLD : owned.size() <= 1 ? MODE_ALL_IN : MODE_BALANCED;
        uint32 const perBase = brain.mode == MODE_HOLD ? 2 : brain.mode == MODE_BALANCED ? 1 : 0;
        uint32 maxGuards = brain.mode == MODE_HOLD ? n / 2 : n * 35 / 100;

        // guards of bases we lost go back on the attack; everyone without a job attacks
        for (Creature* b : bots)
        {
            Order& o = brain.orders[b->GetGUID()];
            if (o.role != ROLE_GUARD && o.role != ROLE_ATTACKER)
                o.role = ROLE_ATTACKER;
            if (o.role == ROLE_GUARD && (o.base < 0 || std::ranges::find(owned, uint8(o.base)) == owned.end()))
            {
                o.role = ROLE_ATTACKER;
                o.base = -1;
            }
        }

        uint32 guards = 0;
        for (uint8 base : owned)
        {
            Position const pos = BasePos(bg, base);
            std::vector<Creature*> here;
            for (Creature* b : bots)
            {
                Order const& o = brain.orders[b->GetGUID()];
                if (o.role == ROLE_GUARD && o.base == int8(base))
                    here.push_back(b);
            }
            uint32 const want = std::min<uint32>(perBase, maxGuards > guards ? maxGuards - guards : 0);
            while (here.size() > want)
            {
                Order& o = brain.orders[here.back()->GetGUID()];
                o.role = ROLE_ATTACKER;
                o.base = -1;
                here.pop_back();
            }
            while (here.size() < want)
            {
                Creature* best = nullptr;
                float bestScore = -100000.f;
                for (Creature* b : bots)
                {
                    if (brain.orders[b->GetGUID()].role != ROLE_ATTACKER)
                        continue;
                    float const score = Suit(b, ROLE_GUARD) * 3.f - b->GetExactDist2d(pos.m_positionX, pos.m_positionY) / 30.f;
                    if (score > bestScore)
                    {
                        bestScore = score;
                        best = b;
                    }
                }
                if (!best)
                    break;
                Order& o = brain.orders[best->GetGUID()];
                o.role = ROLE_GUARD;
                o.base = int8(base);
                here.push_back(best);
            }
            guards += uint32(here.size());
        }

        // a base under attack: the closest teammates go help
        uint32 const now = getMSTime();
        std::vector<Unit*> const enemies = Enemies(bg, team);
        for (uint8 base : owned)
        {
            Position const pos = BasePos(bg, base);
            uint32 enemiesHere = 0, oursHere = 0;
            for (Unit const* e : enemies)
                if (e->GetExactDist2d(pos.m_positionX, pos.m_positionY) < 35.f)
                    ++enemiesHere;
            for (Creature const* b : bots)
                if (b->IsAlive() && b->GetExactDist2d(pos.m_positionX, pos.m_positionY) < 35.f)
                    ++oursHere;
            if (enemiesHere == 0)
            {
                for (Creature* b : bots)
                {
                    Order& o = brain.orders[b->GetGUID()];
                    if (o.reinforce == int8(base))
                        o.reinforce = -1;
                }
                continue;
            }
            if (enemiesHere <= oursHere)
                continue;

            uint32 coming = 0;
            for (Creature* b : bots)
            {
                Order const& o = brain.orders[b->GetGUID()];
                if (o.reinforce == int8(base) && !TimeReached(o.reinforceUntil, now))
                    ++coming;
            }
            uint32 need = std::min<uint32>(3, enemiesHere - oursHere + 1);
            need = need > coming ? need - coming : 0;

            std::vector<Creature*> helpers;
            for (Creature* b : bots)
            {
                Order const& o = brain.orders[b->GetGUID()];
                if (!b->IsAlive() || (o.reinforce >= 0 && !TimeReached(o.reinforceUntil, now)))
                    continue;
                if (o.role == ROLE_GUARD) // guards of other bases only leave if their own base is quiet
                {
                    Position const own = BasePos(bg, uint8(o.base));
                    bool threatened = false;
                    for (Unit const* e : enemies)
                        if (e->GetExactDist2d(own.m_positionX, own.m_positionY) < 35.f)
                            threatened = true;
                    if (threatened || o.base == int8(base))
                        continue;
                }
                helpers.push_back(b);
            }
            std::ranges::sort(helpers, [&pos](Creature const* a, Creature const* b) {
                return a->GetExactDist2d(pos.m_positionX, pos.m_positionY) < b->GetExactDist2d(pos.m_positionX, pos.m_positionY);
            });
            Creature* first = nullptr;
            for (std::size_t i = 0; i < helpers.size() && need > 0; ++i, --need)
            {
                Order& o = brain.orders[helpers[i]->GetGUID()];
                o.reinforce = int8(base);
                o.reinforceUntil = now + 45000;
                if (!first)
                    first = helpers[i];
            }
            if (first && TimeReached(brain.calloutAt, now))
            {
                Callout(bg, team, first, Acore::StringFormat("Heading to {}!", BaseName(bg, base)));
                brain.calloutAt = now + 20000;
            }
        }
    }

    // current order of a bot; re-evaluates the team every few seconds
    Order GetOrder(Battleground* bg, TeamId team, Creature const* bot)
    {
        std::lock_guard<std::recursive_mutex> lock(BrainLock);
        uint32 const now = getMSTime();
        Brain& brain = Brains[Key(bg, team)];
        brain.lastUse = now;
        if (TimeReached(brain.nextEval, now))
        {
            brain.nextEval = now + 3000;
            std::vector<Creature*> bots = TeamBots(bg, team);
            for (auto it = brain.orders.begin(); it != brain.orders.end();)
                it = std::ranges::none_of(bots, [&it](Creature const* b) { return b->GetGUID() == it->first; }) ? brain.orders.erase(it) : std::next(it);
            switch (bg->GetBgTypeID())
            {
                case BATTLEGROUND_WS: EvaluateWS(bg, team, brain, bots); break;
                case BATTLEGROUND_AB:
                case BATTLEGROUND_EY: EvaluateBases(bg, team, brain, bots); break;
                default: break;
            }
            for (auto it = Brains.begin(); it != Brains.end();)
                it = (now - it->second.lastUse > 600000) ? Brains.erase(it) : std::next(it);
        }
        auto bit = Brains.find(Key(bg, team));
        if (bit == Brains.end())
            return Order();
        auto oit = bit->second.orders.find(bot->GetGUID());
        return oit != bit->second.orders.end() ? oit->second : Order();
    }

    bool Supported(Battleground const* bg)
    {
        switch (bg->GetBgTypeID())
        {
            case BATTLEGROUND_WS: case BATTLEGROUND_AB: case BATTLEGROUND_EY: return true;
            default: return false;
        }
    }
}

namespace NikoCraftBGBrain
{
    std::vector<std::string> Describe(Battleground* bg, TeamId team)
    {
        std::vector<std::string> lines;
        if (!bg || !Supported(bg))
        {
            lines.emplace_back("Roles are used in Warsong Gulch, Arathi Basin and Eye of the Storm.");
            return lines;
        }
        std::vector<Creature*> const bots = TeamBots(bg, team);
        if (bots.empty())
        {
            lines.emplace_back("No generated bots on your team.");
            return lines;
        }
        GetOrder(bg, team, bots.front()); // make sure the team is evaluated
        std::lock_guard<std::recursive_mutex> lock(BrainLock);
        Brain& brain = Brains[Key(bg, team)];
        lines.push_back(Acore::StringFormat("Team plan: {} ({} bots)", ModeName(brain.mode), bots.size()));
        uint32 const now = getMSTime();
        for (Creature const* b : bots)
        {
            Order const& o = brain.orders[b->GetGUID()];
            std::string line = Acore::StringFormat("  {} - {}", b->GetName(), RoleName(o.role));
            if (o.role == ROLE_GUARD && o.base >= 0)
                line += Acore::StringFormat(" ({})", BaseName(bg, uint8(o.base)));
            if (o.reinforce >= 0 && !TimeReached(o.reinforceUntil, now))
                line += Acore::StringFormat(", helping at {}", BaseName(bg, uint8(o.reinforce)));
            if (!b->IsAlive())
                line += " [dead]";
            lines.push_back(std::move(line));
        }
        return lines;
    }

}

//////////////////////////////////////////////////////////////////////////////////////////////////////
// bot_ai members
//////////////////////////////////////////////////////////////////////////////////////////////////////

// where the brain wants this bot to go: a node (path there), the current node (hold position) or nullptr (stock logic)
WanderNode const* bot_ai::_nikoBGTarget() const
{
    if (!NikoCraftBGBrain::Enabled() || !IAmFree() || !IsWanderer() || !_travel_node_cur)
        return nullptr;
    Battleground* bg = GetBG();
    if (!bg || bg->GetStatus() != STATUS_IN_PROGRESS || !Supported(bg) || IsFlagCarrier(me))
        return nullptr;
    TeamId const team = bg->GetBotTeamId(me->GetGUID());
    if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
        return nullptr;

    Order const o = GetOrder(bg, team, me);
    if (bg->GetBgTypeID() == BATTLEGROUND_WS)
    {
        // runners: straight to the enemy flag room while their flag sits there (reaching the node picks it up - stock
        // OnWanderNodeReached). Stock travel only went there by chance: runners were picked but never took a flag
        if (o.role == ROLE_RUNNER)
        {
            BattlegroundWS* ws = dynamic_cast<BattlegroundWS*>(bg);
            TeamId const enemy = Battleground::GetOtherTeamId(team);
            if (!ws || ws->GetFlagState(enemy) != BG_WS_FLAG_STATE_ON_BASE)
                return nullptr; // carried or dropped: stock logic / follow our carrier
            WanderNode const* flagRoom = FlagRoomNode(bg, enemy);
            if (!flagRoom || _travel_node_cur == flagRoom)
                return nullptr; // there: stock logic picks it up on arrival
            return flagRoom;
        }
        if (o.role != ROLE_DEFENDER)
            return nullptr; // escorts/hunters: stock travel + role-based following
        WanderNode const* home = FlagRoomNode(bg, team);
        if (!home)
            return nullptr;
        return (_travel_node_cur == home || me->GetExactDist2d(home) < 12.f) ? _travel_node_cur : home;
    }

    int8 const base = (o.reinforce >= 0 && !TimeReached(o.reinforceUntil, getMSTime())) ? o.reinforce :
        (o.role == ROLE_GUARD ? o.base : int8(-1));
    if (base < 0)
        return nullptr; // attackers: stock logic
    WanderNode const* node = BaseNode(bg, uint8(base));
    if (!node)
        return nullptr;
    return (_travel_node_cur == node || me->GetExactDist2d(node) < 15.f) ? _travel_node_cur : node;
}

// Warsong Gulch: who to follow by role (escorts our carrier, defenders and hunters theirs)
Unit* bot_ai::_nikoBGFollowUnit(bool& handled) const
{
    handled = false;
    if (!NikoCraftBGBrain::Enabled() || !IAmFree() || !IsWanderer())
        return nullptr;
    Battleground* bg = GetBG();
    if (!bg || bg->GetStatus() != STATUS_IN_PROGRESS || bg->GetBgTypeID() != BATTLEGROUND_WS)
        return nullptr;
    TeamId const team = bg->GetBotTeamId(me->GetGUID());
    if (team != TEAM_ALLIANCE && team != TEAM_HORDE)
        return nullptr;
    Order const o = GetOrder(bg, team, me);
    if (o.role == ROLE_NONE)
        return nullptr;
    BattlegroundWS* ws = dynamic_cast<BattlegroundWS*>(bg);
    if (!ws)
        return nullptr;
    handled = true;

    Unit* ours = ObjectAccessor::GetUnit(*me, ws->GetFlagPickerGUID(Battleground::GetOtherTeamId(team)));
    Unit* theirs = ObjectAccessor::GetUnit(*me, ws->GetFlagPickerGUID(team));
    auto within = [this](Unit const* u, float dist) {
        return u && u != me && u->IsInWorld() && u->IsAlive() && u->GetMap() == me->GetMap() && me->GetDistance(u) <= dist;
    };

    switch (o.role)
    {
        case ROLE_ESCORT:
            if (within(ours, 150.f)) return ours;
            if (within(theirs, 40.f)) return theirs;
            return nullptr;
        case ROLE_RUNNER:
        {
            if (within(ours, 120.f)) return ours;
            // close to their flag on its stand: grab it, even with defenders on us. Stock bots only take it on reaching
            // the flag node, which a runner in a fight never does (the self test found runners fighting 30 yd from it)
            TeamId const enemy = Battleground::GetOtherTeamId(team);
            if (ws->GetFlagState(enemy) == BG_WS_FLAG_STATE_ON_BASE && !me->HasInvisibilityAura() && !me->HasStealthAura())
            {
                if (GameObject* flag = bg->GetBGObject(enemy == TEAM_ALLIANCE ? BG_WS_OBJECT_A_FLAG : BG_WS_OBJECT_H_FLAG))
                {
                    float const dist = me->GetDistance(flag);
                    if (dist < INTERACTION_DISTANCE)
                    {
                        me->RemoveAurasByType(SPELL_AURA_MOUNTED);
                        bg->EventBotClickedOnFlag(me, flag);
                    }
                    else if (dist < 35.f)
                        BotMovement(BOT_MOVE_POINT, flag);
                }
            }
            return nullptr;
        }
        case ROLE_DEFENDER:
            if (within(theirs, 70.f)) return theirs;
            return nullptr;
        case ROLE_HUNTER:
            if (within(theirs, 150.f)) return theirs;
            if (within(ours, 80.f)) return ours;
            return nullptr;
        default:
            return nullptr;
    }
}
