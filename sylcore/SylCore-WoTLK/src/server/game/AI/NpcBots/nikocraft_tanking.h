/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Tanking (docs/TANKING.md in the repack), on top of the telegraphs: a tank is the one who takes an enemy's hits,
 * and blocks them by hand.
 * - Aggro from hits: each point of damage a telegraphing enemy deals a unit gives that unit HitThreat% threat on it (a
 *   blocked hit counts what it would have dealt); damage and healing give DamageThreat% of their old threat; an
 *   enemy's threat on everyone halves every ThreatHalfLife seconds. Dodging costs nothing.
 * - The guard, held (the NikoCraftGuard addon: mouse button 4 by default, "NCGD" addon messages): a shield or Bear
 *   Form blocks, a Death Knight / Blade Wall / Evasive Guard parries - any telegraphed attack from the front, which then
 *   does nothing at all. A bar of blocked damage (GuardHealthPct of maximum health; spells GuardSpellCost% of theirs)
 *   that refills when let go; emptied, the hit gets through and the guard is broken for GuardBreak seconds. Raised
 *   within PerfectWindow ms before the hit: a perfect block - free, and a little of your resource. While guarding,
 *   no auto-attack swings; a cast bar lowers it. Tank bots guard the swings aimed at them (the telegraphs order it).
 * - Tank bots use the tank kit (2026-11-28): a spell from in front with the tank inside is guarded too; a hit is guarded
 *   only if the guard holds (a perfect block, a block cooldown, a bar that takes it) - else the tank steps out rather
 *   than break it; the block cooldown (Shield Block, Holy Shield, Dancing Rune Weapon) as the bar runs low; a perfect
 *   block readies Revenge (Riposte) in the bot's own cooldowns; no cast bar that would run into a guarded hit.
 * PvP is untouched: only telegraphing creatures (NikoCraftTelegraph::Telegraphs) are affected.
 *
 * Settings (npcbots.conf): NikoCraft.Tanking.Enable, .HitThreat, .DamageThreat, .ThreatHalfLife, .Guard,
 * .GuardHealthPct, .GuardSpellCost, .GuardRefill, .GuardBreak, .PerfectWindow, .BotCooldownAt, .BotGuardSpells.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_TANKING_H
#define NIKOCRAFT_TANKING_H

#include "Define.h"
#include "ObjectGuid.h"
#include <string>

class Player;
class SpellInfo;
class Unit;
class WorldPacket;
class WorldSession;

namespace NikoCraftTanking
{
    enum class Guard : uint8
    {
        None,
        Block,      // a shield, Bear Form
        Parry,      // a Death Knight, Blade Wall, Evasive Guard
    };

    void LoadConfig();

    // ---- aggro ----
    // ThreatMgr::AddThreat: a telegraphing creature's threat from damage and healing, scaled (the hit threat passes, and
    // so does a tank's ability or spell in its tank stance - `hated` the one it is for, `spell` what caused it)
    float ScaleThreat(Unit const* owner, Unit const* hated, SpellInfo const* spell, float threat);
    // Unit::DealDamage: a telegraphing creature hurt `victim` - hit threat for it
    void OnHurt(Unit* attacker, Unit* victim, uint32 damage);
    // ... and for a hit `victim` blocked (what it would have dealt)
    void GiveHitThreat(Unit* attacker, Unit* victim, uint32 damage);
    // Unit::Update, as the threat list goes to the client (every 2 sec): the fading
    void FadeThreat(Unit* owner, uint32 ms);

    // a tank stance is up (Defensive Stance, Bear Form, Righteous Fury, Frost Presence, Evasive Guard, Bedrock, Fel
    // Bastion, Void Warden): its threat passes whole
    bool TankStanceUp(Unit const* unit);

    // ---- the guard ----
    Guard KindOf(Unit const* unit);             // the unit's guard (None: it has none)
    // a Blade Wall warrior's guard blocks and parries at once: a guarded swing is both - every block effect (Sanctified
    // Bulwark, Bedrock, Counterweight) and every parry one (Steel Riposte) - shown as a block; a guarded spell a block. An
    // Evasive Guard rogue with two weapons too (2026-12-02)
    bool BlocksAndParries(Unit const* unit);
    // WorldSocket, on the network thread as it arrives: the guard key ("NCGD" 1 / 0 addon messages) - true: it was the
    // key, taken (not queued: no world update's wait)
    bool OnSocketPacket(uint32 account, WorldPacket const& packet);
    // ChatHandler: the rest of the addon's messages ("?" - and the key, if it came the long way) - true: it was its
    bool HandleAddonMessage(WorldSession* session, std::string const& msg);
    // the guard's commitment: the key held, or let go less than 0.25 sec ago - no attack (Player::Update: no swing;
    // Spell::prepare: no harmful cast); an attack (a swing, a harmful cast) - the guard can't come up for 0.25 sec
    // (OnAttack)
    bool HoldsSwing(Unit const* unit);
    bool IsAttack(SpellInfo const* info);       // a spell the commitment counts as an attack (harmful, not a taunt)
    void OnAttack(Unit* unit);                  // the unit just attacked (Player::Update after a swing, Spell::prepare)
    // Player::Update: a player ready to swing, in reach and facing its target, whose swing didn't go - what held it back,
    // in the log
    void SwingWatch(Player* player);
    // Player::Update: a player left charging or jumping (or a charge's, a jump's, a Tumble's move left in its controlled
    // slot) with nothing moving it for a second - a charge or a Running Lunge that never arrived, a hop cut short - is
    // cleared: those states drop every auto-attack swing
    void HealStuckMove(Player* player);
    // Unit::AttackerStateUpdate: a player's swing dropped without a word - why, in the log (once in 5 s)
    void SwingDropped(Unit const* attacker, char const* why);
    // ... a note on a player's swing (once in 5 s), a sample of what its swings come to (once in 30 s: outcome, damage),
    // and the main hand's swings counted (the self test)
    void SwingNote(Unit const* attacker, std::string const& what);
    void SwingSample(Unit const* attacker, Unit const* victim, uint32 outcome, uint32 damage);
    // Unit::AttackStop: a player's attack on a living target stopped - by the server, not its client: why, in the log (once
    // in 5 s). StopReason: what is about to stop it (its client asking - not logged; a spell that cancels auto-attack; the
    // target evading), for the next AttackStopped on this thread
    void StopReason(char const* why);
    // why `attacker` may not attack `target` (Unit::_IsValidAttackTarget's checks, the first that fails, with the
    // factions, flags and reactions): the log of a refused attack
    std::string WhyNotAttackable(Unit const* attacker, Unit const* target);
    void AttackStopped(Unit const* attacker, Unit const* victim);
    constexpr uint32 SPELL_GUARDING = 111130;   // the guard held: walks slower, a shield held up (tools/telegraphs/telegraphs.py)
    constexpr uint32 SPELL_GUARDING_PARRY = 111131; // ... a parrying guard's (its look: a parrying stance)
    // a telegraphed attack from `attacker` landing on `victim`, `damage` what it would deal (a spell's: before its
    // cost): true - guarded (no damage, none of its effects), `kind` block or parry, `perfect` within the window;
    // false - it lands (no guard up, from behind, or the guard broke on it)
    bool TryGuard(Unit* victim, Unit* attacker, uint32 damage, bool spell, Guard& kind, bool& perfect);
    // ... and after one was guarded: its threat, the rage it would have given, a perfect block's reward (each class its own)
    void AfterGuard(Unit* victim, Unit* attacker, uint32 damage, bool perfect);
    // a tank bot's guard for a swing: up from `upAt` to `downAt` (game time, ms) - one window with any it runs into
    void BotGuard(Unit* bot, uint64 upAt, uint64 downAt);
    void OnPlayerUpdate(Player* player, uint32 diff);   // the bar to the addon
    void OnLogout(Player* player);

    // ---- tank bots and the tank kit (2026-11-28) ----
    enum class BotPlan : uint8
    {
        Guard,      // its guard is up for the hit (ordered)
        NoGuard,    // no guard for this one (no guard to have, from behind, a cast bar of its own running till then, a
                    // boss's warning): a swing it takes, a spell it steps out of - as before the kit
        StepOut,    // the guard wouldn't hold (broken, the bar short of it, no block cooldown to use): out of it instead
    };
    // the telegraphs, as an attack winds up at a tank bot (a swing at it, a spell with it inside): its guard raised at
    // `upAt` for the hit at `hitAt` (game time, ms), `damage` what it would deal (a spell's: before its cost). Guard when
    // it holds: a perfect block, a block cooldown up then or ready to use (the bot's AI uses it - WantsGuardCooldown), or
    // a bar that takes it after the hits already on their way
    BotPlan BotPlanGuard(Unit* bot, Unit* attacker, uint32 damage, bool spell, uint64 upAt, uint64 hitAt);
    // the class AIs: use the block cooldown (Shield Block, Holy Shield, Dancing Rune Weapon) now - the guard bar under
    // BotCooldownAt % while hits keep coming, or a hit on its way the bar can't take
    bool WantsGuardCooldown(Unit const* bot);
    // ... and keep it for that meanwhile (not on a Shield Slam, not as a damage cooldown): the bar worn down lately
    bool KeepsGuardCooldown(Unit const* bot);
    // bot_ai::doCast: no cast bar or channel that would still run when a hit its guard is ordered up for lands
    bool BotHoldsCast(Unit* bot, SpellInfo const* spell);

    // ---- the self test ----
    struct Results
    {
        uint32 blocks = 0, parries = 0, perfect = 0, broken = 0, spellBlocks = 0, fromBehind = 0;
        uint32 free = 0;                            // guarded for nothing: a block cooldown up
        uint64 hurt = 0, hitThreat = 0;         // damage an attacker dealt (telegraphing), and the hit threat given for it
        // tank bots' plans (BotPlanGuard): guards ordered (of them for spells), steps out instead, counting on the
        // block cooldown
        uint32 botGuards = 0, botSpellGuards = 0, botStepOuts = 0, botCooldownCounted = 0;
    };
}

#endif
