/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Sprint and Vigor - see nikocraft_vigor.h (docs/VIGOR.md in the repack).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_vigor.h"
#include "nikocraft_combos.h"
#include "nikocraft_telegraph.h"
#include "nikocraft_classless.h"
#include "nikocraft_perks.h"
#include "bot_ai.h"
#include "botcommon.h"
#include "botmgr.h"
#include "Config.h"
#include "Creature.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "Player.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "WorldSession.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr std::string_view PREFIX = "NCVG";
    constexpr Powers POWER_VIGOR = POWER_FOCUS;     // no player uses Focus in 3.3.5 (hunter pets do: theirs is their own)
    constexpr uint32 TICK = 100;                    // ms between a player's Vigor updates
    constexpr uint32 AURA_CHECK = 1000;             // ... between looks at its food, drink and Well Fed
    constexpr uint32 SPRINT_GRACE = 400;            // a lunge or a dive this soon after the sprint stopped still counts
    constexpr uint32 LUNGE_COOLDOWN = 2500;
    constexpr float LUNGE_RANGE = 12.f;             // edge to edge, yards
    constexpr float EATING_FACTOR = 4.f;            // eating or drinking: it comes back this much faster
    constexpr float WELL_FED_FACTOR = 1.25f;
    constexpr float ARMOR_DRAIN = 1.f / 50.f;       // each point of armor weight: 2% faster drain (the bar itself stays
                                                    // full size)
    constexpr float PATHFINDER_DRAIN = 4.f;         // each % of Pathfinder speed: drain over 100 + 4x that
    constexpr float RHYTHM_FLOW = 0.1f;             // Battle Rhythm: each point, a tenth of the pace right after spending

    std::atomic<bool> s_on{ true };
    std::atomic<uint32> s_max{ 100 }, s_speed{ 200 }, s_loud{ 10 }, s_windedPct{ 25 }, s_windedSlow{ 20 }, s_lungeCost{ 20 },
        s_diveCost{ 15 }, s_divePct{ 150 }, s_potion{ 40 }, s_regenDelay{ 1000 }, s_tireMs{ 8000 };
    // the punch: after one, Vigor waits this long - no perk shortens it; and the global cooldown (half a second)
    std::atomic<uint32> s_punchDelay{ 3000 }, s_gcd{ 500 };
    constexpr uint32 SPELL_PUNCH = 111001;          // Armless Strike (NikoCraftCombos::SPELL_ARMLESS_STRIKE)
    std::atomic<float> s_drain{ 10.f }, s_regen{ 12.f }, s_regenCombat{ 6.f };
    std::atomic<bool> s_tire{ true };

    struct State
    {
        bool key = false;                           // Shift held (the addon)
        bool sprinting = false;
        bool winded = false;
        float vigor = -1.f;                         // -1: not read from the character yet
        int32 shown = -1;                           // the Focus power as last set here (-1: none yet)
        uint32 acc = 0;                             // ms since its last tick
        uint64 spentAt = 0, sprintEndedAt = 0, lungeAt = 0, auraCheckAt = 0, punchAt = 0;
        bool eating = false, wellFed = false;
        uint32 offKey = 0, offMove = 0, offFaster = 0, offWinded = 0, offDry = 0, ticks = 0;     // why not sprinting (ticks)
    };

    std::mutex s_lock;                              // the states: the world thread (addon messages) and the map threads
    std::unordered_map<ObjectGuid, State> s_states;

    uint64 Now()
    {
        return uint64(GameTime::GetGameTimeMS().count());
    }

    // heavy armor weighs on it: a classless character's encumbrance (not a Death Knight's - nikocraft_classless.cpp)
    uint32 Weight(Player const* player)
    {
        if (player->getClass() == CLASS_DEATH_KNIGHT || !NikoCraftClassless::Is(player))
            return 0;
        return NikoCraftClassless::ArmorWeight(player);
    }

    float MaxOf(Player const* /*player*/, uint32 /*weight*/)
    {
        return float(s_max);
    }

    // a faster speed buff than the sprint's (a rogue's Sprint, Dash): the sprint adds nothing - and costs nothing
    bool FasterBuff(Player const* player)
    {
        for (AuraEffect const* eff : player->GetAuraEffectsByType(SPELL_AURA_MOD_INCREASE_SPEED))
            if (eff->GetId() != NikoCraftVigor::SPELL_SPRINTING && eff->GetAmount() >= int32(s_speed))
                return true;
        return false;
    }

    // running on foot: forward or to a side (backing up isn't sped up), not walking, swimming, mounted, flying, carried
    char const* s_lastNo = "";                      // (the self test: the last reason a sprint couldn't be)
    char const* s_lastRefused = "";                 // (... and why a buff the server keeps on couldn't go on)
    bool CanSprint(Player const* player)
    {
        char const* no = !player->IsAlive() ? "dead" : player->IsMounted() ? "mounted" : player->IsInFlight() ? "on a flight" :
            player->GetVehicle() ? "in a vehicle" : player->IsFlying() ? "flying" : player->HasUnitState(UNIT_STATE_ROOT) ? "rooted" :
            player->HasUnitMovementFlag(MOVEMENTFLAG_SWIMMING) ? "swimming" : player->HasUnitMovementFlag(MOVEMENTFLAG_WALKING) ? "walking" : nullptr;
        if (no)
        {
            s_lastNo = no;
            return false;
        }
        // (HasUnitMovementFlag wants every flag it is given: one at a time)
        return player->HasUnitMovementFlag(MOVEMENTFLAG_FORWARD) || player->HasUnitMovementFlag(MOVEMENTFLAG_STRAFE_LEFT) ||
            player->HasUnitMovementFlag(MOVEMENTFLAG_STRAFE_RIGHT);
    }

    // eating or drinking (a food or drink aura: it ends when you stand up), Well Fed (any food buff of that name)
    void LookAtFood(Player const* player, bool& eating, bool& wellFed)
    {
        eating = wellFed = false;
        for (auto const& [id, app] : player->GetAppliedAuras())
        {
            SpellInfo const* info = app->GetBase()->GetSpellInfo();
            if ((info->AuraInterruptFlags & AURA_INTERRUPT_FLAG_NOT_SEATED) &&
                (info->HasAura(SPELL_AURA_MOD_REGEN) || info->HasAura(SPELL_AURA_MOD_POWER_REGEN) ||
                 info->HasAura(SPELL_AURA_OBS_MOD_HEALTH) || info->HasAura(SPELL_AURA_OBS_MOD_POWER)))
                eating = true;
            if (info->SpellName[0] && std::strcmp(info->SpellName[0], "Well Fed") == 0)
                wellFed = true;
        }
    }

    // a buff the server keeps on (the sprint: as long as the key is held), its amounts from the settings
    void Keep(Unit* unit, uint32 spellId, bool on, int32 amount0, int32 amount1)
    {
        Aura* aura = unit->GetAura(spellId);
        if (!on)
        {
            if (aura)
                unit->RemoveAurasDueToSpell(spellId);
            return;
        }
        if (!aura)
            aura = unit->AddAura(spellId, unit);
        if (!aura)
        {
            SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId);
            s_lastRefused = info && unit->IsImmunedToSpell(info) ? "immune" : "refused";
            return;
        }
        if (AuraEffect* eff = aura->GetEffect(EFFECT_0))
            if (eff->GetAmount() != amount0)
                eff->ChangeAmount(amount0);
        if (AuraEffect* eff = aura->GetEffect(EFFECT_1))
            if (eff->GetAmount() != amount1)
                eff->ChangeAmount(amount1);
    }

    // your bots following you (hired, out of a fight, not told to stay) sprint as you do
    void BotsSprint(Player* player, bool sprinting)
    {
        BotMgr* mgr = player->GetBotMgr();
        if (!mgr)
            return;
        for (auto const& [guid, bot] : *mgr->GetBotMap())
        {
            if (!bot || !bot->IsInWorld() || bot->GetMap() != player->GetMap())
                continue;
            bot_ai const* ai = bot->GetBotAI();
            bool const follows = sprinting && bot->IsAlive() && !bot->IsInCombat() && ai && !ai->IAmFree() &&
                !ai->HasBotCommandState(BOT_COMMAND_STAY | BOT_COMMAND_FULLSTOP | BOT_COMMAND_INACTION);
            if (follows != bot->HasAura(NikoCraftVigor::SPELL_SPRINTING))
                Keep(bot, NikoCraftVigor::SPELL_SPRINTING, follows, int32(s_speed), 0);
        }
    }
}

namespace NikoCraftVigor
{
    void LoadConfig()
    {
        s_on = sConfigMgr->GetOption<bool>("NikoCraft.Vigor.Enable", true);
        s_max = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.Max", 100), 20, 1000);
        s_speed = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.SprintSpeed", 200), 0, 500);
        s_drain = std::clamp(sConfigMgr->GetOption<float>("NikoCraft.Vigor.SprintDrain", 10.f), 0.f, 1000.f);
        s_regen = std::clamp(sConfigMgr->GetOption<float>("NikoCraft.Vigor.Regen", 12.f), 0.f, 1000.f);
        s_regenCombat = std::clamp(sConfigMgr->GetOption<float>("NikoCraft.Vigor.RegenCombat", 6.f), 0.f, 1000.f);
        s_regenDelay = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.RegenDelay", 1000), 60000);
        s_punchDelay = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.PunchRegenDelay", 3000), 60000);
        s_gcd = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.GlobalCooldown", 500), 1500);
        s_windedPct = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.WindedPct", 25), 100);
        s_windedSlow = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.WindedSlow", 20), 90);
        s_loud = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.Loud", 10), 40);
        s_lungeCost = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.LungeCost", 20), 1000);
        s_diveCost = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.DiveCost", 15), 1000);
        s_divePct = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.DivePct", 150), 100, 300);
        s_potion = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.Potion", 40), 1000);
        s_tire = sConfigMgr->GetOption<bool>("NikoCraft.Vigor.CreaturesTire", true);
        s_tireMs = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.TireSeconds", 8), 2, 120) * 1000;
    }

    bool Enabled()
    {
        return s_on;
    }

    void OnPlayerUpdate(Player* player, uint32 diff)
    {
        if (!s_on || !player || !player->IsInWorld())
            return;
        uint64 const now = Now();
        // what it's doing (the world read outside the lock)
        bool const moving = CanSprint(player);
        bool const faster = moving && FasterBuff(player);
        bool const canSprint = moving && !faster;
        bool const inCombat = player->IsInCombat();
        uint32 const weight = Weight(player);
        float const max = MaxOf(player, weight);
        int32 const pathfinder = NikoCraftPerks::SpeedPct(player);   // (the perk totals have their own lock: not under ours)
        int32 const secondWind = NikoCraftPerks::VigorRegenPct(player);
        int32 const rhythm = NikoCraftPerks::VigorRhythm(player);
        bool lookAtFood = false;
        int32 const field = int32(player->GetPower(POWER_VIGOR));
        float vigor = 0.f;
        bool sprinting = false, winded = false, started = false, stopped = false;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            State& st = s_states[player->GetGUID()];
            st.acc += diff;
            if (st.acc < TICK && st.vigor >= 0.f)
                return;
            float const dt = std::min<uint32>(st.acc, 1000) / 1000.f;
            st.acc = 0;
            if (st.vigor < 0.f)
                st.vigor = std::min(float(field), max);     // the character's own (it is saved)
            else if (st.shown >= 0 && field != st.shown)
            {
                // the power changed elsewhere - a spell's Vigor cost taken (Spell::TakePower), a level's reset: followed
                st.vigor = std::clamp(st.vigor + float(field - st.shown), 0.f, max);
                if (field < st.shown)
                    st.spentAt = now;
            }
            if (now >= st.auraCheckAt)
            {
                st.auraCheckAt = now + AURA_CHECK;
                lookAtFood = true;                  // (looked at below, outside the lock; it counts from the next tick)
            }
            st.vigor = std::min(st.vigor, max);
            bool const want = st.key && canSprint && !st.winded && st.vigor > 0.f;
            ++st.ticks;
            if (!want)
                ++(!st.key ? st.offKey : !moving ? st.offMove : faster ? st.offFaster : st.winded ? st.offWinded : st.offDry);
            if (want)
            {
                float const drain = s_drain * (1.f + ARMOR_DRAIN * float(weight)) * 100.f / (100.f + PATHFINDER_DRAIN * float(pathfinder));
                st.vigor = std::max(0.f, st.vigor - drain * dt);
                st.spentAt = now;
                if (st.vigor <= 0.f)
                    st.winded = true;               // run dry: winded till a quarter is back
            }
            else
            {
                float rate = inCombat ? s_regenCombat : s_regen;
                if (st.eating)
                    rate *= EATING_FACTOR;
                if (st.wellFed)
                    rate *= WELL_FED_FACTOR;
                rate *= 1.f + float(secondWind) / 100.f;     // Second Wind (a perk)
                // right after a punch none comes back, whatever the perks; right after spending anything else none
                // either - but with Battle Rhythm (a perk) some does
                if (st.punchAt && now - st.punchAt < s_punchDelay)
                    rate = 0.f;
                else if (now - st.spentAt < s_regenDelay)
                    rate *= std::min(1.f, float(rhythm) * RHYTHM_FLOW);
                st.vigor = std::min(max, st.vigor + rate * dt);
            }
            if (st.winded && st.vigor >= max * float(s_windedPct) / 100.f)
                st.winded = false;
            bool const now_sprinting = want && !st.winded;
            started = now_sprinting && !st.sprinting;
            stopped = !now_sprinting && st.sprinting;
            if (stopped)
                st.sprintEndedAt = now;
            st.sprinting = now_sprinting;
            sprinting = st.sprinting;
            winded = st.winded;
            vigor = st.vigor;
        }
        // the bar: its maximum (armor changes it) and its value
        if (player->GetMaxPower(POWER_VIGOR) != uint32(max))
            player->UpdateMaxPower(POWER_VIGOR);
        uint32 const shown = uint32(vigor + 0.5f);
        if (player->GetPower(POWER_VIGOR) != shown)
            player->SetPower(POWER_VIGOR, shown);
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_states[player->GetGUID()].shown = int32(player->GetPower(POWER_VIGOR));
        }
        Keep(player, SPELL_SPRINTING, sprinting, int32(s_speed), int32(s_loud));
        Keep(player, SPELL_WINDED, winded, -int32(s_windedSlow), 0);
        if (started || stopped || (sprinting && player->GetBotMgr()))
            BotsSprint(player, sprinting);
        if (lookAtFood)
        {
            bool eating = false, wellFed = false;
            LookAtFood(player, eating, wellFed);
            std::lock_guard<std::mutex> guard(s_lock);
            State& st = s_states[player->GetGUID()];
            st.eating = eating;
            st.wellFed = wellFed;
        }
    }

    void OnLogout(Player* player)
    {
        if (!player)
            return;
        BotsSprint(player, false);
        std::lock_guard<std::mutex> guard(s_lock);
        s_states.erase(player->GetGUID());
    }

    bool HandleAddonMessage(WorldSession* session, std::string const& msg)
    {
        if (msg.size() < PREFIX.size() + 1 || msg.compare(0, PREFIX.size(), PREFIX) != 0 || msg[PREFIX.size()] != '\t')
            return false;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld())
            return true;
        std::string const body = msg.substr(PREFIX.size() + 1);
        if (body == "1" || body == "0")
            SetKeyHeld(player, body == "1");
        else if (body == "L")
            OnAttackSwing(player, player->GetSelectedUnit());
        else if (body == "T")
            NikoCraftCombos::SecondTumble(player);      // Tumble pressed while cooling down: a second one for Vigor
        return true;
    }

    void SetKeyHeld(Player* player, bool down)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        s_states[player->GetGUID()].key = down;
    }

    void OnAfterUpdateMaxPower(Player* player, uint8 power, float& value)
    {
        if (power != POWER_VIGOR || !player)
            return;
        value = s_on ? MaxOf(player, Weight(player)) : 0.f;
    }

    void OnAttackSwing(Player* player, Unit* target)
    {
        if (!s_on || !player || !target || !player->IsAlive() || player->IsMounted() || !target->IsAlive() ||
            !player->IsValidAttackTarget(target) || player->IsWithinMeleeRange(target) || player->GetDistance(target) > LUNGE_RANGE ||
            !player->IsWithinLOSInMap(target) || player->HasUnitState(UNIT_STATE_ROOT) || player->HasUnitState(UNIT_STATE_CASTING))
            return;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(s_lock);
            State& st = s_states[player->GetGUID()];
            bool const sprinted = st.sprinting || (st.sprintEndedAt && now - st.sprintEndedAt < SPRINT_GRACE);
            if (!sprinted || now - st.lungeAt < LUNGE_COOLDOWN || st.vigor < float(s_lungeCost))
                return;
            st.vigor -= float(s_lungeCost);
            st.spentAt = now;
            st.lungeAt = now;
        }
        player->CastSpell(target, SPELL_LUNGE, true);
    }

    float DiveDistance(Unit* unit, float distance)
    {
        Player* player = unit ? unit->ToPlayer() : nullptr;
        if (!s_on || !player)
            return distance;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_states.find(player->GetGUID());
        if (it == s_states.end())
            return distance;
        State& st = it->second;
        bool const sprinted = st.sprinting || (st.sprintEndedAt && now - st.sprintEndedAt < SPRINT_GRACE);
        if (!sprinted || st.vigor < float(s_diveCost))
            return distance;
        st.vigor -= float(s_diveCost);
        st.spentAt = now;
        return distance * float(s_divePct) / 100.f;
    }

    void OnHitDone(Unit* attacker)
    {
        if (!attacker || !attacker->IsPlayer() || !attacker->HasAura(SPELL_LUNGE))
            return;
        // (mid-damage: the buff counted for this hit - it goes right after)
        ObjectGuid const guid = attacker->GetGUID();
        attacker->m_Events.AddEventAtOffset([attacker, guid]() {
            if (attacker->GetGUID() == guid)
                attacker->RemoveAurasDueToSpell(SPELL_LUNGE, guid);
        }, Milliseconds(1));
    }

    void OnSpellCast(Player* player, Spell* spell)
    {
        if (!s_on || !player || !spell)
            return;
        if (spell->GetSpellInfo()->Id == SPELL_PUNCH)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_states[player->GetGUID()].punchAt = Now();
            return;
        }
        if (!spell->m_CastItem)
            return;
        ItemTemplate const* proto = spell->m_CastItem->GetTemplate();
        if (proto && proto->Class == ITEM_CLASS_CONSUMABLE && proto->SubClass == ITEM_SUBCLASS_POTION)
            Restore(player, float(s_potion));
    }

    int32 CostOf(Player const* player, int32 cost)
    {
        if (!player || cost <= 0)
            return cost;
        return cost * (100 - std::min(NikoCraftPerks::VigorCostPct(player), 90)) / 100;     // Light Strikes (a perk)
    }

    bool FixedCost(uint32 spellId)
    {
        return spellId == SPELL_PUNCH;
    }

    uint32 GlobalCooldown()
    {
        return s_gcd;
    }

    bool IsSprinting(Unit const* unit)
    {
        if (!unit || !unit->IsPlayer())
            return unit && unit->HasAura(SPELL_SPRINTING);
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_states.find(unit->GetGUID());
        return it != s_states.end() && it->second.sprinting;
    }

    float Get(Player const* player)
    {
        if (!player)
            return 0.f;
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_states.find(player->GetGUID());
        return it != s_states.end() && it->second.vigor >= 0.f ? it->second.vigor : float(player->GetPower(POWER_VIGOR));
    }

    bool Spend(Player* player, float amount)
    {
        if (!player)
            return false;
        std::lock_guard<std::mutex> guard(s_lock);
        State& st = s_states[player->GetGUID()];
        if (st.vigor < 0.f)
            st.vigor = float(player->GetPower(POWER_VIGOR));
        if (st.vigor < amount)
            return false;
        st.vigor -= amount;
        st.spentAt = Now();
        return true;
    }

    void Restore(Player* player, float amount)
    {
        if (!player)
            return;
        float const max = MaxOf(player, Weight(player));
        std::lock_guard<std::mutex> guard(s_lock);
        State& st = s_states[player->GetGUID()];
        if (st.vigor < 0.f)
            st.vigor = float(player->GetPower(POWER_VIGOR));
        st.vigor = std::min(max, st.vigor + amount);
    }

    bool CreaturesTire()
    {
        return s_on && s_tire;
    }

    uint32 TireMs()
    {
        return s_tireMs;
    }
}
