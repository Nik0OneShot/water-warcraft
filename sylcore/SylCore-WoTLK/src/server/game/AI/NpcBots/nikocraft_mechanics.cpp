/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Boss mechanics for hired bots - see nikocraft_mechanics.h.
 *
 * Threads: the rules are loaded / reloaded in the world thread while no map updates; bot AI (map threads)
 * only reads them. The fight recorder is written from map threads and saved from the world thread, under
 * _recLock.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_mechanics.h"
#include "nikocraft_raidjobs.h"
#include "bot_ai.h"
#include "botmgr.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "DBCStores.h"
#include "Field.h"
#include "GameObject.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "GridTerrainData.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PointMovementGenerator.h"
#include "QueryResult.h"
#include "Random.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TemporarySummon.h"
#include "StringFormat.h"
#include "Timer.h"
#include "World.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace NikoCraftMechanics
{
    static bool _enabled = true;
    static bool _botsTakePlayerMechanics = true;

    static inline bool TimeReached(uint32 stamp, uint32 now) { return int32(now - stamp) >= 0; }

    // Trial of the Crusader, Twin Val'kyr: the essences come from clicking orbs (players only). Bots take the colour of the
    // vortex being cast (8 s cast) - same colour = immune - and start with light (Specials()).
    static constexpr uint32 NPC_EYDIS = 34496, NPC_FJOLA = 34497;
    static constexpr uint32 SPELL_LIGHT_ESSENCE = 65686, SPELL_DARK_ESSENCE = 65684;
    static constexpr uint32 SPELL_LIGHT_VORTEX = 66046, SPELL_DARK_VORTEX = 66058;
    static std::unordered_set<uint32> _lightVortex, _darkVortex;

    void LoadConfig()
    {
        _enabled = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Mechanics.Enable", true);
        _botsTakePlayerMechanics = sConfigMgr->GetOption<bool>("NpcBot.NikoCraft.Mechanics.BotsTakePlayerMechanics", true);
        NikoCraftRaidJobs::LoadConfig();
    }

    bool Enabled() { return _enabled; }
    bool BotsTakePlayerMechanics() { return _enabled && _botsTakePlayerMechanics; }

    static char const* const TypeNames[MAX_TYPES] = { "", "RUN_OUT", "AVOID_HOLDER", "GATHER_HOLDER", "AVOID_NPC", "AVOID_OBJECT",
        "AVOID_CAST", "AVOID_FRONT", "AVOID_REAR", "STAY_NEAR", "SPREAD", "STACK_UP", "STOP_ATTACK", "HOLD_CAST", "KEEP_MOVING",
        "STAND_STILL", "KILL_FIRST", "INTERRUPT", "DISPEL_FIRST", "NO_DISPEL", "HIDE_BEHIND", "BREAK_LOS", "AVOID_CAST_TARGET", "HEAL_NPC", "FACE_AWAY", "TANK_SWAP", "KILL_EVENLY", "KILL_OWN", "STAND_BETWEEN", "AVOID_BEAM" };

    struct Rule
    {
        uint32 id = 0;
        int32 map = -1;
        uint8 type = 0;
        uint32 spell = 0;
        uint32 entry = 0;
        float radius = 0.f;
        int32 param = 0;
        uint8 roles = 0;
        std::string comment;
        std::unordered_set<uint32> spells; // spell + its difficulty variants
        std::unordered_set<uint32> selfSpells; // AVOID_HOLDER / GATHER_HOLDER: param = aura the bot itself must have (+ variants)
        uint8 selfStacks = 0;                  // self_aura / self_stacks columns: any rule only while the bot has that aura (>= stacks)
        std::unordered_set<uint32> selfAura;
    };

    // per map: the rules for it plus the "any map" ones, and the entries the searches look for
    struct MapRules
    {
        std::vector<Rule const*> rules;
        std::unordered_set<uint32> npcEntries;     // AVOID_NPC, AVOID_FRONT/REAR, STAY_NEAR, SPREAD, STACK_UP, AVOID_CAST with an entry
        std::unordered_set<uint32> objectEntries;  // AVOID_OBJECT
        bool anyCaster = false;                    // AVOID_CAST without an entry (any hostile caster)
        bool hasMovement = false;
        bool hasKillFirst = false;
        float killFirstRange = 0.f;
        bool hasStopAttack = false;
        bool hasInterrupt = false;
        bool hasDispelFirst = false;
        bool hasHealNpc = false;
        bool hasCastTarget = false;
        std::unordered_set<uint32> corpseEntries;  // AVOID_NPC with param bit 1: dead ones count too (exploding corpses)
    };

    static std::vector<Rule> _rules;
    static std::unordered_map<int32, MapRules> _byMap;  // map id -> rules (includes the -1 ones)
    static MapRules _anyMap;                            // maps without rules of their own
    static std::unordered_set<uint32> _noDispel;        // all maps
    static std::unordered_set<uint32> _ruleSpells;      // every spell any rule mentions (recorder report)
    static std::unordered_set<uint32> _ruleEntries;

    static MapRules const* RulesFor(uint32 mapId)
    {
        auto it = _byMap.find(int32(mapId));
        if (it != _byMap.end())
            return &it->second;
        return _anyMap.rules.empty() ? nullptr : &_anyMap;
    }

    bool HasRulesFor(uint32 mapId)
    {
        MapRules const* r = RulesFor(mapId);
        return r && r->hasMovement;
    }

    static bool IsMovementType(uint8 t)
    {
        switch (t)
        {
            case RUN_OUT: case AVOID_HOLDER: case GATHER_HOLDER: case AVOID_NPC: case AVOID_OBJECT: case AVOID_CAST:
            case AVOID_FRONT: case AVOID_REAR: case STAY_NEAR: case SPREAD: case STACK_UP: case HOLD_CAST:
            case KEEP_MOVING: case STAND_STILL: case HIDE_BEHIND: case BREAK_LOS: case AVOID_CAST_TARGET: case FACE_AWAY: case TANK_SWAP:
            case STAND_BETWEEN: case AVOID_BEAM:
                return true;
            default:
                return false;
        }
    }

    static void AddToMap(MapRules& m, Rule const* r)
    {
        m.rules.push_back(r);
        if (IsMovementType(r->type))
            m.hasMovement = true;
        switch (r->type)
        {
            case AVOID_NPC: case AVOID_FRONT: case AVOID_REAR: case STAY_NEAR: case SPREAD: case STACK_UP: case BREAK_LOS:
            case FACE_AWAY: case TANK_SWAP:
                if (r->entry)
                    m.npcEntries.insert(r->entry);
                if (r->type == AVOID_NPC && (r->param & 1))
                    m.corpseEntries.insert(r->entry);
                if (r->type == STAY_NEAR && r->param > 1)
                    m.npcEntries.insert(uint32(r->param)); // the caster whose cast sends bots there
                break;
            case HOLD_CAST:
                if (r->entry)
                    m.npcEntries.insert(r->entry);
                break;
            case AVOID_CAST_TARGET:
                if (r->entry)
                    m.npcEntries.insert(r->entry);
                else
                    m.anyCaster = true;
                m.hasCastTarget = true;
                break;
            case STAND_BETWEEN:
            case AVOID_BEAM:
                m.npcEntries.insert(r->entry);
                if (r->param > 0)
                    m.npcEntries.insert(uint32(r->param));
                break;
            case KILL_EVENLY:
            case KILL_OWN:
                m.hasKillFirst = true;
                m.killFirstRange = std::max(m.killFirstRange, r->radius > 0.f ? r->radius : 60.f);
                break;
            case HEAL_NPC:
                m.hasHealNpc = true;
                break;
            case AVOID_CAST:
                if (r->entry)
                    m.npcEntries.insert(r->entry);
                else
                    m.anyCaster = true;
                break;
            case AVOID_OBJECT:
                m.objectEntries.insert(r->entry);
                break;
            case HIDE_BEHIND:
                m.npcEntries.insert(r->entry);
                if (r->param > 0)
                    m.objectEntries.insert(uint32(r->param));
                break;
            case KILL_FIRST:
                m.hasKillFirst = true;
                m.killFirstRange = std::max(m.killFirstRange, r->radius > 0.f ? r->radius : 40.f);
                break;
            case STOP_ATTACK:
                m.hasStopAttack = true;
                break;
            case INTERRUPT:
                m.hasInterrupt = true;
                break;
            case DISPEL_FIRST:
                m.hasDispelFirst = true;
                break;
            default:
                break;
        }
    }

    // 10/25/heroic versions of a spell (SpellDifficulty.dbc)
    static std::unordered_map<uint32, std::vector<uint32>> BuildVariants()
    {
        std::unordered_map<uint32, std::vector<uint32>> out;
        for (uint32 i = 0; i < sSpellDifficultyStore.GetNumRows(); ++i)
        {
            SpellDifficultyEntry const* e = sSpellDifficultyStore.LookupEntry(i);
            if (!e)
                continue;
            std::vector<uint32> ids;
            for (int32 id : e->SpellID)
                if (id > 0)
                    ids.push_back(uint32(id));
            for (uint32 id : ids)
                out[id].insert(out[id].end(), ids.begin(), ids.end());
        }
        return out;
    }

    void Load()
    {
        _rules.clear();
        _byMap.clear();
        _anyMap = MapRules();
        _noDispel.clear();
        _ruleSpells.clear();
        _ruleEntries.clear();

        std::unordered_map<uint32, std::vector<uint32>> const variants = BuildVariants();
        uint32 skipped = 0;
        if (QueryResult result = WorldDatabase.Query("SELECT id, map, type, spell, entry, radius, param, roles, comment, self_aura, self_stacks FROM nikocraft_bot_mechanic"))
        {
            do
            {
                Field* f = result->Fetch();
                Rule r;
                r.id = f[0].Get<uint32>();
                r.map = f[1].Get<int32>();
                r.type = f[2].Get<uint8>();
                r.spell = f[3].Get<uint32>();
                r.entry = f[4].Get<uint32>();
                r.radius = f[5].Get<float>();
                r.param = f[6].Get<int32>();
                r.roles = f[7].Get<uint8>();
                r.comment = f[8].Get<std::string>();
                uint32 const selfAura = f[9].Get<uint32>();
                r.selfStacks = f[10].Get<uint8>();
                if (selfAura)
                {
                    r.selfAura.insert(selfAura);
                    auto v = variants.find(selfAura);
                    if (v != variants.end())
                        r.selfAura.insert(v->second.begin(), v->second.end());
                }
                if (r.type == 0 || r.type >= MAX_TYPES || (r.spell && !sSpellMgr->GetSpellInfo(r.spell)))
                {
                    ++skipped;
                    LOG_DEBUG("server.loading", "nikocraft_bot_mechanic {}: bad type or unknown spell {} - skipped", r.id, r.spell);
                    continue;
                }
                if (r.spell)
                {
                    r.spells.insert(r.spell);
                    auto v = variants.find(r.spell);
                    if (v != variants.end())
                        r.spells.insert(v->second.begin(), v->second.end());
                }
                if ((r.type == AVOID_HOLDER || r.type == GATHER_HOLDER) && r.param > 0)
                {
                    r.selfSpells.insert(uint32(r.param));
                    auto v = variants.find(uint32(r.param));
                    if (v != variants.end())
                        r.selfSpells.insert(v->second.begin(), v->second.end());
                }
                _rules.push_back(std::move(r));
            } while (result->NextRow());
        }

        _lightVortex = { SPELL_LIGHT_VORTEX };
        _darkVortex = { SPELL_DARK_VORTEX };
        for (auto const& [ids, id] : { std::pair{ &_lightVortex, SPELL_LIGHT_VORTEX }, std::pair{ &_darkVortex, SPELL_DARK_VORTEX } })
        {
            auto v = variants.find(id);
            if (v != variants.end())
                ids->insert(v->second.begin(), v->second.end());
        }

        // pointers are stable from here on
        std::unordered_set<int32> maps;
        for (Rule const& r : _rules)
            if (r.map >= 0)
                maps.insert(r.map);
        for (Rule const& r : _rules)
        {
            if (r.map < 0)
            {
                AddToMap(_anyMap, &r);
                for (int32 m : maps)
                    AddToMap(_byMap[m], &r);
            }
            else
                AddToMap(_byMap[r.map], &r);
            if (r.type == NO_DISPEL)
                _noDispel.insert(r.spells.begin(), r.spells.end());
            _ruleSpells.insert(r.spells.begin(), r.spells.end());
            if (r.entry)
                _ruleEntries.insert(r.entry);
        }
        LOG_INFO("server.loading", ">> NikoCraft boss mechanics: {} rules for {} maps{} ({})", uint32(_rules.size()), uint32(maps.size()),
            skipped ? Acore::StringFormat(", {} skipped", skipped) : std::string(), _enabled ? "on" : "off");
    }

    // ---- helpers ---------------------------------------------------------------------------------
    static Aura* FindAura(Unit const* u, Rule const& r, uint32 minStacks = 0)
    {
        for (uint32 id : r.spells)
            if (Aura* a = u->GetAura(id))
                if (!minStacks || a->GetStackAmount() >= minStacks)
                    return a;
        return nullptr;
    }

    static bool IsCastingRule(Unit const* u, Rule const& r)
    {
        for (CurrentSpellTypes t : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
            if (Spell const* s = u->GetCurrentSpell(t))
                if (s->m_spellInfo && r.spells.count(s->m_spellInfo->Id))
                    return true;
        return false;
    }

    static bool RoleMatch(Rule const& r, uint8 roles) { return r.roles == 0 || (r.roles & roles); }

    // self_aura / self_stacks: the rule only applies while the bot carries that aura (with enough stacks)
    static bool SelfAuraMatch(Unit const* bot, Rule const& r)
    {
        if (r.selfAura.empty())
            return true;
        bool const without = r.selfStacks == 255;
        for (uint32 id : r.selfAura)
        {
            if (Aura const* a = bot->GetAura(id))
            {
                if (without)
                    return false;
                uint8 const stacks = a->GetStackAmount();
                if (r.selfStacks >= 128)
                    return stacks <= r.selfStacks - 128; // "at most"
                if (stacks >= std::max<uint8>(r.selfStacks, 1))
                    return true;
            }
        }
        return without;
    }

    // where a cast lands: its destination, or the unit it targets
    static bool CastTargetSpot(Unit const* caster, Rule const& r, float& x, float& y)
    {
        for (CurrentSpellTypes t : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        {
            Spell const* sp = caster->GetCurrentSpell(t);
            if (!sp || !sp->m_spellInfo || !r.spells.count(sp->m_spellInfo->Id))
                continue;
            if (sp->m_targets.HasDst())
            {
                if (WorldLocation const* dst = sp->m_targets.GetDstPos())
                {
                    x = dst->GetPositionX();
                    y = dst->GetPositionY();
                    return true;
                }
            }
            if (Unit const* u = sp->m_targets.GetUnitTarget())
            {
                x = u->GetPositionX();
                y = u->GetPositionY();
                return true;
            }
        }
        return false;
    }

    // AVOID_HOLDER / GATHER_HOLDER with param: only for bots that carry that aura themselves (e.g. same / opposite charges)
    static bool SelfMatch(Unit const* bot, Rule const& r)
    {
        if (r.selfSpells.empty())
            return true;
        for (uint32 id : r.selfSpells)
            if (bot->HasAura(id))
                return true;
        return false;
    }

    // the bot's group: its master, the master's bots, other players of the group and theirs
    static void GroupMembers(Creature const* bot, Player const* master, std::vector<Unit*>& out)
    {
        std::unordered_set<Unit*> seen;
        auto add = [&](Unit* u) {
            if (u && u->IsInWorld() && u->IsAlive() && u->FindMap() == bot->FindMap() && seen.insert(u).second)
                out.push_back(u);
        };
        auto addWithBots = [&](Player* p) {
            add(p);
            if (BotMgr* mgr = p->GetBotMgr())
                for (auto const& [guid, b] : *mgr->GetBotMap())
                    add(b);
        };
        if (Group const* group = master->GetGroup())
        {
            for (GroupReference const* itr = group->GetFirstMember(); itr; itr = itr->next())
                if (Player* p = itr->GetSource())
                    if (p->IsInWorld() && p->FindMap() == bot->FindMap())
                        addWithBots(p);
        }
        addWithBots(const_cast<Player*>(master));
    }

    static Unit* OffTankOf(std::vector<Unit*> const& group, Player const* master)
    {
        Unit* first = nullptr;
        for (Unit* u : group)
            if (u->IsNPCBot())
                if (bot_ai const* ai = u->ToCreature()->GetBotAI())
                {
                    if (ai->HasRole(BOT_ROLE_TANK_OFF))
                        return u;
                    if (ai->IsTank())
                    {
                        if (first)
                            return u; // the second tank
                        first = u;
                    }
                }
        return first ? first : const_cast<Player*>(master);
    }

    static Unit* TankOf(std::vector<Unit*> const& group, Player const* master)
    {
        for (Unit* u : group)
            if (u->IsNPCBot())
                if (bot_ai const* ai = u->ToCreature()->GetBotAI())
                    if (ai->IsTank())
                        return u;
        return const_cast<Player*>(master);
    }

    // ---- what a bot has to do right now ----------------------------------------------------------
    struct Circle { float x, y, r; };
    struct Cone { float x, y, o, half, len; };

    struct Situation
    {
        std::vector<Circle> circles;
        std::vector<Cone> cones;
        bool hasAnchor = false;
        float ax = 0.f, ay = 0.f;
        float anchorRadius = 0.f;

        void SetAnchor(float x, float y, float radius)
        {
            hasAnchor = true;
            ax = x;
            ay = y;
            anchorRadius = radius;
        }
        float AnchorDist(float x, float y) const { return std::sqrt((x - ax) * (x - ax) + (y - ay) * (y - ay)); }
        bool active = false;
        bool holdHere = false;   // personal constraint: stay put once safe (run out, gather, stay near)
        bool keepMoving = false;
        bool standStill = false;
        bool holdCast = false;
        bool interruptCast = false; // HOLD_CAST from a boss cast (Flame Jets): stop what you're casting too
        bool faceAway = false;      // FACE_AWAY: turn the back to (fx, fy)
        float fx = 0.f, fy = 0.f;
        Unit* taunt = nullptr;      // TANK_SWAP: taunt this one
        bool inBeam = false;        // STAND_BETWEEN: this bot soaks a beam (AVOID_BEAM doesn't apply)

        struct Beam { float x1, y1, x2, y2, r; };
        std::vector<Beam> beams;    // AVOID_BEAM: lines to keep off
        struct Eye { float x, y, z; };
        std::vector<Eye> eyes;      // BREAK_LOS: get out of these creatures' line of sight

        bool Seen(Map const* map, uint32 phase, float x, float y, float z) const
        {
            for (Eye const& e : eyes)
            {
                if ((x - e.x) * (x - e.x) + (y - e.y) * (y - e.y) > 120.f * 120.f)
                    continue;
                if (map->isInLineOfSight(x, y, z + 2.f, e.x, e.y, e.z, phase, LINEOFSIGHT_ALL_CHECKS, VMAP::ModelIgnoreFlags::Nothing))
                    return true;
            }
            return false;
        }

        bool InDanger(float x, float y) const
        {
            for (Circle const& c : circles)
                if ((x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) < c.r * c.r)
                    return true;
            for (Beam const& b : beams)
            {
                float const dx = b.x2 - b.x1, dy = b.y2 - b.y1;
                float const len2 = dx * dx + dy * dy;
                float t = len2 > 0.01f ? ((x - b.x1) * dx + (y - b.y1) * dy) / len2 : 0.f;
                t = std::clamp(t, 0.f, 1.f);
                float const px = b.x1 + t * dx - x, py = b.y1 + t * dy - y;
                if (px * px + py * py < b.r * b.r)
                    return true;
            }
            for (Cone const& c : cones)
            {
                float const dx = x - c.x, dy = y - c.y;
                float const d2 = dx * dx + dy * dy;
                if (d2 > c.len * c.len || d2 < 0.01f)
                    continue;
                float diff = std::atan2(dy, dx) - c.o;
                while (diff > float(M_PI)) diff -= 2.f * float(M_PI);
                while (diff < -float(M_PI)) diff += 2.f * float(M_PI);
                if (std::fabs(diff) < c.half)
                    return true;
            }
            return false;
        }
    };

    // casters seen casting an AVOID_CAST spell: keep away a little longer (param ms); AVOID_CAST_TARGET spots likewise
    static std::mutex _lingerLock;
    static std::unordered_map<ObjectGuid, std::pair<uint32, float>> _linger; // caster -> (until, radius)
    struct LingerSpot { float x, y, r; uint32 until; };
    static std::vector<LingerSpot> _lingerSpots;

    // STAND_BETWEEN: one bot per beam source
    static std::mutex _beamLock;
    static std::unordered_map<uint64, std::pair<ObjectGuid, uint32>> _beamClaims;

    static bool ClaimBeam(uint32 ruleId, ObjectGuid source, ObjectGuid bot, uint32 now)
    {
        uint64 const key = (uint64(ruleId) << 32) ^ source.GetCounter();
        std::lock_guard<std::mutex> lock(_beamLock);
        auto it = _beamClaims.find(key);
        if (it != _beamClaims.end() && it->second.first != bot && !TimeReached(it->second.second, now))
            return false;
        _beamClaims[key] = { bot, now + 1500 };
        if (_beamClaims.size() > 200)
            std::erase_if(_beamClaims, [now](auto const& kv) { return TimeReached(kv.second.second, now); });
        return true;
    }

    static void HeiganDance(Creature* bot, Situation& s); // hand-written: Naxxramas, Heigan (below)

    static void Evaluate(Creature* bot, Player const* master, uint8 roles, Situation& s)
    {
        MapRules const* m = RulesFor(bot->GetMapId());
        if (!m || !m->hasMovement)
            return;

        std::vector<Unit*> group;
        GroupMembers(bot, master, group);

        // creatures and objects the rules care about, one search each
        std::vector<Creature*> npcs;
        if (!m->npcEntries.empty() || m->anyCaster)
        {
            auto check = [m, bot](Creature* c) {
                if (c->IsNPCBotOrPet())
                    return false;
                if (!c->IsAlive())
                    return m->corpseEntries.count(c->GetEntry()) != 0;
                if (m->npcEntries.count(c->GetEntry()))
                    return true;
                return m->anyCaster && c->IsInCombat() && c->IsHostileTo(bot) && c->IsNonMeleeSpellCast(false, false, true);
            };
            std::list<Creature*> found;
            Acore::CreatureListSearcher searcher(bot, found, check);
            Cell::VisitAllObjects(bot, searcher, 80.f);
            npcs.assign(found.begin(), found.end());
        }
        std::vector<GameObject*> objects;
        if (!m->objectEntries.empty())
        {
            auto check = [m](GameObject* go) { return go->isSpawned() && m->objectEntries.count(go->GetEntry()); };
            std::list<GameObject*> found;
            Acore::GameObjectListSearcher searcher(bot, found, check);
            Cell::VisitAllObjects(bot, searcher, 60.f);
            objects.assign(found.begin(), found.end());
        }

        uint32 const now = getMSTime();
        if (bot->GetMapId() == 533)
            HeiganDance(bot, s);
        for (Rule const* rp : m->rules)
        {
            Rule const& r = *rp;
            if (!RoleMatch(r, roles) || !SelfAuraMatch(bot, r))
                continue;
            switch (r.type)
            {
                case RUN_OUT:
                    if (FindAura(bot, r))
                    {
                        for (Unit* u : group)
                            if (u != bot)
                                s.circles.push_back({ u->GetPositionX(), u->GetPositionY(), r.radius });
                        s.active = s.holdHere = true;
                    }
                    break;
                case AVOID_HOLDER:
                    if (!SelfMatch(bot, r))
                        break;
                    // a bot carrying it (player-only abilities can pick bots) gets away from the others itself
                    if (r.selfSpells.empty() && FindAura(bot, r))
                    {
                        for (Unit* u : group)
                            if (u != bot)
                                s.circles.push_back({ u->GetPositionX(), u->GetPositionY(), r.radius });
                        s.active = s.holdHere = true;
                        break;
                    }
                    for (Unit* u : group)
                        if (u != bot && FindAura(u, r))
                        {
                            s.circles.push_back({ u->GetPositionX(), u->GetPositionY(), r.radius });
                            s.active = true;
                        }
                    break;
                case GATHER_HOLDER:
                    if (!SelfMatch(bot, r))
                        break;
                    if ((!FindAura(bot, r) || !r.selfSpells.empty()) && !s.hasAnchor)
                    {
                        Unit const* nearest = nullptr;
                        for (Unit* u : group)
                            if (u != bot && FindAura(u, r) && (!nearest || bot->GetExactDist2d(u) < bot->GetExactDist2d(nearest)))
                                nearest = u;
                        if (nearest)
                        {
                            s.SetAnchor(nearest->GetPositionX(), nearest->GetPositionY(), r.radius);
                            s.active = s.holdHere = true;
                        }
                    }
                    break;
                case AVOID_NPC:
                    for (Creature* c : npcs)
                        if (c->GetEntry() == r.entry && (c->IsAlive() || (r.param & 1)) && (!r.spell || FindAura(c, r) || IsCastingRule(c, r)) &&
                            !((r.param & 2) && bot->GetVictim() == c))
                        {
                            s.circles.push_back({ c->GetPositionX(), c->GetPositionY(), r.radius + c->GetCombatReach() * 0.5f });
                            s.active = true;
                        }
                    break;
                case STAND_BETWEEN:
                    if (!s.hasAnchor)
                    {
                        Creature const* tgt = nullptr;
                        for (Creature* c : npcs)
                            if (c->GetEntry() == uint32(r.param) && c->IsAlive() && (!tgt || bot->GetExactDist2d(c) < bot->GetExactDist2d(tgt)))
                                tgt = c;
                        if (!tgt)
                            break;
                        for (Creature* src : npcs)
                        {
                            if (src->GetEntry() != r.entry || !src->IsAlive())
                                continue;
                            // one beam per spot: a portal and the beamer it summons share entry and place (Netherspite)
                            bool twin = false;
                            for (Creature* o : npcs)
                                if (o != src && o->GetEntry() == r.entry && o->IsAlive() && o->GetExactDist2d(src) < 1.f && o->GetGUID() < src->GetGUID())
                                    twin = true;
                            if (twin || !ClaimBeam(r.id, src->GetGUID(), bot->GetGUID(), now))
                                continue;
                            float const angle = tgt->GetAbsoluteAngle(src);
                            // radius > 0: that far from `param` (the boss); radius < 0: that far in front of the source - the
                            // source stands still, so the spot barely moves when the boss does (Netherspite wanders)
                            float const total = tgt->GetExactDist2d(src);
                            float const d = r.radius < 0.f ? std::max(1.f, total + r.radius)
                                                           : std::max(1.f, std::min(r.radius > 0.f ? r.radius : 6.f, total - 3.f));
                            s.SetAnchor(tgt->GetPositionX() + d * std::cos(angle), tgt->GetPositionY() + d * std::sin(angle), 0.8f);
                            s.active = s.holdHere = s.inBeam = true;
                            break;
                        }
                    }
                    break;
                case AVOID_BEAM:
                    for (Creature* a : npcs)
                    {
                        if (a->GetEntry() != r.entry || !a->IsAlive() || (r.spell && !FindAura(a, r) && !IsCastingRule(a, r)))
                            continue;
                        Creature const* b = nullptr;
                        for (Creature* c : npcs)
                            if (c != a && c->GetEntry() == uint32(r.param) && c->IsAlive() && a->GetExactDist2d(c) < 100.f &&
                                (!b || a->GetExactDist2d(c) < a->GetExactDist2d(b)))
                                b = c;
                        if (b)
                        {
                            s.beams.push_back({ a->GetPositionX(), a->GetPositionY(), b->GetPositionX(), b->GetPositionY(), r.radius });
                            s.active = true;
                        }
                    }
                    break;
                case BREAK_LOS:
                    for (Creature* c : npcs)
                        if (c->GetEntry() == r.entry && c->IsAlive() && (r.spell ? (FindAura(c, r) || IsCastingRule(c, r)) : c->IsInCombat()))
                        {
                            s.eyes.push_back({ c->GetPositionX(), c->GetPositionY(), c->GetPositionZ() + c->GetCollisionHeight() });
                            s.active = s.holdHere = true;
                        }
                    break;
                case AVOID_CAST_TARGET:
                    for (Creature* c : npcs)
                    {
                        float x, y;
                        if ((!r.entry || c->GetEntry() == r.entry) && c->IsAlive() && CastTargetSpot(c, r, x, y))
                        {
                            s.circles.push_back({ x, y, r.radius });
                            s.active = true;
                            if (r.param > 0)
                            {
                                std::lock_guard<std::mutex> lock(_lingerLock);
                                _lingerSpots.push_back({ x, y, r.radius, now + uint32(r.param) });
                            }
                        }
                    }
                    break;
                case AVOID_OBJECT:
                    for (GameObject* go : objects)
                        if (go->GetEntry() == r.entry)
                        {
                            s.circles.push_back({ go->GetPositionX(), go->GetPositionY(), r.radius });
                            s.active = true;
                        }
                    break;
                case AVOID_CAST:
                    for (Creature* c : npcs)
                        if ((!r.entry || c->GetEntry() == r.entry) && IsCastingRule(c, r))
                        {
                            s.circles.push_back({ c->GetPositionX(), c->GetPositionY(), r.radius });
                            s.active = true;
                            if (r.param > 0)
                            {
                                std::lock_guard<std::mutex> lock(_lingerLock);
                                _linger[c->GetGUID()] = { now + uint32(r.param) + 500, r.radius };
                            }
                        }
                    break;
                case AVOID_FRONT:
                case AVOID_REAR:
                    for (Creature* c : npcs)
                        if (c->GetEntry() == r.entry && (r.spell ? (FindAura(c, r) || IsCastingRule(c, r)) : c->IsInCombat()))
                        {
                            float const o = c->GetOrientation() + (r.type == AVOID_REAR ? float(M_PI) : 0.f);
                            float const half = float(std::clamp<int32>(r.param ? r.param : 90, 10, 340)) * float(M_PI) / 360.f;
                            s.cones.push_back({ c->GetPositionX(), c->GetPositionY(), o, half, r.radius + c->GetCombatReach() });
                            s.active = true;
                        }
                    break;
                case STAY_NEAR:
                    if (!s.hasAnchor && r.param > 1)
                    {
                        bool triggered = false;
                        for (Creature* c : npcs)
                            if (c->GetEntry() == uint32(r.param) && IsCastingRule(c, r))
                                triggered = true;
                        if (!triggered)
                            break;
                        Creature const* best = nullptr;
                        for (Creature* c : npcs)
                            if (c->GetEntry() == r.entry && c->IsAlive() && (!best || bot->GetExactDist2d(c) < bot->GetExactDist2d(best)))
                                best = c;
                        if (best)
                        {
                            s.SetAnchor(best->GetPositionX(), best->GetPositionY(), r.radius + best->GetCombatReach());
                            s.active = s.holdHere = true;
                        }
                        break;
                    }
                    if (!s.hasAnchor)
                    {
                        Creature const* best = nullptr;
                        for (Creature* c : npcs)
                            if (c->GetEntry() == r.entry && (r.spell ? (FindAura(c, r) || IsCastingRule(c, r)) : ((r.param & 1) || c->IsInCombat())) &&
                                (!best || bot->GetExactDist2d(c) < bot->GetExactDist2d(best)))
                                best = c;
                        if (best)
                        {
                            s.SetAnchor(best->GetPositionX(), best->GetPositionY(), r.radius + best->GetCombatReach());
                            s.active = s.holdHere = true;
                        }
                    }
                    break;
                case SPREAD:
                    for (Creature* c : npcs)
                        if (c->GetEntry() == r.entry && c->IsInCombat())
                        {
                            for (Unit* u : group)
                                if (u != bot)
                                    s.circles.push_back({ u->GetPositionX(), u->GetPositionY(), r.radius });
                            s.active = true;
                            break;
                        }
                    break;
                case STACK_UP:
                    if (!s.hasAnchor)
                        for (Creature* c : npcs)
                            if (c->GetEntry() == r.entry && (r.spell ? (FindAura(c, r) || IsCastingRule(c, r)) : c->IsInCombat()))
                            {
                                Unit const* to = r.param == 1 ? static_cast<Unit const*>(master) : r.param == 2 ? OffTankOf(group, master) : TankOf(group, master);
                                if (to != bot)
                                {
                                    s.SetAnchor(to->GetPositionX(), to->GetPositionY(), r.radius);
                                    s.active = s.holdHere = true;
                                }
                                break;
                            }
                    break;
                case HIDE_BEHIND:
                    // while the creature casts `spell` (a breath), stand behind the nearest blocker object (`param`) as seen from it
                    if (!s.hasAnchor)
                        for (Creature* c : npcs)
                            if (c->GetEntry() == r.entry && (r.spell ? IsCastingRule(c, r) : c->IsInCombat()))
                            {
                                GameObject const* block = nullptr;
                                for (GameObject* go : objects)
                                    if (go->GetEntry() == uint32(r.param) && (!block || bot->GetExactDist2d(go) < bot->GetExactDist2d(block)))
                                        block = go;
                                if (block)
                                {
                                    float const angle = std::atan2(block->GetPositionY() - c->GetPositionY(), block->GetPositionX() - c->GetPositionX());
                                    float const behind = std::max(r.radius, 2.f);
                                    s.SetAnchor(block->GetPositionX() + behind * std::cos(angle), block->GetPositionY() + behind * std::sin(angle), 1.5f);
                                    s.active = s.holdHere = true;
                                }
                                break;
                            }
                    break;
                case FACE_AWAY:
                    for (Creature* c : npcs)
                        if (c->GetEntry() == r.entry && c->IsAlive() && (FindAura(c, r) || IsCastingRule(c, r)))
                        {
                            s.faceAway = s.active = true;
                            s.fx = c->GetPositionX();
                            s.fy = c->GetPositionY();
                        }
                    break;
                case TANK_SWAP:
                    if (!(roles & ROLE_TANK) || s.taunt)
                        break;
                    for (Creature* c : npcs)
                    {
                        if (c->GetEntry() != r.entry || !c->IsAlive() || !c->IsInCombat())
                            continue;
                        Unit* victim = c->GetVictim();
                        if (victim && victim != bot && std::find(group.begin(), group.end(), victim) != group.end() &&
                            FindAura(victim, r, uint32(std::max<int32>(r.param, 1))))
                        {
                            s.taunt = c;
                            s.active = true;
                            break;
                        }
                    }
                    break;
                case HOLD_CAST:
                    if (r.entry)
                    {
                        for (Creature* c : npcs)
                            if (c->GetEntry() == r.entry && IsCastingRule(c, r))
                                s.holdCast = s.interruptCast = true;
                    }
                    else if (FindAura(bot, r, uint32(std::max<int32>(r.param, 0))))
                        s.holdCast = true;
                    break;
                case KEEP_MOVING:
                    if (FindAura(bot, r, uint32(std::max<int32>(r.param, 0))))
                        s.keepMoving = s.active = true;
                    break;
                case STAND_STILL:
                    if (FindAura(bot, r))
                        s.standStill = s.active = true;
                    break;
                default:
                    break;
            }
        }

        // a bot soaking a beam stands in it on purpose
        if (s.inBeam)
            s.beams.clear();

        // lingering cast zones
        std::lock_guard<std::mutex> lock(_lingerLock);
        for (auto it = _linger.begin(); it != _linger.end();)
        {
            if (TimeReached(it->second.first, now))
            {
                it = _linger.erase(it);
                continue;
            }
            if (Creature const* c = ObjectAccessor::GetCreature(*bot, it->first))
            {
                s.circles.push_back({ c->GetPositionX(), c->GetPositionY(), it->second.second });
                s.active = true;
            }
            ++it;
        }
        std::erase_if(_lingerSpots, [now](LingerSpot const& l) { return TimeReached(l.until, now); });
        if (_lingerSpots.size() > 200)
            _lingerSpots.erase(_lingerSpots.begin(), _lingerSpots.begin() + 100);
        for (LingerSpot const& l : _lingerSpots)
            if (bot->GetExactDist2d(l.x, l.y) < 80.f)
            {
                s.circles.push_back({ l.x, l.y, l.r });
                s.active = true;
            }
    }

    // Naxxramas, Heigan the Unclean: every eruption spares one of four sections, going back and forth. The instance tells
    // the next safe one (instance_naxxramas.cpp, GetData(DATA_HEIGAN_ERUPTION) = section + 1); bots stand on a fissure there.
    static constexpr uint32 NPC_HEIGAN = 15936;
    static constexpr uint32 DATA_HEIGAN_ERUPTION = 101;

    static uint8 HeiganSection(float x, float y) // same as GetEruptionSection() in instance_naxxramas.cpp
    {
        float const hx = 2796.f, hy = -3707.f;
        float const slopes[3] = { (-3685.f - hy) / (2724.f - hx), (-3647.f - hy) / (2749.f - hx), (-3637.f - hy) / (2771.f - hx) };
        y -= hy;
        if (y < 1.f)
            return 0;
        x -= hx;
        if (x > -1.f)
            return 3;
        float const slope = y / x;
        for (uint8 i = 0; i < 3; ++i)
            if (slope > slopes[i])
                return i;
        return 3;
    }

    static void HeiganDance(Creature* bot, Situation& s)
    {
        Creature const* heigan = bot->FindNearestCreature(NPC_HEIGAN, 150.f);
        if (!heigan)
            heigan = bot->FindNearestCreature(351005, 150.f); //NikoCraft: Naxx40 - the vanilla Heigan
        if (!heigan || !heigan->IsInCombat())
            return;
        InstanceScript const* inst = bot->GetInstanceScript();
        uint32 const data = inst ? inst->GetData(DATA_HEIGAN_ERUPTION) : 0;
        if (!data || data > 4)
            return;
        uint8 const safe = uint8(data - 1);
        s.active = s.holdHere = true;
        if (HeiganSection(bot->GetPositionX(), bot->GetPositionY()) == safe)
            return;
        auto check = [safe](GameObject* go) {
            uint32 const display = go->GetGOInfo()->displayId;
            return (display == 6785 || display == 1287) && HeiganSection(go->GetPositionX(), go->GetPositionY()) == safe;
        };
        std::list<GameObject*> found;
        Acore::GameObjectListSearcher searcher(bot, found, check);
        Cell::VisitAllObjects(bot, searcher, 80.f);
        GameObject const* best = nullptr;
        for (GameObject const* go : found)
            if (!best || bot->GetExactDist2d(go) < bot->GetExactDist2d(best))
                best = go;
        if (best && !s.hasAnchor)
            s.SetAnchor(best->GetPositionX(), best->GetPositionY(), 4.f);
    }

    // a reachable spot that is out of danger (and close enough to the anchor, if any)
    static bool FindSpot(Creature* bot, Player const* master, Situation const& s, Position& out, bool smallStep)
    {
        Map const* map = bot->GetMap();
        uint32 const phase = bot->GetPhaseMask();
        float const myZ = bot->GetPositionZ();
        float const leash = 50.f;
        bool const needAnchor = s.hasAnchor && s.AnchorDist(bot->GetPositionX(), bot->GetPositionY()) > s.anchorRadius;
        float const anchorDist = needAnchor ? s.AnchorDist(bot->GetPositionX(), bot->GetPositionY()) : 0.f;

        float cx = bot->GetPositionX(), cy = bot->GetPositionY();
        std::vector<float> rings;
        if (needAnchor)
        {
            cx = s.ax;
            cy = s.ay;
            rings = { s.anchorRadius * 0.35f, s.anchorRadius * 0.65f };
        }
        else if (smallStep)
            rings = { 5.f, 7.f };
        else
            rings = { 5.f, 8.f, 11.f, 15.f, 20.f, 26.f, 33.f, 40.f };

        // start looking away from the nearest danger (or towards ourselves when going to the anchor)
        float start = float(rand_norm()) * 2.f * float(M_PI);
        float best = 1e9f;
        for (Circle const& c : s.circles)
        {
            float const d = bot->GetExactDist2d(c.x, c.y);
            if (d < best)
            {
                best = d;
                start = std::atan2(bot->GetPositionY() - c.y, bot->GetPositionX() - c.x);
            }
        }
        if (needAnchor)
            start = std::atan2(bot->GetPositionY() - cy, bot->GetPositionX() - cx);
        else if (!s.eyes.empty())
            start = std::atan2(bot->GetPositionY() - s.eyes.front().y, bot->GetPositionX() - s.eyes.front().x);

        uint32 pathChecks = 0;
        for (float radius : rings)
        {
            for (int32 i = 0; i < 16; ++i)
            {
                float const step = float(((i + 1) / 2) * (i % 2 ? 1 : -1)) * float(M_PI) / 8.f;
                float const angle = start + step;
                float const x = cx + radius * std::cos(angle);
                float const y = cy + radius * std::sin(angle);
                if (s.InDanger(x, y))
                    continue;
                if (s.hasAnchor && s.AnchorDist(x, y) > s.anchorRadius * 0.9f)
                    continue;
                // a spot the rules give the bot (an anchor) is the point - no leash to you (Netherspite's portals are far)
                if (!needAnchor && master->FindMap() == bot->FindMap() && master->GetExactDist2d(x, y) > leash)
                    continue;
                float const z = map->GetHeight(phase, x, y, myZ + 5.f, true, needAnchor ? 25.f : 15.f);
                if (z <= INVALID_HEIGHT || std::fabs(z - myZ) > (needAnchor ? 12.f : 6.f))
                    continue;
                if (!s.eyes.empty() && s.Seen(map, phase, x, y, z))
                    continue;
                if (++pathChecks > 12)
                    return false;
                PathGenerator path(bot);
                path.SetPathLengthLimit(needAnchor ? anchorDist * 1.6f + 20.f : radius * 2.5f + 20.f);
                path.CalculatePath(x, y, z, false);
                if (path.GetPathType() & (PATHFIND_NOPATH | PATHFIND_INCOMPLETE | PATHFIND_SHORTCUT | PATHFIND_SHORT | PATHFIND_FARFROMPOLY))
                    continue;
                out.Relocate(x, y, z);
                return true;
            }
        }
        return false;
    }

    // ---- hooks for the bot AI --------------------------------------------------------------------
    void AddAoeSpots(Unit const* unit, AoeSpotsVec& spots)
    {
        if (!_enabled)
            return;
        MapRules const* m = RulesFor(unit->GetMapId());
        if (!m || (m->npcEntries.empty() && m->objectEntries.empty() && !m->anyCaster))
            return;
        std::vector<Creature*> npcs;
        {
            auto check = [m, unit](Creature* c) {
                if (c->IsNPCBotOrPet())
                    return false;
                if (!c->IsAlive())
                    return m->corpseEntries.count(c->GetEntry()) != 0;
                return m->npcEntries.count(c->GetEntry()) || (m->anyCaster && c->IsInCombat() && c->IsNonMeleeSpellCast(false, false, true));
            };
            std::list<Creature*> found;
            Acore::CreatureListSearcher searcher(unit, found, check);
            Cell::VisitAllObjects(unit, searcher, 60.f);
            npcs.assign(found.begin(), found.end());
        }
        for (Rule const* rp : m->rules)
        {
            Rule const& r = *rp;
            if (r.type == AVOID_NPC)
            {
                for (Creature* c : npcs)
                    if (!(r.param & 2) && c->GetEntry() == r.entry && (c->IsAlive() || (r.param & 1)) && (!r.spell || FindAura(c, r) || IsCastingRule(c, r)))
                        spots.emplace_back(c->GetPosition(), r.radius + c->GetCombatReach() * 0.5f);
            }
            else if (r.type == AVOID_CAST_TARGET)
            {
                for (Creature* c : npcs)
                {
                    float x, y;
                    if ((!r.entry || c->GetEntry() == r.entry) && c->IsAlive() && CastTargetSpot(c, r, x, y))
                        spots.emplace_back(Position(x, y, c->GetPositionZ()), r.radius);
                }
            }
            else if (r.type == AVOID_CAST)
            {
                for (Creature* c : npcs)
                    if ((!r.entry || c->GetEntry() == r.entry) && IsCastingRule(c, r))
                        spots.emplace_back(c->GetPosition(), r.radius);
            }
        }
        if (!m->objectEntries.empty())
        {
            auto check = [m](GameObject* go) { return go->isSpawned() && m->objectEntries.count(go->GetEntry()); };
            std::list<GameObject*> found;
            Acore::GameObjectListSearcher searcher(unit, found, check);
            Cell::VisitAllObjects(unit, searcher, 60.f);
            for (GameObject* go : found)
                for (Rule const* rp : m->rules)
                    if (rp->type == AVOID_OBJECT && rp->entry == go->GetEntry())
                        spots.emplace_back(go->GetPosition(), rp->radius);
        }
    }

    Unit* PriorityTarget(Creature const* bot, uint8 botRoles)
    {
        if (!_enabled)
            return nullptr;
        MapRules const* m = RulesFor(bot->GetMapId());
        if (!m || !m->hasKillFirst)
            return nullptr;
        bool const dps = botRoles & (ROLE_MELEE | ROLE_RANGED);
        std::unordered_map<uint32, Rule const*> wanted, evenly, own;
        for (Rule const* r : m->rules)
        {
            if (r->type == KILL_OWN)
                own[r->entry] = r;
            else if (dps && r->type == KILL_FIRST && RoleMatch(*r, botRoles))
                wanted[r->entry] = r;
            else if (dps && r->type == KILL_EVENLY && RoleMatch(*r, botRoles))
                evenly[r->entry] = r;
        }
        if (wanted.empty() && evenly.empty() && own.empty())
            return nullptr;

        // the add that is after this very bot (inner demons, fixates): its owner kills it, whatever its role
        if (!own.empty())
        {
            auto ownCheck = [&own, bot](Creature* c) {
                return own.count(c->GetEntry()) && c->IsAlive() && c->GetVictim() == bot && c->isTargetableForAttack(false);
            };
            std::list<Creature*> mine;
            Acore::CreatureListSearcher ownSearcher(bot, mine, ownCheck);
            Cell::VisitAllObjects(bot, ownSearcher, m->killFirstRange);
            if (!mine.empty())
                return mine.front();
        }
        if (!dps)
            return nullptr;

        // a set that must die together (Thekal's priests, Mimiron's parts): the healthiest one
        Creature* evenTarget = nullptr;
        if (!evenly.empty())
        {
            auto evenCheck = [&evenly, bot](Creature* c) {
                return evenly.count(c->GetEntry()) && c->IsAlive() && c->IsInCombat() && c->IsHostileTo(bot) && c->isTargetableForAttack(false);
            };
            std::list<Creature*> set;
            Acore::CreatureListSearcher evenSearcher(bot, set, evenCheck);
            Cell::VisitAllObjects(bot, evenSearcher, m->killFirstRange);
            for (Creature* c : set) // the last one too: they must all fall inside the window
                    if (!evenTarget || c->GetHealthPct() > evenTarget->GetHealthPct())
                        evenTarget = c;
        }
        if (wanted.empty())
            return evenTarget; // kill-first adds would still come first
        auto check = [&wanted, bot](Creature* c) {
            auto it = wanted.find(c->GetEntry());
            if (it == wanted.end() || !c->IsAlive() || !c->IsVisible())
                return false;
            if (!c->IsInCombat() && !c->IsTotem())
            {
                TempSummon const* summon = c->IsSummon() ? c->ToTempSummon() : nullptr;
                Unit const* summoner = summon ? summon->GetSummonerUnit() : nullptr;
                if (!summoner || !summoner->IsInCombat())
                    return false;
            }
            float const range = it->second->radius > 0.f ? it->second->radius : 40.f;
            return bot->GetExactDist(c) <= range && c->IsHostileTo(bot) && c->isTargetableForAttack(false);
        };
        std::list<Creature*> found;
        Acore::CreatureListSearcher searcher(bot, found, check);
        Cell::VisitAllObjects(bot, searcher, m->killFirstRange);
        Creature* best = nullptr;
        int32 bestPrio = 0;
        for (Creature* c : found)
        {
            int32 const prio = wanted[c->GetEntry()]->param;
            if (!best || prio > bestPrio || (prio == bestPrio && bot->GetExactDist(c) < bot->GetExactDist(best)))
            {
                best = c;
                bestPrio = prio;
            }
        }
        return best ? best : evenTarget;
    }

    bool IsAttackBlocked(Creature const* bot, Unit const* target, bool bySpell)
    {
        if (!target)
            return false;
        if (NikoCraftRaidJobs::BlocksAttack(bot, target)) // raid jobs: eggs out of reach, someone else's demon, the brain too early
            return true;
        if (!_enabled)
            return false;
        MapRules const* m = RulesFor(bot->GetMapId());
        if (!m || !m->hasStopAttack)
            return false;
        bool const meleeBot = bot->GetBotAI() && !bot->GetBotAI()->HasRole(BOT_ROLE_RANGED);
        for (Rule const* r : m->rules)
        {
            if (r->type != STOP_ATTACK || (r->entry && target->GetEntry() != r->entry) || (r->spell && !FindAura(target, *r)))
                continue; // no spell: always (immunities from the template)
            if (r->param == 0)
                return true;
            if (r->param == 1 && bySpell)
                return true;
            if (r->param == 2 && !bySpell && meleeBot)
                return true;
        }
        return false;
    }

    bool IsPriorityInterrupt(Unit const* caster)
    {
        if (!_enabled || !caster)
            return false;
        MapRules const* m = RulesFor(caster->GetMapId());
        if (!m || !m->hasInterrupt)
            return false;
        for (Rule const* r : m->rules)
            if (r->type == INTERRUPT && (!r->entry || caster->GetEntry() == r->entry) && IsCastingRule(caster, *r))
                return true;
        return false;
    }

    bool IsPriorityDispel(Unit const* target)
    {
        if (!_enabled || !target)
            return false;
        MapRules const* m = RulesFor(target->GetMapId());
        if (!m || !m->hasDispelFirst)
            return false;
        for (Rule const* r : m->rules)
            if (r->type == DISPEL_FIRST && FindAura(target, *r))
                return true;
        return false;
    }

    bool IsPriorityDispelSpell(uint32 mapId, uint32 spellId)
    {
        if (!_enabled)
            return false;
        MapRules const* m = RulesFor(mapId);
        if (!m || !m->hasDispelFirst)
            return false;
        for (Rule const* r : m->rules)
            if (r->type == DISPEL_FIRST && r->spells.count(spellId))
                return true;
        return false;
    }

    void AddHealNpcs(Creature const* bot, std::list<Unit*>& out)
    {
        if (!_enabled)
            return;
        MapRules const* m = RulesFor(bot->GetMapId());
        if (!m || !m->hasHealNpc)
            return;
        for (Rule const* r : m->rules)
        {
            if (r->type != HEAL_NPC)
                continue;
            float const range = r->radius > 0.f ? r->radius : 40.f;
            float const below = r->param > 0 ? float(r->param) : 100.f;
            auto check = [r, bot, range, below](Creature* c) {
                return c->GetEntry() == r->entry && c->IsAlive() && !c->IsHostileTo(bot) && bot->GetExactDist(c) <= range && c->GetHealthPct() < below;
            };
            std::list<Creature*> found;
            Acore::CreatureListSearcher searcher(bot, found, check);
            Cell::VisitAllObjects(bot, searcher, range);
            for (Creature* c : found)
            {
                // the more it's missing, the more often it's picked among the group
                uint32 const copies = 1 + uint32((100.f - c->GetHealthPct()) / 25.f);
                for (uint32 i = 0; i < copies; ++i)
                    out.push_back(c);
            }
        }
    }

    // where a boss's shot lands, the moment it's launched (instant missiles have no cast time to react to)
    void OnCreatureSpellLaunch(Spell const* spell)
    {
        if (!_enabled || !spell || !spell->m_spellInfo)
            return;
        Unit const* caster = spell->GetCaster();
        MapRules const* m = caster ? RulesFor(caster->GetMapId()) : nullptr;
        if (!m || !m->hasCastTarget)
            return;
        uint32 const id = spell->m_spellInfo->Id;
        uint32 const now = getMSTime();
        for (Rule const* r : m->rules)
        {
            if (r->type != AVOID_CAST_TARGET || r->param <= 0 || !r->spells.count(id) || (r->entry && caster->GetEntry() != r->entry))
                continue;
            float x = 0.f, y = 0.f;
            bool spot = false;
            if (spell->m_targets.HasDst())
            {
                if (WorldLocation const* dst = spell->m_targets.GetDstPos())
                {
                    x = dst->GetPositionX();
                    y = dst->GetPositionY();
                    spot = true;
                }
            }
            if (!spot)
            {
                if (Unit const* u = spell->m_targets.GetUnitTarget())
                {
                    x = u->GetPositionX();
                    y = u->GetPositionY();
                    spot = true;
                }
            }
            if (!spot)
                continue;
            std::lock_guard<std::mutex> lock(_lingerLock);
            _lingerSpots.push_back({ x, y, r->radius, now + uint32(r->param) });
        }
    }

    // ---- hand-written fights ---------------------------------------------------------------------

    static bool CastsAnyOf(Unit const* u, std::unordered_set<uint32> const& ids)
    {
        for (CurrentSpellTypes t : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
            if (Spell const* sp = u->GetCurrentSpell(t))
                if (sp->m_spellInfo && ids.count(sp->m_spellInfo->Id))
                    return true;
        return false;
    }

    bool HiredBotNear(Map* map, Position const& center, float range, bool flat, WorldObject const* losFrom)
    {
        if (!_enabled || !map)
            return false;
        for (auto const& ref : map->GetPlayers())
        {
            Player* p = ref.GetSource();
            if (!p || !p->HaveBot())
                continue;
            for (auto const& [guid, bot] : *p->GetBotMgr()->GetBotMap())
            {
                if (!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->FindMap() != map)
                    continue;
                float const d = flat ? center.GetExactDist2d(bot) : center.GetExactDist(bot);
                if (d <= range && (!losFrom || losFrom->IsWithinLOSInMap(bot)))
                    return true;
            }
        }
        return false;
    }

    void ForEachHiredBot(Map* map, std::function<void(Creature*)> const& fn)
    {
        if (!_enabled || !map)
            return;
        std::vector<Creature*> bots; // collect first: fn may kill or move them
        for (auto const& ref : map->GetPlayers())
        {
            Player* p = ref.GetSource();
            if (!p || !p->HaveBot())
                continue;
            for (auto const& [guid, bot] : *p->GetBotMgr()->GetBotMap())
                if (bot && bot->IsInWorld() && bot->IsAlive() && bot->FindMap() == map)
                    bots.push_back(bot);
        }
        for (Creature* b : bots)
            fn(b);
    }

    bool PickableBot(Unit const* unit)
    {
        if (!unit || !unit->IsNPCBot() || !BotsTakePlayerMechanics() || !unit->IsAlive())
            return false;
        bot_ai const* ai = unit->ToCreature()->GetBotAI();
        return ai && !ai->IAmFree();
    }

    void ForEachPickableBot(Map* map, std::function<void(Creature*)> const& fn)
    {
        if (BotsTakePlayerMechanics())
            ForEachHiredBot(map, fn);
    }

    Unit* SelectPlayerOrBot(Creature const* source, float maxdist, uint32 excludeAura, bool mustBeInLOS)
    {
        if (!source || !source->IsInWorld())
            return nullptr;
        std::vector<Unit*> list;
        auto consider = [&](Unit* u) {
            if (!source->IsWithinDistInMap(u, maxdist, true, false) || !u->IsAlive())
                return;
            if (excludeAura && u->HasAura(excludeAura))
                return;
            if (mustBeInLOS && !source->IsWithinLOSInMap(u))
                return;
            list.push_back(u);
        };
        for (auto const& ref : source->GetMap()->GetPlayers())
            if (Player* p = ref.GetSource())
                if (!p->IsGameMaster())
                    consider(p);
        ForEachPickableBot(source->GetMap(), consider);
        return list.empty() ? nullptr : list[urand(0, uint32(list.size()) - 1)];
    }

    uint8 BotRoles(Unit const* unit)
    {
        if (!unit || !unit->IsNPCBot())
            return 0;
        bot_ai const* ai = unit->ToCreature()->GetBotAI();
        if (!ai)
            return 0;
        uint8 r = 0; // same as bot_ai::_nikoMechRoles
        if (ai->IsTank())
            r |= ROLE_TANK;
        if (ai->HasRole(BOT_ROLE_HEAL))
            r |= ROLE_HEALER;
        if (ai->HasRole(BOT_ROLE_DPS) && !ai->IsTank())
            r |= ai->HasRole(BOT_ROLE_RANGED) ? ROLE_RANGED : ROLE_MELEE;
        if (!r)
            r = ai->HasRole(BOT_ROLE_RANGED) ? ROLE_RANGED : ROLE_MELEE;
        return r;
    }

    uint32 HiredBotsAlive(Map* map, Player const* ignoredOwner)
    {
        if (!_enabled || !map)
            return 0;
        uint32 n = 0;
        for (auto const& ref : map->GetPlayers())
        {
            Player* p = ref.GetSource();
            if (!p || p == ignoredOwner || !p->HaveBot())
                continue;
            for (auto const& [guid, bot] : *p->GetBotMgr()->GetBotMap())
                if (bot && bot->IsInWorld() && bot->IsAlive() && bot->FindMap() == map)
                    ++n;
        }
        return n;
    }

    bool HiredBotNear(WorldObject const* center, float range, bool flat)
    {
        return center && center->IsInWorld() && HiredBotNear(center->GetMap(), *center, range, flat, nullptr);
    }

    void Specials(Creature* bot)
    {
        if (!_enabled || bot->GetMapId() != 649)
            return;
        Creature const* fjola = bot->FindNearestCreature(NPC_FJOLA, 100.f);
        Creature const* eydis = bot->FindNearestCreature(NPC_EYDIS, 100.f);
        if ((!fjola || !fjola->IsInCombat()) && (!eydis || !eydis->IsInCombat()))
            return;
        uint32 want = 0;
        if ((fjola && CastsAnyOf(fjola, _lightVortex)) || (eydis && CastsAnyOf(eydis, _lightVortex)))
            want = SPELL_LIGHT_ESSENCE;
        else if ((fjola && CastsAnyOf(fjola, _darkVortex)) || (eydis && CastsAnyOf(eydis, _darkVortex)))
            want = SPELL_DARK_ESSENCE;
        else if (!bot->HasAura(SPELL_LIGHT_ESSENCE) && !bot->HasAura(SPELL_DARK_ESSENCE))
            want = SPELL_LIGHT_ESSENCE;
        if (!want || bot->HasAura(want))
            return;
        bot->RemoveAurasDueToSpell(want == SPELL_LIGHT_ESSENCE ? SPELL_DARK_ESSENCE : SPELL_LIGHT_ESSENCE);
        bot->CastSpell(bot, want, true);
    }

    bool IsNoDispel(uint32 spellId)
    {
        return _enabled && _noDispel.count(spellId);
    }

    // ---- fight recorder --------------------------------------------------------------------------
    struct RecKey
    {
        uint32 map, spell, caster;
        bool operator==(RecKey const& o) const { return map == o.map && spell == o.spell && caster == o.caster; }
    };
    struct RecKeyHash
    {
        size_t operator()(RecKey const& k) const { return (size_t(k.map) * 1000003u) ^ (size_t(k.spell) * 7919u) ^ size_t(k.caster); }
    };
    struct RecVal
    {
        uint64 damage = 0;
        uint32 hits = 0, auras = 0, deaths = 0, botHits = 0, playerHits = 0;
    };

    static std::mutex _recLock;
    static std::atomic<bool> _anyRecorder{ false };
    static std::unordered_set<ObjectGuid::LowType> _recorders;            // players with the recorder on
    static std::unordered_map<RecKey, RecVal, RecKeyHash> _recDelta;      // not saved yet
    static std::unordered_map<ObjectGuid, RecKey> _lastHit;               // victim -> what hit it last (deaths)
    static uint32 _saveTimer = 0;

    // the player whose recorder this victim belongs to, if any
    static bool IsRecorded(Unit const* victim)
    {
        if (Player const* p = victim->ToPlayer())
            return _recorders.count(p->GetGUID().GetCounter()) != 0;
        if (victim->IsNPCBot())
            if (bot_ai const* ai = victim->ToCreature()->GetBotAI())
                if (!ai->IAmFree())
                    if (Player const* owner = ai->GetBotOwner())
                        return _recorders.count(owner->GetGUID().GetCounter()) != 0;
        return false;
    }

    static bool IsBossSide(Unit const* attacker)
    {
        if (!attacker || attacker->IsControlledByPlayer() || attacker->IsPlayer())
            return false;
        Creature const* c = attacker->ToCreature();
        return c && !c->IsNPCBotOrPet();
    }

    static bool RecordHere(Unit const* victim, Unit const* attacker)
    {
        Map const* map = victim->FindMap();
        if (!map)
            return false;
        if (map->IsDungeon())
            return true;
        Creature const* c = attacker ? attacker->ToCreature() : nullptr;
        return c && c->GetCreatureTemplate()->rank == CREATURE_ELITE_WORLDBOSS;
    }

    static uint32 CasterEntry(Unit const* attacker)
    {
        if (Creature const* c = attacker->ToCreature())
        {
            // summons and triggers of a boss: count them under the boss when we can tell
            if (Unit const* owner = c->GetCharmerOrOwner())
                if (Creature const* oc = owner->ToCreature())
                    return oc->GetEntry();
            return c->GetEntry();
        }
        return 0;
    }

    void RecordDamage(Unit* victim, Unit* attacker, uint32 damage, SpellInfo const* spell)
    {
        if (!_anyRecorder.load(std::memory_order_relaxed) || !victim || !attacker || !damage)
            return;
        if (!IsBossSide(attacker) || !RecordHere(victim, attacker))
            return;
        std::lock_guard<std::mutex> lock(_recLock);
        if (!IsRecorded(victim))
            return;
        RecKey const key{ victim->GetMapId(), spell ? spell->Id : 0u, CasterEntry(attacker) };
        RecVal& v = _recDelta[key];
        v.damage += damage;
        ++v.hits;
        if (victim->IsPlayer())
            ++v.playerHits;
        else
            ++v.botHits;
        _lastHit[victim->GetGUID()] = key;
    }

    void RecordAura(Unit* victim, Aura* aura)
    {
        if (!_anyRecorder.load(std::memory_order_relaxed) || !victim || !aura)
            return;
        Unit* caster = aura->GetCaster();
        if (!IsBossSide(caster) || aura->GetSpellInfo()->IsPositive() || !RecordHere(victim, caster))
            return;
        std::lock_guard<std::mutex> lock(_recLock);
        if (!IsRecorded(victim))
            return;
        RecVal& v = _recDelta[RecKey{ victim->GetMapId(), aura->GetId(), CasterEntry(caster) }];
        ++v.auras;
        if (victim->IsPlayer())
            ++v.playerHits;
        else
            ++v.botHits;
    }

    void RecordDeath(Unit* victim)
    {
        if (!_anyRecorder.load(std::memory_order_relaxed) || !victim)
            return;
        std::lock_guard<std::mutex> lock(_recLock);
        auto it = _lastHit.find(victim->GetGUID());
        if (it == _lastHit.end())
            return;
        ++_recDelta[it->second].deaths;
        _lastHit.erase(it);
    }

    static void SaveRecorder()
    {
        std::unordered_map<RecKey, RecVal, RecKeyHash> delta;
        {
            std::lock_guard<std::mutex> lock(_recLock);
            delta.swap(_recDelta);
        }
        if (delta.empty())
            return;
        CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
        uint32 const now = uint32(time(nullptr));
        for (auto const& [k, v] : delta)
            trans->Append("INSERT INTO nikocraft_bot_mech_log (map, spell, caster, hits, damage, auras, deaths, bot_hits, player_hits, last_seen) "
                "VALUES ({}, {}, {}, {}, {}, {}, {}, {}, {}, {}) ON DUPLICATE KEY UPDATE hits = hits + VALUES(hits), damage = damage + VALUES(damage), "
                "auras = auras + VALUES(auras), deaths = deaths + VALUES(deaths), bot_hits = bot_hits + VALUES(bot_hits), "
                "player_hits = player_hits + VALUES(player_hits), last_seen = VALUES(last_seen)",
                k.map, k.spell, k.caster, v.hits, v.damage, v.auras, v.deaths, v.botHits, v.playerHits, now);
        CharacterDatabase.CommitTransaction(trans);
    }

    void Update(uint32 diff)
    {
        _saveTimer += diff;
        if (_saveTimer < 60000)
            return;
        _saveTimer = 0;
        SaveRecorder();
        std::lock_guard<std::mutex> lock(_recLock);
        if (_lastHit.size() > 5000)
            _lastHit.clear();
    }

    // ---- commands --------------------------------------------------------------------------------
    static std::string SpellName(uint32 id)
    {
        if (!id)
            return "Melee";
        SpellInfo const* si = sSpellMgr->GetSpellInfo(id);
        return si ? std::string(si->SpellName[sWorld->GetDefaultDbcLocale()]) : Acore::StringFormat("spell {}", id);
    }

    static std::string CreatureName(uint32 entry)
    {
        CreatureTemplate const* ct = entry ? sObjectMgr->GetCreatureTemplate(entry) : nullptr;
        return ct ? ct->Name : std::string("?");
    }

    void ShowStatus(ChatHandler* handler, Player* player)
    {
        MapRules const* m = RulesFor(player->GetMapId());
        uint32 counts[MAX_TYPES] = {};
        uint32 total = 0;
        if (m)
            for (Rule const* r : m->rules)
                if (r->map >= 0)
                {
                    ++counts[r->type];
                    ++total;
                }
        std::string types;
        for (uint8 t = 1; t < MAX_TYPES; ++t)
            if (counts[t])
                types += Acore::StringFormat("{}{} {}", types.empty() ? "" : ", ", counts[t], TypeNames[t]);
        bool recording;
        {
            std::lock_guard<std::mutex> lock(_recLock);
            recording = _recorders.count(player->GetGUID().GetCounter()) != 0;
        }
        handler->PSendSysMessage("|cff66ccff[Mechanics]|r {} - {} rules in all. Here: {}{}. Fight recorder: {}.", _enabled ? "on" : "off (NpcBot.NikoCraft.Mechanics.Enable)",
            uint32(_rules.size()), total ? Acore::StringFormat("{} rules", total) : std::string("none"), types.empty() ? "" : " (" + types + ")",
            recording ? "|cff40ff40recording|r" : "off (.botmech log on)");
        handler->PSendSysMessage("Boss abilities that pick players only {} pick your bots too (NpcBot.NikoCraft.Mechanics.BotsTakePlayerMechanics).",
            BotsTakePlayerMechanics() ? "can" : "don't");
    }

    void ListRules(ChatHandler* handler, Player* player)
    {
        MapRules const* m = RulesFor(player->GetMapId());
        uint32 shown = 0, total = 0;
        if (m)
            for (Rule const* r : m->rules)
            {
                if (r->map < 0)
                    continue;
                ++total;
                if (shown >= 25)
                    continue;
                ++shown;
                handler->PSendSysMessage("  {} {}", TypeNames[r->type], r->comment);
            }
        handler->PSendSysMessage("|cff66ccff[Mechanics]|r {} rules on this map{}.", total, total > shown ? Acore::StringFormat(" (first {} shown)", shown) : std::string());
    }

    void SetLogging(ChatHandler* handler, Player* player, bool on)
    {
        {
            std::lock_guard<std::mutex> lock(_recLock);
            if (on)
                _recorders.insert(player->GetGUID().GetCounter());
            else
                _recorders.erase(player->GetGUID().GetCounter());
            _anyRecorder.store(!_recorders.empty());
        }
        if (!on)
            SaveRecorder();
        handler->PSendSysMessage("|cff66ccff[Mechanics]|r Fight recorder {}.", on
            ? "on - in dungeons, raids and at world bosses it notes what hits you and your bots (.botmech report shows the worst)"
            : "off - what it recorded is saved (.botmech report)");
    }

    void Report(ChatHandler* handler, Player* player, bool allMaps)
    {
        SaveRecorder();
        QueryResult result = allMaps
            ? CharacterDatabase.Query("SELECT map, spell, caster, hits, damage, auras, deaths, bot_hits, player_hits FROM nikocraft_bot_mech_log ORDER BY deaths DESC, damage DESC LIMIT 60")
            : CharacterDatabase.Query("SELECT map, spell, caster, hits, damage, auras, deaths, bot_hits, player_hits FROM nikocraft_bot_mech_log WHERE map = {} ORDER BY deaths DESC, damage DESC LIMIT 60", player->GetMapId());
        if (!result)
        {
            handler->SendSysMessage("|cff66ccff[Mechanics]|r Nothing recorded yet - .botmech log on, then fight in a dungeon, raid or at a world boss.");
            return;
        }
        uint32 shown = 0, covered = 0;
        do
        {
            Field* f = result->Fetch();
            uint32 const map = f[0].Get<uint32>(), spell = f[1].Get<uint32>(), caster = f[2].Get<uint32>();
            bool const known = (spell && _ruleSpells.count(spell)) || (!spell && _ruleEntries.count(caster));
            if (known)
            {
                ++covered;
                continue;
            }
            if (shown >= 15)
                continue;
            ++shown;
            MapEntry const* me = sMapStore.LookupEntry(map);
            handler->PSendSysMessage("  |cffffd100{}|r ({}) by {} - {} hits, {} damage, {} debuffs, {} deaths{}", SpellName(spell), spell, CreatureName(caster),
                f[3].Get<uint32>(), f[4].Get<uint64>(), f[5].Get<uint32>(), f[6].Get<uint32>(),
                allMaps && me ? Acore::StringFormat(" [{}]", me->name[sWorld->GetDefaultDbcLocale()]) : std::string());
        } while (result->NextRow());
        handler->PSendSysMessage("|cff66ccff[Mechanics]|r The worst {} things nothing handles yet{} ({} more are covered by rules). Saved in nikocraft_bot_mech_log - ask for rows for them.",
            shown, allMaps ? "" : " on this map", covered);
    }

    void Reload(ChatHandler* handler)
    {
        Load();
        handler->PSendSysMessage("|cff66ccff[Mechanics]|r Reloaded: {} rules.", uint32(_rules.size()));
    }
}

// ---- the bot side ----------------------------------------------------------------------------------
uint8 bot_ai::_nikoMechRoles() const
{
    using namespace NikoCraftMechanics;
    uint8 roles = 0;
    if (IsTank())
        roles |= ROLE_TANK;
    if (HasRole(BOT_ROLE_HEAL))
        roles |= ROLE_HEALER;
    if (HasRole(BOT_ROLE_DPS) && !IsTank())
        roles |= HasRole(BOT_ROLE_RANGED) ? ROLE_RANGED : ROLE_MELEE;
    if (!roles)
        roles = HasRole(BOT_ROLE_RANGED) ? ROLE_RANGED : ROLE_MELEE;
    return roles;
}

void bot_ai::_nikoMechanicsUpdate()
{
    using namespace NikoCraftMechanics;
    if (IAmFree() || !master->IsPlayer() || !me->IsAlive() || me->GetVehicle() || !NikoCraftMechanics::Enabled())
    {
        _nikoMechHoldCast = false;
        return;
    }
    uint32 const now = getMSTime();
    //NikoCraft: raid jobs - clicking, carrying, visiting other realms (nikocraft_raidjobs.cpp)
    if (_nikoJobUpdate(now))
        return;
    // a move in progress
    if (_nikoMechMoveUntil)
    {
        if (TimeReached(_nikoMechMoveUntil, now) || me->GetExactDist2d(&_nikoMechPos) < 1.5f || CCed(me, true))
            _nikoMechMoveUntil = 0;
        else
            return;
    }
    if (!TimeReached(_nikoMechCheckAt, now))
        return;
    _nikoMechCheckAt = now + 250;
    // open world (world bosses): only while fighting
    if (!HasRulesFor(me->GetMapId()) || (!me->GetMap()->IsDungeon() && !me->IsInCombat() && !master->IsInCombat()))
    {
        _nikoMechHoldCast = false;
        _nikoMechNoticeAt = 0;
        return;
    }

    NikoCraftMechanics::Specials(me);
    Situation s;
    Evaluate(me, master, _nikoMechRoles(), s);
    _nikoMechHoldCast = s.holdCast;
    if (s.holdCast && s.interruptCast && IsCasting())
        me->InterruptNonMeleeSpells(false);
    // tank swap: the other tank's debuff is stacked too high - take the boss
    if (s.taunt && TimeReached(_nikoMechTauntAt, now) && s.taunt->IsAlive())
    {
        _nikoMechTauntAt = now + 8000;
        me->CastSpell(s.taunt, 355, true); // Taunt
        me->Attack(s.taunt, true);
    }
    // a gaze: back to it, nothing cast until it's over
    if (s.faceAway)
    {
        if (IsCasting())
            me->InterruptNonMeleeSpells(false);
        if (me->isMoving())
            me->BotStopMovement();
        me->SetFacingTo(Position::NormalizeOrientation(me->GetAbsoluteAngle(s.fx, s.fy) + float(M_PI)));
        _nikoMechHoldCast = true;
        _nikoMechHoldUntil = now + 600;
        return;
    }
    if (!s.active || HasBotCommandState(BOT_COMMAND_FULLSTOP) || CCed(me, true) || JumpingOrFalling())
    {
        _nikoMechNoticeAt = 0;
        return;
    }

    if (s.standStill)
    {
        if (me->isMoving())
            me->BotStopMovement();
        _nikoMechHoldUntil = now + 600;
        return;
    }

    bool const danger = s.InDanger(me->GetPositionX(), me->GetPositionY()) ||
        (!s.eyes.empty() && s.Seen(me->GetMap(), me->GetPhaseMask(), me->GetPositionX(), me->GetPositionY(), me->GetPositionZ()));
    bool const tooFar = s.hasAnchor && s.AnchorDist(me->GetPositionX(), me->GetPositionY()) > s.anchorRadius;
    if (!danger && !tooFar)
    {
        _nikoMechNoticeAt = 0;
        if (s.keepMoving && !me->isMoving() && TimeReached(_nikoMechKeepMoveAt, now))
        {
            _nikoMechKeepMoveAt = now + 1200;
            Position spot;
            if (FindSpot(me, master, s, spot, true))
            {
                _nikoMechPos = spot;
                _nikoMechMoveUntil = now + 2500;
                _nikoMechHoldUntil = now + 2700;
                me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), 0.0f, 0.0f, nullptr, true));
            }
        }
        else if (s.holdHere)
            _nikoMechHoldUntil = now + 600;
        return;
    }

    // reaction time: gladiators react at once, casual bots take a moment
    if (!_nikoMechNoticeAt)
    {
        _nikoMechNoticeAt = now + uint32(900.f - 700.f * GetSkillValue());
        if (!_nikoMechNoticeAt)
            _nikoMechNoticeAt = 1;
    }
    if (!TimeReached(_nikoMechNoticeAt, now))
        return;

    Position spot;
    if (!FindSpot(me, master, s, spot, false))
        return;
    if (IsCasting())
        me->InterruptNonMeleeSpells(false);
    _nikoMechPos = spot;
    _nikoMechMoveUntil = now + 4000;
    _nikoMechHoldUntil = now + 4000 + (s.holdHere ? 600 : 400);
    me->GetMotionMaster()->Add(new PointMovementGenerator<Creature>(1, spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ(), 0.0f, 0.0f, nullptr, true));
}

bool bot_ai::_nikoMechHolds() const
{
    using NikoCraftMechanics::TimeReached;
    return _nikoMechHoldUntil != 0 && !TimeReached(_nikoMechHoldUntil, getMSTime());
}
