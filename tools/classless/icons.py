"""
NikoCraft's own icons for the Classless spells (tools/classless/classless.py), drawn here and written as the client's
texture format (BLP2, DXT1, with mipmaps - the way the game's own icons are stored).

  - Classless: the emblem of the spell book's Classless tab - a ring of the nine class colours around a compass star:
    every class, and none of them.
  - Armless Strike: a bare fist (the game's gauntlet art) over an impact burst.
  - Rock Throw: a rock flying through a dusk sky.
Each spell icon carries the emblem as a small badge in its corner, so a Classless spell reads as one at a glance.

Needs Pillow and numpy; textures() returns {} without them (classless.py then falls back to the game's own icons).
Preview:  python tools\\classless\\icons.py [out folder]   (writes the icons as PNG, 4x)
"""
import io
import math
import os
import struct
import sys

try:
    import numpy as np
    from PIL import Image, ImageDraw, ImageFilter
except ImportError:  # the client patch goes on without them
    np = Image = ImageDraw = ImageFilter = None

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SIZE = 64            # the game's icon size
WORK = 256           # drawn at 4x, then brought down (smooth edges)

# RAID_CLASS_COLORS, in the class order of the client (Warrior ... Druid; no Death Knight - the Adventurer can't be one)
CLASS_COLORS = [(199, 156, 110), (245, 140, 186), (171, 212, 115), (255, 245, 105), (255, 255, 255),
                (0, 112, 222), (105, 204, 240), (148, 130, 201), (255, 125, 10)]
GOLD_LIGHT, GOLD_DARK = (255, 226, 140), (150, 98, 30)


def _radial(size, inner, outer, center=None, power=1.0):
    cx, cy = center or (size / 2, size / 2)
    y, x = np.mgrid[0:size, 0:size]
    d = np.clip(np.hypot(x - cx, y - cy) / (size * 0.72), 0, 1) ** power
    img = np.zeros((size, size, 4), np.float32)
    for k in range(3):
        img[..., k] = inner[k] * (1 - d) + outer[k] * d
    img[..., 3] = 255
    return Image.fromarray(img.astype(np.uint8), 'RGBA')


def _star(draw, cx, cy, r_out, r_in, points, fill, rotation=0.0):
    pts = []
    for i in range(points * 2):
        r = r_out if i % 2 == 0 else r_in
        a = rotation + math.pi * i / points - math.pi / 2
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    draw.polygon(pts, fill=fill)


def wheel(size, with_background=True):
    """The Classless emblem at `size` (square RGBA)."""
    s = size
    img = _radial(s, (46, 60, 82), (10, 12, 20), power=0.9) if with_background else Image.new('RGBA', (s, s), (0, 0, 0, 0))
    c = s / 2
    r_out, r_in = s * 0.43, s * 0.235
    # the wedges, lit from the top left
    ring = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(ring)
    n = len(CLASS_COLORS)
    for i, color in enumerate(CLASS_COLORS):
        start = -90 + i * 360 / n
        mid = math.radians(start + 180 / n)
        light = 0.9 + 0.18 * (-math.cos(mid) * 0.6 - math.sin(mid) * 0.8)      # facing the top left: brighter
        shade = tuple(min(255, int(v * light)) for v in color) + (255,)
        d.pieslice([c - r_out, c - r_out, c + r_out, c + r_out], start, start + 360 / n, fill=shade)
    # the separators between the classes
    for i in range(n):
        a = math.radians(-90 + i * 360 / n)
        d.line([(c + r_in * math.cos(a), c + r_in * math.sin(a)), (c + r_out * math.cos(a), c + r_out * math.sin(a))],
               fill=(20, 16, 12, 255), width=max(1, int(s * 0.012)))
    # the hole in the middle
    d.ellipse([c - r_in, c - r_in, c + r_in, c + r_in], fill=(0, 0, 0, 0))
    hole = Image.new('L', (s, s), 0)
    ImageDraw.Draw(hole).ellipse([c - r_in, c - r_in, c + r_in, c + r_in], fill=255)
    ring.putalpha(Image.fromarray(np.minimum(np.array(ring.getchannel('A')), 255 - np.array(hole))))
    # a soft inner shadow on the ring (depth)
    depth = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    ImageDraw.Draw(depth).ellipse([c - r_out * 0.98, c - r_out * 0.98, c + r_out * 0.98, c + r_out * 0.98],
                                  outline=(0, 0, 0, 120), width=int(s * 0.05))
    depth = depth.filter(ImageFilter.GaussianBlur(s * 0.02))
    img.alpha_composite(ring)
    img.alpha_composite(depth)
    # the gold rims
    d = ImageDraw.Draw(img)
    w = max(1, int(s * 0.03))
    for r, col in ((r_out + w * 0.5, GOLD_DARK), (r_out, GOLD_LIGHT), (r_in, GOLD_LIGHT), (r_in - w * 0.5, GOLD_DARK)):
        d.ellipse([c - r, c - r, c + r, c + r], outline=col + (255,), width=w)
    # the centre: a dark disc and the compass star with a glow
    d.ellipse([c - r_in + w, c - r_in + w, c + r_in - w, c + r_in - w], fill=(24, 30, 44, 255))
    glow = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    _star(ImageDraw.Draw(glow), c, c, r_in * 1.05, r_in * 0.3, 4, (255, 240, 190, 200))
    img.alpha_composite(glow.filter(ImageFilter.GaussianBlur(s * 0.03)))
    d = ImageDraw.Draw(img)
    _star(d, c, c, r_in * 0.95, r_in * 0.26, 4, GOLD_LIGHT + (255,))
    _star(d, c, c, r_in * 0.55, r_in * 0.18, 4, (255, 255, 240, 255), rotation=math.pi / 4)
    _star(d, c, c, r_in * 0.95, r_in * 0.26, 4, None)
    return img


def badge(img):
    """The emblem small in the bottom right corner, on a dark disc."""
    s = img.size[0]
    b = int(s * 0.33)
    x, y = s - b - int(s * 0.03), s - b - int(s * 0.03)
    shadow = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    ImageDraw.Draw(shadow).ellipse([x - s * 0.02, y - s * 0.02, x + b + s * 0.02, y + b + s * 0.02], fill=(0, 0, 0, 200))
    img.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(s * 0.015)))
    small = wheel(b, with_background=False)
    disc = Image.new('RGBA', (b, b), (0, 0, 0, 0))
    ImageDraw.Draw(disc).ellipse([b * 0.06, b * 0.06, b * 0.94, b * 0.94], fill=(16, 20, 30, 255))
    disc.alpha_composite(small)
    img.alpha_composite(disc, (x, y))
    return img


def armless_strike(fist):
    """fist: the game's gauntlet icon (64x64 RGBA). Its dark background gives way to an impact burst."""
    s = WORK
    img = _radial(s, (255, 236, 150), (150, 40, 8), center=(s * 0.42, s * 0.42), power=0.65)
    d = ImageDraw.Draw(img)
    # the burst's rays
    for i in range(14):
        a = 2 * math.pi * i / 14 + 0.12
        r1, r2 = s * 0.18, s * (0.72 if i % 2 else 0.55)
        w = 0.07
        pts = [(s * 0.42 + r1 * math.cos(a - w), s * 0.42 + r1 * math.sin(a - w)),
               (s * 0.42 + r2 * math.cos(a), s * 0.42 + r2 * math.sin(a)),
               (s * 0.42 + r1 * math.cos(a + w), s * 0.42 + r1 * math.sin(a + w))]
        d.polygon(pts, fill=(255, 250, 210, 150))
    img = img.filter(ImageFilter.GaussianBlur(1.2))
    # the fist, its background keyed out by how dark it is
    inner = fist.crop((3, 3, 61, 61))                      # the art without its painted frame
    fs = int(s * 0.8)
    big = Image.new('RGBA', (s, s), (0, 0, 0, 255))
    big.paste(inner.resize((fs, fs), Image.LANCZOS), (int(s * 0.04), int(s * 0.03)))
    a = np.array(big).astype(np.float32)
    lum = a[..., :3].mean(axis=2)
    alpha = np.clip((lum - 8) / 22.0, 0, 1)
    # keep the fist's own shadows: whatever is inside the fist's silhouette (blurred mask) stays
    solid = Image.fromarray((alpha * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(4))
    alpha = np.maximum(alpha, np.array(solid).astype(np.float32) / 255.0 * 0.92)
    # nothing from the art's corners (bits of its frame): only what lies within the fist's oval
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32)
    fx, fy = s * 0.04 + fs / 2, s * 0.03 + fs / 2
    oval = np.clip((1.0 - np.hypot((xx - fx) / (fs * 0.52), (yy - fy) / (fs * 0.55))) * 12, 0, 1)
    a[..., 3] = alpha * oval * 255
    fist_layer = Image.fromarray(a.astype(np.uint8), 'RGBA')
    # a dark rim around the fist so it sits on the burst
    rim = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    rim.putalpha(fist_layer.getchannel('A').filter(ImageFilter.MaxFilter(7)).filter(ImageFilter.GaussianBlur(3)))
    rim = Image.fromarray((np.array(rim) * np.array([0, 0, 0, 0.7])).astype(np.uint8), 'RGBA')
    img.alpha_composite(rim)
    img.alpha_composite(fist_layer)
    return badge(img.resize((SIZE * 4, SIZE * 4), Image.LANCZOS))


def rock_throw():
    s = WORK
    # a dusk sky: deep blue at the top to amber low
    y = np.linspace(0, 1, s)[:, None]
    sky = np.zeros((s, s, 4), np.float32)
    top, low = np.array([30, 44, 88]), np.array([214, 128, 60])
    for k in range(3):
        sky[..., k] = top[k] * (1 - y) + low[k] * y
    sky[..., 3] = 255
    img = Image.fromarray(sky.astype(np.uint8), 'RGBA')
    d = ImageDraw.Draw(img)
    # the motion streaks (from the bottom left, where it was thrown)
    cx, cy, r = s * 0.6, s * 0.38, s * 0.25
    for k, (off, width, alpha) in enumerate(((-0.55, 0.12, 170), (0.0, 0.18, 220), (0.55, 0.11, 160))):
        nx, ny = math.cos(math.radians(-35 + 90)), math.sin(math.radians(-35 + 90))
        ox, oy = cx + nx * r * off, cy + ny * r * off
        tail = (ox - s * 0.62, oy + s * 0.43)
        trail = Image.new('RGBA', (s, s), (0, 0, 0, 0))
        ImageDraw.Draw(trail).line([tail, (ox, oy)], fill=(255, 236, 200, alpha), width=int(s * width * 0.5))
        img.alpha_composite(trail.filter(ImageFilter.GaussianBlur(s * 0.025)))
    rnd = np.random.default_rng(7)
    # the rock: an uneven outline, shaded by a light from the top left with a noisy, pitted surface
    angles = np.linspace(0, 2 * math.pi, 15, endpoint=False)
    radii = r * (0.82 + 0.22 * rnd.random(15))
    outline = [(cx + rr * math.cos(a), cy + rr * 0.88 * math.sin(a)) for a, rr in zip(angles, radii)]
    mask = Image.new('L', (s, s), 0)
    ImageDraw.Draw(mask).polygon(outline, fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(2))
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32)
    nx_, ny_ = (xx - cx) / r, (yy - cy) / r
    nz = np.sqrt(np.clip(1 - nx_ ** 2 - ny_ ** 2, 0, 1))
    light = np.clip(-0.55 * nx_ - 0.6 * ny_ + 0.6 * nz, 0, 1)
    noise = np.array(Image.fromarray((rnd.random((s // 8, s // 8)) * 255).astype(np.uint8)).resize((s, s), Image.BICUBIC)) / 255.0
    fine = np.array(Image.fromarray((rnd.random((s // 2, s // 2)) * 255).astype(np.uint8)).resize((s, s), Image.BICUBIC)) / 255.0
    tone = 0.25 + 0.75 * light * (0.75 + 0.25 * noise) - 0.12 * (fine > 0.8)
    base = np.array([128, 116, 100], np.float32)
    rock = np.zeros((s, s, 4), np.float32)
    for k in range(3):
        rock[..., k] = np.clip(base[k] * tone * 1.35 + 18 * noise, 0, 255)
    rock[..., 3] = np.array(mask)
    rock_layer = Image.fromarray(rock.astype(np.uint8), 'RGBA')
    edge = Image.new('RGBA', (s, s), (20, 14, 10, 0))
    edge.putalpha(mask.filter(ImageFilter.MaxFilter(5)).point(lambda v: min(255, v)))
    edge = Image.fromarray((np.array(edge) * np.array([1, 1, 1, 0.8])).astype(np.uint8), 'RGBA')
    img.alpha_composite(edge)
    img.alpha_composite(rock_layer)
    # a glint where the light hits
    glint = Image.new('RGBA', (s, s), (0, 0, 0, 0))
    ImageDraw.Draw(glint).ellipse([cx - r * 0.55, cy - r * 0.6, cx - r * 0.15, cy - r * 0.3], fill=(255, 245, 220, 120))
    img.alpha_composite(glint.filter(ImageFilter.GaussianBlur(s * 0.02)))
    return badge(img.resize((SIZE * 4, SIZE * 4), Image.LANCZOS))


def emblem():
    return wheel(SIZE * 4)


# ---- BLP2 / DXT1 --------------------------------------------------------------------------------------------------
def _565(c):
    return (int(c[0]) >> 3) << 11 | (int(c[1]) >> 2) << 5 | (int(c[2]) >> 3)


def _rgb(v):
    r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
    return np.array([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)], np.float32)


def _dxt1_block(px):
    """px: 16 x 3 floats. An opaque DXT1 block (four-colour mode): endpoints along the colours' main axis."""
    mean = px.mean(axis=0)
    centred = px - mean
    cov = centred.T @ centred
    axis = np.array([0.577, 0.577, 0.577], np.float32)
    for _ in range(8):
        nxt = cov @ axis
        norm = np.linalg.norm(nxt)
        if norm < 1e-6:
            break
        axis = nxt / norm
    proj = centred @ axis
    lo, hi = mean + axis * proj.min(), mean + axis * proj.max()
    c0, c1 = _565(np.clip(hi, 0, 255)), _565(np.clip(lo, 0, 255))
    if c0 < c1:
        c0, c1 = c1, c0
    if c0 == c1:
        return struct.pack('<HHI', c0, c1, 0)
    a, b = _rgb(c0), _rgb(c1)
    palette = np.stack([a, b, (2 * a + b) / 3, (a + 2 * b) / 3])
    idx = np.argmin(((px[:, None, :] - palette[None, :, :]) ** 2).sum(axis=2), axis=1)
    bits = 0
    for i, v in enumerate(idx):
        bits |= int(v) << (2 * i)
    return struct.pack('<HHI', c0, c1, bits)


def _dxt1(img):
    a = np.array(img.convert('RGB')).astype(np.float32)
    h, w = a.shape[:2]
    out = bytearray()
    for by in range(0, max(h, 4), 4):
        for bx in range(0, max(w, 4), 4):
            block = np.zeros((4, 4, 3), np.float32)
            for y in range(4):
                for x in range(4):
                    block[y, x] = a[min(by + y, h - 1), min(bx + x, w - 1)]
            out += _dxt1_block(block.reshape(16, 3))
    return bytes(out)


def blp(img):
    """A 64x64 RGBA image as a BLP2 texture laid out as the game's icons are: DXT1, no alpha, mip levels 64 to 1."""
    img = img.convert('RGBA').resize((SIZE, SIZE), Image.LANCZOS)
    mips, size = [], SIZE
    while size >= 1:
        mips.append(_dxt1(img.resize((size, size), Image.LANCZOS) if size != SIZE else img))
        size //= 2
    offsets, sizes, pos = [], [], 148 + 1024
    for m in mips:
        offsets.append(pos)
        sizes.append(len(m))
        pos += len(m)
    offsets += [0] * (16 - len(offsets))
    sizes += [0] * (16 - len(sizes))
    # magic, type 1, compression 2 (DXT), alpha depth 0, alpha type 0, mip flag 17 (as the game's icons), size
    header = struct.pack('<4sIBBBBII', b'BLP2', 1, 2, 0, 0, 17, SIZE, SIZE)
    header += struct.pack('<16I', *offsets) + struct.pack('<16I', *sizes)
    return header + bytes(1024) + b''.join(mips)


# ---- for the client patch -----------------------------------------------------------------------------------------
TEXTURES = {    # the icon's name (classless.py's SpellIcon rows point at Interface\Icons\<name>) -> how it is drawn
    'NikoCraft_Classless': lambda fist: emblem(),
    'NikoCraft_ArmlessStrike': armless_strike,
    'NikoCraft_RockThrow': lambda fist: rock_throw(),
}


def images(fist):
    return {name: draw(fist) for name, draw in TEXTURES.items()}


def textures(read_client_file):
    """{archive path: BLP bytes}; read_client_file(path) -> bytes reads the client's own files (the gauntlet art).
    {} when Pillow / numpy are missing."""
    if Image is None:
        return {}
    fist = Image.open(io.BytesIO(read_client_file('Interface\\Icons\\INV_Gauntlets_04.blp'))).convert('RGBA')
    return {'Interface\\Icons\\%s.blp' % name: blp(img) for name, img in images(fist).items()}


if __name__ == '__main__':
    sys.path.insert(0, os.path.join(ROOT, 'tools', 'client-patch'))
    import build  # noqa: E402
    client = os.path.join(ROOT, 'game', 'World Of Warcraft 3.3.5a')
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'tools', 'classless')
    fist = Image.open(io.BytesIO(build.client_file(client, 'Interface\\Icons\\INV_Gauntlets_04.blp'))).convert('RGBA')
    for name, img in images(fist).items():
        small = img.resize((SIZE, SIZE), Image.LANCZOS)
        # as the game will show it: decoded back from the BLP
        game = Image.open(io.BytesIO(blp(img))).convert('RGBA')
        sheet = Image.new('RGBA', (SIZE * 8 + 8, SIZE * 4), (30, 30, 30, 255))
        sheet.alpha_composite(small.resize((SIZE * 4, SIZE * 4), Image.NEAREST), (0, 0))
        sheet.alpha_composite(game.resize((SIZE * 4, SIZE * 4), Image.NEAREST), (SIZE * 4 + 8, 0))
        path = os.path.join(out, name + '.png')
        sheet.save(path)
        print(name, '->', path)
