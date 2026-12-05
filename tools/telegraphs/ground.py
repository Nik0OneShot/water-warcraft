"""
Telegraphs on the ground (docs/TELEGRAPHS.md): the shape an attack will land in, drawn on the floor under the enemy as
it winds up - a circle, the game's 90-degree cone, a swing's 120-degree cone.

One flat object per telegraph (a GameObject the server puts down, owned by the enemy - sylcore
game/AI/NpcBots/nikocraft_telegraph.cpp): its model has two layers -
  - the AREA: a red rim and a faint red inside, the whole shape, there from the start;
  - the FILL: a brighter red that grows from the enemy (a cone's point, a circle's middle) to the rim and reaches it
    as the attack lands, then FLASHES bright for FLASH_MS - the hit - and the object goes.
The fill is the model's own animation, so the client draws it smoothly: four one-shot animations (the game's Custom0-3,
the ones SMSG_GAMEOBJECT_CUSTOM_ANIM plays - the fishing bobber's bite is Custom0), each growing over one of the
lengths in its duration set; the server picks the length just under the wind-up and starts it so that it ends on the
hit. Three models per shape cover SETS (0.5 to 4 sec); a longer wind-up starts the 4 sec fill late (the area shows
from the start). Before its cue (and after it) the fill is see-through.

Lessons from the first versions, kept here:
  - creatures fade in when they appear (most of a swing's 0.7 sec) - an owned GameObject reaches the client as a new
    object and shows at once (as a hunter's trap or a fishing bobber does);
  - a fill grown by the server (a size update every 30 ms) steps visibly - the client does not smooth sizes; the
    model's own animation is smooth;
  - a flat model at the enemy's feet sinks into any slope - the material draws without the depth test, as the game's
    own ground effects do (Spells\\Shadowfury_Impact_Base.m2, BlackMagic_Precast_Base.m2: flags 0x1F);
  - the client probes an animation lookup as a hash table until an empty slot - a model with no lookup at all (as the
    fishing bobber, also Stand + a custom animation) is safe; a full one-slot table hung the client.

Model space: the square spans -1..1 yard (the object's scale is the shape's radius), its middle the origin, forward
(+X) the textures' downward direction (the game's decals map U to Y and V to X).

One source for both sides:
  - the client patch (tools/client-patch/build.py): client_files() - the models, their skins and textures - and
    client_dbc_edits() - GameObjectDisplayInfo rows for them;
  - the server (tools/telegraphs/telegraphs.py writes it into the telegraphs SQL): server_sql() - the same rows
    (gameobjectdisplayinfo_dbc) and the objects (gameobject_template, its addon).

Preview:  python tools\\telegraphs\\ground.py [out folder]   (writes the textures as PNG and checks the models)
"""
import io
import math
import os
import struct
import sys

try:
    import numpy as np
    from PIL import Image
except ImportError:  # the client patch goes on without the shapes (the server spawns nothing the client lacks)
    np = Image = None

FIRST_GO = 930101           # sylcore nikocraft_telegraph.cpp GO_GROUND_FIRST: shape * len(SETS) + set
FIRST_DISPLAY = 9701        # GameObjectDisplayInfo ids (the client's own end at 9624)
FOLDER = 'Spells\\NikoCraft'
SHAPES = [('Circle', None), ('Cone90', 90), ('Cone120', 120)]   # name, cone arc (None: a circle)
SETS = [(500, 600, 700, 800), (900, 1000, 1250, 1500), (2000, 2500, 3000, 4000)]   # ms - the server's GROUND_SETS
FLASH_MS = 120              # the hit: the fill bright for this long after it reaches the rim...
FADE_MS = 120               # ... then the whole shape fades out this fast (the server removes it then - no slow despawn)
HOLD_MS = 2000              # ... and stays unseen to the animation's end (the object is gone long before)
FILL_START = 0.04           # the fill's first size (a share of the shape)
FILL_GROWING = 0.6          # the fill's strength while it grows (the flash is full strength)
CUSTOM0 = 153               # AnimationData: Custom0..Custom3 = 153..156
# nothing seen: Open and Opened (the state turned active) and Despawn (SMSG_GAMEOBJECT_DESPAWN_ANIM) - the server plays
# them the moment a shape should go, half a second before it destroys it (a shape destroyed while it showed stayed
# frozen on the screen - the client keeps a visible object a destroy takes)
HIDDEN = (148, 149, 157)
HIDDEN_MS = 1000
# the tiles (one flat shape, tilted and lifted over the floor's bumps, floated off a bumpy floor): every shape also
# comes as the tiles of a 6x6 grid over its square - each tile its own object the server lays on the floor right under
# it, its corners' floor heights shared with its neighbours (so their edges meet and the shape bends with the floor),
# depth tested. The fill grows from the shape's middle in every tile alike (each tile's origin is the shape's middle),
# so together they are the one shape. (The first tiles, a 3x3 grid each raised over its own patch, showed steps:
# entries 931001-931720 / displays 9801-10520, cleaned away - a fresh range, so no client keeps a cached old one.)
TILE_GO = 934001            # sylcore nikocraft_telegraph.cpp GO_TILE_FIRST: ((tint * 3 + shape) * 3 + set) * TILES + piece
TILE_DISPLAY = 11001
TILE_GRID = 6
BASE_TILES = TILE_GRID * TILE_GRID                   # forward band major: piece = forward band * TILE_GRID + side band
# ... and each tile's four halves (on a steep bank the tiles kinked - a tilted tile's picture shrinks toward its
# middle, a smaller one less): piece = BASE_TILES + tile * 4 + forward half * 2 + side half - the server lays a steep
# tile's halves in its place; and each half's four quarters (piece 5 * BASE_TILES + (half piece - BASE_TILES) * 4 +
# forward quarter * 2 + side quarter: where the floor still folds under a half - a ledge's edge)
TILES = BASE_TILES * 21
TILE_MATERIAL = 0x17        # unlit, unfogged, two-sided, no depth write - depth tested
# ... and each tile reaches TILE_MARGIN (model units, the square is 2 across) past its cell into its neighbours', its
# alpha fading out over that overlap as its neighbour's fades in - 1 - (1 - a) ** w with the weights summing to one, so
# where they overlap the two together are exactly the shape's own alpha. Its own textures: TILE_TEX square
TILE_MARGIN = 0.03
TILE_TEX = 64               # (a quarter's: TILE_TEX // 2 - the same detail on a quarter of the floor)
# ... the fill on the tiles: grown by its texture, not by its geometry (a tile's fill shrunk toward the shape's middle
# left its own patch of floor - sunk or floating, the fill's ring broken - the client test, 2026-11-29). Each tile's
# fill is two textures multiplied (the client's Combiners_Mod_Mod, combo ops (1, 1) - as SPELLS\Blades_Ring.M2): the
# shape's whole fill (TileFill: over -FILL_DOMAIN..FILL_DOMAIN, transparent at its border, scaled about its middle by a
# texture transform - the client scales about the texture's middle, as its own impact rings), times the tile's own
# fixed mask (white, its alpha the overlap's fade made for the fill's inside: neighbours composite to the shape's own)
FILL_DOMAIN = 1.1
FILL_MASK_ALPHA = 150 / 255.0   # (FILL_INSIDE_ALPHA) the alpha the masks' fades are exact for
COMBOS = (1, 1)                 # the texture combiner ops: Mod (a single texture), Mod_Mod (two)
FILL_KEYS = 16                  # keys in the fill's scale track (the scale is 1/size: keyed so the size grows evenly)
OLD_TILE_GO = (931001, 931721)
OLD_TILE_DISPLAY = (9801, 10521)


def tile_outer(piece):
    """The tile's whole square, its overlap into its neighbours included (model space)."""
    x0, y0, x1, y1 = tile_rect(piece)
    return (x0 - TILE_MARGIN, y0 - TILE_MARGIN, x1 + TILE_MARGIN, y1 + TILE_MARGIN)


def tile_fill_path(shape, tint):
    return '%s\\Telegraph%s%sTileFill.blp' % (FOLDER, tint, shape)


def tile_mask_path(piece):
    return '%s\\TelegraphTileMask%d.blp' % (FOLDER, piece)


def tile_weights(piece):
    """The tile's share of every point of its square (TILE_TEX square over tile_outer): 1 inside its cell, fading out
    over the overlap with each neighbour as the neighbour's fades in (the shares of the tiles over a point sum to 1)."""
    x0, y0, x1, y1 = tile_rect(piece)
    ox0, oy0, ox1, oy1 = tile_outer(piece)
    n = tile_tex(piece)
    edge = 1.0 - 1e-6                                           # (no neighbour past the grid's own edge: no fade there)
    rows = ox0 + (np.arange(n) + 0.5) / n * (ox1 - ox0)            # forward (x)
    cols = oy0 + (np.arange(n) + 0.5) / n * (oy1 - oy0)            # lateral (y)

    def ramp(v, lo, hi, first, last):
        w = np.ones_like(v)
        if not first:
            w = np.minimum(w, np.clip((v - (lo - TILE_MARGIN)) / (2 * TILE_MARGIN), 0.0, 1.0))
        if not last:
            w = np.minimum(w, np.clip(((hi + TILE_MARGIN) - v) / (2 * TILE_MARGIN), 0.0, 1.0))
        return w
    return ramp(rows, x0, x1, x0 <= -edge, x1 >= edge)[:, None] * ramp(cols, y0, y1, y0 <= -edge, y1 >= edge)[None, :]


def tile_mask(piece):
    """The tile's fill mask (alpha): (1 - (1 - a) ** w) / a - multiplied by a fill of alpha a, neighbours composite to a."""
    a = FILL_MASK_ALPHA
    m = (1.0 - np.power(1.0 - a, tile_weights(piece))) / a
    return np.clip(np.rint(m * 255.0), 0, 255).astype(np.uint8)


def tile_tex(piece):
    """A tile's texture size: a quarter's half as wide (the same detail on its quarter of the floor)."""
    return TILE_TEX // 2 if piece >= BASE_TILES * 5 else TILE_TEX


def tile_texture_path(shape, layer, tint, piece):
    return '%s\\Telegraph%s%s%sT%d.blp' % (FOLDER, tint, shape, layer, piece)


def tile_alpha(arc, layer, piece, pattern=None, share=1.0):
    """A tile's alpha (TILE_TEX square over tile_outer): the shape's, faded over the overlap with each neighbour so that
    the two composite to the shape's own alpha exactly."""
    a = shape_alpha(arc, layer, tile_tex(piece), pattern, tile_outer(piece)).astype(np.float64) / 255.0 * share
    out = 1.0 - np.power(np.clip(1.0 - a, 0.0, 1.0), tile_weights(piece))
    return np.clip(np.rint(out * 255.0), 0, 255).astype(np.uint8)


def tile_rect(piece):
    """(x0, y0, x1, y1) in model space (x forward): the grid's tile (x band piece // TILE_GRID, y band piece % TILE_GRID),
    or one of a tile's halves (BASE_TILES and on)."""
    assert 0 <= piece < TILES
    step = 2.0 / TILE_GRID
    if piece < BASE_TILES:
        i, j = divmod(piece, TILE_GRID)
        return (-1.0 + i * step, -1.0 + j * step, -1.0 + (i + 1) * step, -1.0 + (j + 1) * step)
    if piece < BASE_TILES * 5:
        parent, half = divmod(piece - BASE_TILES, 4)
    else:
        parent, half = divmod(piece - BASE_TILES * 5, 4)
        parent += BASE_TILES
    x0, y0, x1, y1 = tile_rect(parent)
    a, b = divmod(half, 2)
    hx, hy = (x1 - x0) / 2, (y1 - y0) / 2
    return (x0 + a * hx, y0 + b * hy, x0 + (a + 1) * hx, y0 + (b + 1) * hy)
OLD_CREATURES = (930021, 930027)   # the first version's shape creatures, displays and models - cleaned away
OLD_DISPLAYS = (32901, 32907)
OLD_MODELS = (9301, 9307)

TEX = 256                   # texture size (the model's radius is half of it)
SUPER = 4                   # drawn at 4x, then brought down (smooth edges)
COLOR = (255, 60, 25)       # one red for every pixel - only the alpha draws the shape
# the tints: name, colour, the alpha's share, the batches' priority plane (the client draws a lower one first: green
# under red under purple), entries / displays from FIRST_GO / FIRST_DISPLAY + this ... and what an attack does, by colour
# and pattern: a Heavy Blow orange; a move that roots, knocks back or interrupts yellow - a knockback with arrows
# pointing out, a root with a web; a Flurry's cone three bands (its three strikes). The last field: the pattern drawn on
# the area (None: plain)
YELLOW = (255, 215, 40)
TINTS = [('', COLOR, 1.0, 0, 0, None), ('Green', (40, 220, 70), 0.75, -2, 10, None), ('Purple', (190, 70, 255), 1.0, 2, 20, None),
         ('Orange', (255, 140, 20), 1.0, 1, 30, None), ('Yellow', YELLOW, 0.9, 1, 40, None),
         ('YellowArrows', YELLOW, 0.9, 1, 50, 'arrows'), ('YellowWeb', YELLOW, 0.9, 1, 60, 'web'),
         ('Bands', COLOR, 1.0, 0, 70, 'bands')]
PATTERN_ALPHA = 190         # a pattern's marks on the area (its inside is AREA_INSIDE_ALPHA)
PULSE_MS = 300              # the fill's last moment: it brightens, pulses, then the flash - "now!"
AREA_RIM, AREA_RIM_ALPHA, AREA_INSIDE_ALPHA = 0.045, 235, 52      # rim: share of the radius
FILL_RIM, FILL_RIM_ALPHA, FILL_INSIDE_ALPHA = 0.035, 255, 150     # the fill's leading edge (its outer arc)
MATERIAL_FLAGS = 0x17       # unlit, unfogged, two-sided, no depth write 0x10 - depth tested: walls, ridges and rocks hide what
                            # is behind them (drawn over everything (0x1F), a cone half behind a ridge showed over it); the
                            # floor doesn't hide it: the server tilts the shape to the floor's plane and lifts it over the
                            # floor's highest bump (nikocraft_telegraph.cpp FitPiece)
BLEND_ALPHA = 2


def entries():
    """[(gameobject entry, display id, shape name, arc, set index, set durations, tint)] in order - the red ones
    (930101-930109), the green (930111-930119), then the purple (930121-930129)."""
    out = []
    for tint, color, share, plane, offset, pattern in TINTS:
        for s, (name, arc) in enumerate(SHAPES):
            for k, durations in enumerate(SETS):
                i = s * len(SETS) + k
                out.append((FIRST_GO + offset + i, FIRST_DISPLAY + offset + i, name, arc, k, durations, tint))
    return out


def tile_entries():
    """[(gameobject entry, display id, shape name, arc, set index, set durations, tint, piece)]: none any more - the tiles
    feathered at their edges (tile_alpha) so neighbours blend into one."""
    out = []
    for t, (tint, color, share, plane, offset, pattern) in enumerate(TINTS):
        assert offset == t * 10
        for s, (name, arc) in enumerate(SHAPES):
            for k, durations in enumerate(SETS):
                for piece in range(TILES):
                    i = ((t * len(SHAPES) + s) * len(SETS) + k) * TILES + piece
                    out.append((TILE_GO + i, TILE_DISPLAY + i, name, arc, k, durations, tint, piece))
    return out


def tile_model_name(shape, set_index, tint, piece):
    return model_name(shape, set_index, tint) + 'P%d' % piece


def tint_of(tint):
    return next(t for t in TINTS if t[0] == tint)


def model_name(shape, set_index, tint=''):
    return 'Telegraph%s%s%s' % (tint, shape, 'ABC'[set_index])


def texture_path(shape, layer, tint=''):
    return '%s\\Telegraph%s%s%s.blp' % (FOLDER, tint, shape, layer)


# ---- the textures --------------------------------------------------------------------------------------------------
def shape_alpha(arc, layer, size=TEX, pattern=None, domain=(-1.0, -1.0, 1.0, 1.0)):
    """The shape's alpha (size x size, 0..255) over `domain` (x0, y0, x1, y1 in model space - the whole square by
    default): the model's origin at the middle, forward toward the bottom row - on the area, a pattern's marks (bands,
    arrows pointing out, a web)."""
    n = size * SUPER
    ys, xs = np.mgrid[0:n, 0:n].astype(np.float32) + 0.5
    dx0, dy0, dx1, dy1 = domain
    lateral = dy0 + xs / n * (dy1 - dy0)         # columns: the model's Y
    forward = dx0 + ys / n * (dx1 - dx0)         # rows: the model's X (forward)
    dist = np.hypot(lateral, forward)
    inside = dist <= 1.0
    to_edge = 1.0 - dist                         # to the round edge (radius units)
    if arc is not None:
        half = math.radians(arc) / 2.0
        angle = np.abs(np.arctan2(lateral, forward))      # 0 = straight ahead
        inside &= angle <= half
        to_side = dist * np.sin(np.clip(half - angle, 0, None))
    if layer == 'Area':
        edge = np.minimum(to_edge, to_side) if arc is not None else to_edge
        a = np.where(edge <= AREA_RIM, AREA_RIM_ALPHA, AREA_INSIDE_ALPHA)
        if pattern:
            a = np.where(_pattern(pattern, arc, dist, lateral, forward) & inside & (edge > AREA_RIM), PATTERN_ALPHA, a)
    else:
        a = np.where(to_edge <= FILL_RIM, FILL_RIM_ALPHA, FILL_INSIDE_ALPHA)   # only the leading (outer) edge
    a = np.where(inside, a, 0).astype(np.float32)
    a = a.reshape(size, SUPER, size, SUPER).mean(axis=(1, 3))
    return np.clip(np.rint(a), 0, 255).astype(np.uint8)


def _pattern(pattern, arc, dist, lateral, forward):
    """Where a pattern's marks are (a boolean image): 'bands' - two rings inside the rim (three bands: a Flurry's three
    strikes); 'arrows' - chevrons along rays, pointing out (a knockback); 'web' - spokes and rings (a root)."""
    angle = np.arctan2(lateral, forward)
    if pattern == 'bands':
        return (np.abs(dist - 1 / 3) < 0.022) | (np.abs(dist - 2 / 3) < 0.022)
    # the rays: a circle's every 60 (arrows) / 30 (web) degrees; a cone's across its arc
    if arc is None:
        step = math.radians(60 if pattern == 'arrows' else 30)
        offset = np.abs(((angle + step / 2) % step) - step / 2)
    else:
        half = math.radians(arc) / 2.0
        rays = np.linspace(-half * 0.6, half * 0.6, 3 if pattern == 'arrows' else 5)
        offset = np.min(np.abs(angle[..., None] - rays), axis=-1)
    side = dist * np.sin(np.minimum(offset, math.pi / 2))         # how far off the nearest ray
    if pattern == 'arrows':
        u = (dist + 0.9 * side) * 4.0                              # a V: its point furthest out, on the ray
        band = u - np.floor(u)
        return (side < 0.12) & (band > 0.55) & (band < 0.75) & (dist > 0.32) & (dist < 0.93)
    if pattern == 'web':
        rings = np.zeros_like(dist, dtype=bool)
        for r in (0.3, 0.55, 0.8):
            rings |= np.abs(dist - r - 0.03 * np.cos(offset * 12)) < 0.014
        return ((side < 0.014) & (dist > 0.08)) | rings
    return np.zeros_like(dist, dtype=bool)


def _565(rgb):
    return (rgb[0] >> 3) << 11 | (rgb[1] >> 2) << 5 | (rgb[2] >> 3)


def _dxt5_alpha_block(values):
    """16 alpha values -> the 8-byte DXT5 alpha block (8-value mode when they differ)."""
    hi, lo = int(values.max()), int(values.min())
    if hi == lo:
        return struct.pack('<BB6s', hi, lo, bytes(6))
    palette = [hi, lo] + [((7 - k) * hi + k * lo) // 7 for k in range(1, 7)]   # codes 2..7: hi -> lo
    pal = np.array(palette, np.int32)
    idx = np.argmin(np.abs(values.astype(np.int32)[:, None] - pal[None, :]), axis=1)
    bits = 0
    for i, v in enumerate(idx):
        bits |= int(v) << (3 * i)
    return struct.pack('<BB', hi, lo) + bits.to_bytes(6, 'little')


def _dxt5(alpha, rgb=COLOR):
    h, w = alpha.shape
    color = struct.pack('<HHI', _565(rgb), _565(rgb), 0)          # one colour: both ends it, every index 0
    out = bytearray()
    for by in range(0, max(h, 4), 4):
        for bx in range(0, max(w, 4), 4):
            block = np.zeros((4, 4), np.uint8)
            for y in range(4):
                for x in range(4):
                    block[y, x] = alpha[min(by + y, h - 1), min(bx + x, w - 1)]
            out += _dxt5_alpha_block(block.reshape(16)) + color
    return bytes(out)


def blp(alpha, rgb=COLOR, share=1.0):
    """An alpha shape as a BLP2 texture: DXT5 (8-bit alpha), mip levels down to 1 x 1 - in `rgb`, its alpha `share` as
    strong."""
    if share != 1.0:
        alpha = np.clip(alpha.astype(np.float32) * share + 0.5, 0, 255).astype(np.uint8)
    size = alpha.shape[0]
    img = Image.fromarray(alpha, 'L')
    mips, s = [], size
    while s >= 1:
        level = np.array(img.resize((s, s), Image.BOX)) if s != size else alpha
        mips.append(_dxt5(level, rgb))
        s //= 2
    offsets, sizes, pos = [], [], 148 + 1024
    for m in mips:
        offsets.append(pos)
        sizes.append(len(m))
        pos += len(m)
    offsets += [0] * (16 - len(offsets))
    sizes += [0] * (16 - len(sizes))
    # magic, type 1 (BLP), encoding 2 (DXT), alpha depth 8, alpha encoding 7 (DXT5), has mips, width, height
    header = struct.pack('<4sIBBBBII', b'BLP2', 1, 2, 8, 7, 1, size, size)
    header += struct.pack('<16I', *offsets) + struct.pack('<16I', *sizes)
    return header + bytes(1024) + b''.join(mips)


# ---- the model (WotLK M2, version 264, and its 00.skin) -----------------------------------------------------------
HEADER_SIZE = 0x130
BOUNDS = (-1.0, -1.0, -0.05, 1.0, 1.0, 0.05)
RADIUS = math.sqrt(2.0)
EMPTY_TRACK = struct.pack('<HhIIII', 0, -1, 0, 0, 0, 0)
STAND, STAND_MS = 0, 1000
FULL = 32767
INTERP_LINEAR = 1
# a square: (x forward, y left) corners, UV (u = (y+1)/2, v = (x+1)/2) - the game's decal's order and triangles
CORNERS = [(-1.0, -1.0), (1.0, -1.0), (-1.0, 1.0), (1.0, 1.0)]
TRIANGLES = [0, 1, 2, 3, 2, 1]
BONE_ANIMATED = 0x200       # as the game's bones that have tracks


class _Blob:
    def __init__(self, head):
        self.data = bytearray(head)

    def put(self, raw):
        while len(self.data) % 16:
            self.data += b'\0'
        at = len(self.data)
        self.data += raw
        return at


def _track(b, per_sequence, fmt, interp=INTERP_LINEAR):
    """An M2Track: for each sequence a list of (ms, value tuple)."""
    times, values = [], []
    for keys in per_sequence:
        times.append(struct.pack('<II', len(keys), b.put(struct.pack('<%dI' % len(keys), *[t for t, _ in keys]))))
        values.append(struct.pack('<II', len(keys), b.put(b''.join(struct.pack(fmt, *v) for _, v in keys))))
    return struct.pack('<HhIIII', interp, -1, len(per_sequence), b.put(b''.join(times)), len(per_sequence), b.put(b''.join(values)))


def m2(name, durations, area_texture, fill_texture, plane=0, rect=(-1.0, -1.0, 1.0, 1.0), material=MATERIAL_FLAGS,
       uv_rect=(-1.0, -1.0, 1.0, 1.0), fill_mask=None):
    """(m2 bytes, skin bytes): the area square (bone 0, still) and the fill square (bone 1) with Stand (the fill unseen)
    and one Custom animation per duration (the fill grows to the rim over it, then flashes). A tile (fill_mask given):
    the fill is `fill_texture` (the whole shape's, over -FILL_DOMAIN..FILL_DOMAIN) grown by a texture transform, times
    the tile's fixed `fill_mask`; the geometry stays on the tile."""
    tile = fill_mask is not None
    head = HEADER_SIZE + (8 if tile else 0)                             # + the texture combiner combos (flag 0x08)
    b = _Blob(bytes(head))
    arrays = {}

    def arr(field, raw, count):
        arrays[field] = (count, b.put(raw) if count else 0)

    raw_name = name.encode('ascii') + b'\0'
    arr(0x08, raw_name, len(raw_name))
    lengths = [STAND_MS] + [d + FLASH_MS + FADE_MS + HOLD_MS for d in durations]
    seqs = b''
    for i, length in enumerate(lengths):
        anim, flags = (STAND, 0x20) if i == 0 else (CUSTOM0 + i - 1, 0x21)   # 0x20: data here; 0x01: plays once
        seqs += struct.pack('<HHIfIhHIIIfffffffhH', anim, 0, length, 0.0, flags, 32767, 0, 0, 0, 0, *BOUNDS, RADIUS, -1, i)
    for j, anim in enumerate(HIDDEN):                                   # looping, nothing seen
        seqs += struct.pack('<HHIfIhHIIIfffffffhH', anim, 0, HIDDEN_MS, 0.0, 0x20, 32767, 0, 0, 0, 0, *BOUNDS, RADIUS, -1, len(lengths) + j)
    arr(0x1C, seqs, len(lengths) + len(HIDDEN))
    arr(0x24, b'', 0)                                                   # no animation lookup (as the fishing bobber)
    # bone 1, the fill: its size per sequence - full in Stand (unseen there), FILL_START to full over the duration
    scale = [[(0, (1.0, 1.0, 1.0))]] + [[(0, (FILL_START, FILL_START, 1.0)), (d, (1.0, 1.0, 1.0)), (length, (1.0, 1.0, 1.0))]
                                        for d, length in zip(durations, lengths[1:])] + [[(0, (1.0, 1.0, 1.0))]] * len(HIDDEN)
    bones = struct.pack('<iIhHI', -1, 0, -1, 0, 0) + EMPTY_TRACK * 3 + struct.pack('<3f', 0.0, 0.0, 0.0)
    if tile:
        bones += struct.pack('<iIhHI', -1, 0, -1, 0, 0) + EMPTY_TRACK * 3 + struct.pack('<3f', 0.0, 0.0, 0.0)
        # the fill's texture: scaled by 1 / its size about its middle (the size growing evenly: FILL_KEYS keys)
        keys = []
        for d, length in zip(durations, lengths[1:]):
            track = []
            for k in range(FILL_KEYS + 1):
                f = k / FILL_KEYS
                size = FILL_START + (1.0 - FILL_START) * f
                track.append((int(round(d * f)), (1.0 / size, 1.0 / size, 1.0)))
            track.append((length, (1.0, 1.0, 1.0)))
            keys.append(track)
        tex_scale = _track(b, [[(0, (1.0, 1.0, 1.0))]] + keys + [[(0, (1.0, 1.0, 1.0))]] * len(HIDDEN), '<3f')
        arr(0x60, EMPTY_TRACK * 2 + tex_scale, 1)                       # translation, rotation: none; scaling
    else:
        fill_scale = _track(b, scale, '<3f')
        bones += struct.pack('<iIhHI', -1, BONE_ANIMATED, -1, 0, 0) + EMPTY_TRACK * 2 + fill_scale + struct.pack('<3f', 0.0, 0.0, 0.0)
    assert len(bones) == 2 * 88
    arr(0x2C, bones, 2)
    arr(0x34, struct.pack('<h', -1), 1)                                 # key bones: none
    verts = b''
    x0, y0, x1, y1 = rect
    ux0, uy0, ux1, uy1 = uv_rect                                        # the square its textures cover
    for bone in (0, 1):
        for x, y in ((x0, y0), (x1, y0), (x0, y1), (x1, y1)):              # as CORNERS, the piece's
            u, v = (y - uy0) / (uy1 - uy0), (x - ux0) / (ux1 - ux0)
            # UV set 1: the whole shape's fill texture (a tile's)
            u1, v1 = (y + FILL_DOMAIN) / (2 * FILL_DOMAIN), (x + FILL_DOMAIN) / (2 * FILL_DOMAIN)
            verts += struct.pack('<3f4B4B3f4f', x, y, 0.0, 255, 0, 0, 0, bone, 0, 0, 0, 0.0, 0.0, 1.0, u, v, u1, v1)
    arr(0x3C, verts, 8)
    tex = b''
    paths = (area_texture, fill_texture) + ((fill_mask,) if tile else ())
    for path in paths:
        raw = path.encode('ascii') + b'\0'
        tex += struct.pack('<IIII', 0, 0, len(raw), b.put(raw))         # hardcoded, clamped
    arr(0x50, tex, len(paths))
    # the layers' strength: the area full in Stand (before the fill's cue) and until the flash ends, then faded out;
    # the fill unseen in Stand, FILL_GROWING while it grows, full in the flash, then faded out with the area - both
    # stay unseen to the animation's end
    gone = [d + FLASH_MS + FADE_MS for d in durations]
    area_weight = _track(b, [[(0, (FULL,))]] + [[(0, (FULL,)), (d + FLASH_MS, (FULL,)), (g, (0,)), (length, (0,))]
                                                for d, g, length in zip(durations, gone, lengths[1:])] + [[(0, (0,))]] * len(HIDDEN), '<h')
    growing = int(FULL * FILL_GROWING)
    # the last PULSE_MS before the hit: it brightens to full, dips, then the flash - a beat you can time a dodge to
    fill_weight = _track(b, [[(0, (0,))]] + [[(0, (growing,)), (d - PULSE_MS, (growing,)), (d - PULSE_MS // 2, (FULL,)),
                                              (d - PULSE_MS // 6, (growing,)), (d, (FULL,)), (d + FLASH_MS, (FULL,)), (g, (0,)),
                                              (length, (0,))] for d, g, length in zip(durations, gone, lengths[1:])] + [[(0, (0,))]] * len(HIDDEN), '<h')
    arr(0x58, area_weight + fill_weight, 2)
    arr(0x68, struct.pack('<h', len(paths) - 1), 1)                     # as the game's models: the last texture's index
    arr(0x70, struct.pack('<HH', material, BLEND_ALPHA), 1)
    arr(0x78, struct.pack('<2H', 0, 1), 2)                              # bone lookup: one combo, both bones
    if tile:
        # combos: the area (one texture: 0); the fill (two: the mask on UV set 0, then the whole fill on UV set 1,
        # transformed - the client puts a batch's second texture on the second UV set, as its own models (Blades_Ring);
        # the other way round it read the whole fill on the tile's own UVs - a little fill in every tile)
        arr(0x80, struct.pack('<3H', 0, 2, 1), 3)                       # texture lookup
        arr(0x88, struct.pack('<3H', 0, 0, 1), 3)                       # UV sets
        arr(0x90, struct.pack('<3H', 0, 1, 1), 3)                       # transparency
        arr(0x98, struct.pack('<3h', -1, -1, 0), 3)                     # texture transforms
        arr(0x130, struct.pack('<%dH' % len(COMBOS), *COMBOS), len(COMBOS))
    else:
        arr(0x80, struct.pack('<2H', 0, 1), 2)                          # texture lookup
        arr(0x88, struct.pack('<H', 0), 1)                              # texture unit (UV set 0)
        arr(0x90, struct.pack('<2H', 0, 1), 2)                          # transparency lookup
        arr(0x98, struct.pack('<h', -1), 1)                             # texture animation: none
    data = b.data
    struct.pack_into('<4sI', data, 0, b'MD20', 264)
    struct.pack_into('<I', data, 0x10, 0x08 if tile else 0)            # global flags (0x08: texture combiner combos)
    struct.pack_into('<I', data, 0x44, 1)                               # one skin profile (00.skin)
    struct.pack_into('<6ff', data, 0xA0, *BOUNDS, RADIUS)
    for field, (count, at) in arrays.items():
        struct.pack_into('<II', data, field, count, at)

    sb = _Blob(bytes(48))
    sv = sb.put(struct.pack('<8H', *range(8)))
    si = sb.put(struct.pack('<12H', *(TRIANGLES + [i + 4 for i in TRIANGLES])))
    sbo = sb.put(bytes(4) * 4 + bytes((1, 0, 0, 0)) * 4)                # per vertex: its bone within the combo
    submeshes = b''
    for layer in (0, 1):
        submeshes += struct.pack('<10H3f3ff', 0, 0, layer * 4, 4, layer * 6, 6, 2, 0, 1, layer, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, RADIUS)
    ss = sb.put(submeshes)
    # flags, priority plane (the fill over the area), shader, submesh, geoset, colour (none), material, layer,
    # texture count, texture, UV set, weight, texture animation
    batches = struct.pack('<BbHHHHHHHHHHH', 16, plane, 0, 0, 0, 0xFFFF, 0, 0, 1, 0, 0, 0, 0)
    if tile:
        batches += struct.pack('<BbHHHHHHHHHHH', 16, plane + 1, 0, 1, 1, 0xFFFF, 0, 0, 2, 1, 1, 1, 1)
    else:
        batches += struct.pack('<BbHHHHHHHHHHH', 16, plane + 1, 0, 1, 1, 0xFFFF, 0, 0, 1, 1, 0, 1, 0)
    sba = sb.put(batches)
    skin = sb.data
    struct.pack_into('<4s10II', skin, 0, b'SKIN', 8, sv, 12, si, 8, sbo, 2, ss, 2, sba, 21)
    return bytes(data), bytes(skin)


def check_m2(data, skin):
    """Reads a model back the way the client walks it: every array inside the file, every index in range, no lookup
    the client could probe forever."""
    assert data[:4] == b'MD20' and struct.unpack_from('<I', data, 4)[0] == 264
    fields = {}
    gflags = struct.unpack_from('<I', data, 0x10)[0]
    end = HEADER_SIZE + (8 if gflags & 0x08 else 0)
    array_fields = [0x08] + list(range(0x14, 0x44, 8)) + list(range(0x48, 0xA0, 8)) + list(range(0xD8, end, 8))
    for off in array_fields:
        count, at = struct.unpack_from('<II', data, off)
        if count:
            assert 0 < at < len(data), hex(off)
        fields[off] = (count, at)
    nverts, nbones, ntex, nseq = fields[0x3C][0], fields[0x2C][0], fields[0x50][0], fields[0x1C][0]
    nweights, nmat = fields[0x58][0], fields[0x70][0]
    for i in range(ntex):
        t, flags, n, o = struct.unpack_from('<IIII', data, fields[0x50][1] + i * 16)
        assert data[o + n - 1] == 0 and o + n <= len(data)
    # every track has one key list per sequence, its times inside the sequence
    lengths = [struct.unpack_from('<I', data, fields[0x1C][1] + i * 64 + 4)[0] for i in range(nseq)]

    def walk(at, label):
        interp, gseq, tc, to, vc, vo = struct.unpack_from('<HhIIII', data, at)
        assert tc == vc and tc in (0, nseq), label
        for s in range(tc):
            n1, o1 = struct.unpack_from('<II', data, to + s * 8)
            n2, o2 = struct.unpack_from('<II', data, vo + s * 8)
            assert n1 == n2 and o1 + 4 * n1 <= len(data), label
            times = struct.unpack_from('<%dI' % n1, data, o1) if n1 else ()
            assert list(times) == sorted(times) and all(t <= lengths[s] for t in times), label
    for i in range(nbones):
        for k in range(3):
            walk(fields[0x2C][1] + i * 88 + 16 + 20 * k, 'bone %d track %d' % (i, k))
    for i in range(nweights):
        walk(fields[0x58][1] + i * 20, 'weight %d' % i)
    for i in range(fields[0x60][0]):
        for k in range(3):
            walk(fields[0x60][1] + i * 60 + 20 * k, 'texture transform %d track %d' % (i, k))
    assert skin[:4] == b'SKIN'
    v = struct.unpack_from('<4s10II', skin)
    skin_verts = struct.unpack_from('<%dH' % v[1], skin, v[2])
    assert all(i < nverts for i in skin_verts)
    for idx in struct.unpack_from('<%dH' % v[3], skin, v[4]):
        assert idx < v[1]
    lookup = lambda off: struct.unpack_from('<%dh' % fields[off][0], data, fields[off][1]) if fields[off][0] else ()  # noqa: E731
    for i in range(v[9]):
        batch = struct.unpack_from('<BbHHHHHHHHHHH', skin, v[10] + i * 24)
        assert batch[3] < v[7] and batch[6] < nmat
        count = batch[8]
        for k in range(count):
            assert lookup(0x80)[batch[9] + k] < ntex and lookup(0x88)[batch[10] + k] in (0, 1)
            assert lookup(0x90)[batch[11] + k] < nweights
            assert lookup(0x98)[batch[12] + k] < fields[0x60][0]
        if count > 1:
            assert gflags & 0x08 and fields[0x130][0] >= batch[2] + count
    for i in range(v[7]):
        sub = struct.unpack_from('<10H', skin, v[8] + i * 48)
        assert sub[2] + sub[3] <= v[1] and sub[4] + sub[5] <= v[3] and sub[7] + sub[6] <= fields[0x78][0]
    # the tables the client probes as hash tables (animations, key bones, attachments) end their probe at a -1 slot
    for off in (0x24, 0x34, 0xF8):
        if fields[off][0]:
            assert -1 in lookup(off), 'lookup at 0x%X has no empty slot' % off
    assert lookup(0x68) == (ntex - 1,)                                  # the last texture's index, as the game's models
    return True


# ---- for the client patch -----------------------------------------------------------------------------------------
def client_files():
    """{archive path: bytes}: the models, their skins and textures ({} without numpy / Pillow)."""
    if np is None:
        return {}
    files = {}
    for tint, rgb, share, plane, offset, pattern in TINTS:
        for shape, arc in SHAPES:
            for layer in ('Area', 'Fill'):
                files[texture_path(shape, layer, tint)] = blp(shape_alpha(arc, layer, pattern=pattern), rgb, share)
    for go, display, shape, arc, set_index, durations, tint in entries():
        name = model_name(shape, set_index, tint)
        data, skin = m2(name, durations, texture_path(shape, 'Area', tint), texture_path(shape, 'Fill', tint), tint_of(tint)[3])
        check_m2(data, skin)
        files['%s\\%s.m2' % (FOLDER, name)] = data
        files['%s\\%s00.skin' % (FOLDER, name)] = skin
    for tint, rgb, share, plane, offset, pattern in TINTS:
        for shape, arc in SHAPES:
            files[tile_fill_path(shape, tint)] = blp(shape_alpha(arc, 'Fill', TEX, None, (-FILL_DOMAIN, -FILL_DOMAIN, FILL_DOMAIN, FILL_DOMAIN)), rgb, share)
            for piece in range(TILES):
                files[tile_texture_path(shape, 'Area', tint, piece)] = blp(tile_alpha(arc, 'Area', piece, pattern, share), rgb)
    for piece in range(TILES):
        files[tile_mask_path(piece)] = blp(tile_mask(piece), (255, 255, 255))
    for go, display, shape, arc, set_index, durations, tint, piece in tile_entries():
        name = tile_model_name(shape, set_index, tint, piece)
        data, skin = m2(name, durations, tile_texture_path(shape, 'Area', tint, piece), tile_fill_path(shape, tint),
                        tint_of(tint)[3], tile_outer(piece), TILE_MATERIAL, tile_outer(piece), tile_mask_path(piece))
        check_m2(data, skin)
        files['%s\\%s.m2' % (FOLDER, name)] = data
        files['%s\\%s00.skin' % (FOLDER, name)] = skin
    return files


def _f(v):
    return struct.unpack('<I', struct.pack('<f', v))[0]


def display_row(display):
    """GameObjectDisplayInfo (19 fields): the model (its string set by an edit), no sounds, its box."""
    return [display, 0] + [0] * 10 + [_f(BOUNDS[0]), _f(BOUNDS[1]), _f(BOUNDS[2]), _f(BOUNDS[3]), _f(BOUNDS[4]), _f(BOUNDS[5]), 0]


def client_dbc_edits():
    """{table: build.py edits} - the rows for the shapes' models."""
    rows, names = [], []
    for go, display, shape, arc, set_index, durations, tint in entries():
        rows.append(display_row(display))
        names.append(('str', display, 1, '%s\\%s.mdx' % (FOLDER, model_name(shape, set_index, tint))))
    for go, display, shape, arc, set_index, durations, tint, piece in tile_entries():
        rows.append(display_row(display))
        names.append(('str', display, 1, '%s\\%s.mdx' % (FOLDER, tile_model_name(shape, set_index, tint, piece))))
    return {'GameObjectDisplayInfo.dbc': [('append', rows)] + names}


# ---- for the server -----------------------------------------------------------------------------------------------
def server_sql():
    rows = entries() + [(go, display, shape, arc, k, durations, tint) for go, display, shape, arc, k, durations, tint, _ in tile_entries()]
    names = {go: model_name(shape, k, tint) for go, display, shape, arc, k, durations, tint in entries()}
    names.update({go: tile_model_name(shape, k, tint, piece) for go, display, shape, arc, k, durations, tint, piece in tile_entries()})
    ids = lambda k: ','.join(str(r[k]) for r in rows)  # noqa: E731
    span = lambda a: ','.join(str(i) for i in range(*a))  # noqa: E731
    out = ['', '-- Telegraphs on the ground (tools/telegraphs/ground.py): one flat object per telegraph - the area, and the fill',
           '-- growing to it (the model\'s own Custom0-3 animations) - owned by the enemy; the client patch carries the models.',
           '-- the first version\'s shapes were creatures: gone',
           'DELETE FROM `creature_template` WHERE `entry` IN (%s);' % span(OLD_CREATURES),
           'DELETE FROM `creature_template_model` WHERE `CreatureID` IN (%s);' % span(OLD_CREATURES),
           'DELETE FROM `creature_template_movement` WHERE `CreatureId` IN (%s);' % span(OLD_CREATURES),
           'DELETE FROM `creature_model_info` WHERE `DisplayID` IN (%s);' % span(OLD_DISPLAYS),
           'DELETE FROM `creaturedisplayinfo_dbc` WHERE `ID` IN (%s);' % span(OLD_DISPLAYS),
           'DELETE FROM `creaturemodeldata_dbc` WHERE `ID` IN (%s);' % span(OLD_MODELS),
           '-- the first tiles (a 3x3 grid): gone',
           'DELETE FROM `gameobject_template` WHERE `entry` BETWEEN %d AND %d;' % (OLD_TILE_GO[0], OLD_TILE_GO[1] - 1),
           'DELETE FROM `gameobject_template_addon` WHERE `entry` BETWEEN %d AND %d;' % (OLD_TILE_GO[0], OLD_TILE_GO[1] - 1),
           'DELETE FROM `gameobjectdisplayinfo_dbc` WHERE `ID` BETWEEN %d AND %d;' % (OLD_TILE_DISPLAY[0], OLD_TILE_DISPLAY[1] - 1),
]
    out.append('DELETE FROM `gameobjectdisplayinfo_dbc` WHERE `ID` IN (%s);' % ids(1))
    out.append('INSERT INTO `gameobjectdisplayinfo_dbc` VALUES')
    out.append(',\n'.join("(%d,'%s\\\\%s.mdx',0,0,0,0,0,0,0,0,0,0,%s,%s,%s,%s,%s,%s,0)" % (
        display, FOLDER.replace('\\', '\\\\'), names[go], *[repr(v) for v in BOUNDS])
        for go, display, shape, arc, k, durations, tint in rows) + ';')
    out.append('-- type 5 (generic), no name; not selectable (0x10): nothing to point at')
    out.append('DELETE FROM `gameobject_template` WHERE `entry` IN (%s);' % ids(0))
    out.append('INSERT INTO `gameobject_template` (`entry`, `type`, `displayId`, `name`, `IconName`, `castBarCaption`, `unk1`, `size`, '
               + ', '.join('`Data%d`' % i for i in range(24)) + ', `AIName`, `ScriptName`, `VerifiedBuild`) VALUES')
    out.append(',\n'.join("(%d,5,%d,'','','','',1,%s,'','',NULL)" % (go, display, ','.join(['0'] * 24))
                          for go, display, *_ in rows) + ';')
    out.append('DELETE FROM `gameobject_template_addon` WHERE `entry` IN (%s);' % ids(0))
    out.append('INSERT INTO `gameobject_template_addon` (`entry`, `faction`, `flags`, `mingold`, `maxgold`, `artkit0`, `artkit1`, '
               '`artkit2`, `artkit3`) VALUES')
    out.append(',\n'.join('(%d,0,16,0,0,0,0,0,0)' % r[0] for r in rows) + ';')
    return '\n'.join(out) + '\n'


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else None
    files = client_files()
    if not files:
        print('numpy / Pillow missing - no shapes')
        return 1
    for path, data in files.items():
        if path.endswith('.blp'):
            img = Image.open(io.BytesIO(data))            # Pillow's own BLP reader: the texture decodes
            img.load()
            if out:
                os.makedirs(out, exist_ok=True)
                img.convert('RGBA').save(os.path.join(out, os.path.basename(path)[:-4] + '.png'))
    print('Ground telegraphs: %d files, %d bytes; models check out, textures decode' % (len(files), sum(map(len, files.values()))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
