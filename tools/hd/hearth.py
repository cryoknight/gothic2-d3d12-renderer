"""Fireplaces of stone: every stone one of its own, in beds of mortar, under a worn slab.
Seen from the front they stand towards -z, the wall behind them is at the greatest z."""
import zlib
import numpy as np
import mrm, rock
from odds import Out

UNTIL = (450, 1000, 2200, 1e9)
FACES = [(k, s) for k in range(3) for s in (-1, 1)]
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)

def steps(lo, hi, cell, r, fine=True):
    """places from lo to hi: close together where the edge is round"""
    r = min(r, (hi - lo) * .45); n = max(1, int(round((hi - lo - 2 * r) / cell))) if cell else 1
    return (np.r_[lo, lo + r * .35, np.linspace(lo + r, hi - r, n + 1), hi - r * .35, hi] if fine else np.r_[lo, np.linspace(lo + r, hi - r, n + 1), hi]) if r > 0 else np.linspace(lo, hi, n + 1)

def block(lo, hi, cell, r, wear=0., rough=0., seed=0, warp=None, without=(), crack=(), more=()):
    """a worn block, more: (axis, places) where it must have corners; yields per side its places, normals, (across, up) in cm and triangles.  r: how round the edges; wear: how much deeper in places;
    rough: how uneven its faces, cm; warp: puts the places where they belong; crack: (axis, place) of fine cracks through the whole block"""
    lo, hi = np.asarray(lo, float), np.asarray(hi, float); grid = [steps(lo[k], hi[k], cell, r, cell < 8) for k in range(3)]
    for k, places in more: grid[k] = np.unique(np.r_[grid[k][np.abs(grid[k][:, None] - np.array(places)).min(1) > .3], places])
    at = seed * 37.7; P, F, AB, S = [], [], [], []
    for k, s in FACES:
        if (k, s) in without: continue
        a, b = [i for i in range(3) if i != k]; A, B = np.meshgrid(grid[a], grid[b], indexing='ij'); p = np.empty(A.shape + (3,)); p[..., a], p[..., b], p[..., k] = A, B, hi[k] if s > 0 else lo[k]
        n, m = A.shape; i = np.arange(n * m).reshape(n, m); q = np.concatenate([np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3)])
        if (s > 0) != (k != 1): q = q[:, ::-1]
        F.append(q + sum(map(len, P))); P.append(p.reshape(-1, 3)); AB.append(np.stack([A, B], -1).reshape(-1, 2)); S.append(np.full(n * m, FACES.index((k, s))))
    p, f, ab, side = map(np.concatenate, (P, F, AB, S))
    if r > 0:
        big = np.clip(1 + (wear * np.clip(rock.noise(p + at, 9, seed) * 1.6 + .2, 0, 1) if wear else 0), 1, None); rr = np.minimum(r * big, (hi - lo).min() * .48)[:, None]
        core = np.clip(p, lo + rr, hi - rr); d = p - core; l = np.linalg.norm(d, axis=1, keepdims=True); out = d / np.maximum(l, 1e-9); x = core + out * np.minimum(l, rr)
        if rough: x = x + out * (rough * (1.2 * rock.noise(p + at, 14, seed + 1) + .8 * rock.noise(p + at, 4.5, seed + 2) - 1))[:, None]
        for axis, place in crack:
            o = np.delete(p, axis, 1); w = place + 9 * rock.noise(np.c_[o, o[:, :1] * 0] + at, 11, seed + 3) - 4.5 + 2.5 * rock.noise(np.c_[o, o[:, :1] * 0] + at, 3.5, seed + 4); x = x - out * (1.1 * np.exp(-((p[:, axis] - w) / .7) ** 2))[:, None]
    else: x = p.copy()
    if warp is not None: x = warp(x)
    e = np.cross(x[f[:, 1]] - x[f[:, 0]], x[f[:, 2]] - x[f[:, 0]]); mid = x.mean(0)
    if ((x[f].mean(1) - mid) * e).sum() < 0: f = f[:, ::-1]; e = -e
    if r > 0: w = np.unique(np.round(p * 50).astype(int), axis=0, return_inverse=True)[1].reshape(-1)
    else: w = np.arange(len(p))
    t = np.zeros((w.max() + 1, 3))
    for k in range(3): np.add.at(t, w[f[:, k]], e)
    return x, unit(t[w]), ab, side, f

class Picture:
    """where in the game's picture there is what; places in pixels of it"""
    def __init__(self, t, stones, plain, edge, mortar): self.h, self.w = mrm.texture(t).shape[:2]; self.stones, self.plain, self.edge, self.mortar = [np.array(s, float) for s in stones], plain, edge, mortar
    def uv(self, rect, a, b): x0, y0, x1, y1 = rect; return np.stack([(x0 + (x1 - x0) * a) / self.w, (y0 + (y1 - y0) * b) / self.h], -1)
    def stone(self, wide, high, rng):
        r = np.log([(s[2] - s[0]) / (s[3] - s[1]) for s in self.stones]) - np.log(wide / high); return self.stones[rng.choice(np.argsort(abs(r))[:7])]

def fold(t): t = np.asarray(t) % 2; return np.where(t > 1, 2 - t, t)              # there and back: no seam

class Skin:
    """the outside of a wall that goes around corners: outline(y) gives its corners (x, z) from left to right, seen from outside"""
    def __init__(self, outline): self.outline = outline
    def at(self, s, y, d):
        """s: side number + how far along it, y: height, d: cm out from it"""
        O = self.outline(y); k = np.clip(np.floor(s).astype(int), 0, O.shape[1] - 2); j = np.arange(len(s)); a, b = O[j, k], O[j, k + 1]; f = (s - k)[:, None]; way = unit(b - a); out = np.stack([way[:, 1], -way[:, 0]], 1)
        def turn(c, near):              # at a corner both sides meet: along the half of the angle
            other = np.clip(near, 0, O.shape[1] - 2); w = unit(O[j, other + 1] - O[j, other]); o = np.stack([w[:, 1], -w[:, 0]], 1); h = unit(out + o); return h / np.maximum((h * out).sum(1), .3)[:, None]
        at = lambda m: a * (1 - f) + b * f + (turn(a, k - 1) * (1 - f) + turn(b, k + 1) * f) * m[:, None]
        p = at(d); return np.stack([p[:, 0], y, p[:, 1]], 1)
    def long(self, y): O = self.outline(np.array([y]))[0]; return np.linalg.norm(np.diff(O, axis=0), axis=1)

def courses(y0, y1, high, rng):
    n = max(1, int(round((y1 - y0) / high))); h = rng.uniform(.78, 1.22, n); return y0 + (y1 - y0) * np.r_[0, np.cumsum(h) / h.sum()]

def laid(o, part, pic, skin, y0, y1, high, wide, out, level, rng, free=None, joint=1.1):
    """stones in courses on a skin; free(y): what is left out, as [(from, to)] cm along the wall, both functions of the height"""
    Y = courses(y0, y1, high, rng); cell = (6.5, 14, 0)[level]
    for c in range(len(Y) - 1):
        lo, hi = Y[c], Y[c + 1]; L = skin.long((lo + hi) / 2); C = np.r_[0, np.cumsum(L)]; spans = [(0., C[-1])]
        gap = free((lo + hi) / 2, C) if free else None
        if gap: spans = [(0., gap[0]), (gap[1], C[-1])]
        for a, b in spans:
            n = max(1, int(round((b - a) / wide))); w = rng.uniform(.62, 1.4, n); X = a + (b - a) * np.r_[0, np.cumsum(w) / w.sum()]
            for q in C[1:-1]:                                   # no joint on a corner: one stone goes around it, long and short by turns
                if a < q < b:
                    near = abs(X - q) < wide * .3
                    if near.any(): X[near] = q + wide * .42 * (1 if c % 2 else -1)
            X = np.unique(np.r_[a, X[(X > a + 5) & (X < b - 5)], b])
            for u0, u1 in zip(X[:-1], X[1:]):
                seed = int(rng.integers(1 << 20)); stand = out * rng.uniform(.65, 1.1); j = joint / 2; W, H = u1 - u0, hi - lo; bends = [q for q in C[1:-1] if u0 + 2 < q < u1 - 2]
                x, _, ab, side, f = block((u0 + j, lo + j, -1.5), (u1 - j, hi - j, stand), cell, (2.1, 1.7, 0)[level], (1.3, 1, 0)[level], (.75, .4, 0)[level], seed, None, ((2, -1),))
                if bends:                                       # a row of corners exactly on the edge
                    q = bends[0]; col = np.unique(ab[side == 5][:, 0]); m = col[np.argmin(abs(col - q))]; x[abs(ab[:, 0] - m) < 1e-6, 0] = q
                def end(u, y):                                  # beside an opening whose edge leans
                    if not gap: return u
                    g = free(y, C); last = min(b - a, u1 - u0); t = np.clip((u - b + last) / last if b == gap[0] else (u - a) / last, 0, 1) if last > 0 else 0; t = t if b == gap[0] else 1 - t; return u + (g[0] - gap[0]) * t if b == gap[0] else u + (g[1] - gap[1]) * t if a == gap[1] else u
                u = end(x[:, 0], x[:, 1]); k = np.clip(np.searchsorted(C, u, 'right') - 1, 0, len(L) - 1); s = k + (u - C[k]) / L[k]; y = x[:, 1]; p = skin.at(s, y, x[:, 2]); away = (skin.at(s, y, x[:, 2] + 1) - p) * (side == 5)[:, None]
                r = pic.stone(W, H, rng); m = rng.random() < .5; A = np.clip((x[:, 0] - u0) / W, 0, 1); B = np.clip((hi - y) / H, 0, 1); edge = side != 5
                A = np.where(edge & (side < 2), np.where(A < .5, .06, .94) + (x[:, 2] - stand) * .004, A); B = np.where(edge & (side > 1), np.where(B < .5, .06, .94), B)
                put(o, part, p, f, pic.uv(r, 1 - A if m else A, B), away, (x[:, 0] * 50).round(), (x[:, 1] * 50).round(), (x[:, 2] * 50).round())

def put(o, part, p, f, uv, out, *key):
    """normals from the places as they are now; out: roughly which way is out, for all or for each"""
    e = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
    if (e * (out if np.ndim(out) == 1 else out[f[:, 0]])).sum() < 0: f = f[:, ::-1]
    e = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
    w = np.unique(np.stack(key, 1).astype(int), axis=0, return_inverse=True)[1].reshape(-1) if key else np.arange(len(p)); t = np.zeros((w.max() + 1, 3))
    for k in range(3): np.add.at(t, w[f[:, k]], e)
    o.put(part, p, unit(t[w]), uv, f)

def bed(o, part, pic, skin, y0, y1, level, free=None, out=.4):
    """the mortar behind the stones"""
    L = skin.long((y0 + y1) / 2); cell = (7, 25, 60)[level]; ys = np.linspace(y0, y1, max(1, int((y1 - y0) / cell)) + 1); C = np.r_[0, np.cumsum(L)]
    for k in range(len(L)):
        spans = [(k, k + 1., None)]
        if free: g = lambda y: free(y, C); spans = [(k, k + 1., None)] if not (C[k] < g(y0)[0] < C[k + 1]) else [(k, None, 0), (None, k + 1., 1)]
        for a, b, which in spans:
            t = np.linspace(0, 1, max(1, int(L[k] / cell)) + 1); T, Y = np.meshgrid(t, ys, indexing='ij'); y = Y.reshape(-1)
            if which is None: s = a + T.reshape(-1)
            else: e = k + (free(y, C)[which] - C[k]) / L[k]; s = (k + (e - k) * T.reshape(-1)) if which == 0 else e + (k + 1 - e) * T.reshape(-1)
            p = skin.at(s, y, np.full(len(s), out)); n, m = T.shape; i = np.arange(n * m).reshape(n, m)
            o_ = skin.at(s, y, np.full(len(s), out + 1)) - p
            if level < 2: p = p + o_ * (.5 * rock.noise(p, 5, 9))[:, None]
            f = np.concatenate([np.stack([i[:-1, :-1], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:]], -1).reshape(-1, 3)])
            put(o, part, p, f, pic.uv(pic.mortar, fold(s * L[k] / 60), fold(y / 60)), o_, np.arange(len(p)))

def slab(o, part, pic, lo, hi, level, seed, r=2.2, wear=1.6, rough=.8, crack=(), warp=None, rect=None, span=(150, 60)):
    x, n, ab, side, f = block(lo, hi, (5, 16, 0)[level], (r, r * .8, 0)[level], (wear, wear * .6, 0)[level], (rough, rough * .5, 0)[level], seed, warp, (), crack if level == 0 else ()); size = np.subtract(hi, lo); uv = np.zeros((len(x), 2))
    for k, (axis, s) in enumerate(FACES):
        on = side == k; a, b = [i for i in range(3) if i != axis]; A, B = (ab[on, 0] - lo[a]), (ab[on, 1] - lo[b])
        if axis == 1: uv[on] = pic.uv(rect or pic.plain, fold(A / span[0] + seed * .37), fold(B / span[1] + seed * .21))
        elif axis == 2: uv[on] = pic.uv(rect or pic.edge, fold(A / span[0] + seed * .37), fold((size[1] - B) / span[1] + seed * .13))
        else: uv[on] = pic.uv(rect or pic.edge, fold(B / span[0] + .1), fold((size[1] - A) / span[1] + seed * .13))
    o.put(part, x, n, uv, f)

def arch(o, part, pic, line, wide, z0, z1, level, seed):
    """cut stones around an opening: line: its edge from the lower left over the top, each piece of it one or more stones"""
    line = np.array(line, float); way = unit(np.diff(line, axis=0)); out = np.stack([-way[:, 1], way[:, 0]], 1); mitre = [out[0]] + [unit(a + b) / (unit(a + b) @ a) for a, b in zip(out[:-1], out[1:])] + [out[-1]]; k = 0
    for i in range(len(way)):
        L = np.linalg.norm(line[i + 1] - line[i]); n = max(1, int(round(L / 30)))
        for c in range(n):
            t0, t1 = c / n, (c + 1) / n; k += 1; half = .45 / L
            def warp(x, t0=t0 + half, t1=t1 - half, i=i):
                t = (t0 + (t1 - t0) * x[:, 0] / 30)[:, None]; p = line[i] * (1 - t) + line[i + 1] * t + (mitre[i] * (1 - t) + mitre[i + 1] * t) * x[:, 1:2]; return np.c_[p, x[:, 2]]
            slab(o, part, pic, (0, -1., z0), (30, wide, z1), level, seed + k, 1.3, 1.5, .4, warp=warp, rect=tuple(pic.stones[(seed + k * 5) % len(pic.stones)]), span=(33, 26))

BIG = Picture('OBJ_CITY_BOULDERBIG_01', [(18, 15, 41, 39), (49, 15, 94, 39), (132, 15, 172, 39), (211, 15, 254, 39), (293, 15, 334, 39), (343, 15, 382, 39), (452, 15, 492, 39),
    (32, 46, 79, 70), (277, 46, 315, 70), (321, 46, 351, 70), (357, 46, 405, 70), (453, 46, 505, 70), (17, 77, 60, 102), (342, 77, 369, 102), (376, 77, 418, 102), (456, 77, 499, 102),
    (35, 108, 70, 135), (312, 108, 352, 135), (360, 108, 395, 135), (404, 108, 430, 135), (438, 108, 473, 135), (34, 143, 74, 170), (359, 143, 397, 170), (403, 143, 444, 170)],
    (190, 336, 398, 403), (190, 336, 398, 403), (240, 344, 392, 398))
POOR = Picture('OBJ_CITY_BOULDERPOOR_01', [(63, 268, 96, 289), (73, 309, 107, 334), (19, 353, 60, 366), (24, 387, 59, 405), (63, 387, 97, 405), (100, 372, 146, 382), (180, 295, 217, 311), (166, 320, 193, 335),
    (184, 341, 208, 363), (214, 342, 252, 362), (175, 390, 208, 408), (322, 339, 370, 351), (375, 338, 399, 352), (404, 339, 446, 365), (322, 358, 342, 377), (348, 357, 399, 366), (372, 396, 408, 414),
    (442, 422, 482, 432), (390, 425, 428, 444), (326, 451, 347, 475), (422, 466, 456, 477), (442, 449, 497, 457), (352, 481, 383, 492)],
    (330, 246, 428, 284), (330, 246, 428, 284), (314, 20, 350, 120))

def ring(rows):
    """an outline that goes in towards the top: rows of (y, half width, front, back)"""
    r = np.array(rows, float)
    def at(y): w, f, b = (np.interp(y, r[:, 0], r[:, k]) for k in (1, 2, 3)); return np.stack([np.stack([-w, b], -1), np.stack([-w, f], -1), np.stack([w, f], -1), np.stack([w, b], -1)], 1)
    return Skin(at)

def inside(m, wide, y0, y1, z0, z1):
    """the fire's own place stays the game's"""
    out = []
    for k, (_, a) in enumerate(m.parts):
        p = a[..., :3].astype(float); mid = p.mean(1); on = (abs(p[..., 0]).max(1) < wide + .6) & (p[..., 1].min(1) > y0 - .6) & (p[..., 1].max(1) < y1 + .6) & (p[..., 2].min(1) > z0 - .6) & (p[..., 2].max(1) < z1 + .6)
        flat = (np.ptp(p[..., 2], axis=1) < .1) & (mid[:, 2] < z0 + .6); out.append(np.concatenate([a, m.normals[k]], 2)[on & ~flat].astype(float))
    return np.concatenate(out)

def large(o, m, level, rng, up=(63, 133, 183)):
    base, pic = rock.GAME, BIG; body, hood = ring([(-167, 157, -30, 70), (-37, 157, -30, 70)]), ring([(-18, 87, -15, 70), (up[0], 62, 5, 70), (up[1], 52, 15, 70), (up[2], 42, 66, 70)])
    def free(y, C):
        """the opening with its cut stones, along the wall"""
        half = np.interp(y, (-167, -107, -87, -74, -73.9), (88, 88, 70, 62, 0)); mid = (C[1] + C[2]) / 2; return None if np.ndim(half) == 0 and half <= 0 else (mid - half, mid + half)
    laid(o, base, pic, body, -167, -37, 25, 40, 4.4, level, rng, free); laid(o, base, pic, hood, -18, up[1], 21, 33, 3.6, level, rng); laid(o, base, pic, hood, up[1], up[2], 17, 30, 3, level, rng)
    bed(o, base, pic, body, -73.5, -37, level); bed(o, base, pic, body, -167, -107, level, free); bed(o, base, pic, body, -107, -87, level, free); bed(o, base, pic, body, -87, -74, level, free)
    for a, b in ((-18, up[0]), up[:2], up[1:]): bed(o, base, pic, hood, a, b, level)
    arch(o, base, pic, [(-77, -167), (-77, -107), (-57, -87), (57, -87), (77, -107), (77, -167)], 13, -36, -14, level, 40)
    slab(o, base, pic, (-173, -37.5, -47), (173, -17.5, 70), level, 3, 2.8, 2.2, 1.1, ((0, 61.),)); 
    for k, (a, b) in enumerate(((-183, -58), (-57, 71), (72, 183))): slab(o, base, pic, (a, -182.5, -71), (b, -166.5, 70), level, 11 + k, 2, 1.6, .9)
    return inside(m, 77, -167, -42, -30, 60)

def small(o, m, level, rng, up=(45, 130, 150)):
    base, pic = rock.GAME, POOR; body, hood = ring([(-150, 111, -10, 75), (-50, 111, -10, 75)]), ring([(-35, 106, 0, 75), (up[0], 61, 20, 75), (up[1], 51, 30, 75), (up[2], 50, 70, 75)])
    def free(y, C): mid = (C[1] + C[2]) / 2; return mid - 51 + y * 0, mid + 51 + y * 0
    laid(o, base, pic, body, -150, -50, 18, 30, 4.2, level, rng, free); laid(o, base, pic, hood, -35, up[0], 17, 32, 3.8, level, rng); laid(o, base, pic, hood, up[0], up[1], 16, 27, 3.4, level, rng); laid(o, base, pic, hood, up[1], up[2], 14, 26, 3, level, rng)
    bed(o, base, pic, body, -150, -50, level, lambda y, C: tuple(np.asarray(e) + d for e, d in zip(free(y, C), (5, -5))))
    for a, b in ((-35, up[0]), up[:2], up[1:]): bed(o, base, pic, hood, a, b, level)
    for s in (-1, 1): arch(o, base, pic, [(-41, -150), (-41, -50)] if s < 0 else [(41, -50), (41, -150)], 9.6, -15, 12, level, 60 + 9 * s)
    slab(o, base, pic, (-41, -150, -9.5), (41, -138.8, 60), level, 33, 1, 1, .6)
    slab(o, base, pic, (-122, -50.5, -22), (122, -34.5, 75), level, 5, 2.6, 2.4, 1.2, ((0, -38.),)); slab(o, base, pic, (-67, -150.5, -76), (67, -139.5, -9), level, 21, 2, 2, 1, ((0, 22.),))
    return inside(m, 41, -140, -50, -10, 60)

MODELS = {'NW_CITY_FIREPLACE_LARGE_01': large, 'NW_CITY_FIREPLACE_LARGE_011': lambda *a: large(*a, up=(27, 76, 111)), 'NW_CITY_FIREPLACE_NORMAL_01': small, 'NW_CITY_FIREPLACE_NORMAL_011': lambda *a: small(*a, up=(37, 97, 112))}

def build(m):
    versions = []; A = np.concatenate([a for _, a in m.parts]).astype(float); N = np.concatenate(m.normals); turn = (np.cross(A[:, 1, :3] - A[:, 0, :3], A[:, 2, :3] - A[:, 0, :3]) * N.sum(1)).sum() < 0
    for level, until in enumerate(UNTIL[:3]):
        o = Out(); rest = MODELS[m.name](o, m, level, np.random.default_rng(zlib.crc32(m.name[:26].encode()))); r = rest.reshape(-1, 8)
        o.put(rock.GAME, r[:, :3], r[:, 5:], r[:, 3:5], np.arange(len(r)).reshape(-1, 3)[:, ::-1 if turn else 1]); v, i, s = o.joined(); i = i.reshape(-1, 3)
        versions.append((until, v, (i[:, ::-1] if turn else i).reshape(-1).copy(), s))
    v = np.concatenate([A[..., :3], N, A[..., 3:]], 2).reshape(-1, 8).astype('<f4'); versions.append((UNTIL[3], v, np.arange(len(v), dtype='<u4'), [(rock.GAME, 0, len(v))])); return versions, 0
