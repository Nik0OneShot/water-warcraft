/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * The talent rework (docs/TALENT_REWORK.md in the repack): talents made for a character who can take every class's.
 * The spells and talent rows are data - tools/talents/rework.py writes them for the server (spell_dbc, talent_dbc) and
 * the client patch from one source. This is what the game doesn't do by itself: the talents' effects, read from their
 * ranks' values (effect 0 of the passive aura, its tooltip's $s1).
 *
 * Warrior:
 * - Arms: Shrug It Off (bleed, poison and disease on you hurt less and end sooner), Single-Minded (a stacking damage
 *   bonus against the target you keep hitting), Open Wounds (crits on a target bleeding from your Rend or Deep Wounds
 *   ignore armor), Calculated Strikes (Mortal Strike, Slam and Overpower against targets above 75% health), Follow
 *   Through (those three can give an extra attack); Improved Charge, Tactical Mastery (druid forms too), Iron Will.
 * - Fury: Seething Blood (rage whenever you become Enraged), Bloodrush (a kill gives rage and may finish the
 *   cooldowns of Bloodthirst and Whirlwind), Indomitable Fury (less damage taken while Enraged), Red Mist (a crit can
 *   make the next Bloodthirst, Whirlwind or Slam free); Improved Intercept.
 * - Protection: Hold the Line (less damage with three or more enemies on you), Last Bastion (less damage below 30%
 *   health), Counterweight (a block makes the next Shield Slam, Revenge or Devastate stronger), Relentless Victory
 *   (Victory Rush without a kill - then a cooldown, which a kill finishes); Warbringer. Victory Rush heals (data).
 * - Blade Wall (Fury, row 10): a dual-wield tank - parry and a damage penalty while dual-wielding in Defensive
 *   Stance, Blade Ward and Twin Slam, the shield abilities without a shield, parries that count as blocks and strike
 *   back, Greatsword Guard.
 *
 * Paladin:
 * - Retribution: Unwavering Faith (damaging Judgements heal you), Righteous Fervor (melee crits restore mana).
 * - Holy: Pure of Heart (data).
 * - Protection: Sanctified Bulwark (blocks heal you), Consecrated Ground (less damage in your own Consecration),
 *   Humbling Judgement (Judgements lower the target's damage), Reckoning (faster swings, its charges counted here).
 *   Ardent Defender and Last Bastion don't stack.
 *
 * Hunter:
 * - Beast Mastery: Stand Together (less damage for you and your pet on one target), Focused Fire (all your damage
 *   while the pet is out - the game's dummy was never read); Catlike Reflexes (data).
 * - Marksmanship: Long Shot (shots from 20 yards or more).
 * - Survival, the universal melee tree: Predatory Reflexes (a dodge or parry makes the next melee attack stronger;
 *   Counterattack after a dodge too), Hawk Eye (Hawk and Dragonhawk give melee attack power), Killer Instinct (any
 *   attack on a target with your Hunter's Mark), Expose Weakness and Master Tactician (melee rolls them too).
 *   An Adventurer's parry lights Counterattack as a hunter's does.
 *
 * Rogue, Priest, Death Knight, Shaman, Mage, Warlock, Druid (one round - docs/TALENT_REWORK.md): Light Feet (a dodge
 * lowers the damage taken), Merciless Strikes (combo-point abilities below 35% health), Dirty Fighting (Rogue abilities
 * on stunned targets), Killing Momentum (energy from kills), Duelist's Guard and Evasive Guard (the rogue tank: energy
 * from dodges); Sanguine Strikes (Blood Strike and Heart
 * Strike heal), Frozen Bulwark (less damage in Frost Presence), Plague Ward (diseased enemies hit softer); Earthen Guard
 * (less damage under a Shaman shield), Heart of the Mountain and Bedrock (the shaman tank: Rockbiter Weapon and a shield
 * double the threat and add armor; Earth Shock and Stoneclaw Totem taunt, Lightning Shield strikes every attacker
 * and keeps its orbs, blocks restore mana, Granite Ward); Demonbound (the warlock tank, 2026-12-02: Fel Bastion -
 * Metamorphosis's shape as a lasting stance, Searing Pain taunts in it; the Voidwalker an offtank, Void Warden). The
 * rest is data (rework.py).
 *
 * Opened 2026-11-27: the talents the rework had narrowed to their own class's spells (Cruelty, Conviction, Malice,
 * Arcane Instability, Holy Power, the converters...) are the game's own again, for everything (rework.py OPENED); the
 * game's own class-wide talents reach other classes' spells too (OpenTalentAffects, below).
 *
 * And rules for every class: one extra attack every 6 sec at most, from all sources together; crowd control on a
 * player never shortened by more than 75% in all (Willpower, Iron Will and the like). Percent stat, expertise and
 * maximum-health talents from several classes add up (the rule that only the best class's counted is gone).
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_REWORK_H
#define NIKOCRAFT_REWORK_H

#include "Define.h"

class Aura;
class Item;
struct SpellModifier;
class Player;
class SpellInfo;
class Totem;
class Unit;

namespace NikoCraftRework
{
    // the rework's spells (tools/talents/rework.py); a talent's ranks are consecutive ids
    enum Spells : uint32
    {
        SHRUG_IT_OFF        = 110001,   // 5 ranks
        SINGLE_MINDED       = 110011,   // 3
        SINGLE_MINDED_BUFF  = 110014,
        OPEN_WOUNDS         = 110021,   // 5
        OPEN_WOUNDS_BUFF    = 110026,
        CALCULATED_STRIKES  = 110031,   // 5
        FOLLOW_THROUGH      = 110041,   // 5
        FOLLOW_THROUGH_ATTACK = 110046,
        SEETHING_BLOOD      = 110051,   // 3
        BLOODRUSH           = 110061,   // 5
        INDOMITABLE_FURY    = 110071,   // 3
        RED_MIST            = 110081,   // 5
        RED_MIST_BUFF       = 110086,
        HOLD_THE_LINE       = 110091,   // 5
        LAST_BASTION        = 110101,   // 5
        COUNTERWEIGHT       = 110111,   // 5
        COUNTERWEIGHT_BUFF  = 110116,
        BLADE_WALL          = 110121,
        BLADE_WARD          = 110122,
        TWIN_SLAM           = 110123,
        BLADE_WALL_ONE      = 110124,   // + 1: its hidden half (rage, Pummel, Disarm)
        BLADE_WALL_GREAT    = 110126,   // + 1
        GREATSWORD_GUARD    = 110128,
        TWIN_SLAM_OFFHAND   = 110129,
        STEEL_RIPOSTE       = 110130,
        UNWAVERING_FAITH    = 110201,   // 5 ranks
        UNWAVERING_FAITH_HEAL = 110206,
        RIGHTEOUS_FERVOR    = 110211,   // 3
        RIGHTEOUS_FERVOR_MANA = 110214,
        SANCTIFIED_BULWARK  = 110221,   // 5
        SANCTIFIED_BULWARK_HEAL = 110226,
        CONSECRATED_GROUND  = 110231,   // 5
        HUMBLING_JUDGEMENT  = 110241,   // 5
        HUMBLING_JUDGEMENT_DEBUFF = 110246,
        RECKONING_BUFF      = 20178,    // the game's, changed: 50% faster swings, 4 charges
        ARDENT_DEFENDER     = 31850,    // the game's, 3 ranks
        STAND_TOGETHER      = 110301,   // 3 ranks
        LONG_SHOT           = 110311,   // 3
        PREDATORY_REFLEXES  = 110321,   // 3
        PREDATORY_REFLEXES_BUFF = 110324,
        TALONED_ASPECT      = 110331,   // Hawk Eye's melee attack power
        FOCUSED_FIRE        = 35029,    // the game's, 2 ranks (effect 0 a dummy aura now)
        HAWK_EYE            = 19498,    // the game's, 3 ranks (effect 1: the share of the aspect's ranged attack power)
        LIGHT_FEET          = 110411,   // 3 ranks
        LIGHT_FEET_BUFF     = 110414,
        MERCILESS_STRIKES   = 110421,   // 5
        DIRTY_FIGHTING      = 110431,   // 5
        KILLING_MOMENTUM    = 110441,   // 5
        KILLING_MOMENTUM_ENERGY = 110446,
        DUELISTS_GUARD      = 110451,   // the rogue tank: teaches Evasive Guard
        EVASIVE_GUARD       = 110452,
        EVASIVE_GUARD_ENERGY = 110453,
        SANGUINE_STRIKES    = 110501,   // 2
        SANGUINE_STRIKES_HEAL = 110503,
        FROZEN_BULWARK      = 110511,   // 5
        PLAGUE_WARD         = 110531,   // 5
        EARTHEN_GUARD       = 110601,   // 3
        HEART_OF_THE_MOUNTAIN = 110621, // the shaman tank: Rockbiter Weapon with a shield puts you in Bedrock
        BEDROCK             = 110622,
        EARTHEN_CHALLENGE   = 110623,   // Earth Shock's taunt under Bedrock
        EARTHEN_CHALLENGE_AREA = 110624, // Stoneclaw Totem's, onto the shaman
        GRANITE_WARD        = 110625,
        EARTHEN_RESOLVE     = 110626,   // mana from a block
        SPIRIT_WEAPONS_THREAT = 36591,  // the game's: Spirit Weapons' lower threat (effect 1)
        STONECLAW_TOTEM     = 5730,     // rank 1
        // the warlock tank (2026-12-02)
        DEMONBOUND          = 110801,   // the talent: teaches Fel Bastion and the demon abilities; the Voidwalker an offtank
        FEL_BASTION         = 110802,   // Metamorphosis's shape as a tanking stance (no time limit)
        DEMONBOUND_PETS     = 110803,   // on the warlock while the talent is known: Torment and Suffering twice as fast
        VOID_WARDEN         = 110804,   // on its Voidwalker: double threat, 20% less damage taken
        FEL_CHALLENGE       = 110805,   // a taunt: Searing Pain's in Fel Bastion, and the Voidwalker's Torment's
        VOID_CHALLENGE      = 110806,   // the Voidwalker's pack taunt with Suffering
        METAMORPHOSIS_TALENT = 59672,   // the game's: teaches Metamorphosis and the same demon abilities
        OVERPOWER           = 7384,     // the game's: its own dodge window (OVERPOWER_AURA_STATE), no combo point
        TASTE_FOR_BLOOD_BUFF = 60503,   // the game's: Overpower usable while it lasts (it ignores the aura state)
        // the Paladin and Priest in tandem (rework.py tandem_spells)
        SPIRITUAL_FOCUS_PRIEST = 110701, // 5 ranks: Spiritual Focus's companion - the Priest's heals
        DIVINE_FURY_PALADIN = 110706,   // 5: Divine Fury's - Holy Light
        ASPIRATION_PALADIN  = 110711,   // 2: Aspiration's - Divine Protection, Hand of Sacrifice, Divine Sacrifice
        LIGHT_TWINS_CRIT    = 110713,   // the old twins rule's aura (Holy Power with Holy Specialization) - only taken off now
        LIGHTS_GRACE_PRIEST = 110714,   // Light's Grace's buff: Greater Heal too
        INFUSION_PRIEST     = 110715,   // 2: Infusion of Light's buffs: Heal and Greater Heal too
        SURGE_PALADIN       = 110717,   // Surge of Light's buff: Flash of Light and Exorcism too
        BULWARK_OF_FAITH_BUFF = 110718,
        TWIN_LIGHTS         = 110721,   // 2
        BULWARK_OF_FAITH    = 110723,   // 2
        DUSK_AND_DAWN       = 110725,   // 2
        DUSK_FALLS          = 110727,   // after a Holy spell: the next Shadow spell
        DAWN_BREAKS         = 110728,   // after a Shadow spell: the next Holy spell
        VICTORY_RUSH_HEAL   = 110731,   // Victory Rush triggers it on you: 5% of maximum health (data)
        RELENTLESS_VICTORY  = 110732,   // Protection: its aura is Victory Rush's aura state (data); effect 0 the cooldown in sec
        VICTORY_RUSH        = 34428,
        POISED              = 110741,   // the tree pass: dodge and cast - the next spell casts faster (aura 65, its amount)
        COUNTER_STRIKE      = 110742,   // ... counter-strike - the next melee attack deals more damage (dummy, its amount)
        FEINT               = 1966,     // the game's, rank 1: a timed dodge now (nikocraft_telegraph Feinted)
        VICTORIOUS          = 32216,    // the game's: a kill that yields experience or honor - Victory Rush usable
        FROST_PRESENCE      = 48263,
        FROST_FEVER         = 55095,
        BLOOD_PLAGUE        = 55078,
    };

    // the tree pass (2026-11-28): the new parts of the game's talents are dummy auras marked by their misc value
    // (tools/talents/rework.py MARK_*) - found by the marker, whatever the class
    constexpr int32 MARK_POISED = 1109001, MARK_COUNTER = 1109002, MARK_GUARD_BAR = 1109003, MARK_GUARD_REFILL = 1109004;
    int32 BestMarked(Unit const* unit, int32 mark);    // the highest amount of a marked dummy on the unit (0: none)
    int32 SumMarked(Unit const* unit, int32 mark);     // ... all of them added up

    // Overpower's window (from combo points): an aura state no spell of the game uses - set for 5 sec when your target
    // dodges (Unit.cpp), Overpower asks for it (rework.py), the client lights the button from it; Taste for Blood holds it
    // while its buff lasts; using Overpower ends it
    constexpr uint32 OVERPOWER_AURA_STATE = 9;

    constexpr uint32 EXTRA_ATTACK_COOLDOWN_MS = 6000;
    constexpr int32 CROWD_CONTROL_LIMIT_PCT = 75;

    // the value of the highest rank a unit has of a talent (effect `effIndex` of its passive aura; 0: none)
    int32 Value(Unit const* unit, uint32 firstRank, uint8 ranks, uint8 effIndex = 0);

    // damage a player (or its pet) takes (a melee swing: no spell; a spell; a periodic tick), from `attacker` when
    // known: Shrug It Off, Indomitable Fury, Hold the Line, Last Bastion, Stand Together, Frozen Bulwark, Plague Ward,
    // Earthen Guard...
    void ModifyDamageTaken(Unit* victim, SpellInfo const* spell, uint32& damage, Unit* attacker = nullptr);
    // damage a player's spell does: Calculated Strikes, and what every kind of damage gets (Killer Instinct, Focused
    // Fire, Long Shot, Predatory Reflexes)
    void ModifySpellDamageDone(Unit* attacker, Unit* victim, SpellInfo const* spell, int32& damage);
    // a player's melee swing (no spell) and periodic damage
    void ModifyMeleeDamageDone(Unit* attacker, Unit* victim, uint32& damage);
    void ModifyPeriodicDamageDone(Unit* attacker, Unit* victim, SpellInfo const* spell, uint32& damage);
    // Unit::ProcDamageAndSpellFor (the hit phase): melee hits and crits done, blocks and parries taken; spells' hits and
    // heals (the Paladin and Priest in tandem - `amount`: the damage or the healing)
    void OnProc(Unit* self, bool isVictim, Unit* target, uint32 procFlag, uint32 procExtra, SpellInfo const* procSpell, uint32 amount = 0);
    // a heal a player casts (Unit::HealBySpell): Twin Lights
    void ModifyHealDone(Unit* healer, Unit* target, SpellInfo const* spell, uint32& heal);
    // the tandem's absorbs (scripts/Custom/nikocraft_rework_script.cpp): Sacred Shield's shield on `shielded` absorbed
    // damage (Reflective Shield) or was used up (Rapture) - the paladin's Priest talents; Power Word: Shield absorbed
    // damage on `shielded` (Spiritual Attunement)
    void SacredWardAbsorbed(Unit* shielded, Unit* attacker, SpellInfo const* attackSpell, uint32 absorbed, AuraEffect const* aurEff);
    void SacredWardBroken(Unit* shielded);
    void ShieldAbsorbedOn(Unit* shielded, uint32 absorbed);
    // an aura went on a unit (an Enrage: Seething Blood; Victorious: Relentless Victory's cooldown over)
    void OnAuraApply(Unit* unit, Aura* aura);
    // a player killed something; honorable: it gave experience or honor (Bloodrush)
    void OnKill(Player* killer, bool honorable);
    // a player's update: Blade Wall's buffs follow its weapons and stance, Bedrock its imbue and shield
    void OnUpdate(Player* player);
    // the shaman tank: Bedrock up; the gear it needs (Rockbiter Weapon on the main-hand weapon, a shield); its threat
    // (in percent, raised so that Spirit Weapons doesn't lower it); may the Lightning Shield strike this attacker (each
    // attacker once every 3 sec)
    bool BedrockUp(Unit const* unit);
    bool BedrockGear(Item const* mainHand, Item const* offHand);
    int32 BedrockThreat(Unit const* unit);
    bool OrbReady(Unit const* victim, Unit const* attacker);
    // Totem::InitSummon: a Stoneclaw Totem of a shaman in Bedrock taunts onto the shaman and shields it - true: the
    // totem's own taunt is left out
    bool OnTotemSummon(Totem* totem);
    // a player cast a spell at `target` (Blade Ward: Greatsword Guard; Charge and Intercept: Warbringer; Victory Rush:
    // Relentless Victory's cooldown)
    void OnSpellCast(Player* player, SpellInfo const* spell, Unit* target = nullptr);
    // Spell::CheckItems, Player::RemoveItemDependentAurasAndCasts: Devastate, Shield Wall and Spell Reflection without a
    // shield, under Blade Wall
    bool IgnoresShield(Unit const* caster, SpellInfo const* spell);
    // one extra attack every 6 sec for a player, from any source: may one happen now (and it counts)?
    bool TakeExtraAttack(Unit const* unit);
    bool ExtraAttackReady(Unit const* unit);
    // Unit::ModSpellDuration, a harmful aura on a player: Shrug It Off; crowd control never shortened below 25% of
    // `original` (its duration before any reduction)
    void ModHarmfulDuration(Unit const* target, SpellInfo const* spell, int32 original, int32& duration, bool crowdControl);
    // rage a unit keeps when it shapeshifts into a druid form (Stance Mastery, Tactical Mastery - as a warrior stance)
    uint32 RageKeptOnShift(Unit const* unit);

    // the game's class-wide talents (Impale, Spell Power, Fire Power, Spiritual Healing... - nikocraft_rework.cpp,
    // OPEN_TALENTS) reach the same kind of spell among your other classes' and Classless spells: does this spell
    // modifier (not matching by the game's rule) act on `spell`? Player::IsAffectedBySpellmod asks.
    // NikoCraft.Talents.OpenClassWide (npcbots.conf): LoadConfig reads it; the self test can switch it
    bool OpenTalentAffects(Player const* player, SpellInfo const* spell, SpellModifier const* mod);
    void LoadConfig();
    void LoadOpenTalents();     // the table of their ranks and the pets' spells (startup; or the first use)
    // an aura came off a unit (the tandem's companions)
    void OnAuraRemove(Unit* unit, Aura const* aura);
    void OnLogout(Player* player);
}

#endif
