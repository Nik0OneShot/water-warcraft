"""
NikoCraft's talent rework (docs/TALENT_REWORK.md): the spells and talents it adds or changes - one source for both
sides.

- The server: `python tools\\talents\\rework.py` writes the SQL (spell_dbc, talent_dbc and spell_threat rows) to the
  sylcore custom updates (data/sql/custom/db_world). The worldserver applies it at startup and again whenever the file
  changes (Updates.Redundancy). The spells' effects that the game doesn't do by itself live in
  game/AI/NpcBots/nikocraft_rework.cpp; its spell ids are the ones below.
- The client: tools/client-patch/build.py calls client_spells() / client_talents() and puts the same rows in its copy
  of Spell.dbc and Talent.dbc (the talent window and the tooltips), and client_only_spells() - rows only the client
  gets (a requirement it checks itself that the server checks its own way).

A spell is a copy of a spell of the game (its row in the client's Spell.dbc) with changes: its id, name, rank,
texts and effects. Ids 110000 - 110999 are the rework's own.
"""
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DBC_DIR = os.path.join(ROOT, 'repack', 'data', 'dbc')
SQL_OUT = os.path.join(ROOT, 'sylcore', 'SylCore-WoTLK', 'data', 'sql', 'custom', 'db_world',
                       '2026_11_26_01_nikocraft_talent_rework.sql')

SPELL_FIELDS = 234
FLOATS = {47, 77, 78, 79, 101, 102, 103, 119, 120, 121, 216, 217, 218, 229, 230, 231}
# the spell_dbc columns that are unsigned (the rest signed): the SQL writes each the way its column takes it
UNSIGNED = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
            34, 35, 36, 37, 38, 39, 40, 42, 43, 44, 45, 46, 48, 49, 50, 51, 71, 72, 73, 83, 84, 85, 86, 87, 88, 89, 90, 91, 92,
            93, 94, 95, 96, 97, 98, 99, 100, 104, 105, 106, 107, 108, 109, 116, 117, 118, 122, 123, 124, 125, 126, 127, 128, 129,
            130, 131, 132, 133, 134, 135, 152, 169, 186, 203, 204, 205, 206, 207, 208, 209, 210, 211, 212, 213, 214, 215, 219, 220,
            221, 222, 223, 225, 226, 227, 232, 233}
NAME, RANK, DESC, AURA_DESC = 136, 153, 170, 187           # enUS strings (16 locales and a flags field each)
STRING_BLOCKS = (NAME, RANK, DESC, AURA_DESC)
STRING_FIELDS = {b + k for b in STRING_BLOCKS for k in range(16)}

# Spell.dbc fields
CATEGORY, DISPEL, MECHANIC, ATTR0, ATTR1, ATTR2, ATTR3 = 1, 2, 3, 4, 5, 6, 7
STANCES = 12
RECOVERY, CATEGORY_RECOVERY = 29, 30
PROC_FLAGS, PROC_CHANCE, PROC_CHARGES = 34, 35, 36
DURATION, POWER, COST, RANGE, STACK = 40, 41, 42, 46, 49
ITEM_CLASS, ITEM_SUBCLASS, ITEM_INVTYPES = 68, 69, 70
EFFECT, DIE, BP, EFF_MECHANIC, TARGET_A, TARGET_B, RADIUS, AURA, PERIOD = 71, 74, 80, 83, 86, 89, 92, 95, 98
MISC, MISC_B, TRIGGER = 110, 113, 116
# EffectSpellClassMask: three words for each effect - 122-124 effect 0, 125-127 effect 1, 128-130 effect 2 (the game's
# own rows are laid out so: Elemental Weapons' effect 0 is 0, 0x100000, 0 in 122-124). Until 2026-12-02 the rework
# wrote word 0 of the three effects at 122-124, word 1 at 125-127, word 2 at 128-130: a spell modifier on effect 1 or 2,
# or with a word 1 or 2 mask, reached the wrong spells or none (Bitter Frost, Quickened Storm, Quick Hands' Mutilate,
# Bedrock's Earth Shock threat...), and clearing an effect cleared parts of the others' masks (the talent check found it)
MASK = 122


def mask_field(k, word):
    return MASK + 3 * k + word
ICON, ACTIVE_ICON = 133, 134
FAMILY, FAMILY_FLAGS = 208, 209

# values
ATTR0_PASSIVE, ATTR0_HIDDEN = 0x40, 0x80
ATTR3_REQUIRES_OFF_HAND = 0x01000000
ATTR3_IGNORE_CASTER_MODIFIERS = 0x20000000
EFFECT_SCHOOL_DAMAGE, EFFECT_APPLY_AURA, EFFECT_EXTRA_ATTACKS = 2, 6, 19
EFFECT_WEAPON_PERCENT, EFFECT_LEARN_SPELL, EFFECT_DISPEL = 31, 36, 38
AURA_DUMMY, AURA_THREAT, AURA_REFLECT, AURA_PARRY = 4, 10, 28, 47
AURA_DAMAGE_DONE_PCT, AURA_FLAT_MOD, AURA_PCT_MOD = 79, 107, 108
AURA_RAGE_FROM_DAMAGE, AURA_MECHANIC_DURATION = 213, 232
AURA_IGNORE_SHAPESHIFT, AURA_ARMOR_PENETRATION_PCT = 275, 280
SPELLMOD_DAMAGE, SPELLMOD_CRIT_CHANCE, SPELLMOD_COST = 0, 7, 14
MECHANIC_DISARM = 3
TARGET_CASTER, TARGET_ENEMY = 1, 6
DURATION_10S, DURATION_5S, DURATION_6S, DURATION_FOREVER = 1, 28, 32, 21
ITEM_CLASS_WEAPON, MELEE_WEAPONS = 2, 0x2a5f3
SCHOOL_PHYSICAL, SCHOOL_ALL = 1, 127

# warrior abilities (SpellFamilyFlags words 0, 1, 2)
CHARGE = (0x1, 0, 0)
INTERCEPT = (0x40000000, 0, 0)
PUMMEL = (0x8, 0, 0)
RED_MIST_STRIKES = (0x200000, 0x400 | 0x4, 0)                    # Slam; Bloodthirst, Whirlwind
SHIELD_SLAM_FLAGS = (0, 0x200, 0)
COUNTERWEIGHT_STRIKES = (0x400, 0x200 | 0x40, 0)                 # Revenge; Shield Slam (Twin Slam), Devastate
VICTORY_RUSH_FLAGS = (0, 0x100, 0)
VICTORIOUS_FLAGS = (0, 0x40000, 0)       # the game's Victorious: a warrior aura with these is Victory Rush's aura state
AURA_MELEE_HASTE = 138
EFFECT_HEAL, EFFECT_ENERGIZE = 10, 30
EFFECT_TRIGGER_SPELL, EFFECT_HEAL_PCT = 64, 136
# Victory Rush: heals 5% of your maximum health; Relentless Victory - no kill needed, then a cooldown
VICTORY_RUSH, VICTORY_RUSH_HEAL, RELENTLESS_VICTORY = 34428, 110731, 110732
# Overpower's own window (2026-12-02): no combo point, an aura state of its own (nikocraft_rework.h)
OVERPOWER, OVERPOWER_AURA_STATE, CASTER_AURA_STATE = 7384, 9, 20
ATTR1_FINISHING_MOVE_DAMAGE, ATTR1_COMBO_ON_BLOCK = 0x00100000, 0x40000000
VICTORY_RUSH_HEAL_PCT, RELENTLESS_VICTORY_COOLDOWN = 5, 20
SCHOOL_HOLY = 2
FAMILY_WARRIOR, FAMILY_PALADIN, FAMILY_HUNTER = 4, 10, 9
# hunter spells: the dodge of Aspect of the Monkey (word 0) and of the Dragonhawk's dodge aura (word 2)
MONKEY_DODGE = (0x80000, 0, 0x2000)
SPELLMOD_EFFECT1, SPELLMOD_DOT = 3, 22
AURA_ATTACK_POWER = 99


def _read(table):
    with open(os.path.join(DBC_DIR, table), 'rb') as f:
        return f.read()


_spell_rows = None
_spell_strings = None


def spell_table():
    """The client's Spell.dbc: id -> row (234 ints), and its string block."""
    global _spell_rows, _spell_strings
    if _spell_rows is None:
        data = _read('Spell.dbc')
        count, fields, size, strsize = struct.unpack_from('<4I', data, 4)
        assert fields == SPELL_FIELDS
        _spell_rows = {}
        for i in range(count):
            row = list(struct.unpack_from('<%di' % fields, data, 20 + i * size))
            _spell_rows[row[0]] = row
        _spell_strings = data[20 + count * size:20 + count * size + strsize]
    return _spell_rows, _spell_strings


def string_at(offset):
    _, strings = spell_table()
    return strings[offset:strings.index(b'\0', offset)].decode('utf8')


def icon_of(spell_id):
    return spell_table()[0][spell_id][ICON]


class Spell:
    """A spell row: a copy of `base` with changes. Strings are kept apart (the client stores offsets)."""

    def __init__(self, spell_id, base, name=None, rank=None, desc=None, aura_desc=None):
        rows, _ = spell_table()
        self.id = spell_id
        self.base = base
        self.row = list(rows[base])
        self.row[0] = spell_id
        self.strings = {block: string_at(self.row[block]) for block in STRING_BLOCKS}
        for block, text in ((NAME, name), (RANK, rank), (DESC, desc), (AURA_DESC, aura_desc)):
            if text is not None:
                self.strings[block] = text

    def set(self, field, value):
        if field in FLOATS:
            value = struct.unpack('<i', struct.pack('<f', float(value)))[0]
        value = int(value) & 0xFFFFFFFF
        self.row[field] = value - 0x100000000 if value >= 0x80000000 else value     # signed, as the table and the server keep it
        return self

    def no_effect(self, k):
        for base in (EFFECT, DIE, 77, BP, EFF_MECHANIC, TARGET_A, TARGET_B, RADIUS, AURA, PERIOD, 101, 104, 107, MISC,
                     MISC_B, TRIGGER, 119, 216, 229):
            self.set(base + k, 0)
        for word in range(3):
            self.set(mask_field(k, word), 0)
        return self

    def effect(self, k, effect, aura=0, value=0, misc=0, misc_b=0, trigger=0, target=TARGET_CASTER, mask=(0, 0, 0),
               dice=1):
        """Effect k (0-2). `value` is what the effect does (BasePoints + 1 with one die, as the game stores it)."""
        self.no_effect(k)
        self.set(EFFECT + k, effect).set(AURA + k, aura).set(BP + k, value - dice if dice else value)
        self.set(DIE + k, dice).set(MISC + k, misc).set(MISC_B + k, misc_b).set(TRIGGER + k, trigger)
        self.set(TARGET_A + k, target)
        for word in range(3):
            self.set(mask_field(k, word), mask[word])
        self.set(101 + k, 1.0)        # EffectMultipleValue
        self.set(229 + k, 1.0)        # EffectBonusMultiplier
        return self

    def flags(self, family_flags):
        for k in range(3):
            self.set(FAMILY_FLAGS + k, family_flags[k])
        return self


class Talent:
    """A talent row (Talent.dbc, 23 fields): an existing one with new ranks, or a new one."""

    def __init__(self, talent_id, ranks, tab=None, row=None, column=None):
        self.id = talent_id
        base = talent_table().get(talent_id)
        self.row = list(base) if base else [0] * 23
        self.row[0] = talent_id
        if tab is not None:
            self.row[1], self.row[2], self.row[3] = tab, row, column
        for k in range(9):
            self.row[4 + k] = ranks[k] if k < len(ranks) else 0


_talent_rows = None


def talent_table():
    global _talent_rows
    if _talent_rows is None:
        data = _read('Talent.dbc')
        count, fields, size, _ = struct.unpack_from('<4I', data, 4)
        _talent_rows = {}
        for i in range(count):
            row = list(struct.unpack_from('<%di' % fields, data, 20 + i * size))
            _talent_rows[row[0]] = row
    return _talent_rows


# ---- the spells ---------------------------------------------------------------------------------------------------
PASSIVE_BASE = 16462          # Deflection rank 1: a passive talent aura
BUFF_BASE = 12880             # Enrage (the warrior talent's proc): a plain buff


def passive(spell_id, name, rank, desc, value, icon_spell, *more_effects):
    """A talent rank: a passive dummy aura holding its value (the server's code reads it), its tooltip from $s1."""
    s = Spell(spell_id, PASSIVE_BASE, name, 'Rank %d' % rank, desc, '')
    s.set(ICON, icon_of(icon_spell)).set(ACTIVE_ICON, 0).set(FAMILY, 4).flags((0, 0, 0))
    s.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, value)
    s.no_effect(1).no_effect(2)
    for k, fn in enumerate(more_effects, start=1):
        fn(s, k)
    return s


def buff(spell_id, name, desc, aura_desc, icon_spell, duration, hidden=False):
    s = Spell(spell_id, BUFF_BASE, name, '', desc, aura_desc)
    s.set(ICON, icon_of(icon_spell)).set(DISPEL, 0).set(MECHANIC, 0).set(DURATION, duration).set(STACK, 0)
    s.set(PROC_FLAGS, 0).set(PROC_CHANCE, 101).set(PROC_CHARGES, 0).set(FAMILY, 4).flags((0, 0, 0))
    s.set(ATTR0, (s.row[ATTR0] | ATTR0_HIDDEN) if hidden else (s.row[ATTR0] & ~ATTR0_HIDDEN))
    for k in range(3):
        s.no_effect(k)
    return s


def ranks(first, count, name, desc, values, icon_spell, *more):
    return [passive(first + r, name, r + 1, desc, values[r], icon_spell, *more) for r in range(count)]


def spells():
    """Every new spell of the rework (ids 110000 and up)."""
    return warrior_spells() + paladin_spells() + hunter_spells() + seven_spells() + tandem_spells()


def changed_spells():
    """Spells of the game the rework changes: the server and the client get the whole row."""
    return merged(warrior_changed() + paladin_changed() + hunter_changed() + seven_changed() + buff_changed() + tandem_changed())


def merged(rows):
    """One row per spell: a spell two parts change (Vampiric Embrace: a buff that lasts, and the tandem's Holy damage)
    gets both - each part's fields and texts that differ from the game's."""
    game, _ = spell_table()
    out, seen = [], {}
    for s in rows:
        first = seen.get(s.id)
        if first is None:
            seen[s.id] = s
            out.append(s)
            continue
        base = game[s.id]
        for i, v in enumerate(s.row):
            if v != base[i] and i not in STRING_FIELDS:
                first.row[i] = v
        for block, text in s.strings.items():
            if text != string_at(base[block]):
                first.strings[block] = text
    return out


def talents():
    return warrior_talents() + paladin_talents() + hunter_talents() + seven_talents() + tandem_talents()


def warrior_spells():
    out = []
    # Arms
    out += ranks(110001, 5, 'Shrug It Off', 'Reduces the damage you take from bleed, poison and disease effects by $s1%, and their duration '
                 'on you by $s1%.', [4, 8, 12, 16, 20], 20594)
    out += ranks(110011, 3, 'Single-Minded', 'Each of your melee hits on the same target increases your damage against it by 1%, up to $s1%. '
                 'Attacking another target starts over.', [3, 6, 9], 1130)
    sm = buff(110014, 'Single-Minded', 'Damage increased against your target.', 'Damage increased by $s1%.', 1130, DURATION_10S)
    sm.effect(0, EFFECT_APPLY_AURA, AURA_DAMAGE_DONE_PCT, 1, misc=SCHOOL_ALL).set(STACK, 9)
    out.append(sm)
    out += ranks(110021, 5, 'Open Wounds', 'Your melee critical strikes against a target bleeding from your Rend or Deep Wounds ignore $s1% '
                 'of its armor for 6 sec.', [2, 4, 6, 8, 10], 1943)
    ow = buff(110026, 'Open Wounds', 'Your attacks ignore some of your target\'s armor.', 'Your attacks ignore $s1% of your target\'s armor.',
              1943, DURATION_6S)
    ow.effect(0, EFFECT_APPLY_AURA, AURA_ARMOR_PENETRATION_PCT, 2)
    out.append(ow)
    out += ranks(110031, 5, 'Calculated Strikes', 'Your Mortal Strike, Slam and Overpower deal $s1% more damage to targets above 75% '
                 'health.', [2, 4, 6, 8, 10], 8676)
    out += ranks(110041, 5, 'Follow Through', 'Your Mortal Strike, Slam and Overpower have a $s1% chance to give you an extra attack. This '
                 'can\'t happen more often than once every 6 sec, together with every other extra attack.', [4, 8, 12, 16, 20], 5171)
    ft = Spell(110046, 16459, 'Follow Through', '', 'You get an extra attack.', '')
    out.append(ft)
    # Fury
    out += ranks(110051, 3, 'Seething Blood', 'Whenever you become Enraged you gain $s1 rage. Any Enrage counts: Enrage, Wrecking Crew, '
                 'Death Wish, Berserker Rage, Bloodrage, and other classes\' enrages.', [2, 4, 6], 5229)
    out += ranks(110061, 5, 'Bloodrush', 'Killing an enemy that yields experience or honor gives you $s1 rage and a $s2% chance to finish '
                 'the cooldowns of your Bloodthirst and Whirlwind.', [2, 4, 6, 8, 10], 34026)
    for r, s in enumerate(out[-5:]):
        s.effect(1, EFFECT_APPLY_AURA, AURA_DUMMY, 20 * (r + 1))
    out += ranks(110071, 3, 'Indomitable Fury', 'While you are Enraged you take $s1% less damage.', [2, 4, 6], 18499)
    out += ranks(110081, 5, 'Red Mist', 'Your melee critical strikes have a $s1% chance to make your next Bloodthirst, Whirlwind or Slam '
                 'cost no rage.', [2, 4, 6, 8, 10], 49016)
    rm = buff(110086, 'Red Mist', 'Your next Bloodthirst, Whirlwind or Slam costs no rage.', 'Your next Bloodthirst, Whirlwind or Slam costs '
              'no rage.', 49016, DURATION_10S)
    rm.effect(0, EFFECT_APPLY_AURA, AURA_PCT_MOD, -100, misc=SPELLMOD_COST, mask=RED_MIST_STRIKES).set(PROC_CHARGES, 1)
    out.append(rm)
    # Protection
    out += ranks(110091, 5, 'Hold the Line', 'While three or more enemies are attacking you, you take $s1% less damage.', [2, 4, 6, 8, 10], 1161)
    out += ranks(110101, 5, 'Last Bastion', 'While you are below 30% health, you take $s1% less damage.', [2, 4, 6, 8, 10], 871)
    out += ranks(110111, 5, 'Counterweight', 'Blocking an attack makes your next Shield Slam, Revenge or Devastate deal $s1% more damage.',
                 [3, 6, 9, 12, 15], 72)
    cw = buff(110116, 'Counterweight', 'Your next Shield Slam, Revenge or Devastate deals more damage.', 'Your next Shield Slam, Revenge or '
              'Devastate deals $s1% more damage.', 72, DURATION_10S)
    cw.effect(0, EFFECT_APPLY_AURA, AURA_PCT_MOD, 3, misc=SPELLMOD_DAMAGE, mask=COUNTERWEIGHT_STRIKES).set(PROC_CHARGES, 1)
    out.append(cw)
    # Blade Wall: a dual-wield tank
    bw = passive(110121, 'Blade Wall', 1, 'While you dual-wield in Defensive Stance, you parry 10% more often; with two two-handed '
                 'weapons (Titan\'s Grip) you parry 20% more often. Teaches Blade Ward and Twin Slam. Devastate, Shield Wall and Spell '
                 'Reflection work without a shield, Pummel works in Defensive Stance, your parries count as blocks for Counterweight '
                 'and can strike back with your off-hand, and Disarm on you lasts 50% shorter. Your guard bar is also $s1% bigger.', 0, 674)
    bw.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, 10, misc=MARK_GUARD_BAR)     # the tree pass: a bigger guard bar
    bw.set(RANK, 0).strings[RANK] = ''
    bw.effect(1, EFFECT_LEARN_SPELL, trigger=110122, dice=0).effect(2, EFFECT_LEARN_SPELL, trigger=110123, dice=0)
    out.append(bw)
    ward = Spell(110122, 2565, 'Blade Ward', '', 'Increases your chance to parry by $s1% for $d. Requires two weapons.', 'Parry chance '
                 'increased by $s1%.')
    ward.set(ITEM_CLASS, ITEM_CLASS_WEAPON).set(ITEM_SUBCLASS, MELEE_WEAPONS).set(ATTR3, ward.row[ATTR3] | ATTR3_REQUIRES_OFF_HAND)
    ward.set(ICON, icon_of(3127)).flags((0, 0, 0))
    ward.effect(0, EFFECT_APPLY_AURA, AURA_PARRY, 40).no_effect(1)
    out.append(ward)
    slam = Spell(110123, 23922, 'Twin Slam', '', 'Strike with both weapons for $s2% of their damage, dispelling $s1 magic effect on the '
                 'target. Also causes a high amount of threat. Requires two weapons.', '')
    slam.set(ITEM_CLASS, ITEM_CLASS_WEAPON).set(ITEM_SUBCLASS, MELEE_WEAPONS).set(ATTR3, slam.row[ATTR3] | ATTR3_REQUIRES_OFF_HAND)
    slam.set(ICON, icon_of(7386)).set(RANK, 0).strings[RANK] = ''
    slam.effect(1, EFFECT_WEAPON_PERCENT, 0, 100, target=TARGET_ENEMY)
    slam.effect(2, 64, trigger=110129, target=TARGET_ENEMY, dice=0)          # TRIGGER_SPELL: the off-hand strike
    out.append(slam)
    off = Spell(110129, 44949, 'Twin Slam', '', '', '')
    off.set(ATTR3, off.row[ATTR3] | ATTR3_REQUIRES_OFF_HAND).set(ICON, icon_of(7386)).flags((0, 0, 0))
    off.effect(0, EFFECT_WEAPON_PERCENT, 0, 100, target=TARGET_ENEMY).set(RADIUS, 0)
    out.append(off)
    out += blade_wall_buffs()
    guard = Spell(110128, 23920, 'Greatsword Guard', '', 'Reflects the next spell cast on you.', 'Reflecting the next spell cast on you.')
    guard.set(ITEM_CLASS, -1).set(ITEM_SUBCLASS, 0).set(STANCES, 0).set(COST, 0).set(RECOVERY, 0).set(CATEGORY, 0)
    guard.set(CATEGORY_RECOVERY, 0).set(DURATION, DURATION_5S).flags((0, 0, 0))
    out.append(guard)
    strike = Spell(110130, 44949, 'Steel Riposte', '', 'Strikes back with your off-hand weapon.', '')
    strike.set(ATTR3, strike.row[ATTR3] | ATTR3_REQUIRES_OFF_HAND).set(ICON, icon_of(14251)).flags((0, 0, 0))
    strike.effect(0, EFFECT_WEAPON_PERCENT, 0, 100, target=TARGET_ENEMY).set(RADIUS, 0)
    out.append(strike)
    out += victory_rush_spells()
    return out


def victory_rush_spells():
    """Victory Rush's heal (the game's Victory Rush triggers it on you) and Relentless Victory (Protection): Victory Rush
    without a kill and in any stance - its aura is Victory Rush's aura state as long as you have it (the family flags of
    the game's Victorious), so the client lets you cast it too; the server gives the cooldown (nikocraft_rework.cpp)."""
    # Bloodthirst's heal: no crit, no spell power - the 5% as it is, for any character
    heal = Spell(VICTORY_RUSH_HEAL, 23880, 'Victory Rush', '', '', '')
    heal.set(ICON, icon_of(VICTORY_RUSH)).flags((0, 0, 0))
    heal.effect(0, EFFECT_HEAL_PCT, value=VICTORY_RUSH_HEAL_PCT)
    rv = passive(RELENTLESS_VICTORY, 'Relentless Victory', 1, 'Your Victory Rush no longer needs a kill, but used without a kill it '
                 'has a $s1 sec cooldown. Killing an enemy that yields experience or honor '
                 'finishes the cooldown.', RELENTLESS_VICTORY_COOLDOWN, VICTORY_RUSH)
    rv.set(RANK, 0).strings[RANK] = ''
    rv.flags(VICTORIOUS_FLAGS)
    rv.effect(1, EFFECT_APPLY_AURA, AURA_IGNORE_SHAPESHIFT, 0, mask=VICTORY_RUSH_FLAGS, dice=0)
    return [heal, rv]


def blade_wall_buffs():
    out = []
    # tanks deal their full damage: no damage penalty - and so no threat or rage making up for one
    for spell_id, name, parry, desc in (
            (110124, 'Blade Wall', 10, 'Parry chance increased by 10%.'),
            (110126, 'Blade Wall: Greatswords', 20, 'Parry chance increased by 20%.')):
        b = buff(spell_id, name, desc, desc, 674, DURATION_FOREVER)
        b.effect(0, EFFECT_APPLY_AURA, AURA_PARRY, parry).no_effect(1).no_effect(2)
        out.append(b)
        h = buff(spell_id + 1, name, '', '', 674, DURATION_FOREVER, hidden=True)
        h.no_effect(0)
        h.effect(1, EFFECT_APPLY_AURA, AURA_IGNORE_SHAPESHIFT, 0, mask=PUMMEL, dice=0)
        h.effect(2, EFFECT_APPLY_AURA, AURA_MECHANIC_DURATION, -50, misc=MECHANIC_DISARM)
        out.append(h)
    return out


def warrior_changed():
    rows, _ = spell_table()
    out = []
    for sid in (12285, 12697):        # Improved Charge: Charge in any stance or form
        s = Spell(sid, sid, desc=string_at(rows[sid][DESC]).rstrip('.') + ', and lets you use Charge in any stance or form.')
        s.effect(1, EFFECT_APPLY_AURA, AURA_IGNORE_SHAPESHIFT, 0, mask=CHARGE, dice=0)
        out.append(s)
    for sid in (29888, 29889):        # Improved Intercept: Intercept in any stance or form
        s = Spell(sid, sid, desc=string_at(rows[sid][DESC]).rstrip('.') + ', and lets you use Intercept in any stance or form.')
        s.effect(1, EFFECT_APPLY_AURA, AURA_IGNORE_SHAPESHIFT, 0, mask=INTERCEPT, dice=0)
        out.append(s)
    # Cruelty: the game's own again - all your melee crit (opened 2026-11-27, see OPENED)
    for sid in (12300, 12959, 12960):  # Iron Will: under the crowd control limit
        out.append(Spell(sid, sid, desc=string_at(rows[sid][DESC]) + ' Crowd control on you is never shortened by more than 75% in all, '
                                                                     'with Willpower and other such effects.'))
    for sid in (12295, 12676, 12677):  # Tactical Mastery: druid forms too
        text = string_at(rows[sid][DESC]).replace('when you change stances', 'when you change stances or shapeshift into a druid form')
        out.append(Spell(sid, sid, desc=text))
    for sid in (29598, 29599):        # Shield Mastery -> Shield Discipline (the Defense perk is Shield Mastery)
        out.append(Spell(sid, sid, name='Shield Discipline'))
    for sid in (29140, 29143, 29144):  # Vitality -> Ironclad (the Defense perk is Vitality)
        out.append(Spell(sid, sid, name='Ironclad'))
    out.append(Spell(57499, 57499, desc='Your Charge, Intercept and Intervene abilities are now usable while in combat and in any stance, '
                                        'and all three remove all movement impairing effects on you.'))
    # Victory Rush heals you (a heal of its own, on you: a miss or a dodge doesn't stop it)
    vr = Spell(VICTORY_RUSH, VICTORY_RUSH, desc='Instantly attack the target causing ${$AP*$m1/100} damage and heal yourself for %d%% '
               'of your maximum health.  Can only be used within $32216d after you kill an enemy that yields experience or '
               'honor.  Damage is based on your attack power.' % VICTORY_RUSH_HEAL_PCT)
    vr.effect(1, EFFECT_TRIGGER_SPELL, trigger=VICTORY_RUSH_HEAL, dice=0)
    vr.set(STANCES, 0).set(STANCES + 1, 0)     # any stance, or none (whatever your spec); a kill still lights it
    out.append(vr)
    # tanks deal their full damage: Defensive Stance's "damage caused" reduction goes
    out.append(Spell(7376, 7376, desc='Decreases damage taken from all sources by $s1%.\nIncreases threat generated by $s3%.').no_effect(1))
    out.append(Spell(71, 71, desc='A defensive combat stance.  Decreases damage taken by $7376s1%.  Increases threat generated.'))
    # Overpower's own window: the game marked "your target dodged" with a combo point and cleared your combo points when
    # the window ended - a classless character's rogue and druid combo points with it. No combo point now (nor "enable at
    # dodge"): the caster aura state the server sets for 5 sec on a dodge (Unit.cpp, nikocraft_rework.h
    # OVERPOWER_AURA_STATE) - the client lights the button from it, as Revenge's
    op = Spell(OVERPOWER, OVERPOWER)
    op.set(ATTR1, op.row[ATTR1] & ~(ATTR1_FINISHING_MOVE_DAMAGE | ATTR1_COMBO_ON_BLOCK))
    out.append(op.set(CASTER_AURA_STATE, OVERPOWER_AURA_STATE))
    return out


def client_only_spells():
    """Rows only the client gets: Devastate, Shield Wall and Spell Reflection without the shield it checks itself - the
    server keeps the requirement and lets Blade Wall past it (nikocraft_rework.cpp IgnoresShield)."""
    # Devastate (its five ranks), Shield Wall, Spell Reflection - the players' own
    return [Spell(sid, sid).set(ITEM_CLASS, -1).set(ITEM_SUBCLASS, 0) for sid in (20243, 30016, 30022, 47497, 47498, 871, 23920)]


def warrior_talents():
    return [
        Talent(130, range(110001, 110006)),      # Arms: Deflection -> Shrug It Off
        Talent(136, range(110011, 110014)),      # Two-Handed Weapon Specialization -> Single-Minded
        Talent(132, range(110021, 110026)),      # Poleaxe Specialization -> Open Wounds
        Talent(125, range(110031, 110036)),      # Mace Specialization -> Calculated Strikes
        Talent(123, range(110041, 110046)),      # Sword Specialization -> Follow Through
        Talent(2250, range(110051, 110054)),     # Fury: Armored to the Teeth -> Seething Blood
        Talent(1581, range(110061, 110066)),     # Dual Wield Specialization -> Bloodrush
        Talent(1657, range(110071, 110074)),     # Precision -> Indomitable Fury
        Talent(156, range(110081, 110086)),      # Flurry -> Red Mist
        Talent(2300, [110121], tab=164, row=9, column=2),   # new: Blade Wall, row 10 column 3
        Talent(138, range(110091, 110096)),      # Protection: Anticipation -> Hold the Line
        Talent(140, range(110101, 110106)),      # Toughness -> Last Bastion
        Talent(702, range(110111, 110116)),      # One-Handed Weapon Specialization -> Counterweight
        Talent(2303, [RELENTLESS_VICTORY], tab=163, row=3, column=3),   # new: Relentless Victory, row 4 column 4
    ]


# ---- the paladin --------------------------------------------------------------------------------------------------
def paladin_passive(spell_id, name, rank, desc, value, icon_spell):
    return passive(spell_id, name, rank, desc, value, icon_spell).set(FAMILY, FAMILY_PALADIN)


def paladin_spells():
    out = []
    # Retribution
    out += [paladin_passive(110201 + r, 'Unwavering Faith', r + 1, 'Your damaging Judgements heal you for $s1% of your maximum health.',
                            r + 1, 1022) for r in range(5)]
    heal = Spell(110206, 20267, 'Unwavering Faith', '', 'Heals you.', '').set(FAMILY, FAMILY_PALADIN).flags((0, 0, 0))
    heal.effect(0, EFFECT_HEAL, 0, 1, target=TARGET_CASTER).no_effect(1).no_effect(2)
    heal.set(ATTR3, heal.row[ATTR3] | ATTR3_IGNORE_CASTER_MODIFIERS)     # exactly the share of health
    out.append(heal)
    out += [paladin_passive(110211 + r, 'Righteous Fervor', r + 1, 'Your melee critical strikes restore $s1% of your maximum mana.',
                            r + 1, 54428) for r in range(3)]
    mana = Spell(110214, 20268, 'Righteous Fervor', '', 'Restores mana.', '').set(FAMILY, FAMILY_PALADIN).flags((0, 0, 0))
    mana.effect(0, EFFECT_ENERGIZE, 0, 1, misc=0, target=TARGET_CASTER).no_effect(1).no_effect(2)
    out.append(mana)
    # Protection (was 0.4% a rank, its tooltip showing 0%)
    out += [paladin_passive(110221 + r, 'Sanctified Bulwark', r + 1, 'Your blocks heal you for $s1% of your maximum health.',
                            r + 1, 20925) for r in range(5)]
    bulwark = Spell(110226, 20267, 'Sanctified Bulwark', '', 'Heals you.', '').set(FAMILY, FAMILY_PALADIN).flags((0, 0, 0))
    bulwark.effect(0, EFFECT_HEAL, 0, 1, target=TARGET_CASTER).no_effect(1).no_effect(2)
    bulwark.set(ATTR3, bulwark.row[ATTR3] | ATTR3_IGNORE_CASTER_MODIFIERS)
    out.append(bulwark)
    out += [paladin_passive(110231 + r, 'Consecrated Ground', r + 1, 'While you stand in your own Consecration you take $s1% less damage.',
                            2 * (r + 1), 26573) for r in range(5)]
    out += [paladin_passive(110241 + r, 'Humbling Judgement', r + 1, 'Your Judgements reduce the damage done by their target by $s1% for '
                            '10 sec.', r + 1, 20184) for r in range(5)]
    humble = Spell(110246, 26017, 'Humbling Judgement', '', 'Damage done reduced.', 'Damage done reduced by $s1%.')
    humble.set(FAMILY, FAMILY_PALADIN).flags((0, 0, 0)).set(ICON, icon_of(20184))
    humble.effect(0, EFFECT_APPLY_AURA, AURA_DAMAGE_DONE_PCT, -1, misc=SCHOOL_ALL, target=TARGET_ENEMY).no_effect(1).no_effect(2)
    out.append(humble)
    return out


def paladin_changed():
    rows, _ = spell_table()
    text = lambda sid: string_at(rows[sid][DESC])         # noqa: E731
    out = []
    # Conviction, Sanctity of Battle, Crusade, Sheath of Light: the game's own again (opened 2026-11-27, see OPENED)
    for sid in (9453, 25836, 31844, 31845, 53519):                     # Unyielding Faith, Stoicism: the crowd control limit
        out.append(Spell(sid, sid, desc=text(sid) + ' Crowd control on you is never shortened by more than 75% in all, with '
                                                    'Willpower and other such effects.'))
    for sid in (31822, 31823):                                         # Pure of Heart: curses and magic
        s = Spell(sid, sid, desc='Reduces the duration of Curse and Magic effects on you by $s1%.')
        out.append(s.set(MISC + 1, 1).no_effect(2))
    # Holy Power, Holy Guidance, Touched by the Light, Enlightened Judgements, Divinity: the game's own again (opened
    # 2026-11-27, see OPENED)
    for sid in (20177, 20179, 20181, 20180, 20182):                    # Reckoning: faster swings, not extra attacks
        out.append(Spell(sid, sid, desc='Gives you a $h% chance after blocking or being hit by any damaging attack that your next 4 weapon '
                                        'swings within $20178d are 50% faster.'))
    reck = Spell(20178, 20178, desc='Your next 4 weapon swings are 50% faster.', aura_desc='Your next $n weapon swings are 50% faster.')
    out.append(reck.set(PROC_FLAGS, 0).effect(0, EFFECT_APPLY_AURA, AURA_MELEE_HASTE, 50))
    # Combat Expertise: the game's own again - its crit for everything (opened 2026-11-27); its Stamina and expertise add
    # up with other classes' (the percent stat rule is gone, 2026-12-02)
    return out


def paladin_talents():
    return [
        Talent(1403, range(110201, 110206)),     # Retribution: Deflection -> Unwavering Faith
        Talent(1410, range(110211, 110214)),     # Two-Handed Weapon Specialization -> Righteous Fervor
        Talent(1629, range(110221, 110226)),     # Protection: Anticipation -> Sanctified Bulwark
        Talent(1423, range(110231, 110236)),     # Toughness -> Consecrated Ground
        Talent(1429, range(110241, 110246)),     # One-Handed Weapon Specialization -> Humbling Judgement (5 ranks)
    ]


# ---- the hunter ---------------------------------------------------------------------------------------------------
def hunter_passive(spell_id, name, rank, desc, value, icon_spell):
    return passive(spell_id, name, rank, desc, value, icon_spell).set(FAMILY, FAMILY_HUNTER)


def hunter_spells():
    out = []
    # Beast Mastery
    out += [hunter_passive(110301 + r, 'Stand Together', r + 1, 'While your pet attacks the same target as you, you and your pet take '
                           '$s1% less damage.', 2 * (r + 1), 53271) for r in range(3)]
    # Marksmanship
    out += [hunter_passive(110311 + r, 'Long Shot', r + 1, 'Your shots deal $s1% more damage to targets 20 yards or more away.',
                           r + 1, 20736) for r in range(3)]
    # Survival
    out += [hunter_passive(110321 + r, 'Predatory Reflexes', r + 1, 'After you dodge or parry an attack, your next melee attack within 6 sec '
                           'deals $s1% more damage - any melee attack. In addition, Counterattack can be used after a dodge too.',
                           4 * (r + 1), 1495) for r in range(3)]
    pr = buff(110324, 'Predatory Reflexes', 'Your next melee attack deals more damage.', 'Your next melee attack deals $s1% more damage.',
              1495, DURATION_6S).set(FAMILY, FAMILY_HUNTER)
    pr.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, 4)
    out.append(pr)
    # Hawk Eye's melee attack power: passive (not saved - the server keeps it in step with the aspect each update)
    talons = buff(110331, 'Taloned Aspect', 'Melee attack power increased (Hawk Eye).', 'Melee attack power increased by $s1.', 13165,
                  DURATION_FOREVER, hidden=True).set(FAMILY, FAMILY_HUNTER)
    talons.set(ATTR0, talons.row[ATTR0] | ATTR0_PASSIVE).effect(0, EFFECT_APPLY_AURA, AURA_ATTACK_POWER, 1)
    out.append(talons)
    return out


def hunter_changed():
    rows, _ = spell_table()
    text = lambda sid: string_at(rows[sid][DESC])         # noqa: E731
    out = []
    # Beast Mastery
    for r, sid in enumerate((35029, 35030)):                           # Focused Fire: all your damage while the pet is out
        s = Spell(sid, sid, desc='All damage done by you is increased by $s1% while your pet is active, and the critical strike chance of '
                                 'your pet\'s special abilities is increased by $s2% while Kill Command is active.')
        out.append(s.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, r + 1))  # was a bare dummy effect the server never read
    for r, sid in enumerate((34462, 34464, 34465)):                    # Catlike Reflexes: the dodge of your Monkey and Dragonhawk
        s = Spell(sid, sid, desc='Increases the dodge bonus of your Aspect of the Monkey and Aspect of the Dragonhawk by $s1% and your pet\'s '
                                 'chance to dodge by $s2%. In addition, reduces the cooldown of your Kill Command ability by $/1000;s3 sec.')
        out.append(s.effect(0, EFFECT_APPLY_AURA, AURA_FLAT_MOD, r + 1, misc=SPELLMOD_EFFECT1, mask=MONKEY_DODGE))
    # The Beast Within, and Marksmanship's Focused Aim, Lethal Shots, Master Marksman: the game's own again (opened
    # 2026-11-27, see OPENED)
    # Survival
    for r, sid in enumerate((19498, 19499, 19500)):                    # Hawk Eye: Hawk and Dragonhawk give melee attack power too
        s = Spell(sid, sid, desc='Increases the range of your ranged weapons by $s1 yards, and your Aspect of the Hawk and Aspect of the '
                                 'Dragonhawk also increase your melee attack power by $s2% of the ranged attack power they give.')
        out.append(s.effect(1, EFFECT_APPLY_AURA, AURA_DUMMY, (33, 66, 100)[r]))
    for r, sid in enumerate((19370, 19371, 19373)):                    # Killer Instinct: on a marked target, any attack
        s = Spell(sid, sid, desc='All your attacks deal $s1% more damage to a target with your Hunter\'s Mark.').set(FAMILY, FAMILY_HUNTER)
        out.append(s.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, r + 1))
    for sid in (34500, 34502, 34503):                                  # Expose Weakness: melee crits too (the server rolls those)
        out.append(Spell(sid, sid, desc=text(sid).replace('Your ranged criticals', 'Your ranged and melee criticals')))
    out.append(Spell(34501, 34501, desc=text(34501).replace('Your ranged criticals', 'Your ranged and melee criticals')))
    for sid in (34506, 34507, 34508, 34838, 34839):                    # Master Tactician: melee hits too (its crit for everything again)
        out.append(Spell(sid, sid, desc=text(sid).replace('Your successful ranged attacks', 'Your successful ranged and melee attacks')))
    for sid in (34833, 34834, 34835, 34836, 34837):
        out.append(Spell(sid, sid, desc=text(sid).replace('Your successful ranged attacks', 'Your successful ranged and melee attacks')))
    return out


def hunter_talents():
    return [
        Talent(1395, range(110301, 110304)),     # Beast Mastery: Thick Hide -> Stand Together
        Talent(1362, range(110311, 110314)),     # Marksmanship: Ranged Weapon Specialization -> Long Shot
        Talent(1311, range(110321, 110324)),     # Survival: Deflection -> Predatory Reflexes
    ]


# ---- the other seven classes (docs/TALENT_REWORK.md, "The other seven classes") -----------------------------------
FAMILY_MAGE, FAMILY_WARLOCK, FAMILY_PRIEST, FAMILY_DRUID, FAMILY_ROGUE, FAMILY_SHAMAN, FAMILY_DK = 3, 5, 6, 7, 8, 11, 15
SPELLMOD_COOLDOWN = 11
AURA_DODGE, AURA_DAMAGE_TAKEN_PCT = 49, 87
POWER_ENERGY = 3
CC_NOTE = ' Crowd control on you is never shortened by more than 75% in all, with Willpower and other such effects.'
# masks (SpellFamilyFlags words) worked out from the game's spells - see the talents that use them
QUICK_HANDS_STRIKES = (0x2000006, 0x200000, 0)     # Sinister Strike, Backstab, Hemorrhage; Mutilate
FROST_STRIKE = (0, 0x4, 0)
STORMSTRIKE_LAVA_LASH = (0, 0x1000010, 0x4)


# the shaman tank (Heart of the Mountain, Bedrock)
EARTH_SHOCK = (0x100000, 0, 0)
SPELLMOD_THREAT = 2
AURA_TAUNT, AURA_SCHOOL_ABSORB, AURA_BASE_RESISTANCE_PCT = 11, 69, 142
EFFECT_ATTACK_ME = 114
POWER_MANA = 0
ATTR0_CANT_CANCEL = 0x80000000
DMG_CLASS = 213
DURATION_15S = 8
ROCKBITER_RANKS = (8017, 8018, 8019, 10399)


def class_passive(spell_id, name, rank, desc, value, icon_spell, family):
    return passive(spell_id, name, rank, desc, value, icon_spell).set(FAMILY, family)


def edited(sid, old=None, new=None, desc=None, aura_desc=None, family=None):
    """A spell of the game, its tooltip edited: `old` replaced by `new` (it must be there), or a new `desc`."""
    rows, _ = spell_table()
    if desc is None and old is not None:
        text = string_at(rows[sid][DESC])
        assert old in text, (sid, old)
        desc = text.replace(old, new)
    if aura_desc is None and old is not None:
        aura = string_at(rows[sid][AURA_DESC])
        aura_desc = aura.replace(old, new) if old in aura else None
    s = Spell(sid, sid, desc=desc, aura_desc=aura_desc)
    if family is not None:
        s.set(FAMILY, family)
    return s


# -- the Rogue
def rogue_spells():
    out = []
    out += [class_passive(110401 + r, 'Quick Hands', r + 1, 'Reduces the energy cost of your Sinister Strike, Backstab, Hemorrhage and '
                          'Mutilate abilities by $s1.', 0, 6774, FAMILY_ROGUE)
            .effect(0, EFFECT_APPLY_AURA, AURA_FLAT_MOD, -(r + 1), misc=SPELLMOD_COST, mask=QUICK_HANDS_STRIKES) for r in range(5)]
    out += [class_passive(110411 + r, 'Light Feet', r + 1, 'After you dodge an attack, you take $s1% less damage for 5 sec.', 2 * (r + 1),
                          5277, FAMILY_ROGUE) for r in range(3)]
    feet = buff(110414, 'Light Feet', 'Damage taken reduced.', 'Damage taken reduced by $s1%.', 5277, DURATION_5S).set(FAMILY, FAMILY_ROGUE)
    out.append(feet.effect(0, EFFECT_APPLY_AURA, AURA_DAMAGE_TAKEN_PCT, -2, misc=SCHOOL_ALL))
    out += [class_passive(110421 + r, 'Merciless Strikes', r + 1, 'Your abilities that add combo points deal $s1% more damage to targets '
                          'below 35% health.', 2 * (r + 1), 2098, FAMILY_ROGUE) for r in range(5)]
    out += [class_passive(110431 + r, 'Dirty Fighting', r + 1, 'Your Rogue abilities deal $s1% more damage to stunned targets.', 2 * (r + 1),
                          1833, FAMILY_ROGUE) for r in range(5)]
    out += [class_passive(110441 + r, 'Killing Momentum', r + 1, 'Killing an enemy that yields experience or honor restores $s1 energy.',
                          5 * (r + 1), 51690, FAMILY_ROGUE) for r in range(5)]
    for sid, name in ((110446, 'Killing Momentum'), (110453, 'Evasive Guard')):
        energy = Spell(sid, 20268, name, '', 'Restores energy.', '').set(FAMILY, FAMILY_ROGUE).flags((0, 0, 0))
        out.append(energy.effect(0, EFFECT_ENERGIZE, 0, 1, misc=POWER_ENERGY, target=TARGET_CASTER).no_effect(1).no_effect(2))
    # Duelist's Guard: the rogue tank - teaches Evasive Guard. Its tooltip says it's the tank talent (looked through the
    # rogue trees and found nothing about tanking); with two weapons its guard blocks too
    guard = class_passive(110451, 'Duelist\'s Guard', 1, 'The rogue\'s tank talent. Teaches Evasive Guard, a tanking stance you put on and '
                          'take off: while it is up you dodge 10% more often, cause twice the threat, and every attack you dodge restores '
                          '10 energy. Your guard (held) parries attacks from the front, and with a weapon in each hand it blocks them too.',
                          0, 1966, FAMILY_ROGUE)
    guard.set(RANK, 0).strings[RANK] = ''
    out.append(guard.effect(1, EFFECT_LEARN_SPELL, trigger=110452, dice=0))
    stance = Spell(110452, 25780, 'Evasive Guard', '', 'A tanking stance: you dodge $s2% more often and cause twice the threat, and every '
                   'attack you dodge restores 10 energy. Your guard (held) parries attacks from the front, and with a weapon in each '
                   'hand it blocks them too. Cancel it to leave the stance.',
                   'Dodge chance increased by $s2%, threat doubled.')
    stance.set(FAMILY, FAMILY_ROGUE).flags((0, 0, 0)).set(ICON, icon_of(31230)).set(COST, 0).set(POWER, POWER_ENERGY)
    stance.set(DURATION, DURATION_FOREVER).set(RANK, 0).strings[RANK] = ''
    stance.effect(0, EFFECT_APPLY_AURA, AURA_THREAT, 100, misc=SCHOOL_ALL).effect(1, EFFECT_APPLY_AURA, AURA_DODGE, 10)
    out.append(stance.no_effect(2))            # no damage penalty
    return out


def rogue_changed():
    out = []
    # Malice, Murder, Precision, Slaughter from the Shadows: the game's own again (opened 2026-11-27, see OPENED)
    for sid in (31208, 31209):                                         # Fleet Footed: the crowd control limit
        out.append(Spell(sid, sid, desc=string_at(spell_table()[0][sid][DESC]) + CC_NOTE))
    return out


def rogue_talents():
    return [
        Talent(221, range(110401, 110406)),      # Combat: Dual Wield Specialization -> Quick Hands
        Talent(187, range(110411, 110414)),      # Deflection -> Light Feet
        Talent(182, range(110421, 110426)),      # Close Quarters Combat -> Merciless Strikes
        Talent(184, range(110431, 110436)),      # Mace Specialization -> Dirty Fighting
        Talent(242, range(110441, 110446)),      # Hack and Slash -> Killing Momentum
        Talent(2301, [110451], tab=181, row=9, column=2),   # new: Duelist's Guard, row 10 column 3
    ]


# -- the Priest
def priest_changed():
    out = []
    # Focused Power, Focused Will, Blessed Resilience: the game's own again (opened 2026-11-27, see OPENED)
    for sid in (14522, 14788, 14789, 14790, 14791):                    # Unbreakable Will: the crowd control limit
        out.append(Spell(sid, sid, desc=string_at(spell_table()[0][sid][DESC]) + CC_NOTE))
    return out


# -- the Death Knight
def dk_spells():
    out = []
    out += [class_passive(110501 + r, 'Sanguine Strikes', r + 1, 'Your Blood Strike and Heart Strike heal you for $s1% of your maximum '
                          'health.', r + 1, 45902, FAMILY_DK) for r in range(2)]
    heal = Spell(110503, 20267, 'Sanguine Strikes', '', 'Heals you.', '').set(FAMILY, FAMILY_DK).flags((0, 0, 0))
    heal.effect(0, EFFECT_HEAL, 0, 1, target=TARGET_CASTER).no_effect(1).no_effect(2)
    out.append(heal.set(ATTR3, heal.row[ATTR3] | ATTR3_IGNORE_CASTER_MODIFIERS))
    out += [class_passive(110511 + r, 'Frozen Bulwark', r + 1, 'While in Frost Presence you take $s1% less damage.', r + 1, 48263,
                          FAMILY_DK) for r in range(5)]
    out += [class_passive(110521 + r, 'Bitter Frost', r + 1, 'Reduces the runic power cost of your Frost Strike by $/10;s1.', 0, 49143,
                          FAMILY_DK).effect(0, EFFECT_APPLY_AURA, AURA_FLAT_MOD, -(30, 60, 100)[r], misc=SPELLMOD_COST, mask=FROST_STRIKE)
            for r in range(3)]
    out += [class_passive(110531 + r, 'Plague Ward', r + 1, 'Enemies infected with your Frost Fever or Blood Plague deal $s1% less damage '
                          'to you.', r + 1, 45462, FAMILY_DK) for r in range(5)]
    return out


def dk_changed():
    out = []
    # Dark Conviction, Bloody Vengeance, Black Ice, Virulence, Desolation, Ebon Plaguebringer: the game's own again
    # (opened 2026-11-27, see OPENED)
    rows, _ = spell_table()
    for sid in (49146, 51267):                                         # On a Pale Horse: the crowd control limit
        out.append(Spell(sid, sid, desc=string_at(rows[sid][DESC]) + CC_NOTE))
    return out


def dk_talents():
    return [
        Talent(2217, range(110501, 110503)),     # Blood: Two-Handed Weapon Specialization -> Sanguine Strikes
        Talent(1968, range(110511, 110516)),     # Frost: Toughness -> Frozen Bulwark
        Talent(2022, range(110521, 110524)),     # Nerves of Cold Steel -> Bitter Frost
        Talent(2218, range(110531, 110536)),     # Unholy: Anticipation -> Plague Ward
    ]


# -- the Shaman
def shaman_spells():
    out = []
    out += [class_passive(110601 + r, 'Earthen Guard', r + 1, 'While your Lightning Shield, Water Shield or Earth Shield is on you, you take '
                          '$s1% less damage.', r + 1, 974, FAMILY_SHAMAN) for r in range(3)]
    out += [class_passive(110611 + r, 'Quickened Storm', r + 1, 'Reduces the cooldown of your Stormstrike and Lava Lash abilities by '
                          '$/1000;s1 sec.', 0, 17364, FAMILY_SHAMAN)
            .effect(0, EFFECT_APPLY_AURA, AURA_FLAT_MOD, -500 * (r + 1), misc=SPELLMOD_COOLDOWN, mask=STORMSTRIKE_LAVA_LASH) for r in range(3)]
    return out + shaman_tank_spells()


BEDROCK_TEXT = ('you cause twice the threat and your armor from items is increased by 50%. Your Earth Shock taunts its target and '
                'causes twice the threat, the orbs of your Lightning Shield are not used up and strike every enemy that hits you '
                '(each enemy at most once every 3 sec), your Stoneclaw Totem taunts nearby enemies onto you instead of onto itself '
                'and shields you for 10% of your maximum health, every attack you block restores 1% of your maximum mana, and '
                'Spirit Weapons no longer lowers your threat.')


def shaman_tank_spells():
    """Heart of the Mountain: the shaman tank - Rockbiter Weapon with a shield puts you in Bedrock (nikocraft_rework.cpp)."""
    out = []
    heart = class_passive(110621, 'Heart of the Mountain', 1, 'Rockbiter Weapon becomes your tanking stance. While it is on your '
                          'main-hand weapon and you hold a shield, you are in Bedrock: ' + BEDROCK_TEXT + ' Not in a druid form or '
                          'Ghost Wolf.', 0, 8071, FAMILY_SHAMAN)
    heart.set(RANK, 0).strings[RANK] = ''
    out.append(heart)
    bedrock = buff(110622, 'Bedrock', 'Rockbiter Weapon and a shield: ' + BEDROCK_TEXT,
                   'Threat doubled, armor from items increased by $s2%. Earth Shock taunts.', 8017, DURATION_FOREVER)
    bedrock.set(FAMILY, FAMILY_SHAMAN).set(ATTR0, bedrock.row[ATTR0] | ATTR0_CANT_CANCEL)
    bedrock.effect(0, EFFECT_APPLY_AURA, AURA_THREAT, 100, misc=SCHOOL_ALL)        # the server raises it against Spirit Weapons
    bedrock.effect(1, EFFECT_APPLY_AURA, AURA_BASE_RESISTANCE_PCT, 50, misc=SCHOOL_PHYSICAL)
    out.append(bedrock.effect(2, EFFECT_APPLY_AURA, AURA_PCT_MOD, 100, misc=SPELLMOD_THREAT, mask=EARTH_SHOCK))
    # Earthen Challenge: Earth Shock's taunt (Taunt's), and Stoneclaw Totem's for the enemies around (Challenging Shout's)
    for sid, base, icon, desc in ((110623, 355, 8042, 'Taunts the target to attack you.'),
                                  (110624, 1161, 5730, 'Forces all nearby enemies to focus attacks on you for $d.')):
        taunt = Spell(sid, base, 'Earthen Challenge', '', desc, 'Taunted.')
        taunt.set(FAMILY, FAMILY_SHAMAN).flags((0, 0, 0)).set(ICON, icon_of(icon)).set(STANCES, 0).set(STANCES + 1, 0)
        taunt.set(CATEGORY, 0).set(RECOVERY, 0).set(CATEGORY_RECOVERY, 0).set(POWER, POWER_MANA).set(COST, 0)
        out.append(taunt.set(DMG_CLASS, 0))       # with a family and no damage class it can't miss
    ward = buff(110625, 'Granite Ward', 'Absorbs damage.', 'Absorbs damage.', 5730, DURATION_15S).set(FAMILY, FAMILY_SHAMAN)
    out.append(ward.effect(0, EFFECT_APPLY_AURA, AURA_SCHOOL_ABSORB, 1, misc=SCHOOL_ALL))     # the server sets the amount
    mana = Spell(110626, 20268, 'Earthen Resolve', '', 'Restores mana.', '').set(FAMILY, FAMILY_SHAMAN).flags((0, 0, 0))
    out.append(mana.effect(0, EFFECT_ENERGIZE, 0, 1, misc=POWER_MANA, target=TARGET_CASTER).no_effect(1).no_effect(2))
    return out


def shaman_changed():
    rows, _ = spell_table()
    out = []
    # Elemental Precision, Elemental Devastation, Thundering Strikes, Weapon Mastery, Purification, Blessing of the
    # Eternals, Nature's Blessing: the game's own again (opened 2026-11-27, see OPENED)
    for sid in ROCKBITER_RANKS:                                         # Rockbiter Weapon: the shaman tank's stance
        text = string_at(rows[sid][DESC])
        out.append(edited(sid, desc=text + '  With Heart of the Mountain, Rockbiter Weapon on your main-hand weapon while you hold a '
                          'shield puts you in Bedrock, a tanking stance.'))
    return out


def shaman_talents():
    return [
        Talent(601, range(110601, 110604)),      # Enhancement: Anticipation -> Earthen Guard
        Talent(1692, range(110611, 110614)),     # Dual Wield Specialization -> Quickened Storm
        Talent(2302, [110621], tab=263, row=9, column=2),   # new: Heart of the Mountain, row 10 column 3
    ]


# -- the Mage
def mage_changed():
    # Arcane Instability, Mind Mastery, Playing with Fire, Critical Mass, Pyromaniac, Precision, Piercing Ice, Arctic
    # Winds: the game's own again (opened 2026-11-27, see OPENED)
    return []


# -- the Warlock The warlock tank: Demonbound (Demonology, row 10 column 3) teaches Fel Bastion - Metamorphosis's demon
# shape as a tanking stance, no time limit - and the demon abilities, and makes the Voidwalker an offtank
# (nikocraft_rework.cpp UpdateDemonbound: Void Warden, its taunts at enemies hitting anyone but you).
DEMONBOUND, FEL_BASTION, DEMONBOUND_PETS, VOID_WARDEN, FEL_CHALLENGE, VOID_CHALLENGE = 110801, 110802, 110803, 110804, 110805, 110806
METAMORPHOSIS, SHADOW_CLEAVE = 47241, 50581
METAMORPHOSIS_ABILITIES = 59673         # the game's: teaches Challenging Howl, Demon Charge and Immolation Aura
FORM_METAMORPHOSIS = 22
STANCES_NOT = 14
PET_TAUNTS = (0x2000000, 0, 0)          # the Voidwalker's Torment and Suffering
SUMMON_VOIDWALKER = 697
SEARING_PAIN_RANKS = (5676, 17919, 17920, 17921, 17922, 17923, 27210, 30459, 47814, 47815)
FEL_BASTION_TEXT = ('your armor from items is increased by 600%, you cause twice the threat, you are 6% less likely to be critically '
                    'hit by melee attacks, stuns and snares on you last 50% shorter, and you can use your demon abilities '
                    '(Immolation Aura, Shadow Cleave, Demon Charge, Challenging Howl). Your Searing Pain taunts its target, and '
                    'your guard (held) blocks attacks from the front.')


def warlock_spells():
    out = []
    talent = class_passive(DEMONBOUND, 'Demonbound', 1, 'The warlock\'s tank talent. Teaches Fel Bastion, Metamorphosis\'s demon shape as a '
                           'tanking stance you put on and take off, with no time limit: ' + FEL_BASTION_TEXT + ' Your Voidwalker becomes '
                           'your offtank: set to Defensive, it taunts and holds enemies that attack anyone but you, causes twice the '
                           'threat, takes 20% less damage, and its Torment and Suffering come back twice as fast.', 0,
                           SUMMON_VOIDWALKER, FAMILY_WARLOCK)
    talent.set(RANK, 0).strings[RANK] = ''
    talent.effect(0, EFFECT_LEARN_SPELL, trigger=FEL_BASTION, dice=0)
    talent.effect(1, EFFECT_LEARN_SPELL, trigger=SHADOW_CLEAVE, dice=0)
    out.append(talent.effect(2, EFFECT_LEARN_SPELL, trigger=METAMORPHOSIS_ABILITIES, dice=0))
    # Fel Bastion: Metamorphosis's shape (its form passives - the crit and stun numbers - come with the shape), its armor;
    # double threat in place of its +20% damage (tanks deal their full damage, no more); no time limit, no cooldown. Its
    # family flags cleared: Glyph of Metamorphosis's 6 seconds would make a lasting aura a 6 second one
    stance = Spell(FEL_BASTION, METAMORPHOSIS, 'Fel Bastion', '', 'A tanking stance: you take Metamorphosis\'s demon shape and keep it - '
                   + FEL_BASTION_TEXT + ' Cancel it to leave the stance.',
                   'Demon shape: armor from items increased by $s2%, threat doubled.')
    stance.flags((0, 0, 0)).set(DURATION, DURATION_FOREVER).set(CATEGORY, 0).set(RECOVERY, 0).set(CATEGORY_RECOVERY, 0)
    stance.set(COST, 0).set(STANCES_NOT, 1 << (FORM_METAMORPHOSIS - 1))     # not while in the demon shape already
    out.append(stance.effect(2, EFFECT_APPLY_AURA, AURA_THREAT, 100, misc=SCHOOL_ALL))
    # on the warlock while Demonbound is known (the server puts it on - a talent that teaches gets no aura of its own):
    # the Voidwalker's taunts come back twice as fast (a pet's cooldowns take its master's spell modifiers)
    pets = buff(DEMONBOUND_PETS, 'Demonbound', 'Your Voidwalker\'s Torment and Suffering come back twice as fast.', '', SUMMON_VOIDWALKER,
                DURATION_FOREVER, hidden=True)
    pets.set(FAMILY, FAMILY_WARLOCK).set(ATTR0, pets.row[ATTR0] | ATTR0_PASSIVE | ATTR0_CANT_CANCEL)
    out.append(pets.effect(0, EFFECT_APPLY_AURA, AURA_PCT_MOD, -50, misc=SPELLMOD_COOLDOWN, mask=PET_TAUNTS))
    # on the Voidwalker of a Demonbound warlock
    ward = buff(VOID_WARDEN, 'Void Warden', 'Holds your master\'s foes.', 'Holding its master\'s foes: threat doubled, damage taken '
                'reduced by 20%.', SUMMON_VOIDWALKER, DURATION_FOREVER)
    ward.set(FAMILY, FAMILY_WARLOCK).set(ATTR0, ward.row[ATTR0] | ATTR0_CANT_CANCEL)
    ward.effect(0, EFFECT_APPLY_AURA, AURA_THREAT, 100, misc=SCHOOL_ALL)
    out.append(ward.effect(1, EFFECT_APPLY_AURA, AURA_DAMAGE_TAKEN_PCT, -20, misc=SCHOOL_ALL))
    # Searing Pain's taunt in Fel Bastion (Taunt's, as Earth Shock's Earthen Challenge)
    taunt = Spell(FEL_CHALLENGE, 355, 'Fel Challenge', '', 'Taunts the target to attack you.', 'Taunted.')
    taunt.set(FAMILY, FAMILY_WARLOCK).flags((0, 0, 0)).set(ICON, icon_of(5676)).set(STANCES, 0).set(STANCES + 1, 0)
    taunt.set(CATEGORY, 0).set(RECOVERY, 0).set(CATEGORY_RECOVERY, 0).set(POWER, POWER_MANA).set(COST, 0)
    out.append(taunt.set(DMG_CLASS, 0))       # with a family and no damage class it can't miss
    # the Voidwalker's pack taunt with Suffering (Challenging Shout's: the enemies around it, 6 sec)
    pack = Spell(VOID_CHALLENGE, 1161, 'Void Challenge', '', 'Forces all nearby enemies to focus attacks on the Voidwalker for $d.', 'Taunted.')
    pack.set(FAMILY, FAMILY_WARLOCK).flags((0, 0, 0)).set(ICON, icon_of(17735)).set(STANCES, 0).set(STANCES + 1, 0)
    pack.set(CATEGORY, 0).set(RECOVERY, 0).set(CATEGORY_RECOVERY, 0).set(POWER, POWER_MANA).set(COST, 0)
    out.append(pack.set(DMG_CLASS, 0))
    return out


def warlock_changed():
    # Suppression, Malediction, Demonic Tactics, Demonic Pact, Backlash, Pyroclasm: the game's own again (opened
    # 2026-11-27, see OPENED)
    rows, _ = spell_table()
    out = []
    for sid in SEARING_PAIN_RANKS:
        assert string_at(rows[sid][NAME]) == 'Searing Pain', sid
        out.append(edited(sid, desc=string_at(rows[sid][DESC]) + '  In Fel Bastion it also taunts its target.'))
    # Metamorphosis and Fel Bastion are one shape: not both at once
    meta = edited(METAMORPHOSIS, desc=string_at(rows[METAMORPHOSIS][DESC]) + '  Not while you are in Fel Bastion.')
    out.append(meta.set(STANCES_NOT, 1 << (FORM_METAMORPHOSIS - 1)))
    return out


def warlock_talents():
    return [
        Talent(2304, [DEMONBOUND], tab=303, row=9, column=2),   # new: Demonbound, Demonology row 10 column 3
    ]


# -- the Druid
def druid_changed():
    out = []
    for sid in (16909, 16910, 16911, 16912, 16913):                    # Vengeance -> Astral Fury (the Paladin has the name)
        out.append(Spell(sid, sid, name='Astral Fury'))
    # Lunar Guidance, Balance of Power, Earth and Moon, Nurturing Instinct, Naturalist, Natural Perfection: the game's
    # own again (opened 2026-11-27, see OPENED)
    return out


def seven_spells():
    return rogue_spells() + dk_spells() + shaman_spells() + warlock_spells() + tree_pass_spells()


def seven_changed():
    return rogue_changed() + priest_changed() + dk_changed() + shaman_changed() + mage_changed() + warlock_changed() + druid_changed() + \
        tree_pass_changed()

# ---- the tree pass (2026-11-28, docs/TALENT_REWORK.md "The tree pass"): talents for the telegraphs and the guard ----
# The picks: threat reduction (near worthless now - damage threat counts a fifth and fades) becomes "dodge and
# cast" for casters and "counter-strike" for melee; dodge, parry and block talents also feed the guard; Feint is a
# timed dodge. The server finds the new parts by their marker (a dummy aura's misc value - nikocraft_rework.cpp,
# nikocraft_tanking.cpp), so the talents of any class count for anyone (classless).
POISED, COUNTER_STRIKE = 110741, 110742
MARK_POISED, MARK_COUNTER, MARK_GUARD_BAR, MARK_GUARD_REFILL = 1109001, 1109002, 1109003, 1109004
AURA_CAST_SPEED = 65
FEINT_RANKS = (1966, 6768, 8637, 11303, 25302, 27448, 48658, 48659)
CAST = 'after you dodge an attack your next spell within 6 sec casts $s%d%% faster'
STRIKE = 'after you dodge, block or parry an attack your next melee attack within 6 sec deals $s%d%% more damage'


def tree_pass_spells():
    poised = buff(POISED, 'Poised', 'Your next spell casts faster.', 'Your next spell casts $s1% faster.', 1953, DURATION_6S)
    poised.effect(0, EFFECT_APPLY_AURA, AURA_CAST_SPEED, 10)
    strike = buff(COUNTER_STRIKE, 'Counter-Strike', 'Your next melee attack deals more damage.', 'Your next melee attack deals $s1% more '
                  'damage.', 14251, DURATION_6S)
    strike.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, 5)
    return [poised, strike]


def _marked(ids, k, values, mark, desc, drop=()):
    """Talent ranks of the game: effect k becomes a marked dummy aura holding the rank's value; `drop` effects go."""
    out = []
    for r, sid in enumerate(ids):
        s = Spell(sid, sid, desc=desc[r] if isinstance(desc, (list, tuple)) else desc)
        s.effect(k, EFFECT_APPLY_AURA, AURA_DUMMY, values[r], misc=mark)
        for d in drop:
            s.no_effect(d)
        out.append(s)
    return out


def _by_ranks(count, top):
    return [top * (r + 1) // count for r in range(count)]


def tree_pass_changed():
    out = []
    # dodge and cast: the casters' threat reduction - 10/20/30% (two ranks: 15/30)
    for ids, k, desc, drop in (
            ((14523, 14784, 14785), 0, 'Reduces the chance your helpful spells and damage over time effects will be dispelled by $s2%, and '
                                       + CAST % 1 + '.', (2,)),                                                          # Silent Resolve
            ((15318, 15272, 15320), 0, 'After you dodge an attack your next spell within 6 sec casts $s1% faster, and you receive $s2% of your '
                                       'base mana when your Shadow Word: Pain or Vampiric Touch spells are dispelled.', ()),  # Shadow Affinity
            ((11210, 12592), 0, 'Reduces the chance your helpful spells and damage over time effects will be dispelled by $s2%, and '
                                + CAST % 1 + '.', ()),                                                                    # Arcane Subtlety
            ((11083, 12351), 1, 'Reduces the pushback suffered from damaging attacks while casting Fire spells by $s1%, and ' + CAST % 2 + '.',
             ()),                                                                                                         # Burning Soul
            ((11160, 12518, 12519), 1, 'Reduces the mana cost of all spells by $s1%, and ' + CAST % 2 + '.', ()),        # Frost Channeling
            ((30672, 30673, 30674), 1, 'Increases your chance to hit with Fire, Frost and Nature spells by $s1%, and ' + CAST % 2 + '.', ()),
            ((29187, 29189, 29191), 0, 'Reduces the chance your helpful spells and damage over time effects will be dispelled by $s2%, and '
                                       + CAST % 1 + '.', ()),                                                            # Healing Grace
            ((18213, 18372), 1, 'Returns $s3% of your maximum mana if the target is killed by you while you drain its soul. In addition, '
                                + CAST % 2 + '.', ()),                                                                    # Improved Drain Soul
            ((17917, 17918), 1, 'Increases the range of your Destruction spells by $s1%, and ' + CAST % 2 + '.', ()),    # Destructive Reach
            ((16819, 16820), 1, 'Increases the range of your Balance spells and Faerie Fire (Feral) ability by $s1%, and ' + CAST % 2 + '.',
             ()),                                                                                                         # Nature's Reach
            ((17118, 17119, 17120), 0, 'Reduces the chance your helpful spells, Moonfire, and Insect Swarm will be dispelled by $s2%, and '
                                       + CAST % 1 + '.', ()),                                                            # Subtlety
            ((17123, 17124), 0, 'Reduces the cooldown of Tranquility by $s2%, and ' + CAST % 1 + '.', ())):              # Improved Tranquility
        out += _marked(ids, k, _by_ranks(len(ids), 30), MARK_POISED, desc, drop)
    # counter-strike: the melee threat reduction - 5/10/15% (five ranks: 3-15, two: 8/15)
    for ids, k, top, desc in (
            ((29759, 29760, 29761, 29762, 29763), 1, 15, 'Increases Strength by $s1% while in Berserker Stance, and there ' + STRIKE % 2 + '.'),
            ((31879, 31880, 31881), 1, 15, 'Increases the critical strike chance of all Judgements capable of a critical hit by $s1%, and '
                                           + STRIKE % 2 + '.'),                                                          # Fanaticism
            ((48997, 49490, 49491), 0, 15, 'Increases the critical strike chance of Blood Strike, Scourge Strike, Heart Strike and '
                                           'Obliterate by $s2%, and ' + STRIKE % 1 + '.'),                               # Subversion
            ((30892, 30893), 0, 15, 'Reduces the chance you are critically hit by melee and ranged attacks by $s2%, and ' + STRIKE % 1 + '.')):
        out += _marked(ids, k, [round(top * (r + 1) / len(ids)) for r in range(len(ids))], MARK_COUNTER, desc)
    # Spirit Weapons: its threat spell (36591) carries the counter-strike and a bigger guard bar
    weapons = Spell(36591, 36591)
    weapons.effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, 5, misc=MARK_GUARD_BAR).effect(1, EFFECT_APPLY_AURA, AURA_DUMMY, 15, misc=MARK_COUNTER)
    out.append(weapons)
    out.append(Spell(16268, 16268, desc='Gives a chance to parry enemy melee attacks, makes your guard bar $36591s1% bigger, and after you '
                                        'dodge, block or parry an attack your next melee attack within 6 sec deals $36591s2% more damage.'))
    # the guard: dodge / parry / block chance talents make the bar bigger (5% a rank), block value talents refill it faster
    guard = ' Your guard bar is also $s%d%% bigger.'
    refill = ' Your guard bar also refills $s%d%% faster.'
    rows, _ = spell_table()
    for ids, k, mark, per, tail in (
            ((12298, 12724, 12725, 12726, 12727), 2, MARK_GUARD_BAR, 5, guard),      # Shield Specialization
            ((29598, 29599), 2, MARK_GUARD_REFILL, 15, refill),                       # Shield Discipline
            ((20127, 20130, 20135), 2, MARK_GUARD_REFILL, 10, refill),                # Redoubt
            ((13712, 13788, 13789), 2, MARK_GUARD_BAR, 5, guard),                     # Lightning Reflexes
            ((57878, 57880, 57881), 2, MARK_GUARD_BAR, 5, guard),                     # Natural Reaction
            ((17002, 24866), 1, MARK_GUARD_BAR, 5, guard),                            # Feral Swiftness
            ((19549, 19550, 19551), 1, MARK_GUARD_BAR, 5, guard),                     # Improved Aspect of the Monkey
            ((49145, 49495, 49497), 1, MARK_GUARD_BAR, 5, guard)):                    # Spell Deflection
        desc = string_at(rows[ids[0]][DESC]).rstrip() + tail % (k + 1)
        out += _marked(ids, k, [per * (r + 1) for r in range(len(ids))], mark, desc)
    # Catlike Reflexes: all three effects taken - the server knows its ranks, the text says it
    for r, sid in enumerate((34462, 34464, 34465)):
        out.append(Spell(sid, sid, desc='Increases the dodge bonus of your Aspect of the Monkey and Aspect of the Dragonhawk by $s1% and your '
                                        'pet\'s chance to dodge by $s2%. In addition, reduces the cooldown of your Kill Command ability by '
                                        '$/1000;s3 sec. Your guard bar is also ' + str(5 * (r + 1)) + '% bigger.'))
    # Feint: a timed dodge (its threat drop and its area damage reduction as before)
    for sid in FEINT_RANKS:
        text = string_at(rows[sid][DESC]).rstrip()
        out.append(Spell(sid, sid, desc=text + '  For 1 sec after you use it, any telegraphed attack that lands on you is dodged.'))
    return out



def seven_talents():
    return rogue_talents() + dk_talents() + shaman_talents() + warlock_talents()


# ---- buffs that last: a class's long buffs never run out - stats, armor, resistances, attack and
# spell power, the seals, the armors and shields; the party versions too (one cast still covers everyone). They still
# fall off at death (as the Hunter's aspects do) and charges still run out (Inner Fire, the Shaman's shields). Not:
# cooldowns (Bone Shield, Fear Ward, Beacon of Light), utility (Levitate, Water Walking, Unending Breath, Detect
# Invisibility). The Greater Blessings' 30 minutes were their point (they reached only the target's class): they are
# permanent too and reach everyone in the party or raid, whatever the class - Prayer of Fortitude's targets (chose it,
# docs/TALENT_REWORK.md). Battle Shout costs no rage. NPCBots leave a permanent buff alone (their own longer
# durations, their "about to run out" checks: //NikoCraft: buffs last forever).
FOREVER_BUFFS = {      # every rank (the names are checked against Spell.dbc)
    'Battle Shout': [2048, 5242, 6192, 6673, 11549, 11550, 11551, 25289, 47436],
    'Commanding Shout': [469, 47439, 47440],
    'Horn of Winter': [57330, 57623],
    'Mark of the Wild': [1126, 5232, 5234, 6756, 8907, 9884, 9885, 26990, 48469],
    'Gift of the Wild': [21849, 21850, 26991, 48470],
    'Thorns': [467, 782, 1075, 8914, 9756, 9910, 26992, 53307],
    'Arcane Intellect': [1459, 1460, 1461, 10156, 10157, 27126, 42995],
    'Arcane Brilliance': [23028, 27127, 43002],
    'Dalaran Intellect': [61024],
    'Dalaran Brilliance': [61316],
    'Amplify Magic': [1008, 8455, 10169, 10170, 27130, 33946, 43017],
    'Dampen Magic': [604, 8450, 8451, 10173, 10174, 33944, 43015],
    'Focus Magic': [54646],
    'Frost Armor': [168, 7300, 7301],
    'Ice Armor': [7302, 7320, 10219, 10220, 27124, 43008],
    'Mage Armor': [6117, 22782, 22783, 27125, 43023, 43024],
    'Molten Armor': [30482, 43045, 43046],
    'Blessing of Kings': [20217],
    'Blessing of Might': [19740, 19834, 19835, 19836, 19837, 19838, 25291, 27140, 48931, 48932],
    'Blessing of Sanctuary': [20911],
    'Blessing of Wisdom': [19742, 19850, 19852, 19853, 19854, 25290, 27142, 48935, 48936],
    'Seal of Command': [20375],
    'Seal of Corruption': [53736],
    'Seal of Justice': [20164],
    'Seal of Light': [20165],
    'Seal of Righteousness': [20154, 21084],
    'Seal of Vengeance': [31801],
    'Seal of Wisdom': [20166],
    'Power Word: Fortitude': [1243, 1244, 1245, 2791, 10937, 10938, 25389, 48161],
    'Prayer of Fortitude': [21562, 21564, 25392, 48162],
    'Divine Spirit': [14752, 14818, 14819, 25312, 27841, 48073],
    'Prayer of Spirit': [27681, 32999, 48074],
    'Shadow Protection': [976, 10957, 10958, 25433, 48169],
    'Prayer of Shadow Protection': [27683, 39374, 48170],
    'Inner Fire': [588, 602, 1006, 7128, 10951, 10952, 25431, 48040, 48168],
    'Vampiric Embrace': [15286],
    'Lightning Shield': [324, 325, 905, 945, 8134, 10431, 10432, 25469, 25472, 49280, 49281],
    'Water Shield': [24398, 33736, 52127, 52129, 52131, 52134, 52136, 52138, 57960],
    'Earth Shield': [974, 32593, 32594, 49283, 49284],
    'Demon Skin': [687, 696],
    'Demon Armor': [706, 1086, 11733, 11734, 11735, 27260, 47793, 47889],
    'Fel Armor': [28176, 28189, 47892, 47893],
    'Fire Shield': [2947, 8316, 8317, 11770, 11771, 27269, 47983],      # the Imp's
}
FREE_BUFFS = {'Battle Shout'}      # no rage
GREATER_BLESSINGS = {
    'Greater Blessing of Kings': [25898],
    'Greater Blessing of Might': [25782, 25916, 27141, 48933, 48934],
    'Greater Blessing of Sanctuary': [25899],
    'Greater Blessing of Wisdom': [25894, 25918, 27143, 48937, 48938],
}
TARGET_AREA_RAID_CLASS, TARGET_CASTER_AREA_RAID = 61, 56


def timeless(text, ranks):
    """A buff's tooltip without its own duration ($d, or $<id>d of one of its ranks); other spells' durations stay."""
    own = r'\$(?:%s)?d' % '|'.join(str(i) for i in ranks)
    text = re.sub(r'Lasts %s or until' % own, 'Lasts until', text)
    text = re.sub(r'\s*Lasts %s\.' % own, '', text)
    text = re.sub(r' for %s(?=[ .,])' % own, '', text)
    assert not re.search(own + r'\b', text), text
    return text


def buff_changed():
    rows, _ = spell_table()
    out = []
    for name, ranks in FOREVER_BUFFS.items():
        for sid in ranks:
            row = rows[sid]
            assert string_at(row[NAME]) == name, (sid, name)
            s = Spell(sid, sid, desc=timeless(string_at(row[DESC]), ranks),
                      aura_desc=timeless(string_at(row[AURA_DESC]), ranks))
            s.set(DURATION, DURATION_FOREVER)
            if name in FREE_BUFFS:
                s.set(COST, 0).set(204, 0)            # ManaCost, ManaCostPercentage
            out.append(s)
    for name, ranks in GREATER_BLESSINGS.items():
        for sid in ranks:
            row = rows[sid]
            assert string_at(row[NAME]) == name, (sid, name)
            desc = timeless(string_at(row[DESC]), ranks)
            old = 'Gives all members of the raid or group that share the same class with the target the'
            assert old in desc, (sid, desc)
            s = Spell(sid, sid, desc=desc.replace(old, 'Gives everyone in your party or raid the'),
                      aura_desc=timeless(string_at(row[AURA_DESC]), ranks))
            s.set(DURATION, DURATION_FOREVER)
            for k in range(3):
                if row[TARGET_A + k] == TARGET_AREA_RAID_CLASS:
                    s.set(TARGET_A + k, TARGET_CASTER_AREA_RAID)
            out.append(s)
    return out


# ---- Paladin and Priest in tandem (docs/TALENT_REWORK.md, agreed 2026-11-26): their talents reach each other's
# spells. A spell modifier only acts on its own class's spells, so a talent that now reaches the other class carries a
# hidden companion of that class, rank for rank (nikocraft_rework.cpp keeps it in step); the rest is the server's code.
SPELLMOD_PUSHBACK, SPELLMOD_CAST_TIME = 9, 10
AURA_SPELL_CRIT_SCHOOL, AURA_BLOCK_VALUE_PCT = 71, 150
PRIEST_ANY_HEAL = (0x41e00, 0, 0)                  # Healing Focus's: the Priest's healing spells
HOLY_LIGHT = (0x80000000, 0, 0)
HEAL_AND_GREATER_HEAL, GREATER_HEAL = (0x1400, 0, 0), (0x1000, 0, 0)
FLASH_OF_LIGHT_EXORCISM = (0x40000000, 0x2, 0)
PALADIN_GUARDS = (0x2000, 0, 0x104)                # Hand of Sacrifice; Divine Protection, Divine Sacrifice (not Divine Shield)


def priest_passive(spell_id, name, rank, desc, value, icon_spell):
    return passive(spell_id, name, rank, desc, value, icon_spell).set(FAMILY, FAMILY_PRIEST)


def companion_of(spell_id, base, family, effects, charges=None):
    """A hidden copy of a buff or talent for the other class: `effects` k -> (aura, misc, value, mask)."""
    s = Spell(spell_id, base, name=string_at(spell_table()[0][base][NAME]) + ' (in tandem)').set(FAMILY, family).flags((0, 0, 0))
    s.set(ATTR0, s.row[ATTR0] | ATTR0_HIDDEN)
    for k in range(3):
        if k in effects:
            aura, misc, value, mask = effects[k]
            s.effect(k, EFFECT_APPLY_AURA, aura, value, misc=misc, mask=mask)
        else:
            s.no_effect(k)
    if charges is not None:
        s.set(PROC_CHARGES, charges)
    return s


def check_mask(family, mask, names):
    """A companion's mask must catch those spells of the class and no other."""
    rows, _ = spell_table()
    for sid, r in rows.items():
        if r[FAMILY] == family and any(r[FAMILY_FLAGS + k] & mask[k] for k in range(3)):
            assert string_at(r[NAME]) in names, 'mask %r catches %d %s' % (mask, sid, string_at(r[NAME]))
    return mask


def tandem_spells():
    out = []
    # Spiritual Focus (Paladin): your Priest heals' pushback too
    for r, value in enumerate((14, 28, 42, 56, 70)):
        out.append(companion_of(110701 + r, 20205, FAMILY_PRIEST, {0: (AURA_PCT_MOD, SPELLMOD_PUSHBACK, value, PRIEST_ANY_HEAL)}))
    # Divine Fury (Priest): Holy Light 0.1 sec faster a rank
    for r in range(5):
        out.append(companion_of(110706 + r, 18530, FAMILY_PALADIN, {0: (AURA_FLAT_MOD, SPELLMOD_CAST_TIME, -100 * (r + 1), HOLY_LIGHT)}))
    # Aspiration (Priest): Divine Protection, Hand of Sacrifice and Divine Sacrifice come back sooner
    guards = check_mask(FAMILY_PALADIN, PALADIN_GUARDS, {'Divine Protection', 'Hand of Sacrifice', 'Divine Sacrifice'})
    for r in range(2):
        out.append(companion_of(110711 + r, 47507, FAMILY_PALADIN, {0: (AURA_PCT_MOD, SPELLMOD_COOLDOWN, -10 * (r + 1), guards)}))
    # the twins rule (2026-11-26 to 11-27): Holy Power and Holy Specialization - what the weaker added was taken off
    # again. Both count now (OPENED); the aura stays defined so the server can take it off characters that still have it
    out.append(companion_of(110713, 5923, 0, {0: (AURA_SPELL_CRIT_SCHOOL, SCHOOL_HOLY, -1, (0, 0, 0))}))
    # Light's Grace's buff: Greater Heal 0.5 sec faster too
    out.append(companion_of(110714, 31834, FAMILY_PRIEST, {0: (AURA_FLAT_MOD, SPELLMOD_CAST_TIME, -500, GREATER_HEAL)}))
    # Infusion of Light's buffs: Heal and Greater Heal faster too (the next one: a charge)
    for r, value in enumerate((-750, -1500)):
        out.append(companion_of(110715 + r, (53672, 54149)[r], FAMILY_PRIEST,
                                {1: (AURA_FLAT_MOD, SPELLMOD_CAST_TIME, value, HEAL_AND_GREATER_HEAL)}, charges=1))
    # Surge of Light's buff: Flash of Light or Exorcism instant and free too
    out.append(companion_of(110717, 33151, FAMILY_PALADIN, {0: (AURA_PCT_MOD, SPELLMOD_COST, -100, FLASH_OF_LIGHT_EXORCISM),
                                                            1: (AURA_PCT_MOD, SPELLMOD_CAST_TIME, -100, FLASH_OF_LIGHT_EXORCISM),
                                                            2: (AURA_PCT_MOD, SPELLMOD_CRIT_CHANCE, -10000, FLASH_OF_LIGHT_EXORCISM)},
                            charges=1))
    # Bulwark of Faith's block value (while your own Power Word: Shield is on you)
    bulwark = buff(110718, 'Bulwark of Faith', 'Block value increased.', 'Block value increased by $s1%.', 17, DURATION_FOREVER)
    out.append(bulwark.set(FAMILY, FAMILY_PRIEST).effect(0, EFFECT_APPLY_AURA, AURA_BLOCK_VALUE_PCT, 1))
    # the new talents
    out += [priest_passive(110721 + r, 'Twin Lights', r + 1, 'Your Renew on a target makes your Holy Light and Flash of Light on it '
                           '$s1% stronger, and your Holy Shock heal on a target with your Renew renews it.', 5 * (r + 1), 139)
            for r in range(2)]
    out += [priest_passive(110723 + r, 'Bulwark of Faith', r + 1, 'Your Power Word: Shield on yourself raises your block value by $s1%%, '
                           'and Weakened Soul on you lasts %d sec less.' % (2 * (r + 1)), 15 * (r + 1), 17) for r in range(2)]
    out += [priest_passive(110725 + r, 'Dusk and Dawn', r + 1, 'After one of your Holy spells hits, your next Shadow spell deals $s1% '
                           'more damage; after one of your Shadow spells hits, your next Holy spell does.', 5 * (r + 1), 15257)
            for r in range(2)]
    dusk = buff(110727, 'Dusk Falls', 'Your next Shadow spell deals more damage.', 'Your next Shadow spell deals $s1% more damage.', 589,
                DURATION_15S)
    out.append(dusk.set(FAMILY, FAMILY_PRIEST).effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, 1))
    dawn = buff(110728, 'Dawn Breaks', 'Your next Holy spell deals more damage.', 'Your next Holy spell deals $s1% more damage.', 585,
                DURATION_15S)
    out.append(dawn.set(FAMILY, FAMILY_PRIEST).effect(0, EFFECT_APPLY_AURA, AURA_DUMMY, 1))
    return out


def tandem_changed():
    rows, _ = spell_table()
    text = lambda sid: string_at(rows[sid][DESC])         # noqa: E731
    out = []

    def tooltip(sids, old, new, aura=False):
        for sid in sids:
            assert old in text(sid), (sid, old)
            s = Spell(sid, sid, desc=text(sid).replace(old, new))
            if aura and old in string_at(rows[sid][AURA_DESC]):
                s.strings[AURA_DESC] = string_at(rows[sid][AURA_DESC]).replace(old, new)
            out.append(s)

    # Holy Power and Holy Specialization: both count again, as the game has them (opened 2026-11-27, see OPENED)
    tooltip((20205, 20206, 20207, 20209, 20208), 'Flash of Light and Holy Light', 'Flash of Light, Holy Light and your Priest heals')
    tooltip((33150, 33154), 'your next Smite or Flash Heal spell', 'your next Smite, Flash Heal, Flash of Light or Exorcism spell')
    tooltip((53569, 53576), 'Your Holy Shock critical hits reduce the cast time of your next Flash of Light',
            'Your Holy Shock and Priest heal critical effects reduce the cast time of your next Flash of Light, Heal or Greater Heal')
    tooltip((20210, 20212, 20213, 20214, 20215), 'Flash of Light, Holy Light, or Holy Shock heal spell',
            'Flash of Light, Holy Light or Holy Shock heal spell or a Priest heal')
    tooltip((14892, 15362, 15363), 'Prayer of Healing, or Circle of Healing spell',
            'Prayer of Healing, Circle of Healing, Holy Light, Flash of Light or Holy Shock spell')
    tooltip((18530, 18531, 18533, 18534, 18535), 'Heal and Greater Heal spells', 'Heal, Greater Heal and Holy Light spells')
    tooltip((31833, 31835, 31836), 'Gives your Holy Light spell a $h% chance to reduce the cast time of your next Holy Light spell',
            'Gives your Holy Light and Greater Heal spells a $h% chance to reduce the cast time of your next Holy Light or Greater Heal spell')
    tooltip((14748, 14768, 14769), 'your Power Word: Shield by', 'your Power Word: Shield and Sacred Shield by')
    tooltip((47535, 47536, 47537), 'When your Power Word: Shield is completely absorbed',
            'When your Power Word: Shield or Sacred Shield is completely absorbed')
    tooltip((33201, 33202), 'the damage you absorb with Power Word: Shield', 'the damage you absorb with Power Word: Shield or Sacred Shield')
    tooltip((52795, 52797, 52798, 52799, 52800), 'after casting Power Word: Shield,', 'after casting Power Word: Shield, Sacred Shield or Holy '
            'Shield,')
    tooltip((31785, 33776), 'when healed by other friendly targets\' spells.', 'when healed by other friendly targets\' spells, and when '
            'your Power Word: Shield absorbs damage on you.')
    tooltip((47507, 47508), 'Pain Suppression and Penance spells', 'Pain Suppression, Penance, Divine Protection, Hand of Sacrifice and '
            'Divine Sacrifice spells')
    tooltip((47573, 47577, 47578, 51166, 51167), 'your damage done by your Mind Flay and Mind Blast',
            'your damage done by your Mind Flay, Mind Blast, Exorcism and Judgements')
    tooltip((53486, 53488), 'and when your melee attacks critically hit', 'and when your melee attacks or Mind Blast critically hit')
    tooltip((15257, 15331, 15332), 'Your Shadow damage spells have', 'Your Shadow damage spells, Judgements and Exorcism have')
    for s in out[-3:]:
        s.strings[DESC] += ' Each application also increases your Holy damage by 1%.'
    tooltip((33191, 33192, 33193), 'Your Shadow Word: Pain, Mind Flay and Vampiric Touch spells',
            'Your Shadow Word: Pain, Mind Flay and Vampiric Touch spells and your Judgements')
    # Vampiric Embrace: Holy damage too (on top of its buff that lasts: merged())
    ve = Spell(15286, 15286, desc=timeless(text(15286), [15286]).replace('single-target Shadow spell damage', 'single-target Shadow or '
                                                                         'Holy spell damage'),
               aura_desc=string_at(rows[15286][AURA_DESC]).replace('single-target Shadow spell damage caused by casting priest',
                                                                   'single-target Shadow or Holy spell damage you deal'))
    out.append(ve)
    return out


def tandem_talents():
    return [
        Talent(410, range(110721, 110723)),      # Priest Holy: Healing Focus -> Twin Lights
        Talent(350, range(110723, 110725)),      # Discipline: Improved Mana Burn -> Bulwark of Faith
        Talent(542, range(110725, 110727)),      # Shadow: Improved Psychic Scream -> Dusk and Dawn
    ]


def class_spells():
    """class -> the ids of the rework's new spells of that class. The spell book files a spell under its class from
    the client's skill tables; the new spells have no rows there, so the client patch adds them (build.py)."""
    return {1: [s.id for s in warrior_spells()], 2: [s.id for s in paladin_spells()],
            3: [s.id for s in hunter_spells()], 4: [s.id for s in rogue_spells()], 5: [s.id for s in tandem_spells()
                                                                                      if s.row[FAMILY] == FAMILY_PRIEST],
            6: [s.id for s in dk_spells()], 7: [s.id for s in shaman_spells()], 9: [s.id for s in warlock_spells()]}


THREAT = [(110123, 770, 1.0, 0.0)]     # Twin Slam: Shield Slam's threat
# the rework's spell scripts (scripts/Custom/nikocraft_rework_script.cpp): the tandem's absorbs - Sacred Shield's
# shield (Reflective Shield, Rapture) and Power Word: Shield, every rank (Spiritual Attunement)
SCRIPT_NAMES = [(58597, 'spell_nikocraft_sacred_ward_tandem'), (-17, 'spell_nikocraft_pw_shield_tandem')]


def check(new_spells):
    """New names must not be the name of one of the game's spells (two auras of one name confuse)."""
    rows, _ = spell_table()
    taken = {string_at(r[NAME]) for sid, r in rows.items() if sid < 110000}
    allowed = {'Blade Wall', 'Victory Rush'}     # Victory Rush: its heal, no aura - named so in the combat log
    for s in new_spells:
        name = s.strings[NAME]
        if name in taken and s.id >= 110000 and name not in allowed:
            raise SystemExit('%d: the name %r is taken by a spell of the game' % (s.id, name))


# ---- outputs ------------------------------------------------------------------------------------------------------
def _sql_value(field, value, strings):
    if field in STRING_FIELDS:
        block = max(b for b in STRING_BLOCKS if b <= field)
        text = strings[block] if field == block else ''
        return "'" + text.replace('\\', '\\\\').replace("'", "''") + "'"
    if field in FLOATS:
        return repr(round(struct.unpack('<f', struct.pack('<i', value))[0], 6))
    if field in UNSIGNED:
        return str(value & 0xFFFFFFFF)
    return str(value)


# Opened 2026-11-27: the talents rule 3 and the "+damage %" round had narrowed to their own class's spells (Cruelty,
# Conviction, Malice, Murder, Arcane Instability, Holy Power, Sheath of Light, the Holy and Nature converters...) are the
# game's own again - they work on everything, Classless spells and other classes' included, and every class's copy adds
# up. Their rows - talent ranks and the buffs they trigger - used to be written here; now they're taken out of spell_dbc,
# so the game's own (the DBC) count again. What the server still adds on top: Focused Fire's damage (the game's dummy was
# never read) and Master Tactician's melee trigger. The game's own class-wide talents (Impale, Spell Power, Ruin...)
# reach other classes' spells too - the server does that (OPEN_TALENTS in nikocraft_rework.cpp,
# NikoCraft.Talents.OpenClassWide).
OPENED = (
    5923, 5924, 5925, 5926, 11115, 11151, 11367, 11368, 12320, 12852, 12853, 12855, 12856, 12952, 12953, 13705,
    13832, 13843, 13844, 13845, 14138, 14139, 14140, 14141, 14142, 14158, 14159, 14889, 15008, 15009, 15010, 15011,
    15058, 15059, 15060, 16178, 16210, 16211, 16212, 16213, 16255, 16302, 16303, 16304, 16305, 17069, 17070, 17071,
    17072, 17073, 18073, 18093, 18096, 18174, 18175, 18176, 19426, 19427, 19429, 19430, 19431, 20117, 20118, 20119,
    20120, 20121, 25829, 29082, 29084, 29086, 29177, 29178, 29179, 29180, 29438, 29439, 29440, 30160, 30165, 30242,
    30245, 30246, 30247, 30248, 30867, 30868, 30869, 31584, 31585, 31586, 31587, 31588, 31638,
    31639, 31640, 31674, 31675, 31676, 31677, 31678, 31837, 31838, 31839, 31840, 31841, 31858, 31859, 31860, 31866,
    31867, 31868, 32043, 32477, 32483, 32484, 33142, 33145, 33146, 33186, 33190, 33589, 33590, 33591, 33592, 33596,
    33872, 33873, 33881, 33882, 33883, 34293, 34295, 34296, 34471, 34485, 34486, 34487, 34488, 34489, 34692, 34935,
    34938, 34939, 35396, 35397, 45234, 45243, 45244, 47236, 47237, 47238, 47239, 47240, 48506, 48510, 48511, 48962,
    48987, 48988, 49140, 49477, 49478, 49479, 49480, 49503, 49504, 49567, 49568, 49661, 49662, 49663, 49664, 50447,
    50448, 50449, 51099, 51160, 51161, 51554, 51555, 51708, 51709, 51710, 51711, 51712, 53501, 53502, 53503, 53556,
    53557, 53590, 53591, 53592, 53620, 53621, 53622, 63243, 63244, 63245, 63583, 63646, 63647, 63648, 63649, 63650,
    66799, 66800, 66801, 66802, 66803, 66814, 66815, 66816, 66817,
)


def server_sql():
    new = spells()
    check(new)
    rows = new + changed_spells()
    reopened = [i for i in OPENED if i not in {s.id for s in rows}]
    assert len(reopened) == len(OPENED), 'a spell in OPENED is changed again: %s' % sorted(set(OPENED) - set(reopened))
    out = ['-- NikoCraft talent rework (docs/TALENT_REWORK.md) - generated by tools/talents/rework.py, do not edit by hand.',
           '-- The spells and talents it adds or changes; their effects are in game/AI/NpcBots/nikocraft_rework.cpp.', '']
    ids = ','.join(str(s.id) for s in rows)
    out.append('DELETE FROM `spell_dbc` WHERE `ID` IN (%s);' % ids)
    out.append('INSERT INTO `spell_dbc` VALUES')
    out.append(',\n'.join('(' + ','.join(_sql_value(f, v, s.strings) for f, v in enumerate(s.row)) + ')' for s in rows) + ';')
    out.append('-- the talents opened again (OPENED): the game\'s own rows count, not an earlier version of the rework\'s')
    out.append('DELETE FROM `spell_dbc` WHERE `ID` IN (%s);' % ','.join(map(str, OPENED)))
    out.append('')
    tal = talents()
    out.append('DELETE FROM `talent_dbc` WHERE `ID` IN (%s);' % ','.join(str(t.id) for t in tal))
    out.append('INSERT INTO `talent_dbc` VALUES')
    out.append(',\n'.join('(' + ','.join(str(v) for v in t.row) + ')' for t in tal) + ';')
    out.append('')
    out.append('DELETE FROM `spell_script_names` WHERE `ScriptName` IN (%s);' % ','.join("'%s'" % n for _, n in SCRIPT_NAMES))
    out.append('INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES ' +
               ','.join("(%d, '%s')" % s for s in SCRIPT_NAMES) + ';')
    out.append('')
    out.append('DELETE FROM `spell_threat` WHERE `entry` IN (%s);' % ','.join(str(t[0]) for t in THREAT))
    out.append('INSERT INTO `spell_threat` (`entry`, `flatMod`, `pctMod`, `apPctMod`) VALUES ' +
               ','.join('(%d, %d, %s, %s)' % t for t in THREAT) + ';')
    return '\n'.join(out) + '\n'


def client_spells():
    """id -> (row, strings) for the client's Spell.dbc: the new spells, and the changed ones of the game."""
    return {s.id: (s.row, s.strings) for s in spells() + changed_spells() + client_only_spells()}


def client_talents():
    return {t.id: t.row for t in talents()}


def main():
    sql = server_sql()
    os.makedirs(os.path.dirname(SQL_OUT), exist_ok=True)
    with open(SQL_OUT, 'w', encoding='utf8', newline='\n') as f:
        f.write(sql)
    print('Talent rework: %d new spells, %d changed, %d talents -> %s' % (len(spells()), len(changed_spells()), len(talents()), SQL_OUT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
