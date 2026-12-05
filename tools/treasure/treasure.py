"""
Treasure (docs/TREASURE.md): more treasure chests everywhere, and minichests - tiny chests
hidden everywhere you can walk (every zone, every dungeon and raid) that give a level of experience, gold, gear,
sometimes a bag, and Glimmershards (a currency in the character window's Currency tab) - spent in the treasure shop
(the NikoCraftTreasure addon; sylcore game/AI/NpcBots/nikocraft_treasure.cpp). In a dungeon or raid, minichests and
chests also give that instance's own loot.

Three steps:
  python tools\\treasure\\treasure.py pick    - asks the worldserver for spots: writes nikocraft_treasure_pick.txt beside
                                              it; at its next start, while the world loads, it samples the walkable
                                              ground of every continent, dungeon and raid (sylcore
                                              nikocraft_treasure_spots.cpp) into nikocraft_treasure_spots.txt
  python tools\\treasure\\treasure.py spots   - picks from those candidates (how many a zone, how far apart, which chest),
                                              with the world database (MySQL running): each instance's own loot, the
                                              pools - into tools\\treasure\\spots.json (kept in the repository)
  python tools\\treasure\\treasure.py         - writes the SQL from spots.json (deploy runs it; no database needed)
The client's rows (Item.dbc, CurrencyTypes.dbc, CharTitles.dbc, Achievement.dbc) come from client_edits() / item_rows()
(tools/client-patch/build.py reads them).

Minichests: in every zone with life in it and every dungeon and raid, spread over all of it, at the most out-of-the-way
spots each part has - far from roads and creatures, under cover (caves, overhangs, buildings), up on peaks and ledges,
down in hollows, under water. New chests: every zone brought up to its share of treasure chests (the zone's own kind,
or the kind of its level); a few in each dungeon and raid, dropping one piece of its own loot besides.
"""
import json
import math
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SPOTS = os.path.join(HERE, 'spots.json')
SQL_WORLD = os.path.join(ROOT, 'sylcore', 'SylCore-WoTLK', 'data', 'sql', 'custom', 'db_world',
                         '2026_11_30_01_nikocraft_treasure.sql')
SQL_CHARS = os.path.join(ROOT, 'sylcore', 'SylCore-WoTLK', 'data', 'sql', 'custom', 'db_characters',
                         '2026_11_30_01_nikocraft_treasure.sql')
MYSQL = os.path.join(ROOT, 'repack', 'mysql', 'bin', 'mysql.exe')

# ids (sylcore nikocraft_treasure.h keeps the same)
ITEM_GLIMMERSHARD, ITEM_BOTTOMLESS_BAG, ITEM_GLIMMERWEAVE_BAG = 930300, 930301, 930302
GO_MINICHEST = 930300
CURRENCY_GLIMMERSHARDS, CURRENCY_BIT = 361, 30
TITLE_TREASURE_HUNTER, TITLE_BIT = 178, 143
ACHIEVEMENTS = [  # id, points, name, description, finds needed (0: all)
    (4900, 10, 'Treasure Seeker', 'Find 10 minichests.', 10),
    (4901, 25, 'Treasure Hunter', 'Find 50 minichests.', 50),
    (4902, 50, 'Hoard Master', 'Find every minichest in the world.', 0),
]
ACHIEVEMENT_CATEGORY = 97                            # Exploration
ICON_BOX = 2492                                      # SpellIcon: INV_Box_01
GUID_FIRST, GUID_LAST = 5600000, 5650999             # gameobject guids of ours (all of them cleared, then written)
GUID_MINICHEST, GUID_CHEST = 5602000, 5610000        # minichests, new chests (the first build's 5600000+ are gone)
INSTANCE_LOOT = 931000                               # + a map: its chest's template and loot (gameobject_loot_template)
INSTANCE_LOOT_REF = 932000                           # + a map: its own loot (reference_loot_template) - never the chest's id:
# the core looks a reference up in the chest loot store too (LootTemplate::HasQuestDrop) - the same id there recursed forever
SERVER = os.path.join(ROOT, 'repack', 'server')
ASK_FILE = os.path.join(SERVER, 'nikocraft_treasure_pick.txt')
CANDIDATES = os.path.join(SERVER, 'nikocraft_treasure_spots.txt')

MAPS = (0, 1, 530, 571)
CHEST_NAMES = ('%Chest%', '%Footlocker%', '%Strongbox%')
ZONE_CREATURES = 15                                  # a zone with fewer creatures is not one people play in
NO_ZONES = {876, 616, 0}                             # GM Island, the unused Mount Hyjal, no zone
# how many: a share of each zone's walkable ground (the candidates are one a 50-yard cell; 20-yard in instances)
MINI_CELLS, MINI_MIN, MINI_MAX, MINI_SPREAD = 35, 6, 30, 110.0
CHEST_CELLS, CHEST_MIN, CHEST_MAX, CHEST_SPREAD = 70, 4, 18, 90.0
UNDERWATER_SHARE = 0.15                              # of a zone's minichests, at most this many under water
# room for it: nothing solid just above, and this many of eight ways around open at its height (not in a wall, not into a
# hillside) - a chest is wider than a minichest
MINI_OPEN, CHEST_OPEN = 5, 7
# a roof: standing on something built, this many yards above the terrain under it, open to the sky, this much higher
# than the ground around - never, walk or no walk
ROOF_ABOVE, ROOF_ELEV = 2.5, 5.0
# a perch: in a dungeon or raid, or anywhere under cover (a cave, a building), this many yards above the ground around it
# (12 yards around in an instance) - a ledge the walk check climbed at its limit; never, walk or no walk
PERCH_ELEV = 2.5
# ... and a climb: in an instance or under cover, a spot some walk to it failed on as too steep (a 'C' in its walk letters)
# was reached by walks creeping up a slope the check takes at its limit, sampled a yard apart - the Deadmines cove's wall:
# z 30 and 32 reached at once ('+'), 45 and 50 after a failed climb ('C+', 'CC+'), 62 and 68 never. Jagged rock (caves,
# buildings) is steeper between the samples than at them: those are left out


# inside a thing: the client's crates, barrels, carts, bushes - many with no collision, so the worldserver's checks
# never saw them - read from the game's archives (doodads.py); spots found inside one, and the ones checked clean, kept
# in inside.json (a pick checks only what it hasn't seen)
INSIDE_FILE = os.path.join(HERE, 'inside.json')
INSIDE = {}                                          # (map, x, y) -> the model it's inside, '' when clean

# hidden: a minichest stands right beside something - a thing of the client's (a rock, a bush, a crate, a tree's trunk:
# doodads.py beside) or something solid of the world's (a wall, a rock face: at least this many of the eight ways round
# it closed within 1.5 yards at its height)
HIDDEN_FILE = os.path.join(HERE, 'hidden.json')
HIDDEN = {}                                          # (map, x, y) -> what hides it, '' nothing
HIDDEN_WALLS = 2                                     # of the 8 ways round it, at least this many closed: against a wall


def spot_key(c):
    return (c['map'], round(c['x'], 2), round(c['y'], 2))


def load_inside():
    if os.path.isfile(INSIDE_FILE):
        with open(INSIDE_FILE, encoding='utf8') as f:
            for row in json.load(f):
                INSIDE[(row[0], row[1], row[2])] = row[3]


def save_inside():
    with open(INSIDE_FILE, 'w', encoding='utf8') as f:
        json.dump([[k[0], k[1], k[2], v] for k, v in sorted(INSIDE.items())], f, indent=0)


def load_hidden():
    if os.path.isfile(HIDDEN_FILE):
        with open(HIDDEN_FILE, encoding='utf8') as f:
            for row in json.load(f):
                HIDDEN[(row[0], row[1], row[2])] = row[3]


def save_hidden():
    with open(HIDDEN_FILE, 'w', encoding='utf8') as f:
        json.dump([[k[0], k[1], k[2], v] for k, v in sorted(HIDDEN.items())], f, indent=0)



def hidden(c):
    """What hides a minichest there (walls round it, a thing beside it) - '' nothing: out in the open."""
    walls = c.get('walls', 0) + c.get('banks', 0)       # (something solid, a steep bank - not a gentle hillside)
    if walls >= HIDDEN_WALLS:
        return 'against a wall (%d of 8 ways closed)' % walls
    return HIDDEN.get(spot_key(c), '')


def fits(c, need_open, instance=False, mini=False):
    """A spot a chest can stand at: a player walks there (sylcore nikocraft_treasure_spots.cpp Walk), room above and
    around, not a roof, not a perch (in an instance or under cover), not inside a thing (a crate, a bush), not one the
    real client failed to walk to (the reach test); a minichest also hidden (beside a thing or against a wall)."""
    if INSIDE.get(spot_key(c)):
        return False
    if mini and not c.get('bare') and not hidden(c):
        return False
    roof = c['above'] > ROOF_ABOVE and not c['covered'] and c['elev'] > ROOF_ELEV
    perch = c['elev'] > PERCH_ELEV and (instance or c['covered'])
    climb = 'C' in c.get('why', '') and (instance or c['covered'])
    return c['walk'] and c['headroom'] and c['open'] >= need_open and not roof and not perch and not climb
DUNGEON_MINI = (60, 3, 8)                            # cells a minichest, at least, at most
RAID_MINI = (60, 5, 15)
DUNGEON_CHESTS = (150, 1, 3)
RAID_CHESTS = (150, 2, 6)
INSTANCE_SPREAD = 35.0
# boss chests a script brings in (their bosses' loot is in them): the Argent champions', Mal'Ganis's, Eregos's, the Halls of
# Reflection's, Malygos's (heroic and normal, 10 and 25)
SUMMONED_CACHES = {650: (195709, 195710, 195323, 195324, 195374, 195375), 595: (190663, 193597), 578: (191349, 193603),
                   668: (201710, 202212), 616: (193905, 193967)}
INSTANCE_NEAR_MOBS = 60.0                            # an instance's spot: this close to one of its creatures
CHEST_RESPAWN = 1800                                 # every treasure chest respawns in 30 min
# a chest whose loot holds a quest's item is a quest's chest: it keeps its own respawn, and no new chest is one
QUEST_LOOT = ('EXISTS (SELECT 1 FROM `gameobject_loot_template` `l` WHERE `l`.`Entry` = `t`.`Data1` AND '
              '`l`.`QuestRequired` = 1)')


def query(sql):
    out = subprocess.run([MYSQL, '--host=127.0.0.1', '--user=acore', '--password=acore', '-N', '-B', 'acore_world',
                          '-e', sql], capture_output=True, text=True)
    if out.returncode != 0:
        raise SystemExit('the world database could not be read (is MySQL running?): ' + out.stderr.strip()[:300])
    return [line.split('\t') for line in out.stdout.splitlines() if line]


class Grid:
    """Points by map in 64-yard cells: who is near a spot."""

    def __init__(self, cell=64.0):
        self.cell = cell
        self.cells = {}

    def add(self, m, x, y, item):
        self.cells.setdefault((m, int(x // self.cell), int(y // self.cell)), []).append((x, y, item))

    def near(self, m, x, y, r):
        cx, cy, n = int(x // self.cell), int(y // self.cell), int(r // self.cell) + 1
        for i in range(cx - n, cx + n + 1):
            for j in range(cy - n, cy + n + 1):
                for px, py, item in self.cells.get((m, i, j), ()):
                    if (px - x) ** 2 + (py - y) ** 2 <= r * r:
                        yield px, py, item

    def nearest(self, m, x, y, r):
        best = None
        for px, py, item in self.near(m, x, y, r):
            d = math.hypot(px - x, py - y)
            if best is None or d < best[0]:
                best = (d, px, py, item)
        return best


def ask_for_spots():
    with open(ASK_FILE, 'w', encoding='utf8') as f:
        f.write('NikoCraft: pick treasure spots at the next start (tools/treasure/treasure.py)\n')
    print('Asked: the worldserver samples the ground at its next start (a few minutes while it loads) -> %s' % CANDIDATES)


def read_candidates():
    maps, zones, chests, cands = {}, {}, [], {}
    with open(CANDIDATES, encoding='utf8', errors='replace') as f:
        for line in f:
            if line.startswith('#'):
                continue
            p = line.rstrip('\r\n').split('\t')
            if p[0] == 'map':
                maps[int(p[1])] = {'kind': p[2], 'mask': int(p[3]), 'players': int(p[4]), 'name': p[5]}
            elif p[0] == 'zone':
                zones[(int(p[1]), int(p[2]))] = {'creatures': int(p[3]), 'level': int(p[4]), 'name': p[5]}
            elif p[0] == 'chest':
                chests.append((int(p[1]), int(p[2]), int(p[3])))
            elif p[0] == 'c':
                m, zone = int(p[1]), int(p[2])
                c = {'map': m, 'zone': zone, 'x': float(p[4]), 'y': float(p[5]), 'z': float(p[6]), 'road': float(p[7]),
                     'mob': float(p[8]), 'covered': p[9] == '1', 'elev': float(p[10]), 'depth': float(p[11]), 'way': float(p[12]),
                     'headroom': len(p) < 15 or p[13] == '1', 'open': int(p[14]) if len(p) >= 15 else 8,
                     'walk': len(p) < 17 or p[15] == '1', 'above': float(p[16]) if len(p) >= 17 else -999.0,
                     'why': p[17] if len(p) >= 18 else '',
                     'route': [[float(v) for v in pt.split(',')] for pt in p[18].split(';')] if len(p) >= 19 and p[18] != '-' else [],
                     'walls': int(p[19]) if len(p) >= 20 else 0, 'banks': int(p[20]) if len(p) >= 21 else 0}
                cands.setdefault(m if maps.get(m, {}).get('kind') not in (None, 'continent') else (m, zone), []).append(c)
    return maps, zones, chests, cands


class Jitter:
    """random() for a candidate: from its place, the same every run."""

    def __init__(self, c):
        self.v = ((int(c['x'] * 10) * 73856093) ^ (int(c['y'] * 10) * 19349663) ^ (c['map'] * 83492791)) % 100003 / 100003.0

    def random(self):
        return self.v


def score_mini(c, instance, rnd):
    if instance:
        way = 150.0 if c['way'] < 0 else min(c['way'], 300.0)
        # (down in a hollow counts as hidden; up on a ledge no longer does - a perch is left out: fits)
        return 1.5 * min(c['mob'], 40.0) / 40 + 1.0 * min(max(-c['elev'], 0.0), 8.0) / 8 + (c['depth'] > 2) + way / 300 + 0.8 * rnd.random()
    road = 300.0 if c['road'] < 0 else min(c['road'], 300.0)
    return (3.0 * road / 300 + min(c['mob'], 60.0) / 60 + 1.5 * c['covered'] + 1.2 * min(abs(c['elev']), 20.0) / 20 +
            (c['depth'] > 2) + 0.7 * rnd.random())


def score_chest(c, instance, rnd):
    if instance:
        return min(c['mob'], 30.0) / 30 + rnd.random()
    road = 200.0 if c['road'] < 0 else min(c['road'], 200.0)
    return 1.5 * road / 200 + 0.5 * min(c['mob'], 40.0) / 40 + 0.5 * c['covered'] + rnd.random()


def spread_pick(cands, n, spread, block, scores, taken, keep_from=(), quota=None):
    """n of `cands`, best first, the best of each `block`-yard block before any second of a block, none within `spread`
    of another picked one (or of `taken`), nor within `keep_from`'s (points, distance); quota: (test, most) - at most
    `most` of those passing `test`."""
    if n <= 0:
        return []
    quota_left = quota[1] if quota else 0
    order = sorted(range(len(cands)), key=lambda i: -scores[i])
    seen, firsts, rest = set(), [], []
    for i in order:
        c = cands[i]
        key = (int(c['x'] // block), int(c['y'] // block))
        (rest if key in seen else firsts).append(i)
        seen.add(key)
    grid = Grid(max(spread, 32.0))
    for x, y in taken:
        grid.add(0, x, y, None)
    picked = []
    for i in firsts + rest:
        c = cands[i]
        if any(True for _ in grid.near(0, c['x'], c['y'], spread)):
            continue
        if any(any(True for _ in g.near(0, c['x'], c['y'], d)) for g, d in keep_from):
            continue
        if quota and quota[0](c):
            if quota_left <= 0:
                continue
            quota_left -= 1
        grid.add(0, c['x'], c['y'], None)
        picked.append(c)
        if len(picked) >= n:
            break
    return picked


def instance_loot(map_ids):
    """Each dungeon's and raid's own loot: rare and epic gear and epic other things (tier tokens, mounts) its creatures drop
    (every difficulty, through references) - {map: [items]}."""
    if not map_ids:
        return {}
    ids = ','.join(str(m) for m in map_ids)
    pairs = query('SELECT DISTINCT c.map, t.lootid FROM creature c JOIN creature_template ct ON ct.entry = c.id1 JOIN creature_template t '
                  'ON t.entry IN (ct.entry, ct.difficulty_entry_1, ct.difficulty_entry_2, ct.difficulty_entry_3) WHERE t.lootid <> 0 '
                  'AND c.map IN (%s)' % ids)
    # the bosses of its encounters (DungeonEncounter.dbc: an encounter's map; instance_encounters: the creature that ends it)
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'client-patch'))
    import build  # noqa: E402
    import struct
    data, count, fields, size, _ = build.read_dbc('DungeonEncounter.dbc')
    encounter_map = {}
    for i in range(count):
        eid, emap = struct.unpack_from('<2I', data, 20 + i * size)
        encounter_map[eid] = emap
    wanted = set(map_ids)
    bosses = {}
    for e, credit in query('SELECT entry, creditEntry FROM instance_encounters WHERE creditType = 0'):
        m = encounter_map.get(int(e))
        if m in wanted:
            bosses.setdefault(int(credit), set()).add(m)
    if bosses:
        for entry, lootid in query('SELECT ct.entry, t.lootid FROM creature_template ct JOIN creature_template t ON t.entry IN (ct.entry, '
                                   'ct.difficulty_entry_1, ct.difficulty_entry_2, ct.difficulty_entry_3) WHERE t.lootid <> 0 AND ct.entry IN (%s)'
                                   % ','.join(str(b) for b in bosses)):
            for m in bosses[int(entry)]:
                pairs.append([str(m), lootid])
    loot_ids = sorted({int(l) for m, l in pairs})
    rows = {}
    for i in range(0, len(loot_ids), 2000):
        for e, item, ref in query('SELECT Entry, Item, Reference FROM creature_loot_template WHERE Entry IN (%s)'
                                  % ','.join(str(x) for x in loot_ids[i:i + 2000])):
            rows.setdefault(int(e), []).append((int(item), int(ref)))
    # ... and its boss chests: the ones placed there (Cache of the Firelord, the Four Horsemen's), the ones a script
    # brings in (SUMMONED_CACHES) - their loot under its own key (negative: not a creature's)
    chests = [(int(m), int(d1)) for m, d1 in query('SELECT DISTINCT g.map, t.Data1 FROM gameobject g JOIN gameobject_template t ON '
                                                   't.entry = g.id WHERE t.type = 3 AND t.Data1 <> 0 AND g.guid < %d AND g.map IN (%s)'
                                                   % (GUID_FIRST, ids))]
    summoned = [(m, e) for m, es in SUMMONED_CACHES.items() if m in set(map_ids) for e in es]
    if summoned:
        d1_of = {int(e): int(d1) for e, d1 in query('SELECT entry, Data1 FROM gameobject_template WHERE entry IN (%s)'
                                                    % ','.join(str(e) for m, e in summoned))}
        chests += [(m, d1_of[e]) for m, e in summoned if d1_of.get(e)]
    go_ids = sorted({d1 for m, d1 in chests})
    for i in range(0, len(go_ids), 2000):
        for e, item, ref in query('SELECT Entry, Item, Reference FROM gameobject_loot_template WHERE Entry IN (%s)'
                                  % ','.join(str(x) for x in go_ids[i:i + 2000])):
            rows.setdefault(-int(e), []).append((int(item), int(ref)))
    pairs = [(m, l) for m, l in pairs] + [(str(m), str(-d1)) for m, d1 in chests]
    refs = {}
    for e, item, ref in query('SELECT Entry, Item, Reference FROM reference_loot_template'):
        refs.setdefault(int(e), []).append((int(item), int(ref)))
    good = {int(e) for e, in query("SELECT entry FROM item_template WHERE Quality >= 3 AND ((class IN (2, 4) AND InventoryType <> 0) "
                                   "OR (class = 15 AND Quality >= 4)) AND name NOT LIKE '%Test%' AND name NOT LIKE '%Deprecated%' "
                                   "AND name NOT LIKE '%Monster%' AND name NOT LIKE '%[%'")}

    def items_of(entries, table, depth=0):
        out = set()
        for e in entries:
            for item, ref in table.get(e, ()):
                if ref and depth < 3:
                    out |= items_of([ref], refs, depth + 1)
                elif not ref:
                    out.add(item)
        return out

    by_map = {}
    for m, l in pairs:
        by_map.setdefault(int(m), set()).add(int(l))
    return {m: sorted(items_of(ls, rows) & good) for m, ls in by_map.items()}


def pick_spots():
    import random
    if not os.path.isfile(CANDIDATES):
        raise SystemExit('no %s - run: python tools\\treasure\\treasure.py pick, then start the worldserver once' % CANDIDATES)
    maps, zones, existing, cands = read_candidates()
    instances = {int(m) for m, in query('SELECT map FROM instance_template')}
    rnd = random.Random(20261130)
    # the last picks stay where they still pass the checks, with their spawn ids (what a character opened stays true):
    # a re-pick moves only what has to move
    last = {}
    if os.path.isfile(SPOTS):
        with open(SPOTS, encoding='utf8') as f:
            last = json.load(f)

    def last_ids(kind, base):
        return {(c['map'], round(c['x'], 2), round(c['y'], 2)): c.get('guid', base + i) for i, c in enumerate(last.get(kind, []))}
    last_mini, last_chest = last_ids('minichests', GUID_MINICHEST), last_ids('chests', GUID_CHEST)

    def stay(c, ids):
        return 100.0 if (c['map'], round(c['x'], 2), round(c['y'], 2)) in ids else 0.0
    bare = [m for m, info in maps.items() if info['kind'] != 'continent' and m in instances and not cands.get(m)]
    if bare:
        # a map the core keeps without a navmesh (the Argent Coliseum, the Eye of Eternity): beside where its portal puts
        # you - surely where players stand (not its creatures: the Coliseum's crowd stands where no player can go)
        rows = [(int(m), float(x), float(y), float(z)) for m, x, y, z in query(
            'SELECT target_map, target_position_x, target_position_y, target_position_z FROM areatrigger_teleport WHERE target_map IN (%s)'
            % ','.join(str(b) for b in bare))]
        for m, x, y, z in rows:
            zone = next((zz for (zm, zz) in zones if zm == m), 0)
            for k in range(6):
                a, r = k * 1.047 + rnd.random() * 0.5, 2.0 + rnd.random() * 2.0
                cands.setdefault(m, []).append({'map': m, 'zone': zone, 'x': x + r * math.cos(a), 'y': y + r * math.sin(a),
                                                'z': z, 'road': -1.0, 'mob': 30.0, 'covered': False, 'elev': 0.0, 'depth': 0.0,
                                                'way': r, 'headroom': True, 'open': 8, 'walk': True, 'above': -999.0,
                                                'route': [[x, y, z]], 'bare': True})

    # the treasure chest kinds new chests can be: common ones (5+ in the world), not a quest's, and their levels
    like = ' OR '.join("t.name LIKE '%s'" % n for n in CHEST_NAMES)
    kinds = {int(e): (int(d1), int(n)) for e, d1, n in query(
        'SELECT t.entry, t.Data1, COUNT(*) FROM gameobject g JOIN gameobject_template t ON t.entry = g.id WHERE t.type = 3 AND '
        '(%s) AND g.guid < %d AND NOT %s GROUP BY t.entry HAVING COUNT(*) >= 5' % (like, GUID_FIRST, QUEST_LOOT.replace('`', '')))}
    spawn_entry = {}
    if existing:
        for i in range(0, len(existing), 3000):
            part = existing[i:i + 3000]
            for g, e, x, y in query('SELECT guid, id, position_x, position_y FROM gameobject WHERE guid IN (%s)'
                                    % ','.join(str(c[2]) for c in part)):
                spawn_entry[int(g)] = (int(e), float(x), float(y))
    # a chest in a pool counts as much as the pool keeps up (a pool of ten spots with two up: a fifth each)
    pool_of = {int(g): int(pe) for g, pe in query('SELECT guid, pool_entry FROM pool_gameobject')}
    pool_size = {}
    for g, pe in pool_of.items():
        pool_size[pe] = pool_size.get(pe, 0) + 1
    pool_up = {int(e): int(ml) for e, ml in query('SELECT entry, max_limit FROM pool_template')}
    zone_kind_count, kind_levels, chest_points, chest_count = {}, {}, {}, {}
    for m, zone, guid in existing:
        if guid not in spawn_entry:
            continue
        e, x, y = spawn_entry[guid]
        chest_points.setdefault(m, []).append((x, y))
        weight = 1.0
        if guid in pool_of:
            pe = pool_of[guid]
            weight = min(1.0, (pool_up.get(pe) or 1) / pool_size[pe])
        chest_count[(m, zone)] = chest_count.get((m, zone), 0) + weight
        if e in kinds:
            zone_kind_count.setdefault((m, zone), {}).setdefault(e, 0)
            zone_kind_count[(m, zone)][e] += 1
            if (m, zone) in zones:
                kind_levels.setdefault(e, []).append(zones[(m, zone)]['level'])
    kind_level = {e: sum(v) / len(v) for e, v in kind_levels.items()}

    def chest_kind(m, zone, level):
        own = zone_kind_count.get((m, zone))
        if own:
            return max(own.items(), key=lambda kv: (kv[1], -kv[0]))[0]
        return min(kind_level.items(), key=lambda kv: (abs(kv[1] - level), kv[0]))[0]

    minichests, chests, inst_chests = [], [], {}
    mini_grid = {}
    report = []
    # ---- the continents: every zone with life in it
    for key in sorted(k for k in cands if isinstance(k, tuple)):
        m, zone = key
        info = zones.get(key)
        if zone in NO_ZONES or not info or info['creatures'] < ZONE_CREATURES:
            continue
        cs = cands[key]
        n = max(MINI_MIN, min(MINI_MAX, round(len(cs) / MINI_CELLS)))
        room = [c for c in cs if fits(c, MINI_OPEN, mini=True)]
        wide = [c for c in cs if fits(c, CHEST_OPEN)]
        scores = [score_mini(c, False, Jitter(c)) + stay(c, last_mini) for c in room]
        picked = spread_pick(room, n, MINI_SPREAD, 250.0, scores, [], quota=(lambda c: c['depth'] > 2, math.ceil(n * UNDERWATER_SHARE)))
        g = mini_grid.setdefault(m, Grid(64.0))
        for c in picked:
            g.add(0, c['x'], c['y'], None)
            minichests.append(dict(c, o=round(rnd.random() * 6.283, 3), mask=1))
        target = max(CHEST_MIN, min(CHEST_MAX, round(len(cs) / CHEST_CELLS)))
        want = max(0, target - round(chest_count.get(key, 0)))
        kind = chest_kind(m, zone, info['level'])
        scores = [score_chest(c, False, Jitter(c)) + stay(c, last_chest) for c in wide]
        new = spread_pick(wide, want, CHEST_SPREAD, 300.0, scores, chest_points.get(m, []), [(g, 40.0)])
        for c in new:
            chest_points.setdefault(m, []).append((c['x'], c['y']))
            chests.append(dict(c, o=round(rnd.random() * 6.283, 3), mask=1, entry=kind))
        report.append((m, info['name'], len(picked), len(new)))
    # ---- every dungeon and raid
    for m in sorted(k for k in cands if not isinstance(k, tuple)):
        info = maps[m]
        if m not in instances:
            continue
        # the instance's own halls: near its creatures (its map may hold ground outside - the hills around a keep)
        cs = [c for c in cands[m] if c['mob'] <= INSTANCE_NEAR_MOBS]
        if not cs:
            continue
        room = [c for c in cs if fits(c, MINI_OPEN, True, mini=True)]
        wide = [c for c in cs if fits(c, CHEST_OPEN, True)]
        cells, lo, hi = RAID_MINI if info['kind'] == 'raid' else DUNGEON_MINI
        n = max(lo, min(hi, round(len(cs) / cells)))
        scores = [score_mini(c, True, Jitter(c)) + stay(c, last_mini) for c in room]
        picked = spread_pick(room, n, INSTANCE_SPREAD, 70.0, scores, [], quota=(lambda c: c['depth'] > 2, math.ceil(n * 0.2)))
        g = Grid(64.0)
        for c in picked:
            g.add(0, c['x'], c['y'], None)
            minichests.append(dict(c, o=round(rnd.random() * 6.283, 3), mask=info['mask']))
        cells, lo, hi = RAID_CHESTS if info['kind'] == 'raid' else DUNGEON_CHESTS
        want = max(lo, min(hi, round(len(cs) / cells)))
        levels = [z['level'] for (zm, _), z in zones.items() if zm == m and z['creatures']]
        level = max(levels) if levels else 60
        inst_chests[m] = chest_kind(-1, -1, level)              # the base chest of its level (its loot copied)
        scores = [score_chest(c, True, Jitter(c)) + stay(c, last_chest) for c in wide]
        new = spread_pick(wide, want, INSTANCE_SPREAD, 100.0, scores, chest_points.get(m, []), [(g, 25.0)])
        for c in new:
            chests.append(dict(c, o=round(rnd.random() * 6.283, 3), mask=info['mask'], entry=INSTANCE_LOOT + m))
        report.append((m, info['name'], len(picked), len(new)))

    loot = instance_loot(sorted(inst_chests))
    loot = {str(m): v for m, v in loot.items() if v}
    # chests of an instance with no loot of its own: the base chest itself
    for c in chests:
        if c['entry'] >= INSTANCE_LOOT and str(c['entry'] - INSTANCE_LOOT) not in loot:
            c['entry'] = inst_chests[c['entry'] - INSTANCE_LOOT]
    inst = {str(m): {'base': e, 'base_loot': kinds[e][0], 'name': maps[m]['name']} for m, e in inst_chests.items() if str(m) in loot}

    old = {}
    if os.path.isfile(SPOTS):
        with open(SPOTS, encoding='utf8') as f:
            old = json.load(f)
    # spawn ids: a kept spot its own, a new one the next free
    for kind, ids, base in ((minichests, last_mini, GUID_MINICHEST), (chests, last_chest, GUID_CHEST)):
        used = set()
        for c in kind:
            g = ids.get((c['map'], round(c['x'], 2), round(c['y'], 2)))
            if g is not None and g not in used:
                c['guid'] = g
                used.add(g)
        nxt = max(used | {base - 1}) + 1
        for c in kind:
            if 'guid' not in c:
                c['guid'] = nxt
                nxt += 1
    for c in minichests + chests:
        for k in ('road', 'mob', 'covered', 'elev', 'way', 'headroom'):
            c.pop(k, None)
    data = {'minichests': minichests, 'chests': chests, 'instances': inst, 'instance_loot': loot,
            'pools': old.get('pools', {}), 'slow': old.get('slow', [])}
    with open(SPOTS, 'w', encoding='utf8') as f:
        json.dump(data, f, indent=0)
    cont = [r for r in report if r[0] in MAPS]
    ins = [r for r in report if r[0] not in MAPS]
    print('Treasure spots: %d minichests and %d new chests in %d zones; %d minichests and %d chests in %d dungeons and raids '
          '(%d with loot of their own) -> %s' % (sum(r[2] for r in cont), sum(r[3] for r in cont), len(cont),
                                                  sum(r[2] for r in ins), sum(r[3] for r in ins), len(ins), len(loot), SPOTS))


# the treasure chests the respawn applies to (the self test counts the same ones)
STANDARD_CHESTS_UPDATE = (
    'UPDATE `gameobject` `g` JOIN `gameobject_template` `t` ON `t`.`entry` = `g`.`id` SET `g`.`spawntimesecs` = %d '
    'WHERE `t`.`type` = 3 AND (' + ' OR '.join("`t`.`name` LIKE '%s'" % n.replace('%', '%%') for n in CHEST_NAMES) +
    ') AND `g`.`map` IN (' + ','.join(str(m) for m in MAPS) + ') AND `g`.`guid` < ' + str(GUID_FIRST) +
    ' AND `g`.`spawntimesecs` > 10 AND NOT ' + QUEST_LOOT.replace('%', '%%') + ';')


def esc(s):
    return s.replace('\\', '\\\\').replace("'", "''")


def rot(o):
    return 0.0, 0.0, math.sin(o / 2.0), math.cos(o / 2.0)


def copy_row(table, key, base, new_key, sets):
    """SQL copying `table`'s row `base` as `new_key` with `sets` changed (MySQL 8: a temporary table)."""
    out = ['DROP TEMPORARY TABLE IF EXISTS `t_nc`;',
           'CREATE TEMPORARY TABLE `t_nc` SELECT * FROM `%s` WHERE `%s` = %d;' % (table, key, base),
           'UPDATE `t_nc` SET `%s` = %d%s;' % (key, new_key, ''.join(', `%s` = %s' % (k, v) for k, v in sets)),
           'DELETE FROM `%s` WHERE `%s` = %d;' % (table, key, new_key),
           'INSERT INTO `%s` SELECT * FROM `t_nc`;' % table,
           'DROP TEMPORARY TABLE `t_nc`;']
    return out


def langs(prefix, text):
    """The 16 locale columns and the mask of a DBC string."""
    return [("`%s_Lang_enUS`" % prefix, "'%s'" % esc(text)), ("`%s_Lang_Mask`" % prefix, '16712190')]


def world_sql(data):
    out = ['-- NikoCraft treasure (docs/TREASURE.md) - generated by tools/treasure/treasure.py from tools/treasure/spots.json,',
           '-- do not edit by hand.', '']
    # the items: the currency, the Bottomless Bag (its window opens on a right-click: the addon), the 36-slot bag
    out += ['-- Glimmershard: a currency (the Currency tab)']
    out += copy_row('item_template', 'entry', 29434, ITEM_GLIMMERSHARD, [
        ('name', "'Glimmershard'"), ('displayid', '37755'), ('RequiredLevel', '0'), ('ItemLevel', '1'),
        ('description', "'Found in minichests hidden across the world. Spend them in the treasure shop.'")])
    out += ['-- the Bottomless Bag: a right-click opens it (the NikoCraftTreasure addon); what you can\'t carry goes in']
    out += copy_row('item_template', 'entry', 38082, ITEM_BOTTOMLESS_BAG, [
        ('name', "'Bottomless Bag'"), ('class', '15'), ('subclass', '0'), ('InventoryType', '0'), ('ContainerSlots', '0'),
        ('Quality', '5'), ('bonding', '1'), ('maxcount', '1'), ('BuyPrice', '0'), ('SellPrice', '0'),
        ('description', "'Right-click to open. Everything you can''t carry goes in here, and stays.'")])
    out += ['-- the Glimmerweave Bag: 36 slots, the most the client shows']
    out += copy_row('item_template', 'entry', 38082, ITEM_GLIMMERWEAVE_BAG, [
        ('name', "'Glimmerweave Bag'"), ('ContainerSlots', '36'), ('bonding', '1'), ('BuyPrice', '0'), ('SellPrice', '0'),
        ('description', "'Woven from glimmershards.'")])
    out += ['DELETE FROM `item_dbc` WHERE `ID` IN (%d, %d, %d);' % (ITEM_GLIMMERSHARD, ITEM_BOTTOMLESS_BAG, ITEM_GLIMMERWEAVE_BAG),
            'INSERT INTO `item_dbc` VALUES']
    # the table's columns are signed: the sound override's 0xFFFFFFFF is -1 there
    rows = ['(%d,%d,%d,%d,%d,%d,%d,%d)' % tuple(v - (1 << 32) if v >= 1 << 31 else v for v in r) for r in item_rows()]
    out += [',\n'.join(rows) + ';', '']
    # keyed by the item: the server's CurrencyTypes store is looked up by item id (its format's index is ItemID), and
    # this core's *_dbc override loader indexes every table by its first column - so the row's ID is the item's id here
    # (the client's row keeps 361)
    out += ['DELETE FROM `currencytypes_dbc` WHERE `ID` IN (%d, %d);' % (CURRENCY_GLIMMERSHARDS, ITEM_GLIMMERSHARD),
            'INSERT INTO `currencytypes_dbc` VALUES (%d, %d, 1, %d);' % (ITEM_GLIMMERSHARD, ITEM_GLIMMERSHARD, CURRENCY_BIT), '']
    cols = ['`ID`', '`Condition_ID`'] + [c for c, _ in langs('Name', '')] + [c for c, _ in langs('Name1', '')] + ['`Mask_ID`']
    vals = [str(TITLE_TREASURE_HUNTER), '0'] + [v for _, v in langs('Name', '%s the Treasure Hunter')] + \
        [v for _, v in langs('Name1', '%s the Treasure Hunter')] + [str(TITLE_BIT)]
    out += ['DELETE FROM `chartitles_dbc` WHERE `ID` = %d;' % TITLE_TREASURE_HUNTER,
            'INSERT INTO `chartitles_dbc` (%s) VALUES (%s);' % (','.join(cols), ','.join(vals)), '']
    out += ['DELETE FROM `achievement_dbc` WHERE `ID` IN (%s);' % ','.join(str(a[0]) for a in ACHIEVEMENTS)]
    prev = 0
    for aid, points, name, desc, _ in ACHIEVEMENTS:
        cols = ['`ID`', '`Faction`', '`Instance_Id`', '`Supercedes`'] + [c for c, _ in langs('Title', '')] + \
            [c for c, _ in langs('Description', '')] + ['`Category`', '`Points`', '`Ui_Order`', '`Flags`', '`IconID`',
                                                        '`Minimum_Criteria`', '`Shares_Criteria`']
        vals = [str(aid), '-1', '-1', str(prev)] + [v for _, v in langs('Title', name)] + \
            [v for _, v in langs('Description', desc)] + [str(ACHIEVEMENT_CATEGORY), str(points), '0', '0', str(ICON_BOX), '0', '0']
        out += ['INSERT INTO `achievement_dbc` (%s) VALUES (%s);' % (','.join(cols), ','.join(vals))]
        prev = aid
    out += ['']
    # the minichest: a Battered Chest, a third of its size; the script opens it (nikocraft_treasure_script.cpp)
    out += ['-- the minichest']
    out += copy_row('gameobject_template', 'entry', 2843, GO_MINICHEST, [
        ('name', "'Minichest'"), ('size', '0.35'), ('Data0', '0'), ('Data1', '0'), ('Data2', '0'), ('Data3', '0'),
        ('AIName', "''"), ('ScriptName', "'go_nikocraft_minichest'")])
    # each dungeon's and raid's own loot (a minichest there gives two of it: nikocraft_treasure.cpp reads this list), and
    # its chest: a copy of the treasure chest of its level, its loot that chest's and one piece of the instance's besides
    out += ['', '-- every dungeon\'s and raid\'s own loot; its treasure chest']
    out += ['DELETE FROM `reference_loot_template` WHERE `Entry` BETWEEN %d AND %d;' % (INSTANCE_LOOT, INSTANCE_LOOT_REF + 999),
            'DELETE FROM `gameobject_loot_template` WHERE `Entry` BETWEEN %d AND %d;' % (INSTANCE_LOOT, INSTANCE_LOOT + 999),
            'DELETE FROM `gameobject_template` WHERE `entry` BETWEEN %d AND %d;' % (INSTANCE_LOOT, INSTANCE_LOOT + 999)]
    cols = '(`Entry`, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`, `GroupId`, `MinCount`, `MaxCount`, `Comment`)'
    for m, items in sorted(data.get('instance_loot', {}).items(), key=lambda kv: int(kv[0])):
        e, ref = INSTANCE_LOOT + int(m), INSTANCE_LOOT_REF + int(m)
        rows = ["(%d, %d, 0, 0, 0, 1, 1, 1, 1, '')" % (ref, item) for item in items]
        for i in range(0, len(rows), 500):
            out += ['INSERT INTO `reference_loot_template` %s VALUES' % cols, ',\n'.join(rows[i:i + 500]) + ';']
        inst = data['instances'].get(m)
        if not inst:
            continue
        out += copy_row('gameobject_template', 'entry', inst['base'], e, [('Data1', str(e)), ('AIName', "''"), ('ScriptName', "''")])
        out += ['INSERT INTO `gameobject_loot_template` %s SELECT %d, `Item`, `Reference`, `Chance`, `QuestRequired`, `LootMode`, '
                '`GroupId`, `MinCount`, `MaxCount`, `Comment` FROM `gameobject_loot_template` WHERE `Entry` = %d;' % (cols, e, inst['base_loot']),
                "INSERT INTO `gameobject_loot_template` %s VALUES (%d, %d, %d, 100, 0, 1, 0, 1, 1, '%s: its own loot');"
                % (cols, e, ref, ref, esc(inst['name']))]
    out += ['DELETE FROM `gameobject` WHERE `guid` BETWEEN %d AND %d;' % (GUID_FIRST, GUID_LAST)]
    spawns = []
    for i, c in enumerate(data['minichests']):
        r = rot(c['o'])
        spawns.append("(%d,%d,%d,%d,0,%d,1,%.2f,%.2f,%.2f,%.3f,%.4f,%.4f,%.4f,%.4f,0,100,1,'',0,'NikoCraft minichest')" % (
            c.get('guid', GUID_MINICHEST + i), GO_MINICHEST, c['map'], c['zone'], c.get('mask', 1), c['x'], c['y'], c['z'], c['o'], *r))
    for i, c in enumerate(data['chests']):
        r = rot(c['o'])
        spawns.append("(%d,%d,%d,%d,0,%d,1,%.2f,%.2f,%.2f,%.3f,%.4f,%.4f,%.4f,%.4f,%d,100,1,'',0,'NikoCraft: more treasure')" % (
            c.get('guid', GUID_CHEST + i), c['entry'], c['map'], c['zone'], c.get('mask', 1), c['x'], c['y'], c['z'], c['o'], *r, CHEST_RESPAWN))
    for i in range(0, len(spawns), 500):
        out += ['INSERT INTO `gameobject` VALUES', ',\n'.join(spawns[i:i + 500]) + ';']
    out += ['', '-- more of each chest pool filled at once']
    for pool, v in sorted(data['pools'].items(), key=lambda kv: int(kv[0])):
        out.append('UPDATE `pool_template` SET `max_limit` = %d WHERE `entry` = %d;' % (v['new'], int(pool)))
    # the respawns: the chests the first build sped up back at their own first (a quest's chest among them keeps
    # it), then every treasure chest on the four continents at 30 minutes - not a quest's chest, not one that comes
    # back within seconds (a script's)
    out += ['', '-- every treasure chest respawns in %d minutes; a quest\'s chest keeps its own' % (CHEST_RESPAWN // 60)]
    by_old = {}
    for c in data['slow']:
        by_old.setdefault(c['old'], []).append(c['guid'])
    for old, guids in sorted(by_old.items()):
        for i in range(0, len(guids), 500):
            out.append('UPDATE `gameobject` SET `spawntimesecs` = %d WHERE `guid` IN (%s);' % (
                old, ','.join(str(g) for g in guids[i:i + 500])))
    out.append(STANDARD_CHESTS_UPDATE % CHEST_RESPAWN)
    return '\n'.join(out) + '\n'


CHARS_CLEANUP = '''
-- the first build's minichests (spawn ids below 5602000) are gone: their records hide nothing and count for nothing
DELETE FROM `nikocraft_minichest_opened` WHERE `chest` < 5602000;
'''

CHARS = '''-- NikoCraft treasure (docs/TREASURE.md; sylcore game/AI/NpcBots/nikocraft_treasure.cpp) - generated by
-- tools/treasure/treasure.py. A character's shop purchases, the minichests it opened, its Bottomless Bag
CREATE TABLE IF NOT EXISTS `nikocraft_treasure_char` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `talents` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'talent points bought',
  `perks` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'skill (perk) points bought',
  `compass` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'Treasure Compass rank',
  `bottomless` TINYINT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'the Bottomless Bag bought',
  PRIMARY KEY (`guid`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft treasure shop purchases';

CREATE TABLE IF NOT EXISTS `nikocraft_minichest_opened` (
  `guid` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `chest` INT UNSIGNED NOT NULL COMMENT 'the minichest (gameobject guid)',
  `opened` INT UNSIGNED NOT NULL COMMENT 'when it last opened it (unix time) - it refills a week on',
  PRIMARY KEY (`guid`, `chest`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft minichests found';

CREATE TABLE IF NOT EXISTS `nikocraft_bottomless` (
  `item` INT UNSIGNED NOT NULL COMMENT 'item_instance.guid (the item kept as it is)',
  `owner` INT UNSIGNED NOT NULL COMMENT 'characters.guid',
  `entry` INT UNSIGNED NOT NULL,
  `count` INT UNSIGNED NOT NULL DEFAULT 1,
  `stored` INT UNSIGNED NOT NULL DEFAULT 0 COMMENT 'unix time',
  PRIMARY KEY (`item`),
  KEY `owner` (`owner`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COMMENT='NikoCraft Bottomless Bag: items held for their owner';
'''


# ---- the client patch (tools/client-patch/build.py) ----------------------------------------------------------------
def item_rows():
    """Item.dbc rows: ID, class, subclass, sound override, material, display, inventory type, sheath."""
    return [
        [ITEM_GLIMMERSHARD, 10, 0, 0xFFFFFFFF, 0xFFFFFFFF, 37755, 0, 0],    # materials as their item_template rows
        [ITEM_BOTTOMLESS_BAG, 15, 0, 0xFFFFFFFF, 8, 50459, 0, 0],
        [ITEM_GLIMMERWEAVE_BAG, 1, 0, 0xFFFFFFFF, 8, 50459, 18, 0],
    ]


def client_edits():
    """{table: edits} in build.py's EDITS form: the currency, the title, the achievements."""
    title = [TITLE_TREASURE_HUNTER, 0] + [0] * 16 + [16712190] + [0] * 16 + [16712190] + [TITLE_BIT]
    edits = {
        'CurrencyTypes.dbc': [('put', [CURRENCY_GLIMMERSHARDS, ITEM_GLIMMERSHARD, 1, CURRENCY_BIT])],
        'CharTitles.dbc': [('put', title), ('str', TITLE_TREASURE_HUNTER, 2, '%s the Treasure Hunter'),
                           ('str', TITLE_TREASURE_HUNTER, 19, '%s the Treasure Hunter')],
    }
    ach, prev = [], 0
    for aid, points, name, desc, _ in ACHIEVEMENTS:
        row = [aid, 0xFFFFFFFF, 0xFFFFFFFF, prev] + [0] * 16 + [16712190] + [0] * 16 + [16712190] + \
            [ACHIEVEMENT_CATEGORY, points, 0, 0, ICON_BOX] + [0] * 16 + [16712190] + [0, 0]
        ach += [('put', row), ('str', aid, 4, name), ('str', aid, 21, desc)]
        prev = aid
    edits['Achievement.dbc'] = ach
    return edits


def mark_hidden(things):
    """What hides each candidate a minichest could stand at (the ones not against a wall: a thing beside it) - read from
    the client's models once, kept in hidden.json."""
    maps, zones, existing, cands = read_candidates()
    todo = [c for cs in cands.values() for c in cs if spot_key(c) not in HIDDEN and c['walls'] + c['banks'] < HIDDEN_WALLS and
            fits(c, MINI_OPEN, maps.get(c['map'], {}).get('kind') in ('dungeon', 'raid'))]
    for i, c in enumerate(todo):
        b = things.beside(c['map'], c['x'], c['y'], c['z'])
        HIDDEN[spot_key(c)] = ('beside %s (%.1f yd)' % (b[0].replace(chr(92), '/').split('/')[-1], b[1])) if b else ''
        if i % 5000 == 4999:
            print('Treasure: what hides them - %d of %d candidates looked at' % (i + 1, len(todo)))
            save_hidden()
    save_hidden()
    walls = sum(1 for cs in cands.values() for c in cs if c['walls'] + c['banks'] >= HIDDEN_WALLS)
    print('Treasure: %d candidates against a wall, %d beside a thing, %d out in the open (left out for minichests)' % (
        walls, sum(1 for v in HIDDEN.values() if v), sum(1 for v in HIDDEN.values() if not v)))



def main():
    if len(sys.argv) > 1 and sys.argv[1] == 'pick':
        ask_for_spots()
        return
    load_inside()
    load_hidden()
    if len(sys.argv) > 1 and sys.argv[1] == 'spots':
        # pick, then each new pick checked against the client's things (doodads.py): one inside something is left out
        # and the pick made again (the rest stay where they are) - till none is
        try:
            from doodads import Doodads
            things = Doodads()
        except Exception as e:  # noqa: BLE001 - no game client here
            things = None
            print('Treasure: the game client could not be read (%s) - spots not checked for things they are inside' % e)
        if things is None:
            raise SystemExit('Treasure: the game client is needed - minichests must be checked for what hides them')
        mark_hidden(things)
        for round_ in range(40):
            pick_spots()
            if things is None:
                break
            with open(SPOTS, encoding='utf8') as f:
                picked = json.load(f)
            found = 0
            for kind in ('minichests', 'chests'):
                for c in picked[kind]:
                    k = spot_key(c)
                    if k not in INSIDE:
                        INSIDE[k] = things.inside(c['map'], c['x'], c['y'], c['z']) or ''
                        found += bool(INSIDE[k])
            save_inside()
            print('Treasure: round %d - %d new pick(s) inside a thing, left out' % (round_ + 1, found))
            if not found:
                break
    if not os.path.isfile(SPOTS):
        raise SystemExit('no %s - run: python tools\\treasure\\treasure.py spots (MySQL running)' % SPOTS)
    with open(SPOTS, encoding='utf8') as f:
        data = json.load(f)
    with open(SQL_WORLD, 'w', encoding='utf8', newline='\n') as f:
        f.write(world_sql(data))
    with open(SQL_CHARS, 'w', encoding='utf8', newline='\n') as f:
        f.write(CHARS + CHARS_CLEANUP)
    print('Treasure: %d minichests, %d new chests, %d dungeons and raids with loot of their own -> %s' % (
        len(data['minichests']), len(data['chests']), len(data.get('instance_loot', {})), SQL_WORLD))


if __name__ == '__main__':
    main()
