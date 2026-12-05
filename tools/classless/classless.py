"""
The Classless spells (docs/CLASSLESS.md): what a new Adventurer starts with instead of rank 1 of every class's spells -
plain attacks that need no class:

  - Armless Strike (111001): an instant strike with whatever you hold - or your fist - for weapon damage plus a bonus
    that grows with your level. No resource, 6 sec cooldown.
  - Rock Throw (111002): an instant thrown rock, 30 yards, physical damage growing with your level and 10% of your
    ranged attack power. No resource, 6 sec cooldown. It starts your auto attack - out of melee reach, that is:
  - Auto Throw (111003, hidden - not in the spell book): the automatic ranged attack, rocks thrown at the ranged
    attack speed, no ranged weapon needed. The client's "auto ranged combat" switches to it when the target is out of
    melee reach - it was Auto Shot's job, which needs a ranged weapon an Adventurer may not have; the client's own Auto
    Shot row loses the flag that made it the one (client_only_spells), and the server turns the Auto Throw into the
    ranged weapon's own attack while one is equipped (nikocraft_classless.cpp AutoRangedSpell).

One source for both sides: the server's SQL (spell_dbc, the AP bonus, the starting spells and action bar of the
Adventurer, the class trainers teaching rank 1 of each class's basics - a new Adventurer no longer starts with them)
and the client patch (tools/client-patch/build.py: the spells' rows in Spell.dbc, their icons - tools/classless/icons.py
- and the spell book's Classless tab).

Run:  python tools\\classless\\classless.py      (writes the SQL; build.py reads the rest from here)
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'talents'))
sys.path.insert(0, HERE)
import rework as rw  # noqa: E402  (the spell rows: tools/talents/rework.py's builder)
import icons  # noqa: E402

SQL_OUT = os.path.join(ROOT, 'sylcore', 'SylCore-WoTLK', 'data', 'sql', 'custom', 'db_world',
                       '2026_11_26_02_nikocraft_classless_spells.sql')

ARMLESS_STRIKE, ROCK_THROW, AUTO_THROW = 111001, 111002, 111003   # sylcore nikocraft_classless.h keeps the same ids
POWER_FOCUS, PUNCH_VIGOR = 2, 15                     # the punch: Vigor (the Focus power, sylcore nikocraft_vigor.h), nothing else
AUTO_SHOT = 75
ADVENTURER_MASK = 1                             # class 1 (the Warrior class, renamed)

# Spell.dbc fields the rework module has no name for
CAST_TIME, MAX_LEVEL, BASE_LEVEL, SPELL_LEVEL = 28, 37, 38, 39
POINTS_PER_LEVEL = 77                           # EffectRealPointsPerLevel[0] (a float)
GCD_CATEGORY, GCD = 205, 206
MANA_COST_PCT, PREVENTION, DMG_CLASS = 204, 214, 213
INSTANT, RANGE_30, PREVENT_PACIFY = 1, 4, 2
EFFECT_NORMALIZED_WEAPON_DAMAGE, TARGET_ENEMY = 121, 6
ATTR3_REQUIRES_MAIN_HAND_WEAPON = 0x400
ATTR4 = 8
ATTR1_INITIATE_COMBAT = 0x200                   # the client starts auto attack with the spell
ATTR2_AUTO_REPEAT = 0x20                        # an automatic ranged attack
ATTR4_NOT_IN_SPELLBOOK = 0x8000                 # known, but not shown in the spell book (Wow.exe skips it there)
ATTR4_AUTO_RANGED_COMBAT = 0x01000000           # the client's auto ranged attack (Wow.exe keeps the last one learned)

# the icons: SpellIcon rows of the client (its ids end at 4375) -> NikoCraft's texture, or the game's own when the
# textures can't be drawn here (no Pillow / numpy)
ICON_ARMLESS_STRIKE, ICON_ROCK_THROW, ICON_CLASSLESS = 4400, 4401, 4402
ICONS = {
    ICON_ARMLESS_STRIKE: ('NikoCraft_ArmlessStrike', 'INV_Gauntlets_04'),
    ICON_ROCK_THROW: ('NikoCraft_RockThrow', 'INV_Stone_04'),
    ICON_CLASSLESS: ('NikoCraft_Classless', 'INV_Misc_Map_01'),
}

# rank 1 of each class's basics: a class came with them, so no trainer taught them - an Adventurer starts without
# them now and learns them at a trainer (level 1, 10 copper), in the class trainers' first list. A spell of a class
# brings its spell line and the line's passives, never its other active spells (nikocraft_classless.cpp SkipsLineSpell);
# rank 2 needs rank 1 (the game's own trainer rule).
TRAINER_BASICS = {
    200001: (78, 2457),         # Warrior: Heroic Strike, Battle Stance
    200003: (635, 21084),       # Paladin: Holy Light, Seal of Righteousness
    200013: (2973, 75),         # Hunter: Raptor Strike, Auto Shot
    200015: (1752, 2098),       # Rogue: Sinister Strike, Eviscerate
    200011: (585, 2050),        # Priest: Smite, Lesser Heal
    200017: (403, 331),         # Shaman: Lightning Bolt, Healing Wave
    200007: (133, 168),         # Mage: Fireball, Frost Armor
    200009: (686, 687),         # Warlock: Shadow Bolt, Demon Skin
    200005: (5176, 5185),       # Druid: Wrath, Healing Touch
}
BASIC_COST, BASIC_LEVEL = 10, 1

# the Adventurer's first action bar (playercreateinfo_action): Attack, the Classless spells, then the race's own
# spells the game put on the warrior's stance bar - a new Adventurer has no stance, so it uses the main bar
ATTACK = 6603
RACIAL_ACTIONS = {1: [59752], 2: [20572], 3: [20594, 2481], 4: [58984], 5: [20577], 6: [20549], 7: [], 8: [2764, 26297],
                  10: [28730], 11: [28880]}


def armless_strike():
    s = rw.Spell(ARMLESS_STRIKE, 1752, 'Armless Strike', '',      # Sinister Strike (Rank 1): an instant weapon strike
                 'A plain strike anyone can throw - armed or bare-handed - dealing your weapon damage plus $s1. No cooldown: it '
                 'costs Vigor. Three melee abilities landed one after another make a finisher.', '')
    # Vigor combos: no cooldown - not even the global one (it attacks between your abilities); it costs Vigor (the Focus
    # power), which alone limits it
    s.set(rw.POWER, POWER_FOCUS).set(rw.COST, PUNCH_VIGOR).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)
    s.set(GCD_CATEGORY, 0).set(GCD, 0)
    s.set(rw.ITEM_CLASS, -1).set(rw.ITEM_SUBCLASS, 0).set(rw.ITEM_INVTYPES, 0)   # with any weapon, or none:
    s.set(rw.ATTR3, s.row[rw.ATTR3] & ~ATTR3_REQUIRES_MAIN_HAND_WEAPON)          # bare-handed too
    s.set(rw.FAMILY, 0).flags((0, 0, 0))                         # no class's talents touch it
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 80).set(PREVENTION, PREVENT_PACIFY)
    s.set(rw.ICON, ICON_ARMLESS_STRIKE).set(rw.ACTIVE_ICON, 0)
    s.effect(0, EFFECT_NORMALIZED_WEAPON_DAMAGE, value=3, target=TARGET_ENEMY)   # +3, and +1 a level
    s.set(POINTS_PER_LEVEL, 1.0)
    s.no_effect(1).no_effect(2)                                  # no combo point
    return s


def rock_throw():
    s = rw.Spell(ROCK_THROW, 4164, 'Rock Throw', '',               # Throw Rock (a creature's): a thrown rock missile
                 'Hurl a rock at an enemy up to 30 yards away, dealing $s1 Physical damage.', '')
    s.set(CAST_TIME, INSTANT).set(rw.RANGE, RANGE_30)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 6000).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)
    s.set(GCD_CATEGORY, 133).set(GCD, 1500)
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 80).set(PREVENTION, PREVENT_PACIFY)
    s.set(rw.ICON, ICON_ROCK_THROW).set(rw.ACTIVE_ICON, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.effect(0, rw.EFFECT_SCHOOL_DAMAGE, value=8, dice=4, target=TARGET_ENEMY)   # 5 to 8, and +1.2 a level
    s.set(POINTS_PER_LEVEL, 1.2)
    s.no_effect(1).no_effect(2)
    s.set(rw.ATTR1, s.row[rw.ATTR1] | ATTR1_INITIATE_COMBAT)      # and auto attack goes on: the Auto Throw out of reach
    return s


def auto_throw():
    s = rw.Spell(AUTO_THROW, 4164, 'Auto Throw', '',
                 'Throw rocks at your target while it is out of melee reach - a classless character\'s automatic ranged '
                 'attack, no ranged weapon needed.', '')
    s.set(CAST_TIME, INSTANT).set(rw.RANGE, RANGE_30)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)
    s.set(GCD_CATEGORY, 0).set(GCD, 0)                            # like Auto Shot: no global cooldown
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 80).set(PREVENTION, PREVENT_PACIFY)
    s.set(rw.ICON, ICON_ROCK_THROW).set(rw.ACTIVE_ICON, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.ATTR2, s.row[rw.ATTR2] | ATTR2_AUTO_REPEAT)
    s.set(ATTR4, s.row[ATTR4] | ATTR4_AUTO_RANGED_COMBAT | ATTR4_NOT_IN_SPELLBOOK)
    s.effect(0, rw.EFFECT_SCHOOL_DAMAGE, value=4, dice=3, target=TARGET_ENEMY)   # 2 to 4, and +0.6 a level
    s.set(POINTS_PER_LEVEL, 0.6)
    s.no_effect(1).no_effect(2)
    return s


# ---- encumbrance (docs/CLASSLESS.md): debuffs whose stacks are the armor's penalties (sylcore nikocraft_classless.cpp
# works the stacks out: each point of armor weight, less what the Armored Casting / Armored Sneaking perks take off).
# The 3.3.5 client shows an aura's numbers from the table, never what is on it - so the tooltip speaks of a stack, and
# the icon's number is the percent.
ENCUMBERED, CLANKING_ARMOR = 111010, 111011
ICON_PLATE_CHEST, ICON_PLATE_BOOTS = 444, 1612       # INV_Chest_Plate01, INV_Boots_Plate_03
AURA_DUMMY, AURA_MOD_STEALTH_LEVEL, AURA_POWER_COST_SCHOOL_PCT, AURA_POWER_REGEN_PCT = 4, 17, 72, 110
SLOWED_SCHOOLS = 4 | 16 | 32 | 64                    # Fire, Frost, Shadow, Arcane (Holy and Nature are spared)
POWER_ENERGY = 3
DURATION_FOREVER, STACKS = 21, 100
ATTR0_CANT_CANCEL = 0x80000000
STEALTH_SCRIPTS = (1784, -5215, -1856)               # Stealth; Prowl and Vanish, every rank
SPELL_ATTR0_CU_NEGATIVE = 0x7000                     # spell_custom_attr: a debuff


def armor_debuff(spell_id, name, text, icon):
    s = rw.Spell(spell_id, rw.BUFF_BASE, name, '', text, text)
    s.set(rw.ICON, icon).set(rw.ACTIVE_ICON, 0).set(rw.DISPEL, 0).set(rw.MECHANIC, 0)
    s.set(rw.DURATION, DURATION_FOREVER).set(rw.STACK, STACKS)
    s.set(rw.PROC_FLAGS, 0).set(rw.PROC_CHANCE, 101).set(rw.PROC_CHARGES, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.ATTR0, ATTR0_CANT_CANCEL).set(rw.ATTR1, 0).set(rw.ATTR2, 0).set(rw.ATTR3, 0)
    for field in (rw.CATEGORY, ATTR4, ATTR4 + 1, ATTR4 + 2, ATTR4 + 3):      # no cooldown category, AttributesEx4-7
        s.set(field, 0)
    for k in range(3):
        s.no_effect(k)
    return s


def encumbered():
    s = armor_debuff(ENCUMBERED, 'Encumbered', 'Your armor weighs on your spellcasting: each stack makes your Arcane, '
                     'Fire, Frost and Shadow spells take 1% longer to cast and cost 1% more mana.', ICON_PLATE_CHEST)
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_POWER_COST_SCHOOL_PCT, value=1, misc=SLOWED_SCHOOLS)
    s.effect(1, rw.EFFECT_APPLY_AURA, AURA_DUMMY, value=1)          # the cast time: the server reads the stacks
    return s


def clanking_armor():
    s = armor_debuff(CLANKING_ARMOR, 'Clanking Armor', 'Your armor gives you away: each stack makes your energy come '
                     'back 1% slower and makes you easier to spot while sneaking.', ICON_PLATE_BOOTS)
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_POWER_REGEN_PCT, value=-1, misc=POWER_ENERGY)
    s.effect(1, rw.EFFECT_APPLY_AURA, AURA_MOD_STEALTH_LEVEL, value=-2)
    return s


# ---- Undeath (as in the alpha): Forsaken and Death Knights are undead - their creature type is
# (sylcore Unit::GetCreatureType), and this passive: no stun holds them, Holy hurts them 25% more. Players learn it at
# login, NPCBots get it with their racials (nikocraft_classless.cpp Undead / SyncUndeath, bot_ai.cpp)
UNDEATH = 111012
WILL_OF_THE_FORSAKEN = 7744                          # its icon
AURA_STATE_IMMUNITY, AURA_MECHANIC_IMMUNITY, AURA_DAMAGE_PCT_TAKEN = 38, 77, 87
AURA_MOD_STUN, MECHANIC_STUN, SCHOOL_HOLY = 12, 12, 2
UNDEATH_HOLY_PCT = 25


def undeath():
    s = rw.Spell(UNDEATH, rw.PASSIVE_BASE, 'Undeath', '', 'You are undead. No stun can hold you, but Holy damage hurts '
                 'you $s3% more. Spells made for the undead work on you, and those made only for the living don\'t.', '')
    s.set(rw.ICON, rw.icon_of(WILL_OF_THE_FORSAKEN)).set(rw.ACTIVE_ICON, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.ATTR0, s.row[rw.ATTR0] & ~rw.ATTR0_HIDDEN)    # in the spell book, as a racial's passive is
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_MECHANIC_IMMUNITY, 0, misc=MECHANIC_STUN, dice=0)     # stuns by their mechanic
    s.effect(1, rw.EFFECT_APPLY_AURA, AURA_STATE_IMMUNITY, 0, misc=AURA_MOD_STUN, dice=0)       # ... and every stun aura
    s.effect(2, rw.EFFECT_APPLY_AURA, AURA_DAMAGE_PCT_TAKEN, UNDEATH_HOLY_PCT, misc=SCHOOL_HOLY)
    return s


# ---- Summon Sentient Chest: a reagent bank on demand. Every character knows it (the server
# teaches it at login: sylcore scripts/Custom/nikocraft_bank_script.cpp, which summons the chest - creature 930020,
# mod-reagent-bank-account's script - in front of you; a second cast moves it to you). Instant, no cooldown, off the
# global cooldown. Its look: the Mechanical Squirrel's summoning sparkle; its icon: a chest (INV_Box_01).
SUMMON_SENTIENT_CHEST = 111013
SENTIENT_CHEST_NPC = 930020                          # sylcore data/sql/custom/db_world/2026_11_27_03_nikocraft_reagent_chest.sql
SENTIENT_CHEST_MINUTES = 3
MECHANICAL_SQUIRREL = 4055                           # an instant summon with a sparkle
ICON_BOX = 2492                                      # Interface\Icons\INV_Box_01
EFFECT_DUMMY = 3


def summon_sentient_chest():
    s = rw.Spell(SUMMON_SENTIENT_CHEST, MECHANICAL_SQUIRREL, 'Summon Sentient Chest', '',
                 'Calls your Sentient Chest - your reagent bank - to stand in front of you for %d minutes. Calling it again '
                 'brings it to you.' % SENTIENT_CHEST_MINUTES, '')
    s.set(CAST_TIME, INSTANT).set(rw.DURATION, 0)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)
    s.set(GCD_CATEGORY, 0).set(GCD, 0)                            # no cooldown at all, not even the global one
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.ICON, ICON_BOX).set(rw.ACTIVE_ICON, 0)
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    s.effect(0, EFFECT_DUMMY, dice=0, target=rw.TARGET_CASTER)    # the server summons the chest
    return s.no_effect(1).no_effect(2)


# ---- Tumble: the dodge every character has for the telegraphs (docs/TELEGRAPHS.md) - a quick roll
# about 8 yards the way you are moving (back if you stand still) and 0.6 sec in which nothing can hurt you; a telegraphed
# attack that lands meanwhile is dodged. 5 sec cooldown, off the global cooldown, no cost. The server rolls you and
# teaches it at login (sylcore scripts/Custom/nikocraft_telegraph_script.cpp, nikocraft_telegraph.cpp Tumble).
# Its look: Disengage's.
TUMBLE = 111014
TUMBLE_COOLDOWN = 5000
DISENGAGE = 781
SPELL_VISUAL = 131                                   # SpellVisual[0]
DURATION_600MS = 583
AURA_DAMAGE_IMMUNITY, SCHOOL_MASK_ALL = 40, 127


def tumble():
    s = rw.Spell(TUMBLE, MECHANICAL_SQUIRREL, 'Tumble', '',
                 'Tumble out of harm\'s way: a quick roll the way you are moving - backward if you stand still - and for a '
                 'moment nothing can hurt you. A telegraphed attack that lands while you tumble is dodged.',
                 'Tumbling: nothing can hurt you.')
    s.set(CAST_TIME, INSTANT).set(rw.DURATION, DURATION_600MS)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, TUMBLE_COOLDOWN).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)
    s.set(GCD_CATEGORY, 0).set(GCD, 0)                            # off the global cooldown: a reflex
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.ICON, rw.icon_of(DISENGAGE)).set(rw.ACTIVE_ICON, 0).set(SPELL_VISUAL, rw.spell_table()[0][DISENGAGE][SPELL_VISUAL])
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    s.effect(0, EFFECT_DUMMY, dice=0, target=rw.TARGET_CASTER)    # the roll: the server
    s.effect(1, rw.EFFECT_APPLY_AURA, AURA_DAMAGE_IMMUNITY, 0, misc=SCHOOL_MASK_ALL, dice=0, target=rw.TARGET_CASTER)
    return s.no_effect(2)


# ---- Scale to Me: one switch that scales everything to you - creatures, quests, dungeons, raids,
# world bosses, loot and gold (docs/SCALING.md). Every character knows it (the server teaches it at login: sylcore
# scripts/Custom/nikocraft_scale_script.cpp); cast it to turn it on - its buff shows while it's on; cast it again, or cancel
# the buff, to turn it off. Out of combat only, no cooldown. Its icon: Power Infusion's.
SCALE_TO_ME = 111200
POWER_INFUSION = 10060
ATTR0_NOT_IN_COMBAT = 0x10000000                     # can't be cast in combat


def scale_to_me():
    s = rw.Spell(SCALE_TO_ME, MECHANICAL_SQUIRREL, 'Scale to Me', '',
                 'While it\'s on, everything meets you at your level: creatures, quests, dungeons, raids, world bosses, loot '
                 'and gold. Cast it again to turn it off.', 'Everything meets you at your level.')
    s.set(CAST_TIME, INSTANT).set(rw.DURATION, rw.DURATION_FOREVER)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)
    s.set(GCD_CATEGORY, 0).set(GCD, 0)                            # no cooldown at all, not even the global one
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.ICON, rw.icon_of(POWER_INFUSION)).set(rw.ACTIVE_ICON, 0)
    s.set(rw.ATTR0, ATTR0_NOT_IN_COMBAT)
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_DUMMY, 0, dice=0, target=rw.TARGET_CASTER)    # the switch: the server reads it
    return s.no_effect(1).no_effect(2)


# ---- Sprint and Vigor (docs/VIGOR.md): hold Shift to sprint on the Vigor bar (the Focus power).
# The server keeps these on and sets their amounts from its settings (sylcore nikocraft_vigor.cpp): Sprinting while you
# sprint (faster; louder - enemies notice you from further away), Winded when Vigor runs dry (and on a creature that
# chased you a long way), Running Lunge when you sprint into an attack out of reach (a charge in; the first hit harder).
SPRINTING, WINDED, RUNNING_LUNGE = 111140, 111141, 111142
SPRINT, SLOW, CHARGE = 2983, 31589, 100              # their icons (and the lunge's charge: Charge's own)
AURA_MOD_INCREASE_SPEED, AURA_MOD_DECREASE_SPEED, AURA_MOD_DETECTED_RANGE = 31, 33, 91
EFFECT_CHARGE = 96
SPRINT_PCT, LOUD_YARDS, WINDED_PCT, LUNGE_PCT = 200, 10, 20, 30      # (the server's settings decide: NikoCraft.Vigor.*)
RANGE_25 = 34
STANCES_NOT = 13
ATTR0_IS_ABILITY, ATTR0_DO_NOT_SHEATH = 0x10, 0x40000


def vigor_aura(spell_id, name, text, icon):
    s = armor_debuff(spell_id, name, text, icon)
    return s.set(rw.STACK, 0)


def sprinting():
    s = vigor_aura(SPRINTING, 'Sprinting', 'Running flat out: faster, and louder - enemies notice you from further away. '
                   'It spends Vigor.', rw.icon_of(SPRINT))
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_MOD_INCREASE_SPEED, value=SPRINT_PCT)
    s.effect(1, rw.EFFECT_APPLY_AURA, AURA_MOD_DETECTED_RANGE, value=LOUD_YARDS)
    return s


def winded():
    s = vigor_aura(WINDED, 'Winded', 'Out of breath: slower, and no sprinting until a quarter of the Vigor is back.',
                   rw.icon_of(SLOW))
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_MOD_DECREASE_SPEED, value=-WINDED_PCT)
    return s


def running_lunge():
    s = rw.Spell(RUNNING_LUNGE, CHARGE, 'Running Lunge', '',
                 'Sprinting into an attack on an enemy out of reach: you charge in, and your first hit lands $s2% harder.',
                 'Your next hit lands $s2% harder.')
    s.set(CAST_TIME, INSTANT).set(rw.DURATION, rw.DURATION_5S).set(rw.RANGE, RANGE_25)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0).set(GCD_CATEGORY, 0).set(GCD, 0)
    s.set(rw.STANCES, 0).set(STANCES_NOT, 0)
    s.set(rw.ATTR0, ATTR0_IS_ABILITY | ATTR0_DO_NOT_SHEATH).set(rw.ATTR1, 0).set(rw.ATTR2, 0).set(rw.ATTR3, 0)
    for field in (ATTR4, ATTR4 + 1, ATTR4 + 2, ATTR4 + 3):
        s.set(field, 0)
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    s.effect(0, EFFECT_CHARGE, dice=0, target=rw.TARGET_ENEMY)
    s.effect(1, rw.EFFECT_APPLY_AURA, rw.AURA_DAMAGE_DONE_PCT, value=LUNGE_PCT, misc=rw.SCHOOL_PHYSICAL, target=rw.TARGET_CASTER)
    return s.no_effect(2)


# ---- Vigor combos (docs/VIGOR.md): melee abilities landed one after another chain - the Combo buff
# counts them, the third is a finisher (sylcore nikocraft_combos.cpp): Knocked Down, and by the main hand Deep Cut (a
# dagger's bleed), Sweeping Blow (a two-hander's: the others in front), Flurry Strike (bare hands, a fist weapon: two more).
# The server casts these with its own amounts (a share of the finisher's hit).
COMBO, DEEP_CUT, KNOCKED_DOWN, SWEEPING_BLOW, FLURRY_STRIKE = 111143, 111144, 111145, 111146, 111147
REND, BASH, CLEAVE, SINISTER_STRIKE, SLICE_AND_DICE = 772, 5211, 845, 1752, 5171
AURA_PERIODIC_DAMAGE, AURA_MOD_STUN = 3, 12
MECHANIC_BLEED, MECHANIC_STUN_ = 15, 12
DURATION_1S, DURATION_3S, RANGE_MELEE = 36, 27, 2
COMBO_STACKS = 2


def combo_spell(spell_id, base, name, desc, aura_desc=''):
    """A spell the server casts for a finisher: no cost, no cooldown, no stance, no class's talents."""
    s = rw.Spell(spell_id, base, name, '', desc, aura_desc)
    s.set(CAST_TIME, INSTANT).set(rw.RANGE, RANGE_MELEE)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0).set(GCD_CATEGORY, 0).set(GCD, 0)
    s.set(rw.STANCES, 0).set(STANCES_NOT, 0)
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    return s


def combo_buff():
    s = vigor_aura(COMBO, 'Combo', 'Melee abilities landed one after another: the third is a finisher.',
                   rw.icon_of(SLICE_AND_DICE))
    s.set(rw.DURATION, DURATION_3S).set(rw.STACK, COMBO_STACKS)
    s.set(rw.ATTR0, 0)                                           # (it can be cancelled: that drops the chain)
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_DUMMY, value=1)
    return s


def deep_cut():
    s = combo_spell(DEEP_CUT, REND, 'Deep Cut', 'A dagger finisher\'s bleed.', 'Bleeding $s1 damage every second.')
    s.set(rw.DURATION, rw.DURATION_6S).set(rw.MECHANIC, MECHANIC_BLEED)
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_PERIODIC_DAMAGE, value=1, target=rw.TARGET_ENEMY)
    s.set(rw.PERIOD, 1000).set(rw.EFF_MECHANIC, MECHANIC_BLEED)
    return s.no_effect(1).no_effect(2)


def knocked_down():
    s = combo_spell(KNOCKED_DOWN, BASH, 'Knocked Down', 'A finisher knocks the enemy down.', 'Knocked down.')
    s.set(rw.DURATION, DURATION_1S).set(rw.MECHANIC, MECHANIC_STUN_)
    s.effect(0, rw.EFFECT_APPLY_AURA, AURA_MOD_STUN, value=0, dice=0, target=rw.TARGET_ENEMY)
    return s.no_effect(1).no_effect(2)


def sweeping_blow():
    s = combo_spell(SWEEPING_BLOW, CLEAVE, 'Sweeping Blow', 'A two-handed finisher sweeps the others in front of you.')
    s.effect(0, rw.EFFECT_SCHOOL_DAMAGE, value=1, target=rw.TARGET_ENEMY)
    return s.no_effect(1).no_effect(2)


def flurry_strike():
    s = combo_spell(FLURRY_STRIKE, SINISTER_STRIKE, 'Flurry Strike', 'A bare-handed or fist weapon finisher strikes twice more.')
    s.set(rw.ICON, rw.icon_of(13877))                            # Blade Flurry's
    s.effect(0, rw.EFFECT_SCHOOL_DAMAGE, value=1, target=rw.TARGET_ENEMY)
    return s.no_effect(1).no_effect(2)


# ---- the Hearthstone without its cooldown: its spell's 30 min category cooldown (category 1176,
# shared with the Ethereal Portal) gone - on the server and in the client's Spell.dbc (the client keeps its own cooldown
# from it: a hearthstone the server allowed stayed greyed out). Its 10 sec cast stays.
HEARTHSTONE = 8690


def hearthstone():
    s = rw.Spell(HEARTHSTONE, HEARTHSTONE)
    return s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0)


def starting_spells():
    """What a new Adventurer knows from the start."""
    return [armless_strike(), rock_throw(), auto_throw()]


def spells():
    return starting_spells() + [encumbered(), clanking_armor(), undeath(), summon_sentient_chest(), tumble(), scale_to_me(),
                                sprinting(), winded(), running_lunge(), combo_buff(), deep_cut(), knocked_down(), sweeping_blow(),
                                flurry_strike(), hearthstone()]


def spell_ids():
    """The Classless spells the spell book shows (its Classless tab) - the Auto Throw is hidden."""
    return [ARMLESS_STRIKE, ROCK_THROW, SUMMON_SENTIENT_CHEST, TUMBLE, SCALE_TO_ME]


def client_only_spells():
    """Rows only the client gets: Auto Shot without the auto ranged flag - the client's automatic ranged attack is the
    Auto Throw for every character (the server makes it Auto Shot while a bow, gun or crossbow is equipped)."""
    s = rw.Spell(AUTO_SHOT, AUTO_SHOT)
    s.set(ATTR4, s.row[ATTR4] & ~ATTR4_AUTO_RANGED_COMBAT)
    return [s]


# ---- the client patch ---------------------------------------------------------------------------------------------
def client_spells():
    """id -> (row, strings) for the client's Spell.dbc."""
    return {s.id: (s.row, s.strings) for s in spells() + client_only_spells()}


def icon_textures(read_client_file):
    """{archive path: BLP bytes} - NikoCraft's icons; {} when they can't be drawn here."""
    return icons.textures(read_client_file)


def icon_edits(drawn):
    """SpellIcon.dbc edits for build.py: the rows point at NikoCraft's textures (drawn) or the game's own."""
    edits = []
    for icon_id, (ours, games) in ICONS.items():
        edits += [('put', [icon_id, 0]), ('str', icon_id, 1, 'Interface\\Icons\\' + (ours if drawn else games))]
    return edits


# ---- the server ---------------------------------------------------------------------------------------------------
def server_sql():
    rows = spells()
    out = ['-- NikoCraft classless: the Classless spells (docs/CLASSLESS.md) - generated by tools/classless/classless.py, do not edit',
           '-- by hand. A new Adventurer starts with them instead of rank 1 of every class\'s spells; the class trainers teach those.', '']
    out.append('DELETE FROM `spell_dbc` WHERE `ID` IN (%s);' % ','.join(str(s.id) for s in rows))
    out.append('INSERT INTO `spell_dbc` VALUES')
    out.append(',\n'.join('(' + ','.join(rw._sql_value(f, v, s.strings) for f, v in enumerate(s.row)) + ')' for s in rows) + ';')
    out.append('')
    out.append('-- Rock Throw and the Auto Throw: 10% of the ranged attack power on top (the Thrown skill is theirs: the core)')
    out.append('DELETE FROM `spell_bonus_data` WHERE `entry` IN (%d, %d);' % (ROCK_THROW, AUTO_THROW))
    out.append("INSERT INTO `spell_bonus_data` (`entry`, `direct_bonus`, `dot_bonus`, `ap_bonus`, `ap_dot_bonus`, `comments`) "
               "VALUES (%d, 0, 0, 0.1, 0, 'NikoCraft - Rock Throw'), (%d, 0, 0, 0.1, 0, 'NikoCraft - Auto Throw');" % (ROCK_THROW, AUTO_THROW))
    out.append('')
    out.append('-- a new Adventurer (class 1, every race) knows them (PlayerStart.CustomSpells is on)')
    start = starting_spells()
    out.append('DELETE FROM `playercreateinfo_spell_custom` WHERE `Spell` IN (%s);' % ', '.join(str(s.id) for s in start))
    out.append('INSERT INTO `playercreateinfo_spell_custom` (`racemask`, `classmask`, `Spell`, `Note`) VALUES ' + ', '.join(
        "(0, %d, %d, 'NikoCraft: %s (Classless)')" % (ADVENTURER_MASK, s.id, s.strings[rw.NAME]) for s in start) + ';')
    out.append('')
    out.append('-- encumbrance: the armor debuffs are debuffs; Stealth, Prowl and Vanish ask first (not in mail or plate before a')
    out.append('-- rank of Armored Sneaking)')
    out.append('DELETE FROM `spell_custom_attr` WHERE `spell_id` IN (%d, %d);' % (ENCUMBERED, CLANKING_ARMOR))
    out.append('INSERT INTO `spell_custom_attr` (`spell_id`, `attributes`) VALUES (%d, %d), (%d, %d);' % (
        ENCUMBERED, SPELL_ATTR0_CU_NEGATIVE, CLANKING_ARMOR, SPELL_ATTR0_CU_NEGATIVE))
    out.append("DELETE FROM `spell_script_names` WHERE `ScriptName` = 'spell_nikocraft_armored_stealth';")
    out.append('INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES ' + ', '.join(
        "(%d, 'spell_nikocraft_armored_stealth')" % sid for sid in STEALTH_SCRIPTS) + ';')
    out.append('')
    out.append('-- Scale to Me: cast again it turns itself off (sylcore scripts/Custom/nikocraft_scale_script.cpp)')
    out.append("DELETE FROM `spell_script_names` WHERE `ScriptName` = 'spell_nikocraft_scale_to_me';")
    out.append("INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES (%d, 'spell_nikocraft_scale_to_me');" % SCALE_TO_ME)
    out.append('')
    out.append('-- ... and has them on its main bar (buttons 0-4: Attack, the Classless spells, its race\'s spells); on the')
    out.append('-- Battle Stance bar Armless Strike replaces Heroic Strike')
    races = sorted(RACIAL_ACTIONS)
    out.append('DELETE FROM `playercreateinfo_action` WHERE `class` = 1 AND `button` BETWEEN 0 AND 4;')
    values = []
    for race in races:
        for button, action in enumerate([ATTACK, ARMLESS_STRIKE, ROCK_THROW] + RACIAL_ACTIONS[race]):
            values.append('(%d, 1, %d, %d, 0)' % (race, button, action))
    out.append('INSERT INTO `playercreateinfo_action` (`race`, `class`, `button`, `action`, `type`) VALUES\n' + ',\n'.join(values) + ';')
    out.append('UPDATE `playercreateinfo_action` SET `action` = %d WHERE `class` = 1 AND `button` = 73 AND `action` = 78;' % ARMLESS_STRIKE)
    out.append('')
    out.append('-- no Battle Stance cast on a new Adventurer at its first login (a warrior trainer teaches it now)')
    out.append('DELETE FROM `playercreateinfo_cast_spell` WHERE `classMask` = 1 AND `spell` = 2457;')
    out.append('')
    out.append('-- the class trainers teach rank 1 of their class\'s basics (a class used to come with them)')
    pairs = [(lst, spell) for lst, basics in sorted(TRAINER_BASICS.items()) for spell in basics]
    out.append('DELETE FROM `npc_trainer` WHERE (`ID`, `SpellID`) IN (%s);' % ', '.join('(%d, %d)' % p for p in pairs))
    out.append('INSERT INTO `npc_trainer` (`ID`, `SpellID`, `MoneyCost`, `ReqSkillLine`, `ReqSkillRank`, `ReqLevel`, `ReqSpell`) VALUES\n' +
               ',\n'.join('(%d, %d, %d, 0, 0, %d, 0)' % (lst, spell, BASIC_COST, BASIC_LEVEL) for lst, spell in pairs) + ';')
    return '\n'.join(out) + '\n'


def main():
    sql = server_sql()
    os.makedirs(os.path.dirname(SQL_OUT), exist_ok=True)
    with open(SQL_OUT, 'w', encoding='utf8', newline='\n') as f:
        f.write(sql)
    print('Classless: %d spells -> %s' % (len(spells()), SQL_OUT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
