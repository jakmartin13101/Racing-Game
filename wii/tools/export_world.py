"""Converts the browser game's volcano map into the small big-endian files the Wii build embeds.

    python wii/tools/export_world.py            (run from the repository root)

Reads  game/public/world/track.json, height.u16 and masks.png
Writes wii/data/world.bin   terrain at 6 m spacing (513 x 513): heights plus baked vertex colours (RGB565),
                            lava rivers, the lava lake and crater pool, and the village buildings
       wii/data/tracks.bin  the four volcano tracks: racing line rows (1 m apart) with the road's
                            height at its left edge, centre and right edge, width, laps, jumps and the crater leap

The browser game samples its terrain every 1.5 m with 2K textures. The Wii gets a quarter of that resolution
and no textures in the data at all: the colour of the ground (ash, scoria, basalt, dry grass, scorched rock
near lava, the gravel of the road verges) is baked into each vertex here, lit by the same low sun. The ground
under every road is pressed a little below the road so the coarser terrain never pokes through it.
"""
import json
import os
import struct
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'game', 'public', 'world')
OUT = os.path.join(ROOT, 'wii', 'data')
STEP = 4  # 2049 samples -> 513

d = json.load(open(os.path.join(SRC, 'track.json')))
g = d['grid']
ext = d['extent']
half = ext / 2
raw = np.fromfile(os.path.join(SRC, 'height.u16'), dtype='<u2')[: g * g].reshape(g, g).astype(np.float64)
H = d['hmin'] + raw * (d['hmax'] - d['hmin']) / 65535.0

# --- downsample: a small box filter, then every 4th sample
k = 2
pad = np.pad(H, k, mode='edge')
acc = np.zeros_like(H)
for dz in range(-k, k + 1):
    for dx in range(-k, k + 1):
        acc += pad[k + dz:k + dz + g, k + dx:k + dx + g]
Hs = (acc / (2 * k + 1) ** 2)[::STEP, ::STEP].copy()
G = Hs.shape[0]
res = ext / (G - 1)
print('terrain', G, 'x', G, 'at', res, 'm')

# --- the road surface: the browser game drapes its road on the full-resolution ground, so sample that ground at
# each row's left edge, centre and right edge (lat along n = (-tz, tx), as in game/src/track.js)
def height_full(x, z):
    fx = np.clip((np.asarray(x) + half) / (ext / (g - 1)), 0, g - 1.001)
    fz = np.clip((np.asarray(z) + half) / (ext / (g - 1)), 0, g - 1.001)
    ix, iz = fx.astype(int), fz.astype(int)
    tx, tz = fx - ix, fz - iz
    a = H[iz, ix] * (1 - tx) + H[iz, ix + 1] * tx
    b = H[iz + 1, ix] * (1 - tx) + H[iz + 1, ix + 1] * tx
    return a * (1 - tz) + b * tz

ROWS = {}
for t in d['tracks']:
    c = np.array(t['centre'])
    n = len(c)
    w = t['width']
    nxt = np.roll(c, -1, 0) if t['closed'] else np.vstack([c[1:], c[-1:]])
    prv = np.roll(c, 1, 0) if t['closed'] else np.vstack([c[:1], c[:-1]])
    tx, tz = nxt[:, 0] - prv[:, 0], nxt[:, 2] - prv[:, 2]
    L = np.hypot(tx, tz); L[L == 0] = 1
    nx, nz = -tz / L, tx / L
    yl = height_full(c[:, 0] - nx * w / 2, c[:, 2] - nz * w / 2) + 0.1
    yc = height_full(c[:, 0], c[:, 2]) + 0.1
    yr = height_full(c[:, 0] + nx * w / 2, c[:, 2] + nz * w / 2) + 0.1
    kind = np.zeros(n, int)
    bridge = t.get('bridge') or [-1, -1]
    for i in range(n):
        if c[i, 4]:
            kind[i] = 2 if bridge[0] <= i <= bridge[1] else 1
    # bridge deck and the air over the gaps follow the racing line's own height
    m = kind > 0
    yl[m] = yc[m] = yr[m] = c[m, 1]
    # the heightfield dips into the channel at a gap's or bridge's edge rows: carry the road's own slope
    # over the last three rows on each side instead, so trucks don't hit a pothole at the lip
    for i in range(n):
        for side in (-1, 1):
            j = (i + side) % n
            if kind[i] == 0 or kind[j] != 0: continue
            for a in (yl, yc, yr):
                e = [a[(i + side * k) % n] for k in (4, 6)]
                for k in (1, 2, 3):
                    a[(i + side * k) % n] = e[0] + (e[0] - e[1]) / 2 * (4 - k)
    ROWS[t['id']] = (c, nx, nz, yl, yc, yr, kind)

# --- press the coarse ground under the roads below the road surface
xs = -half + np.arange(G) * res
for t in d['tracks']:
    c, nx, nz, yl, yc, yr, kind = ROWS[t['id']]
    w = t['width']
    for i in range(0, len(c), 2):
        if (kind[max(0, i - 6):i + 7] == 1).any():  # lava gap: leave the channel and its banks alone
            continue
        x, z = c[i, 0], c[i, 2]
        low = min(yl[i], yc[i], yr[i]) - 0.3
        r = w / 2 + 5
        ix0 = max(0, int((x - r + half) / res)); ix1 = min(G - 1, int((x + r + half) / res) + 1)
        iz0 = max(0, int((z - r + half) / res)); iz1 = min(G - 1, int((z + r + half) / res) + 1)
        gx, gz = np.meshgrid(xs[ix0:ix1 + 1], xs[iz0:iz1 + 1])
        dist = np.hypot(gx - x, gz - z)
        lim = low + np.clip(dist - w / 2 - 1, 0, None) * 0.7
        blk = Hs[iz0:iz1 + 1, ix0:ix1 + 1]
        m = dist < r
        blk[m] = np.minimum(blk[m], lim[m])

# --- colours
masks = np.asarray(Image.open(os.path.join(SRC, 'masks.png')).convert('RGB')).astype(np.float64) / 255
mi = np.minimum(np.arange(G) * (masks.shape[0] - 1) // (G - 1), masks.shape[0] - 1)
M = masks[np.ix_(mi, mi)]
lavaGlow, road, burn = M[..., 0], M[..., 1], M[..., 2]

gz_, gx_ = np.gradient(Hs, res)
nrm = np.stack([-gx_, np.ones_like(Hs), -gz_], -1)
nrm /= np.linalg.norm(nrm, axis=-1, keepdims=True)
slope = 1 - nrm[..., 1]
sun = np.array([-0.45, 0.78, 0.43]); sun /= np.linalg.norm(sun)
light = 0.42 + 0.72 * np.clip(nrm @ sun, 0, 1)

rng = np.random.default_rng(7)
noise = rng.random((G, G))
noise = (noise + np.roll(noise, 1, 0) + np.roll(noise, 1, 1) + np.roll(noise, -1, 0)) / 4

def mix(a, b, t):
    t = np.clip(t, 0, 1)[..., None]
    return a * (1 - t) + b * t

col = np.zeros((G, G, 3)) + np.array([0.46, 0.42, 0.27])             # dry grass on the plain
col = mix(col, np.array([0.34, 0.27, 0.21]), (Hs - 35) / 70)         # brown volcanic soil on the slopes
col = mix(col, np.array([0.44, 0.42, 0.41]), (Hs - 200) / 140)       # grey ash high on the cone
col = mix(col, np.array([0.21, 0.19, 0.19]), (slope - 0.18) / 0.2)   # dark basalt on steep faces
col = mix(col, np.array([0.12, 0.10, 0.10]), burn * 1.2)             # scorched channels
col = mix(col, np.array([0.40, 0.34, 0.27]), road * 0.8)             # gravel verges along the roads
col = mix(col, np.array([0.45, 0.16, 0.06]), (lavaGlow - 0.55) * 2)  # rock glowing beside the lava
col *= (0.88 + 0.24 * noise)[..., None]
col *= light[..., None]
# lava glow is light of its own: not shaded by the sun
col += np.array([0.5, 0.12, 0.0]) * np.clip((lavaGlow - 0.75) * 3, 0, 1)[..., None]
col = np.clip(col, 0, 1)

def rgb565(c):
    r = (c[..., 0] * 31 + 0.5).astype(np.uint16)
    gg = (c[..., 1] * 63 + 0.5).astype(np.uint16)
    b = (c[..., 2] * 31 + 0.5).astype(np.uint16)
    return (r << 11) | (gg << 5) | b

hmin, hmax = float(Hs.min()) - 1, float(Hs.max()) + 1
hq = np.round((Hs - hmin) / (hmax - hmin) * 65535).astype('>u2')

os.makedirs(OUT, exist_ok=True)
with open(os.path.join(OUT, 'world.bin'), 'wb') as f:
    f.write(b'GRW1')
    f.write(struct.pack('>HHfff', G, 0, ext, hmin, hmax))
    f.write(hq.tobytes())
    f.write(rgb565(col).astype('>u2').tobytes())
    rivers = d['rivers']
    f.write(struct.pack('>H', len(rivers)))
    for r in rivers:
        pts, ws = r['points'], r['width']
        if not isinstance(ws, list):
            ws = [ws] * len(pts)
        f.write(struct.pack('>H', len(pts)))
        for p, w in zip(pts, ws):
            f.write(struct.pack('>ffff', p[0], p[1], p[2], w))
    for key in ('lake', 'crater'):
        o = d[key]
        f.write(struct.pack('>ffff', o['x'], o['z'], o['r'], o['y']))
    b = d['buildings']
    f.write(struct.pack('>H', len(b)))
    for o in b:
        f.write(struct.pack('>ffffffBBH', o['x'], o['z'], o['y'], o['yaw'], o['w'], o['d'], o['floors'], o['kind'], 0))
print('world.bin', os.path.getsize(os.path.join(OUT, 'world.bin')), 'bytes')

# --- tracks
with open(os.path.join(OUT, 'tracks.bin'), 'wb') as f:
    f.write(b'GRT1')
    f.write(struct.pack('>H', len(d['tracks'])))
    for t in d['tracks']:
        c = t['centre']
        n = len(c)
        jump = t.get('jump', t.get('loopJump', -1))
        leap = t.get('leap') or {}
        bridge = t.get('bridge') or [-1, -1]
        f.write(t['name'].encode('ascii', 'replace')[:23].ljust(24, b'\0'))
        f.write(t['id'].encode()[:11].ljust(12, b'\0'))
        f.write(struct.pack('>BBHHHhhhhhhff', 1 if t['closed'] else 0, t['laps'], n, t['start'], t.get('runout', 40),
                            jump, t.get('lip', -1), t.get('land', -1), leap.get('td', -1), bridge[0], bridge[1],
                            t['width'], float(leap.get('v', 0))))
        f.write(struct.pack('>f', float(leap.get('angle', 0))))
        cc, nx, nz, yl, yc, yr, kind = ROWS[t['id']]
        for i in range(n):
            f.write(struct.pack('>fffffBBH', cc[i, 0], cc[i, 2], yl[i], yc[i], yr[i], int(kind[i]), 0, 0))
print('tracks.bin', os.path.getsize(os.path.join(OUT, 'tracks.bin')), 'bytes')
