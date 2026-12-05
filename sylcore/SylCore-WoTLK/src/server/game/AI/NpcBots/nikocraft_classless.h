/*
 * This file is part of the NikoCraft repack (SylCore + NPCBots).
 *
 * Classless - one class for everyone, the Adventurer (docs/CLASSLESS.md in the repack).
 *
 * A classless character learns from every class trainer, puts talent points into any tree, wears any armor and
 * weapon, and has mana, rage and energy at once. The Death Knight's trees, trainers and runes stay with Death
 * Knights (class 6 - what the Death Knight conversion turns an Adventurer into). Everything else that differs by
 * class follows the character's class as stored: the Adventurer is the Warrior class renamed by the client patch.
 *
 * Who is classless: every player character while NikoCraft.Classless.Enable is on, except the accounts in
 * NikoCraft.Classless.ExcludeAccounts and headless sessions (the self test's character stays a warrior). Bots are
 * creatures and never classless.
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU Affero General Public License as published by the
 * Free Software Foundation; either version 3 of the License, or (at your
 * option) any later version.
 */

#ifndef NIKOCRAFT_CLASSLESS_H
#define NIKOCRAFT_CLASSLESS_H

#include "Define.h"
#include "Optional.h"
#include "SharedDefines.h"

class Player;
class Spell;
class SpellInfo;
class Unit;
class WorldObject;
struct SkillRaceClassInfoEntry;
enum ClassContext : uint8; // UnitDefines.h (no include guard)

namespace NikoCraftClassless
{
    // the Classless spells (tools/classless/classless.py makes them): what a new Adventurer starts with instead of
    // rank 1 of every class's spells - a class's spell line comes with the first spell of it learned (OnLearnSpell)
    enum : uint32
    {
        ARMLESS_STRIKE = 111001,
        ROCK_THROW = 111002,
        AUTO_THROW = 111003,    // hidden: the automatic ranged attack (the client switches to it out of melee range)
        AUTO_SHOT = 75,
        // encumbrance: debuffs whose stacks are the penalties, and the perks that lighten them
        ENCUMBERED = 111010,    // a stack: Arcane, Fire, Frost and Shadow spells 1% slower and 1% dearer
        CLANKING_ARMOR = 111011, // a stack: energy 1% slower, 2 stealth levels off
        UNDEATH = 111012,       // passive: immune to stuns, Holy damage taken 25% higher
        PERK_ARMORED_CASTING = 37,
        PERK_ARMORED_SNEAKING = 38,
    };

    // Auto Shot and the Auto Throw: automatic ranged attacks that go on while their caster moves or casts (the core
    // treated Auto Shot alone this way, by its id)
    inline bool IsAutoShot(uint32 spellId) { return spellId == AUTO_SHOT || spellId == AUTO_THROW; }
    // Rock Throw and the Auto Throw: thrown rocks - ranged attacks of the Thrown skill whatever is in the ranged slot
    // (no ammo, the rock's own Physical school). Needing no ranged weapon, the core took them for melee attacks: they
    // trained Unarmed or the weapon in hand, and hit by the level, not by a skill
    inline bool IsRock(uint32 spellId) { return spellId == ROCK_THROW || spellId == AUTO_THROW; }
    // the Classless attacks that give rage as a weapon's hit does (Unit::DealDamage) - while the character has rage (a
    // warrior's spell unlocks it): Armless Strike by the main hand's speed, the rocks by the ranged one (the game
    // gives rage for weapon swings alone)
    inline bool GivesRage(uint32 spellId) { return spellId == ARMLESS_STRIKE || IsRock(spellId); }

    // reads the NikoCraft.Classless.* settings (startup and .reload config); works out which skills are class-bound
    void LoadConfig();
    // once the game tables are loaded
    void OnStartup();
    // at startup, before the character cache: characters of the other classes become Adventurers (their class field becomes the Warrior's);
    // Death Knights stay. Returns how many changed
    uint32 ConvertCharacters();

    bool Enabled();
    bool Is(Player const* player);

    // the undead (as in the alpha): Forsaken and Death Knights - players and NPCBots alike - are of the undead
    // creature type (Unit::GetCreatureType) and have Undeath (no stun holds them, Holy hurts them more)
    bool Undead(Unit const* unit);
    // at login: a player learns Undeath (or loses it - a character that is no longer undead)
    void SyncUndeath(Player* player);

    // the classes a classless character counts as: every playable class but the Death Knight (for Death Knights,
    // every playable class); the character's own class mask otherwise
    uint32 ClassMask(Player const* player);
    // ClassMask for the skills that belong to classes (weapons, armor, class spell lines), the character's own
    // class mask for the rest (racials, languages, professions)
    uint32 SkillClassMask(Player const* player, uint32 skillId);
    // GetSkillRaceClassInfo with the classes a classless character counts as
    SkillRaceClassInfoEntry const* SkillInfo(Player const* player, uint32 skillId);
    // the class whose caster tables apply (base mana, mana regeneration from spirit, spell crit from intellect):
    // a mana class for a classless character, the character's class otherwise
    uint8 CasterClass(Player const* player);

    // a class trainer's gossip (its greeting and its "train me" option have class conditions): a classless character
    // counts as the trainer's class there - that class's mask while the trainer teaches it, 0 elsewhere (the
    // character's own class applies). A pet trainer or a stable master: the Hunter's
    uint32 TrainerGossipClassMask(Player const* player, WorldObject const* trainer);

    // a wand user (wand damage school, wand talents; no ranged attack power from stats): a classless character while
    // a wand is in its ranged slot, mages, priests and warlocks otherwise
    bool WandUser(Unit const* unit);

    // hooks (scripts/Custom/nikocraft_classless_script.cpp)
    Optional<bool> IsClass(Player const* player, Classes playerClass, ClassContext context);
    bool HasActivePowerType(Player const* player, Powers power);
    void TalentPoints(Player const* player, uint32& points);
    void OnLogin(Player* player);
    // a spell learned: the class spell lines it belongs to come with it (and their own spells - a class's hidden
    // passives among them), as a class's starting lines used to come at the start
    void OnLearnSpell(Player* player, uint32 spellId);
    // Player::LearnDefaultSkills (a new character, a spell reset): a classless character starts without its class's
    // spell lines (the Adventurer is the Warrior class: Arms, Fury, Protection) - a Death Knight keeps its own
    bool SkipsStartSkill(Player const* player, uint32 skillId);
    // Player::learnSkillRewardedSpells: a class line coming to a classless character brings its passives (a class's
    // hidden mechanics) but not its active spells - rank 1 of the class's basics is bought at its trainer
    bool SkipsLineSpell(Player const* player, uint32 skillId, SpellInfo const* spell);
    // WorldSession::HandleCastSpellOpcode: the Auto Throw the client casts for its automatic ranged attack becomes the
    // ranged weapon's own attack while one is equipped (Auto Shot, Shoot, Throw, the wand's Shoot)
    uint32 AutoRangedSpell(Player const* player, uint32 spellId);

    // the resources a classless character has unlocked - a bit per power (1 << POWER_MANA...): a spell of a class's
    // lines brings that class's resource (a warrior's rage, a rogue's energy, the others' mana; a druid's bear spells
    // rage, its cat spells energy, the rest mana). A locked one has no maximum (its bar hides) and no income.
    uint8 UnlockedPowers(Player const* player);

    // Encumbrance (docs/CLASSLESS.md): armor has weight - cloth 0, leather 1, mail 2, plate 3 a piece, a shield 2.
    // A classless character (not a Death Knight) pays for it: Arcane, Fire, Frost and Shadow spells 1% slower and 1%
    // dearer a point (Armored Casting takes an eighth off a rank), energy 1% slower and louder sneaking a point above
    // 8 - full leather - (Armored Sneaking, likewise), and no Stealth or Prowl in mail or plate before Armored Sneaking.
    uint32 ArmorWeight(Player const* player);
    bool WearsHeavyArmor(Player const* player);         // a mail or plate piece
    uint32 EncumbranceCastPct(Player const* player);    // the spells' penalty, percent
    uint32 EncumbranceSneakPct(Player const* player);   // the energy / sneaking penalty, percent
    bool StealthBlocked(Player const* player);
    // equipment or perks changed (and at the login): the debuffs' stacks, stealth it may no longer keep
    void UpdateEncumbrance(Player* player);
    // Unit::ModSpellCastTime: the spells' penalty on a classless character's cast
    void ModCastTime(Unit const* caster, SpellInfo const* spellInfo, Spell const* spell, int32& castTime);
    // a channel that ticks (Mind Flay, Arcane Missiles, Blizzard, Drain Life...) lasts longer by the same penalty and
    // ticks as much slower - the same ticks, the same harm, more time; time = the channel's duration, its aura's, or
    // the tick period, each after haste. Channels that don't tick (Mind Control) are left alone
    void StretchChannel(Unit const* caster, SpellInfo const* spellInfo, int32& time);
    // SpellInfo::CalcPowerCost: the Encumbered aura raises every Arcane / Fire / Frost / Shadow spell's cost (the
    // client shows it in the tooltips that way) - the share to take back off a spell armor doesn't weigh on: a
    // hunter's shots, stings and traps, abilities, what items cast
    float CostRelief(Unit const* caster, SpellInfo const* spellInfo, Spell const* spell, uint8 school);
    void OnAfterUpdateMaxPower(Player* player, Powers power, float& value);
    void OnLogout(Player* player);

    // the power the main bar shows for a classless character in a shapeshift form (FORM_NONE: no form)
    Powers DisplayPower(Player const* player, uint8 form);
    // talent points at a level: 0 below 10, then rising to NikoCraft.Classless.TalentPoints at the level cap
    uint32 TalentPointsAt(uint8 level);
}

#endif
