/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Tanking: aggro from hits and the held guard (nikocraft_tanking.h, docs/TANKING.md in the repack).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#include "nikocraft_tanking.h"
#include "nikocraft_combos.h"
#include "nikocraft_rework.h"
#include "nikocraft_telegraph.h"
#include "bot_ai.h"
#include "botcommon.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "GameTime.h"
#include "Item.h"
#include "Log.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ReputationMgr.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "StringFormat.h"
#include "ThreatMgr.h"
#include "Timer.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace
{
    constexpr float PI = float(M_PI);
    // the tank kit (2026-11-28): the block and parry cooldowns make the guard free (first ranks; any rank counts)
    constexpr uint32 SHIELD_BLOCK = 2565, HOLY_SHIELD = 20925, EVASION = 5277, DANCING_RUNE_WEAPON = 49028;
    // ... the tank stances (their abilities keep their whole threat)
    constexpr uint32 RIGHTEOUS_FURY = 25780, FROST_PRESENCE = 48263;
    // ... perfect blocks, each its own: Revenge's cooldown, Riposte's, a Savage Defense shield, a Judgement's Holy burst,
    // the Lightning Shield's strike, Shadow Cleave's cooldown (Fel Bastion)
    constexpr uint32 REVENGE = 6572, RIPOSTE = 14251, SAVAGE_DEFENSE = 62606, HOLY_BURST = 20187, LIGHTNING_SHIELD = 324,
        LIGHTNING_SHIELD_ORB = 26364, SHADOW_CLEAVE = 50581;
    constexpr uint32 REFILL_DELAY = 1000;           // ms after letting go before the bar refills
    constexpr uint32 BAR_INTERVAL = 100;            // ms between looks at a player's bar (it goes to the addon on a change)
    std::string const PREFIX = "NCGD";              // the guard addon's messages, both ways
    // tank bots and the kit (2026-11-28)
    constexpr uint32 BOT_HOLD_AFTER = 200;          // ms a bot's guard stays up past the hit (as the telegraphs order it)
    constexpr uint32 BOT_MERGE = 200;               // ms: a bot's guard windows closer than this are one, held through
    constexpr uint32 BOT_BUSY = 4000;               // ms after a guard order a tank bot counts as taking hits
    constexpr uint32 BOT_KEEP = 10000;              // ms after its bar last paid for a hit it keeps its block cooldown
    constexpr uint32 BOT_COOLDOWN_LEAD = 400;       // ms its AI needs to use the block cooldown before a hit
    constexpr uint32 RUNIC_POWER_DRW = 600;         // Dancing Rune Weapon's 60 runic power

    std::atomic<bool> s_enabled{ true }, s_guardOn{ true }, s_record{ false };
    std::atomic<uint32> s_hitThreat{ 500 }, s_damageThreat{ 20 }, s_halfLife{ 6 };
    std::atomic<uint32> s_guardPct{ 50 }, s_spellCost{ 200 }, s_refill{ 4000 }, s_break{ 4000 }, s_perfect{ 250 };
    std::atomic<uint32> s_botCooldownAt{ 40 };     // % of the bar left below which a tank bot uses its block cooldown
    // the guard's commitment (s, 2026-11-28)
    constexpr uint64 GUARD_RAISE = 150;             // ms from the press until the guard is up (hits before it land)
    constexpr uint64 GUARD_RESTED = 750;            // ms the guard must have been down for its raise to have a perfect window
    constexpr uint64 GUARD_LOCKOUT = 250;           // ms after letting go before an attack, after an attack before a raise
    std::atomic<bool> s_botSpells{ true };          // tank bots guard spells from in front

    thread_local bool t_hitThreat = false;          // the hit threat being added: not scaled down

    struct GuardState
    {
        bool held = false;                          // the key down (a player)
        uint64 heldSince = 0, releasedAt = 0;
        bool rested = true;                         // ... pressed after the guard had rested (GUARD_RESTED): a perfect window
        uint64 lastAttackAt = 0;                    // its last attack (a swing, a harmful cast): no raise for GUARD_LOCKOUT
        // a bot's guard: up then, down then - a window for each hit on its way (several attackers swing at a tank: one
        // order no longer overwrites the other's), windows that run into each other one, held through
        std::vector<std::pair<uint64, uint64>> botWindows;
        uint64 botLastDown = 0;                     // ... the last that ended (the refill waits a second after it)
        std::vector<std::pair<uint64, float>> botPlanned;   // the hits it guards on their way: when, what they cost the bar
        uint64 botOrderedAt = 0;                    // its last guard plan (hits keep coming)
        uint64 botCooldownWanted = 0;               // a hit on its way it counts on its block cooldown for, landing then
        uint64 lastCostAt = 0;                      // a guarded hit last cost the bar then
        float bar = 1.f;                            // left, 0..1
        uint64 brokenUntil = 0;
        uint64 refilledAt = 0;                      // the bar's refill counted up to then
        uint32 perfects = 0, breaks = 0;            // so far (the addon flashes on a new one)
        float refillScale = 1.f;                    // the tree pass: block value talents refill it faster (1 + their %)
        // what the addon was told last
        int32 sentPct = -1, sentBroken = -1, sentGuarding = -1, sentKind = -1;
        uint32 sentPerfects = 0, sentBreaks = 0;
        uint32 barTimer = 0;
    };
    std::mutex s_lock;
    std::unordered_map<ObjectGuid, GuardState> s_guards;                    // (s_lock)
    // a player's guard key, by account: read off the network thread the moment its packet arrives (OnSocketPacket) -
    // not a world update later, as a chat message would be (input delay on a guard is dangerous)
    struct KeyState
    {
        bool held = false;
        uint64 since = 0, releasedAt = 0;           // the precise clock (GetTimeMS), the game clock's own base
        bool rested = true;                         // pressed GUARD_RESTED or more after the last let-go (spam: no perfects)
    };
    std::unordered_map<uint32, KeyState> s_keys;                            // (s_lock)
    std::unordered_map<ObjectGuid, NikoCraftTanking::Results> s_results;    // the self test's tally (s_lock)

    uint64 Now()
    {
        return uint64(GameTime::GetGameTimeMS().count());
    }

    // a bot's guard windows and planned hits that are over (the last window's end kept: the refill waits for it)
    void PruneBot(GuardState& g, uint64 now)
    {
        for (auto it = g.botWindows.begin(); it != g.botWindows.end();)
        {
            if (it->second <= now)
            {
                g.botLastDown = std::max(g.botLastDown, it->second);
                it = g.botWindows.erase(it);
            }
            else
                ++it;
        }
        g.botPlanned.erase(std::remove_if(g.botPlanned.begin(), g.botPlanned.end(),
            [now](std::pair<uint64, float> const& p) { return p.first < now; }), g.botPlanned.end());
    }

    // is a bot's guard up now (`since`: from when)
    bool BotUp(GuardState const& g, uint64 now, uint64* since = nullptr)
    {
        for (std::pair<uint64, uint64> const& w : g.botWindows)
            if (now >= w.first && now < w.second)
            {
                if (since)
                    *since = w.first;
                return true;
            }
        return false;
    }

    // a bot's guard up from `up` to `down`: one window with any it runs into (held through - of those hits only the first
    // can be a perfect block)
    void AddWindow(GuardState& g, uint64 up, uint64 down)
    {
        for (auto it = g.botWindows.begin(); it != g.botWindows.end();)
        {
            if (it->first <= down + BOT_MERGE && up <= it->second + BOT_MERGE)
            {
                up = std::min(up, it->first);
                down = std::max(down, it->second);
                it = g.botWindows.erase(it);
            }
            else
                ++it;
        }
        g.botWindows.emplace_back(up, down);
    }

    // the bar refilled up to now: from a second after it was let go (or the break ended), at its pace - a bot's guard up
    // now: up to when it went up
    void Refill(GuardState& g, uint64 now)
    {
        PruneBot(g, now);
        uint64 botSince = 0;
        bool const botHeld = BotUp(g, now, &botSince);
        if (g.held)
        {
            g.refilledAt = now;
            return;
        }
        if (g.brokenUntil && now < g.brokenUntil)
        {
            g.refilledAt = now;
            return;
        }
        uint64 const to = botHeld ? botSince : now;
        uint64 from = std::max(g.releasedAt + REFILL_DELAY, g.brokenUntil);
        if (g.botLastDown)
            from = std::max(from, g.botLastDown + REFILL_DELAY);
        from = std::max(from, g.refilledAt);
        if (to > from && g.bar < 1.f)
            g.bar = std::min(1.f, g.bar + float(to - from) * g.refillScale / float(std::max<uint32>(s_refill.load(), 1)));
        g.refilledAt = now;
    }

    // a player's key (by its account) into its guard - under s_lock, before anything reads the guard
    void SyncKey(Unit const* unit, GuardState& g)
    {
        Player const* player = unit->ToPlayer();
        WorldSession const* session = player ? player->GetSession() : nullptr;
        if (!session)
            return;
        auto const it = s_keys.find(session->GetAccountId());
        if (it == s_keys.end())
            return;
        KeyState const& k = it->second;
        if (k.held != g.held || k.since != g.heldSince || k.releasedAt != g.releasedAt)
        {
            g.held = k.held;
            g.heldSince = k.since;
            g.releasedAt = k.releasedAt;
            g.rested = k.rested;
            g.barTimer = 0;                         // the addon hears of it at once
        }
    }

    void OnKey(uint32 account, bool down, uint64 at)
    {
        std::lock_guard<std::mutex> guard(s_lock);
        KeyState& k = s_keys[account];
        if (down && !k.held)
        {
            k.held = true;
            k.rested = !k.releasedAt || at >= k.releasedAt + GUARD_RESTED;
            k.since = at;
        }
        else if (!down && k.held)
        {
            k.held = false;
            k.releasedAt = at;
        }
    }

    // a held guard is up from then: the raise time after the press - and after the lockout of an attack just before it
    uint64 HeldUpAt(GuardState const& g)
    {
        return std::max(g.heldSince, g.lastAttackAt ? g.lastAttackAt + GUARD_LOCKOUT : 0) + GUARD_RAISE;
    }

    bool Up(GuardState const& g, uint64 now)
    {
        if (g.brokenUntil && now < g.brokenUntil)
            return false;
        return (g.held && now >= HeldUpAt(g)) || BotUp(g, now);
    }

    uint64 UpSince(GuardState const& g, uint64 now)
    {
        uint64 since = 0;
        if (g.held)
            return HeldUpAt(g);
        BotUp(g, now, &since);
        return since;
    }

    // is `unit` guarding now: up, not broken, a guard to have, no cast bar running
    bool Guarding(Unit const* unit, GuardState const& g, uint64 now)
    {
        return Up(g, now) && NikoCraftTanking::KindOf(unit) != NikoCraftTanking::Guard::None && !unit->IsNonMeleeSpellCast(false);
    }

    // the tree pass: dodge / parry / block chance talents make the guard bar bigger, block value talents refill it
    // faster (their marked dummies - nikocraft_rework.h MARK_GUARD_*); Catlike Reflexes has no effect left for a marker
    constexpr uint32 CATLIKE_REFLEXES[3] = { 34462, 34464, 34465 };

    float BarScale(Unit const* unit)
    {
        int32 pct = NikoCraftRework::SumMarked(unit, NikoCraftRework::MARK_GUARD_BAR);
        for (uint8 r = 0; r < 3; ++r)
            if (unit->HasAura(CATLIKE_REFLEXES[r]))
                pct += 5 * (r + 1);
        return 1.f + float(pct) / 100.f;
    }

    float RefillScale(Unit const* unit)
    {
        return 1.f + float(NikoCraftRework::SumMarked(unit, NikoCraftRework::MARK_GUARD_REFILL)) / 100.f;
    }

    // a block or parry cooldown up (Shield Block, Blade Ward, Holy Shield, Evasion, Dancing Rune Weapon): the guard
    // costs nothing and can't break
    bool FreeGuard(Unit const* unit)
    {
        return unit->GetAuraOfRankedSpell(SHIELD_BLOCK) || unit->HasAura(NikoCraftRework::BLADE_WARD) || unit->GetAuraOfRankedSpell(HOLY_SHIELD) ||
            unit->GetAuraOfRankedSpell(EVASION) || unit->HasAura(DANCING_RUNE_WEAPON);
    }

    // ... how long the one up now lasts (ms; 0: none)
    uint32 FreeGuardLeft(Unit const* unit)
    {
        int32 left = 0;
        for (Aura const* aura : { unit->GetAuraOfRankedSpell(SHIELD_BLOCK), unit->GetAura(NikoCraftRework::BLADE_WARD),
                 unit->GetAuraOfRankedSpell(HOLY_SHIELD), unit->GetAuraOfRankedSpell(EVASION), unit->GetAura(DANCING_RUNE_WEAPON) })
            if (aura)
                left = std::max(left, aura->IsPermanent() ? std::numeric_limits<int32>::max() : aura->GetDuration());
        return uint32(std::max(left, 0));
    }

    // a tank bot's block cooldown (its AI's spell, by first rank): a warrior's Shield Block and a paladin's Holy Shield
    // (their guard is a shield), a Death Knight's Dancing Rune Weapon; 0: none (a bear, a shaman)
    uint32 BotCooldownOf(Creature const* bot)
    {
        switch (bot->GetBotClass())
        {
            case BOT_CLASS_WARRIOR:
                return SHIELD_BLOCK;
            case BOT_CLASS_PALADIN:
                return HOLY_SHIELD;
            case BOT_CLASS_DEATH_KNIGHT:
                return DANCING_RUNE_WEAPON;
            default:
                return 0;
        }
    }

    // ... known and ready (its own cooldowns - the bot's AI keeps them); Dancing Rune Weapon its runic power too
    bool BotCooldownReady(Unit const* unit)
    {
        Creature const* bot = unit->ToCreature();
        bot_ai const* ai = bot && bot->IsNPCBot() ? bot->GetBotAI() : nullptr;
        uint32 const spell = ai ? BotCooldownOf(bot) : 0;
        if (!spell || !ai->HasSpell(spell) || !ai->IsSpellReady(spell, 0, false))
            return false;
        return spell != DANCING_RUNE_WEAPON || bot->GetPower(POWER_RUNIC_POWER) >= RUNIC_POWER_DRW;
    }

    // the cast bar or channel the unit has running: ms left (0: none) - it lowers the guard while it runs
    uint32 CastLeft(Unit const* unit)
    {
        if (!unit->IsNonMeleeSpellCast(false))
            return 0;
        uint32 left = 1;
        for (CurrentSpellTypes type : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
            if (Spell const* cast = unit->GetCurrentSpell(type))
                left = std::max<uint32>(left, uint32(std::max(0, cast->GetTimer())));
        return left;
    }

    // a tank stance: Defensive Stance, Bear Form, Righteous Fury, Frost Presence, Evasive Guard, Bedrock, Fel Bastion (and
    // a Demonbound warlock's Voidwalker, Void Warden)
    bool InTankStance(Unit const* unit)
    {
        ShapeshiftForm const form = unit->GetShapeshiftForm();
        return form == FORM_DEFENSIVESTANCE || form == FORM_BEAR || form == FORM_DIREBEAR || unit->HasAura(RIGHTEOUS_FURY) ||
            unit->HasAura(FROST_PRESENCE) || unit->HasAura(NikoCraftRework::EVASIVE_GUARD) || unit->HasAura(NikoCraftRework::BEDROCK) ||
            unit->HasAura(NikoCraftRework::FEL_BASTION) || unit->HasAura(NikoCraftRework::VOID_WARDEN);
    }

    void Mana(Unit* unit, uint32 pct)
    {
        if (unit->GetMaxPower(POWER_MANA) > 0)
            unit->ModifyPower(POWER_MANA, int32(unit->GetMaxPower(POWER_MANA) * pct / 100));
    }

    void ResetCooldown(Player* player, uint32 firstRank)
    {
        for (uint32 id = sSpellMgr->GetFirstSpellInChain(firstRank); id; id = sSpellMgr->GetNextSpellInChain(id))
            player->RemoveSpellCooldown(id, true);
    }

    // ... a bot's: its AI keeps its cooldowns (the spell by its first rank), if it knows it
    void ResetBotCooldown(Unit* unit, uint32 firstRank)
    {
        Creature* bot = unit->ToCreature();
        if (bot_ai* ai = bot && bot->IsNPCBot() ? bot->GetBotAI() : nullptr)
            if (ai->HasSpell(firstRank))
                ai->SetSpellCooldown(firstRank, 0);
    }

    // a perfect block's reward, each tank its own: a bear a Savage Defense shield and rage; a rogue in Evasive Guard
    // Riposte ready and energy; a Death Knight runic power and a rune back; a shaman in Bedrock a Lightning Shield strike
    // at the attacker and mana; a paladin in Righteous Fury a burst of Holy damage at it and mana; a warrior (anyone with
    // rage) Revenge ready and rage; anyone else mana. A bot as a player (the kit for bots, 2026-11-28): Revenge and
    // Riposte ready in its AI's own cooldowns, its AI casts them; only the rune back wants a player
    void PerfectReward(Unit* unit, Unit* attacker)
    {
        Player* player = unit->ToPlayer();
        ShapeshiftForm const form = unit->GetShapeshiftForm();
        if (form == FORM_BEAR || form == FORM_DIREBEAR)
        {
            unit->ModifyPower(POWER_RAGE, 50);
            unit->CastSpell(unit, SAVAGE_DEFENSE, true);    // (its script absorbs by the bear's attack power: a bot's too)
        }
        else if (unit->HasAura(NikoCraftRework::EVASIVE_GUARD))
        {
            unit->ModifyPower(POWER_ENERGY, 15);
            if (player)
                ResetCooldown(player, RIPOSTE);
            else
                ResetBotCooldown(unit, RIPOSTE);
        }
        else if (unit->getClass() == CLASS_DEATH_KNIGHT && unit->GetMaxPower(POWER_RUNIC_POWER) > 0)
        {
            unit->ModifyPower(POWER_RUNIC_POWER, 100);
            if (player)
                for (uint8 i = 0; i < MAX_RUNES; ++i)
                    if (player->GetRuneCooldown(i))
                    {
                        player->SetRuneCooldown(i, 0);
                        player->AddRunePower(i);
                        break;
                    }
        }
        else if (unit->HasAura(NikoCraftRework::BEDROCK))
        {
            Mana(unit, 2);
            if (Aura const* shield = unit->GetAuraOfRankedSpell(LIGHTNING_SHIELD, unit->GetGUID()))
                if (uint32 const orb = sSpellMgr->GetSpellWithRank(LIGHTNING_SHIELD_ORB, shield->GetSpellInfo()->GetRank()))
                    if (attacker && attacker->IsAlive())
                        unit->CastSpell(attacker, orb, true);
        }
        else if (unit->HasAura(RIGHTEOUS_FURY))
        {
            Mana(unit, 2);
            if (attacker && attacker->IsAlive())
                unit->CastSpell(attacker, HOLY_BURST, true);
        }
        else if (unit->HasAura(NikoCraftRework::FEL_BASTION))
        {
            // a warlock in Fel Bastion: mana, and Shadow Cleave ready (before the rage: a classless warlock may have some)
            Mana(unit, 2);
            if (player)
                ResetCooldown(player, SHADOW_CLEAVE);
        }
        else if (unit->GetMaxPower(POWER_RAGE) > 0)
        {
            unit->ModifyPower(POWER_RAGE, 50);
            if (player)
                ResetCooldown(player, REVENGE);
            else
                ResetBotCooldown(unit, REVENGE);    // its AI casts it while the block's "after a block" lasts
        }
        else
            Mana(unit, 2);
    }

    void SendBar(Player* player, std::string const& body)
    {
        std::string const msg = PREFIX + "\t" + body;
        WorldPacket data;
        ChatHandler::BuildChatPacket(data, CHAT_MSG_WHISPER, LANG_ADDON, player, player, msg);
        player->SendDirectMessage(&data);
    }
}

namespace NikoCraftTanking
{
    bool TankStanceUp(Unit const* unit)
    {
        return unit && InTankStance(unit);
    }

    void LoadConfig()
    {
        s_enabled = sConfigMgr->GetOption<bool>("NikoCraft.Tanking.Enable", true);
        s_hitThreat = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.HitThreat", 500), 5000);
        s_damageThreat = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.DamageThreat", 20), 100);
        s_halfLife = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.ThreatHalfLife", 6), 600);
        s_guardOn = sConfigMgr->GetOption<bool>("NikoCraft.Tanking.Guard", true);
        s_guardPct = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.GuardHealthPct", 50), 5, 500);
        s_spellCost = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.GuardSpellCost", 200), 0, 1000);
        s_refill = std::clamp<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.GuardRefill", 4), 1, 60) * 1000;
        s_break = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.GuardBreak", 4), 60) * 1000;
        s_perfect = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.PerfectWindow", 250), 1000);
        s_botCooldownAt = std::min<uint32>(sConfigMgr->GetOption<uint32>("NikoCraft.Tanking.BotCooldownAt", 40), 100);
        s_botSpells = sConfigMgr->GetOption<bool>("NikoCraft.Tanking.BotGuardSpells", true);
    }

    // ---- aggro ----

    float ScaleThreat(Unit const* owner, Unit const* hated, SpellInfo const* spell, float threat)
    {
        if (!s_enabled || t_hitThreat || threat <= 0.f || s_damageThreat >= 100 || !NikoCraftTelegraph::Telegraphs(owner))
            return threat;
        if (spell && hated && InTankStance(hated))
            return threat;                          // a tank's abilities and spells in its stance: their whole threat
        return threat * float(s_damageThreat.load()) / 100.f;
    }

    void GiveHitThreat(Unit* attacker, Unit* victim, uint32 damage)
    {
        if (!s_enabled || !damage || !attacker || !victim || attacker == victim || !attacker->CanHaveThreatList())
            return;
        float const threat = float(damage) * float(s_hitThreat.load()) / 100.f;
        if (threat <= 0.f)
            return;
        t_hitThreat = true;
        attacker->AddThreat(victim, threat);       // the victim's threat bonuses on top (stances, forms)
        t_hitThreat = false;
        if (s_record)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_results[attacker->GetGUID()].hitThreat += uint64(threat);
        }
    }

    void OnHurt(Unit* attacker, Unit* victim, uint32 damage)
    {
        if (!s_enabled || !damage || !attacker || !victim || attacker == victim || !NikoCraftTelegraph::Telegraphs(attacker))
            return;
        if (s_record)
        {
            std::lock_guard<std::mutex> guard(s_lock);
            s_results[attacker->GetGUID()].hurt += damage;
        }
        GiveHitThreat(attacker, victim, damage);
    }

    void FadeThreat(Unit* owner, uint32 ms)
    {
        if (!s_enabled || !s_halfLife || !owner || !NikoCraftTelegraph::Telegraphs(owner))
            return;
        // waiting its turn in a pack (mob mentality) it lands no hits - its threat kept as it is (faded, it turned on
        // whoever healed last, its aggro reset while still in combat)
        if (Creature const* creature = owner->ToCreature())
            if (NikoCraftTelegraph::MobIsWaiting(creature))
                return;
        float const keep = std::pow(0.5f, float(ms) / (1000.f * float(s_halfLife.load())));
        std::vector<HostileReference*> refs(owner->GetThreatMgr().GetThreatList().begin(), owner->GetThreatMgr().GetThreatList().end());
        for (HostileReference* ref : refs)
            if (ref && ref->GetThreat() > 0.f)
                ref->SetThreat(ref->GetThreat() * keep);
    }

    // ---- the guard ----

    Guard KindOf(Unit const* unit)
    {
        if (!unit || !unit->IsAlive())
            return Guard::None;
        switch (unit->GetShapeshiftForm())
        {
            case FORM_BEAR:
            case FORM_DIREBEAR:
                return Guard::Block;                // the hide is the shield
            case FORM_CAT:
            case FORM_TRAVEL:
            case FORM_AQUA:
            case FORM_FLIGHT:
            case FORM_FLIGHT_EPIC:
            case FORM_MOONKIN:
            case FORM_TREE:
            case FORM_GHOSTWOLF:
            case FORM_SPIRITOFREDEMPTION:
                return Guard::None;
            default:
                break;
        }
        if (Player const* player = unit->ToPlayer())
        {
            if (player->GetShield(true))
                return Guard::Block;
            if (player->HasAura(NikoCraftRework::FEL_BASTION))
                return Guard::Block;                // Fel Bastion: the demon's wings are the shield (2026-12-02)
            if (player->HasAura(NikoCraftRework::EVASIVE_GUARD) || player->HasAura(NikoCraftRework::BLADE_WALL_ONE) ||
                player->HasAura(NikoCraftRework::BLADE_WALL_GREAT))
                return Guard::Parry;
            if (player->getClass() == CLASS_DEATH_KNIGHT && player->GetWeaponForAttack(BASE_ATTACK, true))
                return Guard::Parry;
            return Guard::None;
        }
        if (Creature const* creature = unit->ToCreature())
            if (creature->IsNPCBot())
            {
                if (creature->GetBotClass() == BOT_CLASS_DEATH_KNIGHT)
                    return Guard::Parry;
                // a shield in its off hand (what it shows: NPCBots' own CanBlock only asks whether the hand is free)
                if (ItemTemplate const* off = sObjectMgr->GetItemTemplate(creature->GetUInt32Value(UNIT_VIRTUAL_ITEM_SLOT_ID + 1)))
                    if (off->InventoryType == INVTYPE_SHIELD)
                        return Guard::Block;
            }
        return Guard::None;
    }

    bool BlocksAndParries(Unit const* unit)
    {
        Player const* player = unit ? unit->ToPlayer() : nullptr;
        if (!player || KindOf(unit) != Guard::Parry)
            return false;
        if (player->HasAura(NikoCraftRework::BLADE_WALL_ONE) || player->HasAura(NikoCraftRework::BLADE_WALL_GREAT))
            return true;
        // an Evasive Guard rogue with two weapons blocks with them too, as Blade Wall does; with one, it parries
        return player->HasAura(NikoCraftRework::EVASIVE_GUARD) && player->GetWeaponForAttack(OFF_ATTACK, true);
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
            OnKey(session->GetAccountId(), body == "1", uint64(GetTimeMS().count()));
        else if (body == "?")
        {
            std::lock_guard<std::mutex> guard(s_lock);
            GuardState& g = s_guards[player->GetGUID()];
            g.sentPct = -1;                         // tell it all again
        }
        return true;
    }

    bool OnSocketPacket(uint32 account, WorldPacket const& packet)
    {
        if (!s_guardOn || !account)
            return false;
        // CMSG_MESSAGECHAT: type, language, (a whisper) its target, the text - an addon message to oneself is
        // "NCGD\t1" / "NCGD\t0"
        WorldPacket p(packet);
        try
        {
            p.rpos(0);
            uint32 type = 0, lang = 0;
            p >> type >> lang;
            if (type != CHAT_MSG_WHISPER || lang != LANG_ADDON)
                return false;
            std::string to, msg;
            p >> to >> msg;
            if (msg.size() != PREFIX.size() + 2 || msg.compare(0, PREFIX.size(), PREFIX) != 0 || msg[PREFIX.size()] != '\t' ||
                (msg.back() != '1' && msg.back() != '0'))
                return false;
            OnKey(account, msg.back() == '1', uint64(GetTimeMS().count()));
            return true;
        }
        catch (ByteBufferException const&)
        {
            return false;
        }
    }

    bool HoldsSwing(Unit const* unit)
    {
        if (!s_guardOn || !unit)
            return false;
        if (KindOf(unit) == Guard::None)
            return false;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_guards.find(unit->GetGUID());
        if (it == s_guards.end())
            return false;
        GuardState& g = it->second;
        SyncKey(unit, g);
        return g.held || (g.releasedAt && now < g.releasedAt + GUARD_LOCKOUT);
    }

    void SwingWatch(Player* player)
    {
        if (!player || !player->HasUnitState(UNIT_STATE_MELEE_ATTACKING) || !player->isAttackReady(BASE_ATTACK))
            return;
        Unit* victim = player->GetVictim();
        if (!victim || !player->IsWithinMeleeRange(victim) || !player->HasInArc(2 * float(M_PI) / 3, victim))
            return;
        // ready, in reach, facing - and the swing didn't go this update: why
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, uint64> logged;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(lock);
            uint64& last = logged[player->GetGUID()];
            if (now - last < 5000)
                return;
            last = now;
        }
        std::string why;
        if (player->HasUnitState(UNIT_STATE_CASTING))
        {
            Spell const* cur = player->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            Spell const* chan = player->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            why += Acore::StringFormat(" casting ({})", cur ? cur->GetSpellInfo()->Id : chan ? chan->GetSpellInfo()->Id : 0);
        }
        if (player->HasUnitState(UNIT_STATE_CHARGING))
            why += " charging (a charge or a Running Lunge that never arrived)";
        if (HoldsSwing(player))
            why += " the guard key held (or just let go)";
        LOG_INFO("server", "NikoCraft swing watch: {} ready to swing at {} ({:.1f} yd, facing it) - held back by:{}", player->GetName(),
            victim->GetName(), player->GetDistance(victim), why.empty() ? " nothing seen" : why);
    }

    void HealStuckMove(Player* player)
    {
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, uint64> since;
        if (!player)
            return;
        MotionMaster* mm = player->GetMotionMaster();
        MovementGeneratorType const controlled = mm->GetMotionSlotType(MOTION_SLOT_CONTROLLED);
        bool const controlledMove = controlled == EFFECT_MOTION_TYPE || controlled == POINT_MOTION_TYPE;
        bool const state = player->HasUnitState(UNIT_STATE_CHARGING | UNIT_STATE_JUMPING);
        if ((!state && !controlledMove) || !player->movespline->Finalized() || player->IsInFlight() || player->GetVehicle())
        {
            std::lock_guard<std::mutex> guard(lock);
            since.erase(player->GetGUID());
            return;
        }
        // nothing moving it - for a second now?
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(lock);
            auto const [it, added] = since.emplace(player->GetGUID(), now);
            if (added || now - it->second < 1000)
                return;
            since.erase(it);
        }
        uint32 const states = player->GetUnitState() & (UNIT_STATE_CHARGING | UNIT_STATE_JUMPING);
        player->ClearUnitState(UNIT_STATE_CHARGING | UNIT_STATE_JUMPING);
        if (controlledMove)
            mm->MovementExpiredOnSlot(MOTION_SLOT_CONTROLLED, false);
        LOG_INFO("server", "NikoCraft: {} was left{}{}{} with nothing moving it - cleared (its auto-attack swings again)", player->GetName(),
            (states & UNIT_STATE_CHARGING) ? " charging" : "", (states & UNIT_STATE_JUMPING) ? " jumping" : "",
            controlledMove ? Acore::StringFormat(" (a move left in its controlled slot, type {})", uint32(controlled)) : std::string());
    }

    void SwingDropped(Unit const* attacker, char const* why)
    {
        Player const* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!player)
            return;
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, uint64> logged;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(lock);
            uint64& last = logged[player->GetGUID()];
            if (now - last < 5000)
                return;
            last = now;
        }
        LOG_INFO("server", "NikoCraft swing watch: {}'s swing dropped - {} (unit state 0x{:X})", player->GetName(), why, player->GetUnitState());
    }

    void SwingNote(Unit const* attacker, std::string const& what)
    {
        Player const* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!player)
            return;
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, uint64> logged;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(lock);
            uint64& last = logged[player->GetGUID()];
            if (now - last < 5000)
                return;
            last = now;
        }
        LOG_INFO("server", "NikoCraft swing watch: {}'s swing - {}", player->GetName(), what);
    }

    void SwingSample(Unit const* attacker, Unit const* victim, uint32 outcome, uint32 damage)
    {
        Player const* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!player || !victim)
            return;
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, uint64> logged;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(lock);
            uint64& last = logged[player->GetGUID()];
            if (now - last < 30000)
                return;
            last = now;
        }
        static char const* const OUTCOMES[] = { "evaded", "missed", "dodged", "blocked", "parried", "a glancing blow", "a crit", "a crushing blow", "a hit" };
        LOG_INFO("server", "NikoCraft swing watch: {}'s swings land (a sample, once in 30 s): at {} - {}, {} damage", player->GetName(), victim->GetName(),
            outcome < 9 ? OUTCOMES[outcome] : "?", damage);
    }

    std::string WhyNotAttackable(Unit const* attacker, Unit const* target)
    {
        if (!attacker || !target)
            return "nobody";
        std::string why;
        if (attacker == target)
            why = "itself";
        else if (target->HasUnitState(UNIT_STATE_UNATTACKABLE))
            why = "it's on a flight path (unattackable state)";
        else if (target->IsPlayer() && target->ToPlayer()->IsGameMaster())
            why = "a game master";
        else if (target->IsControlledByPlayer() && target->GetFaction() == 35)
            why = "controlled by a game master (faction 35)";
        else if (!attacker->CanSeeOrDetect(target))
            why = Acore::StringFormat("can't see it (phases {} / {}, its invisibility 0x{:X}, stealth 0x{:X})", attacker->GetPhaseMask(),
                target->GetPhaseMask(), target->m_invisibility.GetFlags(), target->m_stealth.GetFlags());
        else if (!target->IsAlive())
            why = "it's dead";
        else if (target->HasUnitFlag(UNIT_FLAG_NOT_SELECTABLE))
            why = "it's not selectable (UNIT_FLAG_NOT_SELECTABLE)";
        else if (attacker->IsPlayer() && (attacker->ToPlayer()->HasPlayerFlag(PLAYER_FLAGS_UBER) || attacker->ToPlayer()->IsSpectator()))
            why = "you're flagged uber or a spectator";
        else if (target->HasUnitFlag(UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_TAXI_FLIGHT | UNIT_FLAG_NOT_ATTACKABLE_1 | UNIT_FLAG_NON_ATTACKABLE_2))
            why = Acore::StringFormat("its flags say not attackable (0x{:X})", target->GetUnitFlags() &
                (UNIT_FLAG_NON_ATTACKABLE | UNIT_FLAG_TAXI_FLIGHT | UNIT_FLAG_NOT_ATTACKABLE_1 | UNIT_FLAG_NON_ATTACKABLE_2));
        else if (!attacker->HasUnitFlag(UNIT_FLAG_PLAYER_CONTROLLED) && target->IsImmuneToNPC())
            why = "you aren't player-controlled and it's immune to creatures";
        else if (!target->HasUnitFlag(UNIT_FLAG_PLAYER_CONTROLLED) && attacker->IsImmuneToNPC())
            why = "you're immune to creatures (UNIT_FLAG_IMMUNE_TO_NPC on you)";
        else if (attacker->HasUnitFlag(UNIT_FLAG_PLAYER_CONTROLLED) && target->IsImmuneToPC())
            why = "it's immune to players (UNIT_FLAG_IMMUNE_TO_PC)";
        else
        {
            ReputationRank const toIt = attacker->GetReactionTo(target), toYou = target->GetReactionTo(attacker);
            if (toIt > REP_NEUTRAL || toYou > REP_NEUTRAL)
                why = Acore::StringFormat("friendly (your reaction to it {}, its to you {})", uint32(toIt), uint32(toYou));
            else if (toIt == REP_NEUTRAL)
                why = "neutral to you, and you aren't at war with its faction";
            else if (target->IsInSanctuary() || attacker->IsInSanctuary())
                why = "a sanctuary";
            else
                why = "a PvP rule (neither of you flagged)";
        }
        return Acore::StringFormat("{} - your faction {}, flags 0x{:X}, unit state 0x{:X}; its faction {}, flags 0x{:X}, unit state 0x{:X}", why,
            attacker->GetFaction(), attacker->GetUnitFlags(), attacker->GetUnitState(), target->GetFaction(), target->GetUnitFlags(),
            target->GetUnitState());
    }

    thread_local char const* t_stopReason = nullptr;

    void StopReason(char const* why)
    {
        t_stopReason = why;
    }

    void AttackStopped(Unit const* attacker, Unit const* victim)
    {
        char const* const reason = t_stopReason;   // (its caller clears it after: a creature's evade stops all its attackers)
        Player const* player = attacker ? attacker->ToPlayer() : nullptr;
        if (!player || !victim || !player->IsAlive() || !victim->IsAlive() || !victim->GetHealth())
            return;                                 // (a kill, a death: the fight's over)
        if (reason && !*reason)
            return;                                 // its client asked
        static std::mutex lock;
        static std::unordered_map<ObjectGuid, uint64> logged;
        uint64 const now = Now();
        {
            std::lock_guard<std::mutex> guard(lock);
            uint64& last = logged[player->GetGUID()];
            if (now - last < 5000)
                return;
            last = now;
        }
        std::string why = reason ? reason : "";
        if (why.empty())
        {
            Creature const* creature = victim->ToCreature();
            if (creature && creature->IsInEvadeMode())
                why = "it evaded (reset)";
            else if (!player->IsValidAttackTarget(victim))
                why = "it's no longer a valid target";
            else
                why = Acore::StringFormat("unknown (your unit state 0x{:X}, its 0x{:X})", player->GetUnitState(), victim->GetUnitState());
        }
        LOG_INFO("server", "NikoCraft attack: {}'s attack on {} was stopped by the server - {}", player->GetName(), victim->GetName(), why);
    }

    bool IsAttack(SpellInfo const* info)
    {
        if (!info || info->IsPositive() || info->IsPassive() || info->IsAutoRepeatRangedSpell())
            return false;
        for (SpellEffectInfo const& eff : info->Effects)
            if (eff.Effect == SPELL_EFFECT_ATTACK_ME || (eff.Effect == SPELL_EFFECT_APPLY_AURA && eff.ApplyAuraName == SPELL_AURA_MOD_TAUNT))
                return false;                       // a taunt: a tank's call, not an attack
        return true;
    }

    void OnAttack(Unit* unit)
    {
        if (!s_guardOn || !unit)
            return;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_guards.find(unit->GetGUID());
        if (it != s_guards.end())
            it->second.lastAttackAt = now;
    }

    bool TryGuard(Unit* victim, Unit* attacker, uint32 damage, bool spell, Guard& kind, bool& perfect)
    {
        kind = Guard::None;
        perfect = false;
        if (!s_guardOn || !victim || !attacker || victim == attacker)
            return false;
        Guard const has = KindOf(victim);
        if (has == Guard::None)
            return false;
        uint64 const now = Now();
        float const barScale = BarScale(victim), refillScale = RefillScale(victim);
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_guards.find(victim->GetGUID());
            if (it == s_guards.end())
                return false;
            GuardState& g = it->second;
            SyncKey(victim, g);
            Refill(g, now);
            g.refillScale = refillScale;
            if (!Guarding(victim, g, now))
                return false;
            NikoCraftTanking::Results* r = s_record ? &s_results[attacker->GetGUID()] : nullptr;
            if (!victim->HasInArc(PI, attacker))
            {
                if (r)
                    ++r->fromBehind;
                return false;                       // from behind: it lands
            }
            if ((!g.held || g.rested) && int64(now) - int64(UpSince(g, now)) <= int64(s_perfect.load()))
            {
                perfect = true;
                ++g.perfects;
                if (r)
                    ++r->perfect;
            }
            else if (FreeGuard(victim))
            {
                if (r)
                    ++r->free;                      // a block cooldown up: no cost, no break
            }
            else
            {
                float const pool = float(victim->GetMaxHealth()) * float(s_guardPct.load()) / 100.f * barScale;
                float const cost = float(damage) * (spell ? float(s_spellCost.load()) / 100.f : 1.f) / std::max(pool, 1.f);
                if (cost >= g.bar)
                {
                    // the guard breaks on it: it gets through in full, and no guard for a while
                    g.bar = 0.f;
                    g.brokenUntil = now + s_break;
                    g.refilledAt = now;
                    g.lastCostAt = now;
                    ++g.breaks;
                    g.barTimer = 0;                 // the addon hears of it at once
                    if (r)
                        ++r->broken;
                    return false;
                }
                g.bar -= cost;
                g.lastCostAt = now;                 // (a tank bot keeps its block cooldown for its bar a while)
            }
            g.barTimer = 0;                         // the block (its cost, a perfect one's flash) to the addon at once
            kind = has;
            if (r)
            {
                ++(has == Guard::Parry ? r->parries : r->blocks);
                if (spell)
                    ++r->spellBlocks;
            }
        }
        return true;
    }

    void AfterGuard(Unit* victim, Unit* attacker, uint32 damage, bool perfect)
    {
        if (!victim || !attacker)
            return;
        GiveHitThreat(attacker, victim, damage);
        // the rage the hit would have given (a warrior's, a bear's): guarding never starves them
        if (victim->GetMaxPower(POWER_RAGE) > 0 && damage)
            victim->RewardRage(damage, 0, false);
        if (perfect)
        {
            PerfectReward(victim, attacker);
            NikoCraftCombos::OnPerfectDefense(victim);  // Vigor back, a sword's riposte ready
        }
    }

    void BotGuard(Unit* bot, uint64 upAt, uint64 downAt)
    {
        if (!bot)
            return;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        GuardState& g = s_guards[bot->GetGUID()];
        Refill(g, now);
        AddWindow(g, upAt, downAt);
        g.botOrderedAt = now;
    }

    // ---- tank bots and the tank kit (2026-11-28) ----

    BotPlan BotPlanGuard(Unit* bot, Unit* attacker, uint32 damage, bool spell, uint64 upAt, uint64 hitAt)
    {
        if (!s_guardOn || !bot || !attacker || KindOf(bot) == Guard::None || (spell && !s_botSpells))
            return BotPlan::NoGuard;
        // from in front only (the guard takes the front half): a swing at it the front half; a spell, whose wind-up is
        // longer, within 60 degrees either side of where it faces (leeway for turning meanwhile)
        if (!bot->HasInArc(spell ? 2.f * PI / 3.f : PI, attacker))
            return BotPlan::NoGuard;
        uint64 const now = Now();
        // a cast bar or a channel of its own still running when it lands lowers the guard
        if (uint32 const cast = CastLeft(bot); cast && now + cast >= hitAt)
            return BotPlan::NoGuard;
        float const barScale = BarScale(bot), refillScale = RefillScale(bot);
        uint64 const freeUntil = now + FreeGuardLeft(bot);
        bool const cooldown = hitAt >= now + BOT_COOLDOWN_LEAD && BotCooldownReady(bot);
        uint64 const downAt = hitAt + BOT_HOLD_AFTER;
        std::lock_guard<std::mutex> guard(s_lock);
        GuardState& g = s_guards[bot->GetGUID()];
        Refill(g, now);
        g.refillScale = refillScale;
        g.botOrderedAt = now;                       // hits keep coming (a step out too)
        NikoCraftTanking::Results* r = s_record ? &s_results[attacker->GetGUID()] : nullptr;
        // its guard up from then: held through a window this one runs into
        uint64 up = upAt;
        for (std::pair<uint64, uint64> const& w : g.botWindows)
            if (w.first <= downAt + BOT_MERGE && upAt <= w.second + BOT_MERGE)
                up = std::min(up, w.first);
        float cost = 0.f;
        bool holds = true;
        if (g.brokenUntil >= hitAt)
            holds = false;                          // broken still when it lands
        else if (hitAt >= up && hitAt - up <= uint64(s_perfect.load()))
            cost = 0.f;                             // a perfect block: free
        else if (freeUntil > hitAt)
            cost = 0.f;                             // its block cooldown still up then: free
        else
        {
            float const pool = float(bot->GetMaxHealth()) * float(s_guardPct.load()) / 100.f * barScale;
            cost = float(damage) * (spell ? float(s_spellCost.load()) / 100.f : 1.f) / std::max(pool, 1.f);
            float left = g.bar;
            for (std::pair<uint64, float> const& p : g.botPlanned)
                if (p.first <= hitAt)
                    left -= p.second;               // the hits it guards before this one
            if (cost >= left)
            {
                if (cooldown)
                {
                    // its block cooldown makes it free: its AI uses it before the hit (WantsGuardCooldown)
                    g.botCooldownWanted = std::max(g.botCooldownWanted, hitAt);
                    cost = 0.f;
                    if (r)
                        ++r->botCooldownCounted;
                }
                else
                    holds = false;
            }
        }
        if (!holds)
        {
            if (r)
                ++r->botStepOuts;
            return BotPlan::StepOut;
        }
        AddWindow(g, upAt, downAt);
        if (cost > 0.f)
            g.botPlanned.emplace_back(hitAt, cost);
        if (r)
        {
            ++r->botGuards;
            if (spell)
                ++r->botSpellGuards;
        }
        return BotPlan::Guard;
    }

    bool WantsGuardCooldown(Unit const* bot)
    {
        if (!s_guardOn || !bot || KindOf(bot) == Guard::None || FreeGuard(bot))
            return false;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_guards.find(bot->GetGUID());
        if (it == s_guards.end())
            return false;
        GuardState& g = it->second;
        Refill(g, now);
        if (g.brokenUntil > now)
            return false;                           // broken: no use now (it waits for the guard to come back)
        if (g.botCooldownWanted >= now)
            return true;                            // a hit on its way the bar can't take
        if (!g.botOrderedAt || now >= g.botOrderedAt + BOT_BUSY)
            return false;                           // no hits coming
        float left = g.bar;
        for (std::pair<uint64, float> const& p : g.botPlanned)
            left -= p.second;
        return left * 100.f < float(s_botCooldownAt.load());
    }

    bool KeepsGuardCooldown(Unit const* bot)
    {
        if (!s_guardOn || !bot || KindOf(bot) == Guard::None)
            return false;
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_guards.find(bot->GetGUID());
        return it != s_guards.end() && it->second.lastCostAt && now < it->second.lastCostAt + BOT_KEEP;
    }

    bool BotHoldsCast(Unit* bot, SpellInfo const* spell)
    {
        if (!s_guardOn || !bot || !spell)
            return false;
        int32 const length = spell->IsChanneled() ? spell->GetMaxDuration() : int32(spell->CalcCastTime());
        if (length <= 0)
            return false;                           // an instant: it never lowers the guard
        uint64 const now = Now();
        std::lock_guard<std::mutex> guard(s_lock);
        auto const it = s_guards.find(bot->GetGUID());
        if (it == s_guards.end())
            return false;
        for (std::pair<uint64, uint64> const& w : it->second.botWindows)
            if (now + uint64(length) > w.first && now < w.second)
                return true;
        return false;
    }

    // SPELL_GUARDING on a player while its guard key is held (a guard to have, not broken): it walks slower, and
    // others see it guard (its look)
    void UpdateGuardingAura(Player* player)
    {
        Guard const has = s_guardOn ? KindOf(player) : Guard::None;
        bool const hasGuard = has != Guard::None;
        bool want = false;
        {
            uint64 const now = Now();
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_guards.find(player->GetGUID());
            if (it != s_guards.end())
            {
                SyncKey(player, it->second);
                want = hasGuard && it->second.held && !(it->second.brokenUntil > now);
            }
        }
        // the one its guard's kind shows (a shield held up, a parrying stance); the other off
        uint32 const spell = has == Guard::Parry ? SPELL_GUARDING_PARRY : SPELL_GUARDING;
        uint32 const other = spell == SPELL_GUARDING ? SPELL_GUARDING_PARRY : SPELL_GUARDING;
        if (player->HasAura(other))
            player->RemoveAurasDueToSpell(other);
        bool const on = player->HasAura(spell);
        if (want && !on && player->IsAlive() && sSpellMgr->GetSpellInfo(spell))
            player->AddAura(spell, player);
        else if (!want && on)
            player->RemoveAurasDueToSpell(spell);
    }

    void OnPlayerUpdate(Player* player, uint32 diff)
    {
        if (!player || !player->GetSession())
            return;
        UpdateGuardingAura(player);
        uint64 const now = Now();
        float const refillScale = RefillScale(player);
        std::string body;
        {
            std::lock_guard<std::mutex> guard(s_lock);
            auto const it = s_guards.find(player->GetGUID());
            if (it == s_guards.end())
            {
                // a player with a guard to have: the addon hears of it (its bar shows once there is one)
                if (!s_guardOn || KindOf(player) == Guard::None)
                    return;
                s_guards[player->GetGUID()];
                return;
            }
            GuardState& g = it->second;
            SyncKey(player, g);
            if (g.barTimer > diff)
            {
                g.barTimer -= diff;
                return;
            }
            g.barTimer = BAR_INTERVAL;
            Refill(g, now);
            g.refillScale = refillScale;
            int32 const pct = int32(g.bar * 100.f + 0.5f);
            int32 const broken = g.brokenUntil > now ? int32(g.brokenUntil - now) : 0;
            int32 const guarding = Guarding(player, g, now) ? 1 : 0;
            int32 const kind = s_guardOn ? int32(KindOf(player)) : 0;
            if (pct == g.sentPct && (broken > 0) == (g.sentBroken > 0) && guarding == g.sentGuarding && kind == g.sentKind &&
                g.perfects == g.sentPerfects && g.breaks == g.sentBreaks)
                return;
            // fill %, broken for (ms), guarding, the guard (0 none, 1 block, 2 parry), perfect blocks and breaks so far
            body = Acore::StringFormat("{}\t{}\t{}\t{}\t{}\t{}", pct, broken, guarding, kind, g.perfects, g.breaks);
            g.sentPct = pct;
            g.sentBroken = broken;
            g.sentGuarding = guarding;
            g.sentKind = kind;
            g.sentPerfects = g.perfects;
            g.sentBreaks = g.breaks;
        }
        SendBar(player, body);
    }

    void OnLogout(Player* player)
    {
        if (!player)
            return;
        std::lock_guard<std::mutex> guard(s_lock);
        s_guards.erase(player->GetGUID());
        if (player->GetSession())
            s_keys.erase(player->GetSession()->GetAccountId());
    }

    // ---- the self test ----

}
