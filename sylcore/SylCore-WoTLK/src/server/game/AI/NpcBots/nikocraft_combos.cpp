/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Vigor combos - see nikocraft_combos.h (docs/VIGOR.md in the repack).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_combos.h"
#include "nikocraft_perks.h"
#include "nikocraft_telegraph.h"
#include "nikocraft_vigor.h"
#include "bot_ai.h"
#include "botcommon.h"
#include "CellImpl.h"
#include "Config.h"
#include "Creature.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Item.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <list>
#include <mutex>
#include <unordered_map>

namespace
{
    constexpr uint32 CHAIN = 3;                     // the third hit of a chain is the finisher
    constexpr uint32 BOT_WINDOW = 3000;             // a bot's hits chain this close
    constexpr uint32 BOT_FINISHER_EVERY = 6000;     // ... and a bot lands a finisher at most this often
    constexpr uint32 RIPOSTE_MS = 5000;             // a perfect block or a Tumble through readies a riposte this long
    constexpr uint32 SECOND_TUMBLE_EVERY = 5000;    // a second Tumble once a cooldown (Tumble's: 5 sec)
    constexpr float OPENING_BONUS = 0.5f;           // a finisher on an Exposed or Staggered enemy: half again
    constexpr float RIPOSTE_BONUS = 0.6f, SWORD_BONUS = 0.2f;
    constexpr float BLEED_SHARE = 0.4f, SWEEP_SHARE = 0.6f, FLURRY_SHARE = 0.4f;
    constexpr float SWEEP_RANGE = 8.f;
    constexpr uint32 SWEEP_MAX = 4;
    constexpr uint32 EXPOSED_MS = 3000;             // a boss isn't knocked down: Exposed instead
    constexpr int32 BLEED_TICKS = 6;
    constexpr uint32 DOWN_EVERY = 8000;             // one enemy is knocked down (a boss Exposed) by finishers this seldom at most

    std::atomic<bool> s_on{ true };
    std::atomic<uint32> s_window{ 2500 }, s_perfectRestore{ 15 }, s_secondTumbleCost{ 30 };

    struct State
    {
        uint32 hits = 0;
        uint64 lastAt = 0, riposteUntil = 0, nextBotFinisher = 0, secondTumbleAt = 0;
        NikoCraftCombos::Stats stats;
    };
    std::mutex s_lock;
    std::unordered_map<ObjectGuid, State> s_states;
    NikoCraftCombos::Stats s_botTotals;
    std::unordered_map<ObjectGuid, uint64> s_downAt;    // when a finisher last knocked this enemy down (or Exposed it)

    uint64 Now()
    {
        return uint64(GameTime::GetGameTimeMS().count());
    }

    float Lerp3(float v, float casual, float veteran, float gladiator)
    {
        return v < 0.5f ? casual + (veteran - casual) * v * 2.f : veteran + (gladiator - veteran) * (v - 0.5f) * 2.f;
    }

    bool Ours(uint32 spellId)
    {
        return spellId == NikoCraftCombos::SPELL_SWEEPING_BLOW || spellId == NikoCraftCombos::SPELL_FLURRY_STRIKE ||
            spellId == NikoCraftCombos::SPELL_DEEP_CUT;
    }

    enum class Kind : uint8 { Plain, Dagger, Sword, AxeMace, TwoHand, Staff, Fist };

    // what the finisher does, by the main hand: a player's weapon, a bot's
    Kind KindOf(Unit const* unit)
    {
        Item const* item = nullptr;
        if (Player const* player = unit->ToPlayer())
            item = player->GetWeaponForAttack(BASE_ATTACK, true);
        else if (unit->IsNPCBot())
            item = unit->ToCreature()->GetBotAI()->GetEquips(BOT_SLOT_MAINHAND);
        if (!item)
            return unit->IsPlayer() || unit->IsNPCBot() ? Kind::Fist : Kind::Plain;       // bare hands
        ItemTemplate const* proto = item->GetTemplate();
        if (!proto || proto->Class != ITEM_CLASS_WEAPON)
            return Kind::Fist;
        switch (proto->SubClass)
        {
            case ITEM_SUBCLASS_WEAPON_DAGGER: return Kind::Dagger;
            case ITEM_SUBCLASS_WEAPON_SWORD: return Kind::Sword;
            case ITEM_SUBCLASS_WEAPON_AXE:
            case ITEM_SUBCLASS_WEAPON_MACE: return Kind::AxeMace;
            case ITEM_SUBCLASS_WEAPON_AXE2:
            case ITEM_SUBCLASS_WEAPON_MACE2:
            case ITEM_SUBCLASS_WEAPON_SWORD2:
            case ITEM_SUBCLASS_WEAPON_POLEARM:
            case ITEM_SUBCLASS_WEAPON_SPEAR: return Kind::TwoHand;
            case ITEM_SUBCLASS_WEAPON_STAFF: return Kind::Staff;
            case ITEM_SUBCLASS_WEAPON_FIST: return Kind::Fist;
            default: return Kind::Plain;
        }
    }

    // a creature in a fight that no player or bot owns (as the telegraphs: PvP untouched)
    bool Foe(Unit const* attacker, Unit const* victim)
    {
        return victim && victim->IsCreature() && victim->IsAlive() && NikoCraftTelegraph::Telegraphs(victim) &&
            attacker->IsValidAttackTarget(victim);
    }

    // the combo buff: a stack a hit so far (gone with the finisher)
    void ShowChain(Unit* unit, uint32 hits)
    {
        if (!unit->IsPlayer())
            return;
        if (!hits)
        {
            unit->RemoveAurasDueToSpell(NikoCraftCombos::SPELL_COMBO);
            return;
        }
        Aura* aura = unit->GetAura(NikoCraftCombos::SPELL_COMBO);
        if (!aura)
            aura = unit->AddAura(NikoCraftCombos::SPELL_COMBO, unit);
        if (!aura)
            return;
        aura->SetStackAmount(uint8(hits));
        aura->RefreshDuration();
    }

    // the finisher's effects after its hit (they cast spells: never in the middle of a damage calculation)
    void FinisherEffects(Unit* attacker, Unit* victim, Kind kind, int32 damage)
    {
        bool const boss = NikoCraftTelegraph::IsBossLike(victim);
        NikoCraftCombos::Stats add;
        // knocked down (a boss: Exposed) - not again within DOWN_EVERY (a punch a second would hold it down for good)
        bool down = false;
        {
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            uint64& at = s_downAt[victim->GetGUID()];
            if (!at || now - at >= DOWN_EVERY)
            {
                at = now;
                down = true;
            }
        }
        if (down && boss)
        {
            NikoCraftTelegraph::ExposeFor(victim, EXPOSED_MS);
            ++add.exposed;
        }
        else if (down)
        {
            attacker->CastSpell(victim, NikoCraftCombos::SPELL_KNOCKED_DOWN, true);
            ++add.knockdowns;
        }
        switch (kind)
        {
            case Kind::Dagger:
            {
                int32 bp = std::max<int32>(1, int32(float(damage) * BLEED_SHARE) / BLEED_TICKS);
                attacker->CastCustomSpell(victim, NikoCraftCombos::SPELL_DEEP_CUT, &bp, nullptr, nullptr, true);
                ++add.bleeds;
                break;
            }
            case Kind::AxeMace:
                NikoCraftTelegraph::PutOffBalance(victim);
                NikoCraftTelegraph::PutOffBalance(victim);
                ++add.offBalance;
                break;
            case Kind::TwoHand:
            {
                std::list<Unit*> nearby;
                Acore::AnyUnfriendlyUnitInObjectRangeCheck check(attacker, attacker, SWEEP_RANGE);
                Acore::UnitListSearcher<Acore::AnyUnfriendlyUnitInObjectRangeCheck> searcher(attacker, nearby, check);
                Cell::VisitAllObjects(attacker, searcher, SWEEP_RANGE);
                uint32 swept = 0;
                int32 bp = std::max<int32>(1, int32(float(damage) * SWEEP_SHARE));
                for (Unit* u : nearby)
                {
                    if (u == victim || swept >= SWEEP_MAX || !attacker->HasInArc(float(M_PI) * 2.f / 3.f, u) || !Foe(attacker, u))
                        continue;
                    attacker->CastCustomSpell(u, NikoCraftCombos::SPELL_SWEEPING_BLOW, &bp, nullptr, nullptr, true);
                    ++swept;
                }
                ++add.sweeps;
                break;
            }
            case Kind::Staff:
                if (!boss)
                {
                    victim->KnockbackFrom(attacker->GetPositionX(), attacker->GetPositionY(), 10.f, 5.f);
                    ++add.knockbacks;
                }
                break;
            case Kind::Fist:
            {
                int32 const bp = std::max<int32>(1, int32(float(damage) * FLURRY_SHARE));
                ObjectGuid const vg = victim->GetGUID();
                for (uint32 k = 1; k <= 2; ++k)
                    attacker->m_Events.AddEventAtOffset([attacker, vg, bp]() {
                        Unit* v = ObjectAccessor::GetUnit(*attacker, vg);
                        if (v && v->IsAlive() && attacker->IsAlive() && attacker->IsWithinMeleeRange(v))
                        {
                            int32 b = bp;
                            attacker->CastCustomSpell(v, NikoCraftCombos::SPELL_FLURRY_STRIKE, &b, nullptr, nullptr, true);
                        }
                    }, Milliseconds(250 * k));
                ++add.flurries;
                break;
            }
            default:
                break;
        }
        std::lock_guard<std::mutex> guard(s_lock);
        NikoCraftCombos::Stats& s = attacker->IsNPCBot() ? s_botTotals : s_states[attacker->GetGUID()].stats;
        s.knockdowns += add.knockdowns;
        s.exposed += add.exposed;
        s.bleeds += add.bleeds;
        s.offBalance += add.offBalance;
        s.sweeps += add.sweeps;
        s.knockbacks += add.knockbacks;
        s.flurries += add.flurries;
    }
}

namespace NikoCraftCombos
{
    void LoadConfig()
    {
        s_on = sConfigMgr->GetOption<bool>("NikoCraft.Vigor.Combos", true);
        s_window = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.ChainWindow", 2500), 500, 10000);
        s_perfectRestore = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.PerfectRestore", 15), 1000);
        s_secondTumbleCost = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Vigor.SecondTumbleCost", 30), 1000);
    }

    void OnMeleeHit(Unit* attacker, Unit* victim, int32& damage, SpellInfo const* spell)
    {
        if (!s_on || !NikoCraftVigor::Enabled() || !attacker || damage <= 0 || (spell && Ours(spell->Id)))
            return;
        bool const player = attacker->IsPlayer();
        bool const bot = attacker->IsNPCBot();
        // a player's chain is its melee abilities (its swings come on their own); a bot's, any melee hit
        if (!(player && spell && spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE) && !(bot && (!spell || spell->DmgClass == SPELL_DAMAGE_CLASS_MELEE)))
            return;
        if (!Foe(attacker, victim))
            return;
        uint64 const now = Now();
        float const skill = bot ? attacker->ToCreature()->GetBotAI()->GetSkillValue() : 1.f;
        Kind const weapon = KindOf(attacker);
        bool finisher = false, riposte = false;
        uint32 hits = 0;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            State& st = s_states[attacker->GetGUID()];
            if (now - st.lastAt > (bot ? BOT_WINDOW : s_window.load()))
                st.hits = 0;                        // too slow: the chain starts again
            st.lastAt = now;
            ++st.hits;
            ++st.stats.hits;
            // a one-handed sword right after a perfect block (or a Tumble through): this blow is the riposte - a finisher
            // of its own, no chain needed
            if (player && weapon == Kind::Sword && now < st.riposteUntil)
            {
                st.hits = CHAIN;
                riposte = true;
                st.riposteUntil = 0;
            }
            if (st.hits >= CHAIN)
            {
                st.hits = 0;
                if (!bot)
                    finisher = true;
                else if (now >= st.nextBotFinisher && roll_chance_f(Lerp3(skill, 30.f, 60.f, 90.f)))
                {
                    finisher = true;                // a bot lands it by its skill
                    st.nextBotFinisher = now + BOT_FINISHER_EVERY;
                    ++s_botTotals.botFinishers;
                    ++st.stats.botFinishers;        // (its own: the self test counts its team's)
                }
            }
            hits = st.hits;
            if (finisher)
                ++(bot ? s_botTotals.finishers : st.stats.finishers);
        }
        // Battle Rhythm (a perk): each melee ability you land gives Vigor back - not a punch (its 15 is its 15)
        if (player && spell->Id != SPELL_ARMLESS_STRIKE)
            if (int32 const back = NikoCraftPerks::VigorRhythm(attacker->ToPlayer()))
                NikoCraftVigor::Restore(attacker->ToPlayer(), float(back));
        Kind const kind = finisher ? weapon : Kind::Plain;
        if (finisher)
        {
            // the finisher's own hit: harder on an opening (Exposed, Staggered); a one-handed sword ripostes
            float bonus = 1.f;
            bool const opening = victim->HasAura(NikoCraftTelegraph::SPELL_EXPOSED) || victim->HasAura(NikoCraftTelegraph::SPELL_STAGGERED);
            if (opening)
                bonus += OPENING_BONUS;
            if (kind == Kind::Sword)
                bonus += riposte ? RIPOSTE_BONUS : SWORD_BONUS;
            damage = int32(float(damage) * bonus);
            std::lock_guard<std::mutex> guard(s_lock);
            Stats& s = bot ? s_botTotals : s_states[attacker->GetGUID()].stats;
            if (opening)
                ++s.onOpenings;
            if (kind == Kind::Sword && riposte)
                ++s.ripostes;
        }
        // after this hit is done: the combo buff, the finisher's effects
        ObjectGuid const vg = victim->GetGUID();
        int32 const dealt = damage;
        attacker->m_Events.AddEventAtOffset([attacker, vg, finisher, hits, kind, dealt]() {
            ShowChain(attacker, finisher ? 0 : hits);
            if (!finisher)
                return;
            Unit* v = ObjectAccessor::GetUnit(*attacker, vg);
            if (v && v->IsAlive())
                FinisherEffects(attacker, v, kind, dealt);
        }, Milliseconds(1));
    }

    void OnPerfectDefense(Unit* unit)
    {
        Player* player = unit ? unit->ToPlayer() : nullptr;
        if (!s_on || !player || !NikoCraftVigor::Enabled())
            return;
        NikoCraftVigor::Restore(player, float(s_perfectRestore));
        std::lock_guard<std::mutex> guard(s_lock);
        State& st = s_states[player->GetGUID()];
        st.riposteUntil = Now() + RIPOSTE_MS;
        ++st.stats.restores;
    }

    void SecondTumble(Player* player)
    {
        if (!s_on || !player || !player->IsAlive() || !player->HasSpellCooldown(NikoCraftTelegraph::SPELL_TUMBLE) ||
            player->HasUnitState(UNIT_STATE_ROOT) || player->IsInFlight())
            return;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(s_lock);
            State const& st = s_states[player->GetGUID()];
            if (st.secondTumbleAt && now - st.secondTumbleAt < SECOND_TUMBLE_EVERY)
                return;
        }
        if (!NikoCraftVigor::Spend(player, float(s_secondTumbleCost)))
            return;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            State& st = s_states[player->GetGUID()];
            st.secondTumbleAt = now;
            ++st.stats.secondTumbles;
        }
        player->CastSpell(player, NikoCraftTelegraph::SPELL_TUMBLE, TRIGGERED_FULL_MASK);
    }

}
