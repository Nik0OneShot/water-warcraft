"""
Telegraphs (docs/TELEGRAPHS.md): the spell the game shows while a creature winds up a swing.

  - Swing (111100): the wind-up of a creature's melee swing - a cast on itself, so the cast bar shows on your target
    frame and the creature commits (it neither moves nor turns). The server sets its cast time per swing (35% of the
    attack time, 1-1.5 sec) and, when it ends, lets the swing land if its target is still in front of it
    (sylcore game/AI/NpcBots/nikocraft_telegraph.cpp; the spell script spell_nikocraft_swing). Its look is the
    creature Slam's wind-up; it stays out of the combat log (a line for every swing would drown it).
  - The other swings - the same wind-up, named
    on the cast bar: Heavy Blow (111101: half a second longer, hits hard), Crushing Blow (111102: a tank buster - no
    guard stops it, dodge it; elites, rares and bosses), Flurry (111103: three quick strikes after one wind-up).
  - What the fight does to the creature: Exposed (111104: after a heavy blow or a Crushing Blow it is off guard - takes
    30% more damage for a moment), Off Balance (111105: its attacks perfectly dodged or blocked - a stack each, 5% more
    damage taken a stack; at three it is Staggered), Staggered (111106: stunned and 30% more damage taken).
  - Moves by creature type (111110-111120): a signature move each kind of creature uses every
    10-16 sec of a fight (not bosses: their scripts have theirs) - a real spell with its shape, warned and dodged as any:
    Lunge, Maul, Gore, Web Spit, Dive, Stomp, Shield Bash, Grasp, Eruption, Wing Buffet, Step Back (a caster's hop away
    from you). The server picks the move by the creature's type and family (nikocraft_telegraph.cpp MoveOf).

Spells get their telegraphs from their own data on the server - nothing to write for them here.

One source for both sides: the server's SQL (spell_dbc, spell_script_names) and the client patch
(tools/client-patch/build.py reads client_spells()).

Run:  python tools\\telegraphs\\telegraphs.py      (writes the SQL; deploy runs it)
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'talents'))
import rework as rw  # noqa: E402  (the spell rows: tools/talents/rework.py's builder)
sys.path.insert(0, HERE)
import ground  # noqa: E402  (the shapes on the ground under an attack: their creatures and display rows go in this SQL)

SQL_OUT = os.path.join(ROOT, 'sylcore', 'SylCore-WoTLK', 'data', 'sql', 'custom', 'db_world',
                       '2026_11_27_04_nikocraft_telegraphs.sql')

SWING = 111100                                       # sylcore nikocraft_telegraph.h SPELL_SWING
HEAVY_BLOW, CRUSHING_BLOW, FLURRY = 111101, 111102, 111103    # ... SPELL_HEAVY_BLOW, SPELL_CRUSHING_BLOW, SPELL_FLURRY
EXPOSED, OFF_BALANCE, STAGGERED = 111104, 111105, 111106     # ... SPELL_EXPOSED, SPELL_OFF_BALANCE, SPELL_STAGGERED
# mob mentality: a pack's leader, a pack that lost its nerve, a creature fighting desperately
PACK_LEADER, SHAKEN, DESPERATE = 111107, 111108, 111109        # ... SPELL_PACK_LEADER, SPELL_SHAKEN, SPELL_DESPERATE
AURA_DUMMY, AURA_MOD_MELEE_HASTE, AURA_MOD_DAMAGE_PERCENT_DONE = 4, 138, 79
GUARDING = 111130                                    # sylcore nikocraft_tanking.h SPELL_GUARDING: the guard key held
GUARDING_PARRY = 111131                              # ... SPELL_GUARDING_PARRY: the same, a parrying guard (its look)
SPELL_VISUAL = 131                                   # Spell.dbc SpellVisual[0] (and [1] after it)
AURA_MOD_DECREASE_SPEED = 33
# the icons (from the game's own spells): Mortal Strike, Shockwave, Blade Flurry, Expose Armor, Concussion Blow, Bash
ICON_OF = {HEAVY_BLOW: 12294, CRUSHING_BLOW: 46968, FLURRY: 13877, EXPOSED: 8647, OFF_BALANCE: 12809, STAGGERED: 5211,
           PACK_LEADER: 17007, SHAKEN: 5246, DESPERATE: 12292,
           GUARDING: 2565, GUARDING_PARRY: 5277}
AURA_STUN, AURA_DAMAGE_TAKEN_PCT = 12, 87
MECHANIC_STUN = 12
# the moves by creature type (sylcore nikocraft_telegraph.h SPELL_LUNGE ...)
LUNGE, MAUL, GORE, WEB_SPIT, DIVE, STOMP, SHIELD_BASH, GRASP, ERUPTION, WING_BUFFET, STEP_BACK = range(111110, 111121)
CAST_TIME = 28                                       # Spell.dbc CastingTimeIndex
CAST_2S = 5                                          # SpellCastTimes: 2 sec (the caster pace brings it to 1.33)
RANGE_MELEE, RANGE_25 = 2, 34                        # SpellRange: 5 yd, 25 yd
RADIUS = {3: 15, 5: 8, 6: 29, 7: 37, 8: 14}          # SpellRadius ids by yards
DURATION_2S, DURATION_3S = 39, 27                    # SpellDuration
TARGET_SRC_AREA_ENEMY, TARGET_DEST_AREA_ENEMY, TARGET_DEST_DEST, TARGET_SRC_CASTER, TARGET_CONE_ENEMY = 15, 16, 87, 22, 104   # (18 is the caster's own spot)
EFFECT_KNOCK_BACK, EFFECT_INTERRUPT = 98, 68
AURA_ROOT = 26
SCHOOL_NATURE = 8
# the icons: Pounce, Maul, Gore, Web, Dive, War Stomp, Shield Bash, Entangling Roots, Earth Shock, Wing Buffet, Blink
MOVE_ICON = {LUNGE: 9005, MAUL: 6807, GORE: 35290, WEB_SPIT: 4167, DIVE: 23146, STOMP: 20549, SHIELD_BASH: 72,
             GRASP: 339, ERUPTION: 8042, WING_BUFFET: 18500, STEP_BACK: 1953}
TUMBLE = 111014                                      # the players' dodge: its row is tools/classless/classless.py's, its script here
CREATURE_SLAM = 52026                                # a creature's Slam: a 1.5 sec melee wind-up - its look
RANGE_SELF = 1
EFFECT_DUMMY = 3
GCD_CATEGORY, GCD, MANA_COST_PCT = 205, 206, 204
SPELL_LEVEL, BASE_LEVEL, MAX_LEVEL = 39, 38, 37
DMG_CLASS_MELEE, SCHOOL_MASK, SCHOOL_PHYSICAL = 2, 225, 1
ATTR0_DO_NOT_LOG = 0x100                             # out of the combat log
ATTR0_HIDDEN = 0x80
ATTR3_REQUIRES_MAIN_HAND_WEAPON = 0x400


def swing():
    s = rw.Spell(SWING, CREATURE_SLAM, 'Swing', '', 'Winds up a swing at its target - step out of the way.', '')
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0).set(GCD_CATEGORY, 0).set(GCD, 0)
    s.set(rw.RANGE, RANGE_SELF).set(rw.DURATION, 0).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0)
    s.set(rw.DMG_CLASS, DMG_CLASS_MELEE).set(SCHOOL_MASK, SCHOOL_PHYSICAL)
    s.set(rw.ATTR0, (s.row[rw.ATTR0] | ATTR0_DO_NOT_LOG) & ~ATTR0_HIDDEN)
    s.set(rw.ATTR3, s.row[rw.ATTR3] & ~ATTR3_REQUIRES_MAIN_HAND_WEAPON)  # beasts swing too: no weapon needed
    s.set(rw.ITEM_CLASS, -1).set(rw.ITEM_SUBCLASS, 0).set(rw.ITEM_INVTYPES, 0)
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    s.effect(0, EFFECT_DUMMY, dice=0, target=rw.TARGET_CASTER)   # the server lands (or not) the swing
    return s.no_effect(1).no_effect(2)


def swing_like(spell_id, name, desc):
    """Another swing: the same wind-up, its own name and icon on the cast bar."""
    s = swing()
    s.id = spell_id
    s.row[0] = spell_id
    s.strings[rw.NAME] = name
    s.strings[rw.DESC] = desc
    return s.set(rw.ICON, rw.spell_table()[0][ICON_OF[spell_id]][rw.ICON])


def debuff(spell_id, name, aura_desc, effects, stack=0, mechanic=0):
    """A debuff the server puts on a creature (its duration set as it is put on)."""
    s = rw.Spell(spell_id, rw.BUFF_BASE, name, '', aura_desc, aura_desc)
    s.set(rw.POWER, 0).set(rw.COST, 0).set(MANA_COST_PCT, 0)
    s.set(rw.RECOVERY, 0).set(rw.CATEGORY, 0).set(rw.CATEGORY_RECOVERY, 0).set(GCD_CATEGORY, 0).set(GCD, 0)
    s.set(rw.RANGE, RANGE_SELF).set(rw.DURATION, rw.DURATION_10S).set(rw.FAMILY, 0).flags((0, 0, 0))
    s.set(SPELL_LEVEL, 1).set(BASE_LEVEL, 1).set(MAX_LEVEL, 0).set(rw.STACK, stack).set(rw.MECHANIC, mechanic)
    s.set(rw.DISPEL, 0).set(rw.PROC_FLAGS, 0).set(rw.PROC_CHANCE, 0).set(rw.PROC_CHARGES, 0)
    s.set(rw.ICON, rw.spell_table()[0][ICON_OF[spell_id]][rw.ICON])
    s.set(rw.RANK, 0).strings[rw.RANK] = ''
    for k in range(3):
        s.no_effect(k)
    for k, (aura, value, misc) in enumerate(effects):
        s.effect(k, rw.EFFECT_APPLY_AURA, aura=aura, value=value, misc=misc, target=rw.TARGET_CASTER)
    return s


def move(spell_id, name, desc, shape, yards, effects, duration=0):
    """A move by creature type: a wind-up (a 2 sec cast, the caster pace's 1.33 - never under the time to walk out of
    its shape), its shape from its targets - shape 'dest' (a circle where you stood: cast at your spot), 'cone' (in front
    of it), 'around' (a circle around it), 'self' (no shape: a move of its own). effects: [(effect, aura, value, misc)]."""
    s = swing()
    s.id = spell_id
    s.row[0] = spell_id
    s.strings[rw.NAME] = name
    s.strings[rw.DESC] = desc
    s.set(rw.ICON, rw.spell_table()[0][MOVE_ICON[spell_id]][rw.ICON])
    s.set(rw.ATTR0, s.row[rw.ATTR0] & ~ATTR0_DO_NOT_LOG)       # its hits in the combat log, as a spell's
    s.set(CAST_TIME, CAST_2S if shape != 'self' else 1).set(rw.DURATION, duration)
    s.set(rw.RANGE, {'dest': RANGE_25, 'cone': RANGE_MELEE, 'around': RANGE_SELF, 'self': RANGE_SELF}[shape])
    targets = {'dest': (TARGET_DEST_DEST, TARGET_DEST_AREA_ENEMY), 'cone': (TARGET_CONE_ENEMY, 0),
               'around': (TARGET_SRC_CASTER, TARGET_SRC_AREA_ENEMY), 'self': (rw.TARGET_CASTER, 0)}[shape]
    for k in range(3):
        s.no_effect(k)
    for k, (effect, aura, value, misc) in enumerate(effects):
        s.effect(k, effect, aura=aura, value=value, misc=misc, target=targets[0])
        s.set(rw.TARGET_B + k, targets[1])
        if yards:
            s.set(rw.RADIUS + k, RADIUS[yards])
    return s


def moves():
    weapon = rw.EFFECT_WEAPON_PERCENT
    return [
        move(LUNGE, 'Lunge', 'Leaps onto where you stand - step off the spot.', 'dest', 3, [(weapon, 0, 150, 0)]),
        move(MAUL, 'Maul', 'Mauls everything in front of it - get out of the way.', 'cone', 7, [(weapon, 0, 170, 0)]),
        move(GORE, 'Gore', 'Charges onto where you stand, throwing back whoever is there.', 'dest', 3,
             [(weapon, 0, 120, 0), (EFFECT_KNOCK_BACK, 0, 60, 100)]),
        move(WEB_SPIT, 'Web Spit', 'Spits a web where you stand: caught, you are held fast for 3 sec.', 'dest', 3,
             [(weapon, 0, 30, 0), (rw.EFFECT_APPLY_AURA, AURA_ROOT, 0, 0)], duration=DURATION_3S),
        move(DIVE, 'Dive', 'Dives onto where you stand - step off the spot.', 'dest', 3, [(weapon, 0, 140, 0)]),
        move(STOMP, 'Stomp', 'Stomps the ground around it, throwing back whoever is close.', 'around', 6,
             [(weapon, 0, 130, 0), (EFFECT_KNOCK_BACK, 0, 50, 80)]),
        move(SHIELD_BASH, 'Shield Bash', 'Bashes whoever is in front of it - a spell being cast is cut short.', 'cone', 5,
             [(weapon, 0, 80, 0), (EFFECT_INTERRUPT, 0, 0, 0)], duration=DURATION_2S),
        move(GRASP, 'Grasp', 'The ground grasps where you stand: caught, you are held fast for 2 sec.', 'dest', 3,
             [(weapon, 0, 40, 0), (rw.EFFECT_APPLY_AURA, AURA_ROOT, 0, 0)], duration=DURATION_2S),
        move(ERUPTION, 'Eruption', 'The ground erupts where you stand - step off the spot.', 'dest', 3, [(weapon, 0, 150, 0)]),
        move(WING_BUFFET, 'Wing Buffet', 'Buffets everything in front of it, throwing it back.', 'cone', 8,
             [(weapon, 0, 100, 0), (EFFECT_KNOCK_BACK, 0, 70, 120)]),
        move(STEP_BACK, 'Step Back', 'Hops away from whoever crowds it.', 'self', 0, [(EFFECT_DUMMY, 0, 0, 0)]),
    ]


def spells():
    return with_looks(moves() + [swing(),
            swing_like(HEAVY_BLOW, 'Heavy Blow', 'Winds up a heavy blow - it hits hard: step out of the way, or guard it.'),
            swing_like(CRUSHING_BLOW, 'Crushing Blow', 'Winds up a blow no guard can stop - dodge it!'),
            swing_like(FLURRY, 'Flurry', 'Winds up a flurry of three quick strikes - step out of the way.'),
            debuff(EXPOSED, 'Exposed', 'Off guard after a big attack: takes $s1% more damage.',
                   [(AURA_DAMAGE_TAKEN_PCT, 30, rw.SCHOOL_ALL)]),
            debuff(OFF_BALANCE, 'Off Balance', 'Its attacks were perfectly dodged or blocked: takes $s1% more damage a stack - '
                   'at three, it is Staggered.', [(AURA_DAMAGE_TAKEN_PCT, 5, rw.SCHOOL_ALL)], stack=3),
            debuff(STAGGERED, 'Staggered', 'Staggered: stunned, and takes $s2% more damage.',
                   [(AURA_STUN, 0, 0), (AURA_DAMAGE_TAKEN_PCT, 30, rw.SCHOOL_ALL)], mechanic=MECHANIC_STUN),
            debuff(PACK_LEADER, 'Pack Leader', 'Leads its pack: they follow its call - if it falls, they lose their nerve.',
                   [(AURA_DUMMY, 0, 0)]),
            debuff(SHAKEN, 'Shaken', 'Its pack is losing its nerve: it hesitates - attacks $s1% slower.',
                   [(AURA_MOD_MELEE_HASTE, -15, 0)]),
            debuff(DESPERATE, 'Desperate', 'Badly hurt with nowhere to run: deals $s1% more damage and rests less between attacks.',
                   [(AURA_MOD_DAMAGE_PERCENT_DONE, 15, 127)]),
            guarding(GUARDING, 'Guarding: blocks attacks from in front. Movement speed reduced by $s1%.'),
            guarding(GUARDING_PARRY, 'Guarding: parries attacks from in front. Movement speed reduced by $s1%.')])


def guarding(spell_id, desc):
    """The guard key held (commitment - you walk slower while guarding; and others see you guard -
    a shield held up, or a parrying stance): on while the key is down, put on and taken off by the server
    (nikocraft_tanking.cpp UpdateGuardingAura)."""
    s = debuff(spell_id, 'Guarding', desc, [(AURA_MOD_DECREASE_SPEED, -40, 0)])
    return s.set(rw.DURATION, rw.DURATION_FOREVER)

# ---- the looks ----
# Every swing kind and move had the creature Slam's look - Slam has no wind-up look (only its hit), so a creature
# winding up just stood there. Each attack now has its own, made of the game's own pieces: new SpellVisualKit rows
# (an animation, effects on hands / feet / chest, a sound, a camera shake) and SpellVisual rows (the wind-up - the
# "precast" kit, looping while the cast bar runs - the hit, the impact on whoever is hit, a state while an aura is on).
# The server plays a few kits itself (nikocraft_telegraph.h KIT_*): a swing's impact on whoever it lands on, the
# dodge / guard feedback.
VISUAL_KIT_FIELDS, VISUAL_FIELDS = 38, 32
KIT_FIRST, VISUAL_FIRST = 15600, 16700               # past the client's own (15542, 16679)
# SpellVisualKit fields
K_START_ANIM, K_ANIM, K_HEAD, K_CHEST, K_BASE, K_LHAND, K_RHAND = 1, 2, 3, 4, 5, 6, 7
K_WORLD, K_SOUND, K_SHAKE = 14, 15, 16
# SpellVisual fields
V_PRECAST, V_CAST, V_IMPACT, V_STATE = 1, 2, 3, 4
# animations (AnimationData.dbc)
A_READY_ABILITY, A_READY_SPELL_OMNI, A_SPECIAL_2H, A_EMOTE_ROAR, A_SHIELD_BLOCK = 56, 52, 58, 74, 24
# effects (SpellVisualEffectName.dbc) taken from the game's spells
E_DEATH_WISH_HAND = 2202                             # Death Wish: red glowing hands
E_SHADOW_PRECAST_BASE = 1703                         # Killing Spree's state: a purple swirl at the feet
E_SHADOWFLAME_HAND = 4310                            # Shadowflame's precast: purple fire in the hands
E_SHADOW_PRECAST_HAND = 0                            # (looked up: Shadow Bolt's precast hands)
E_ADRENALINE_BASE = 0                                # (looked up: Adrenaline Rush's swirl at the feet)
E_SLAM_IMPACT_CHEST = 1034                           # Slam's impact: sparks on the chest
E_DECISIVE_CHEST = 481                               # Mortal Strike's impact
E_SHOCKWAVE_IMPACT = 4057
E_DEMO_SHOUT_BASE = 377
# sounds (SoundEntries.dbc)
S_PHYSICAL_CAST, S_SWING_SPECIAL, S_BULL_RUSH, S_RAID_WARNING = 48, 3091, 3339, 8959
S_GROWL, S_BEAR_ATTACKS, S_WING_FLAP_SMALL, S_WING_FLAP_HUGE, S_PRECAST_SHADOW = 3960, 5735, 5214, 5059, 745
S_DECISIVE, S_PARRY_METAL, S_WOOSH, S_HOLY_UBER, S_SHIELD_WALL = 3218, 998, 12861, 10015, 3094
# camera shakes (CameraShakes.dbc): a short strong one, a short middling one
SHAKE_BIG, SHAKE_MID = 82, 11

# the kits (their ids: KIT_FIRST + index; sylcore nikocraft_telegraph.h KIT_* mirror the ones the server plays)
KIT_NAMES = ['windup_light', 'windup_heavy', 'windup_flurry', 'windup_crushing', 'hit_crushing', 'impact_light',
             'impact_crushing', 'windup_growl', 'windup_maul', 'windup_quiet', 'windup_dive', 'cast_stomp',
             'windup_grasp', 'windup_wing', 'state_off_balance', 'state_guard_block', 'state_guard_parry',
             'feedback_perfect', 'feedback_dodge', 'feedback_tumble', 'feedback_block']
KIT = {name: KIT_FIRST + i for i, name in enumerate(KIT_NAMES)}
VISUAL_NAMES = ['swing', 'heavy', 'crushing', 'flurry', 'lunge', 'maul', 'gore', 'web_spit', 'dive', 'stomp',
                'shield_bash', 'grasp', 'eruption', 'wing_buffet', 'exposed', 'off_balance', 'staggered',
                'guard_block', 'guard_parry']
VISUAL = {name: VISUAL_FIRST + i for i, name in enumerate(VISUAL_NAMES)}
STEP_BACK_VISUAL = 263                               # Blink's, as it is


def _dbc(name):
    import struct
    data = open(os.path.join(ROOT, 'repack', 'data', 'dbc', name), 'rb').read()
    _, n, fields, size, _ = struct.unpack_from('<4s4I', data, 0)
    return {r[0]: list(r) for r in (struct.unpack_from('<%dI' % fields, data, 20 + i * size) for i in range(n))}


def _looks():
    kits, visuals = _dbc('SpellVisualKit.dbc'), _dbc('SpellVisual.dbc')
    shadow_hand = kits[114][K_LHAND]                 # Shadow Bolt's precast hands
    adrenaline = kits[3853][K_BASE]                  # Adrenaline Rush's swirl
    blink_flash = kits[3394][K_CHEST]                # Blink's flash on the chest

    def kit(src, **f):
        row = list(kits[src])
        for key, value in f.items():
            row[globals()['K_' + key.upper()]] = value & 0xFFFFFFFF
        return row
    NONE = -1
    rows = {
        # the swings' wind-ups: the ready pose (the game's own Concussion Blow wind-up, kit 43), each its sound
        'windup_light': kit(43, sound=S_PHYSICAL_CAST),
        'windup_heavy': kit(43, lhand=E_DEATH_WISH_HAND, rhand=E_DEATH_WISH_HAND, sound=S_SWING_SPECIAL),
        'windup_flurry': kit(43, base=adrenaline, sound=S_BULL_RUSH),
        # the tank buster: a roar, a purple swirl at its feet and purple fire in its hands, the raid warning's chime
        'windup_crushing': kit(43, start_anim=A_EMOTE_ROAR, base=E_SHADOW_PRECAST_BASE, lhand=E_SHADOWFLAME_HAND,
                               rhand=E_SHADOWFLAME_HAND, sound=S_RAID_WARNING),
        # ... its blow: Shockwave's crack across the ground, an overhead smash, the ground shaking
        'hit_crushing': kit(9854, anim=A_SPECIAL_2H, shake=SHAKE_MID),
        # on whoever a swing lands on (the server plays these): sparks; a Crushing Blow's burst and a strong shake
        'impact_light': kit(1666, anim=NONE, chest=E_SLAM_IMPACT_CHEST),
        'impact_crushing': kit(9855, chest=E_DECISIVE_CHEST, sound=S_DECISIVE, shake=SHAKE_BIG),
        # the moves' wind-ups
        'windup_growl': kit(43, sound=S_GROWL),
        'windup_maul': kit(43, start_anim=A_EMOTE_ROAR, base=E_DEMO_SHOUT_BASE, sound=S_BEAR_ATTACKS),
        'windup_quiet': kit(43),
        'windup_dive': kit(43, sound=S_WING_FLAP_SMALL),
        'cast_stomp': kit(5089, shake=SHAKE_MID),     # War Stomp's, the ground shaking
        'windup_grasp': kit(43, anim=A_READY_SPELL_OMNI, lhand=shadow_hand, rhand=shadow_hand, sound=S_PRECAST_SHADOW),
        'windup_wing': kit(4009, sound=S_WING_FLAP_HUGE),
        # openings and the guard: states while their aura is on
        'state_off_balance': kit(1564, sound=0),     # Dazed's dizziness, without its chime on every stack
        # (no animation)
        'state_guard_block': kit(3053, anim=NONE),   # Shield Block's glow and sound
        'state_guard_parry': kit(43, anim=NONE, sound=S_PARRY_METAL),   # a clang as it comes up
        # feedback on you (the server plays these): a perfect guard - sparks and a clang; a dodge - a whoosh; an
        # attack tumbled through - a chime and a flash; a plain guard - the clang
        'feedback_perfect': kit(1666, anim=NONE, chest=E_SLAM_IMPACT_CHEST, sound=S_PARRY_METAL),
        'feedback_dodge': kit(43, anim=NONE, sound=S_WOOSH),
        'feedback_tumble': kit(43, anim=NONE, chest=blink_flash, sound=S_HOLY_UBER),
        'feedback_block': kit(43, anim=NONE, sound=S_SHIELD_WALL),
    }
    kit_rows = []
    for name in KIT_NAMES:
        row = rows[name]
        row[0] = KIT[name]
        kit_rows.append(row)

    def visual(**k):
        row = list(visuals[2719])                    # Concussion Blow's, its kits replaced
        row[V_PRECAST:V_STATE + 1] = [0, 0, 0, 0]
        for key, value in k.items():
            row[globals()['V_' + key.upper()]] = value
        return row
    vrows = {
        'swing': visual(precast=KIT['windup_light']),
        'heavy': visual(precast=KIT['windup_heavy'], cast=324),           # Mortal Strike's swing, weapon trail and all
        'crushing': visual(precast=KIT['windup_crushing'], cast=KIT['hit_crushing']),
        'flurry': visual(precast=KIT['windup_flurry'], cast=324),
        'lunge': visual(precast=KIT['windup_growl'], cast=44, impact=220),   # Charge's trail and dust; a bloody bite
        'maul': visual(precast=KIT['windup_maul'], cast=268, impact=290),    # the game's Maul
        'gore': visual(precast=KIT['windup_growl'], cast=44, impact=220),
        'web_spit': visual(precast=KIT['windup_quiet'], cast=788, state=746),   # a throw; the web on you while held
        'dive': visual(precast=KIT['windup_dive'], cast=395, impact=5930),   # a rush; dust where it lands
        'stomp': visual(precast=KIT['windup_quiet'], cast=KIT['cast_stomp']),
        'shield_bash': visual(precast=KIT['windup_quiet'], cast=468, impact=83),   # the game's Shield Bash
        'grasp': visual(precast=KIT['windup_grasp'], cast=118, state=66),   # roots on you while held
        'eruption': visual(precast=36, cast=3054, impact=3055),              # Earth Shock's
        'wing_buffet': visual(precast=KIT['windup_wing'], cast=13377, impact=5930),
        'exposed': visual(state=2950),               # a mark over its head: your opening
        'off_balance': visual(state=KIT['state_off_balance']),
        'staggered': visual(state=349),              # stunned: the stars
        'guard_block': visual(state=KIT['state_guard_block']),
        'guard_parry': visual(state=KIT['state_guard_parry']),
    }
    visual_rows = []
    for name in VISUAL_NAMES:
        row = vrows[name]
        row[0] = VISUAL[name]
        visual_rows.append(row)
    return kit_rows, visual_rows


def client_dbc_edits():
    """The looks' new SpellVisualKit and SpellVisual rows (tools/client-patch/build.py adds them)."""
    kit_rows, visual_rows = _looks()
    return {'SpellVisualKit.dbc': [('append', kit_rows)], 'SpellVisual.dbc': [('append', visual_rows)]}


def visual_of(spell_id):
    """The look of one of the telegraphs' spells (0: keep the base's)."""
    return {SWING: VISUAL['swing'], HEAVY_BLOW: VISUAL['heavy'], CRUSHING_BLOW: VISUAL['crushing'],
            FLURRY: VISUAL['flurry'], LUNGE: VISUAL['lunge'], MAUL: VISUAL['maul'], GORE: VISUAL['gore'],
            WEB_SPIT: VISUAL['web_spit'], DIVE: VISUAL['dive'], STOMP: VISUAL['stomp'],
            SHIELD_BASH: VISUAL['shield_bash'], GRASP: VISUAL['grasp'], ERUPTION: VISUAL['eruption'],
            WING_BUFFET: VISUAL['wing_buffet'], STEP_BACK: STEP_BACK_VISUAL, EXPOSED: VISUAL['exposed'],
            OFF_BALANCE: VISUAL['off_balance'], STAGGERED: VISUAL['staggered'], GUARDING: VISUAL['guard_block'],
            GUARDING_PARRY: VISUAL['guard_parry']}.get(spell_id, 0)


def with_looks(rows):
    for s in rows:
        v = visual_of(s.id)
        if v:
            s.set(SPELL_VISUAL, v).set(SPELL_VISUAL + 1, 0)
    return rows



def client_spells():
    """id -> (row, strings) for the client's Spell.dbc."""
    return {s.id: (s.row, s.strings) for s in spells()}


def server_sql():
    rows = spells()
    out = ['-- NikoCraft telegraphs (docs/TELEGRAPHS.md) - generated by tools/telegraphs/telegraphs.py, do not edit by hand.',
           '-- Swing and the other swings (Heavy Blow, Crushing Blow, Flurry) winding up, and what the fight does to the',
           '-- creature (Exposed, Off Balance, Staggered) - game/AI/NpcBots/nikocraft_telegraph.cpp.', '']
    out.append('DELETE FROM `spell_dbc` WHERE `ID` IN (%s);' % ','.join(str(s.id) for s in rows))
    out.append('INSERT INTO `spell_dbc` VALUES')
    out.append(',\n'.join('(' + ','.join(rw._sql_value(f, v, s.strings) for f, v in enumerate(s.row)) + ')' for s in rows) + ';')
    out.append('')
    out.append("DELETE FROM `spell_script_names` WHERE `ScriptName` IN ('spell_nikocraft_swing', 'spell_nikocraft_tumble');")
    out.append("INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES %s, (%d, 'spell_nikocraft_tumble');" % (
        ', '.join("(%d, 'spell_nikocraft_swing')" % sid for sid in (SWING, HEAVY_BLOW, CRUSHING_BLOW, FLURRY)), TUMBLE))
    # the moves that carry their creature (a leap, a charge, a dive, a hop away)
    out.append("DELETE FROM `spell_script_names` WHERE `ScriptName` = 'spell_nikocraft_move';")
    out.append("INSERT INTO `spell_script_names` (`spell_id`, `ScriptName`) VALUES %s;" % ', '.join(
        "(%d, 'spell_nikocraft_move')" % sid for sid in (LUNGE, GORE, DIVE, STEP_BACK)))
    return '\n'.join(out) + '\n' + ground.server_sql()


def main():
    sql = server_sql()
    os.makedirs(os.path.dirname(SQL_OUT), exist_ok=True)
    with open(SQL_OUT, 'w', encoding='utf8', newline='\n') as f:
        f.write(sql)
    print('Telegraphs: %d spells -> %s' % (len(spells()), SQL_OUT))
    return 0


if __name__ == '__main__':
    sys.exit(main())
