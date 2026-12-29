"""Spider webs: the game hangs a blurred picture on a few flat strips whose edges show. Here single threads are drawn: ropes that split into fans where
they are fastened, thinner threads between them, dense cobweb in the corners, loose ends, dust. They hang on soft, uneven sheets, two behind each other, and
nothing is drawn at a sheet's edge. Blended, not cut out: the picture's alpha is how much of a place its threads cover."""
import zlib
import numpy as np
import mrm, odds, rock
from rope import smooth, unit

MODELS = ['NW_MISC_SPIDERWEBS_01']
TEX, WHEEL = 'HD_WEB', 'HD_WEB_WHEEL'                       # g2render/webs.cpp draws both in place of the game's flat webs too
SPAN, HANG = 'DECAL_MISC_SPIDERWEB', 'DECAL_MISC_SPIDERWEBHANG'
THICK, HEAVY = 1.9, 1.45                                # threads: how much wider, how much less can be seen through them, than single ones would be
SIZE = 2048                                              # its upper half: a web between two walls; below: two that hang from a ceiling
TILES = {(SPAN, 5): [(0, 0, 1, .5)], (HANG, 3): [(0, .5, .5, 1)], (HANG, 2): [(.5, .5, .75, 1), (.75, .5, 1, 1)]}      # by the columns of the strip
UNTIL = (1000, 2500, 1e9)
FINE = ((22, 11), (12, 6), (6, 4))                       # squares of a sheet along and down
COLOUR = (188, 184, 174)                                 # dusty silk
PART = 2                                                 # pack.mesh_file: an even part has the first of our pictures
BLEND = 2                                                # src/ipc/g2ipc.h: WORLD_BLEND

class Threads:
    """draws in cm; what lies on each other covers more"""
    def __init__(self, w, h, size, seed): self.w, self.h, self.size, self.rng, self.clear, self.lines = w, h, size, np.random.default_rng(seed), np.zeros(size[::-1]), []
    def draw(self, p, wide, cover, keep=True):
        """p: places in cm, y down; wide: cm from the middle to where it is thin"""
        if keep: self.lines.append(p)
        wide, cover = np.asarray(wide, float) * THICK, np.minimum(np.asarray(cover, float) * HEAVY, .95); s = np.array(self.size) / (self.w, self.h); q = p * s; l = np.r_[0, np.cumsum(np.hypot(*np.diff(q, axis=0).T))]; n = max(int(l[-1] * 1.6), 2)
        t = np.linspace(0, l[-1], n); x, y = np.interp(t, l, q[:, 0]), np.interp(t, l, q[:, 1]); at = t / l[-1] if l[-1] else t
        wide = np.interp(at, np.linspace(0, 1, np.size(wide)), np.atleast_1d(wide)) * s.mean(); cover = np.interp(at, np.linspace(0, 1, np.size(cover)), np.atleast_1d(cover))
        thin = np.minimum(wide / .6, 1); wide = np.maximum(wide, .6); r = int(np.ceil(wide.max() * 2.2)); one = np.zeros(self.size[::-1])
        for dy in range(-r, r + 1):
            for dx in range(-r, r + 1):
                i, j = np.floor(x).astype(int) + dx, np.floor(y).astype(int) + dy; ok = (i >= 0) & (j >= 0) & (i < self.size[0]) & (j < self.size[1])
                d = (i + .5 - x) ** 2 + (j + .5 - y) ** 2; np.maximum.at(one, (j[ok], i[ok]), (cover * thin * np.exp(-d / wide ** 2))[ok])
        x0, x1, y0, y1 = max(int(x.min()) - r, 0), int(x.max()) + r + 2, max(int(y.min()) - r, 0), int(y.max()) + r + 2
        a = self.clear[y0:y1, x0:x1]; a[:] = 1 - (1 - a) * (1 - one[y0:y1, x0:x1])
    def sag(self, a, b, deep, rough=.0, n=25):
        t = np.linspace(0, 1, n)[:, None]; p = a + (b - a) * t; p[:, 1:] += 4 * deep * t * (1 - t)
        if rough: k = self.rng.normal(0, rough, (5, 2)); k[[0, -1]] = 0; p += np.stack([np.interp(t[:, 0], np.linspace(0, 1, 5), k[:, c]) for c in (0, 1)], -1)
        return smooth(np.c_[p[::4], np.zeros(len(p[::4]))], 4)[:, :2] if n > 12 else p         # n - 1: a multiple of 4
    def place(self, lines=None):
        lines = lines or self.lines; p = lines[self.rng.integers(len(lines))]; k = self.rng.uniform(0, len(p) - 1.001); i = int(k); return p[i] + (p[i + 1] - p[i]) * (k - i)
    def between(self, n, near, far, wide, cover, lines=None, dense=None):
        """threads from one line to another"""
        made = tries = 0; lines = list(lines or self.lines)
        while made < n and tries < 60 * n:
            tries += 1; a, b = self.place(lines), self.place(lines); d = np.hypot(*(a - b))
            if not near < d < far or (dense is not None and self.rng.random() > dense((a + b) / 2)): continue
            self.draw(self.sag(a, b, d * self.rng.uniform(.01, .09), n=9), wide * self.rng.uniform(.8, 1.3), cover * self.rng.uniform(.5, 1.2), keep=d > 12); made += 1
    def fan(self, knot, ends, wide, cover):
        """threads that part from a knot, some of them part again"""
        for e in ends:
            p = self.sag(knot, e, self.rng.uniform(-2, 3), 1.0); self.draw(p, (wide, wide * .55), (cover, cover * .75))
            for _ in range(self.rng.integers(1, 4)):
                k = self.rng.integers(len(p) // 4, len(p) - 3); f = e + self.rng.normal(0, 1, 2) * np.where(np.abs(e - knot) > 30, 6, 15); self.draw(self.sag(p[k], f, 1, .6), wide * .45, cover * .6)
    def loose(self, n, long, wide, cover):
        for _ in range(n):
            a = self.place(); l = self.rng.uniform(.25, 1) * long; y = np.linspace(0, l, 12); w = np.cumsum(self.rng.normal(0, .035 * l / 3, 12)); w -= w[0]
            self.draw(np.stack([a[0] + w, a[1] + y], -1), wide, (cover, cover * .8, cover * .35), keep=False)
    def dust(self, n):
        for _ in range(n):
            a = self.place(); d = self.rng.normal(0, 1, 2) * self.rng.uniform(.3, 1.4); self.draw(np.stack([a - d, a, a + d]), (.12, self.rng.uniform(.25, .6), .12), self.rng.uniform(.25, .6), keep=False)
    def done(self):
        """nothing is left at the edges, whatever they hang on"""
        h, w = self.clear.shape; x, y = (np.arange(w) + .5) / w * self.w, (np.arange(h) + .5) / h * self.h
        e = np.minimum(np.minimum(x, self.w - x)[None], np.minimum(y, self.h - y)[:, None]); t = ((e - 1.2) / 6).clip(0, 1); return self.clear * t * t * (3 - 2 * t)

def patches(rng, w, h, n, long):
    """where cobweb is dense: 0..1 at p"""
    c = rng.uniform(0, 1, (n, 2)) * (w, h); r = rng.uniform(.4, 1.1, n) * long; return lambda p: float(np.exp(-((c - p) ** 2).sum(1) / r ** 2).max())

def spanned():
    """ropes from wall to wall that part before both ends, no two alike"""
    T = Threads(470, 190, (SIZE, SIZE // 2), 5); r = T.rng; main = []
    for y0, y1, thick in ((14, 38, 1), (40, 30, .7), (58, 92, .85), (96, 70, .6), (104, 128, 1), (150, 118, .7), (164, 172, .9), (182, 150, .5)):
        p = T.sag(np.array([0, y0 + r.uniform(-6, 6)]), np.array([470, y1 + r.uniform(-6, 6)]), r.uniform(2, 14), 4); T.draw(p, np.array([.34, .24, .2, .24, .34]) * thick, np.array([.8, .55, .45, .55, .8]) * thick ** .5); main.append(p)
    for p in main:
        for left in (True, False):
            for _ in range(r.integers(3, 7)):             # what leaves the rope on its way to the wall
                x = r.uniform(25, 150); k = np.abs(p[:, 0] - (x if left else 470 - x)).argmin(); e = np.array([0 if left else 470, p[k][1] + r.normal(0, 14 + x * .22)])
                if r.random() < .3: e = np.array([(x * r.uniform(.2, .8)) if left else 470 - x * r.uniform(.2, .8), 0 if p[k][1] < 95 else 190])
                T.draw(T.sag(p[k], e, r.uniform(-3, 5), 1.6), (.2, .28), (.4, .65))
    wall = lambda p: .05 + .95 * (abs(p[0] - 235) / 235) ** 1.8; some = patches(r, 470, 190, 16, 34)
    T.between(75, 20, 95, .16, .42, dense=lambda p: .25 + .75 * wall(p)); T.between(560, 5, 34, .12, .34, dense=wall); T.between(2600, 1.5, 11, .1, .26, dense=lambda p: wall(p) ** .6 * some(p) ** 1.5)
    T.loose(70, 38, .12, .4); T.dust(330); return T.done()

def hung(w, n, seed):
    """from the ceiling: threads of every length that lean together, some run into each other, some hang free"""
    T = Threads(w, 234, (round(w / 290 * SIZE / 2), SIZE // 2), seed); r = T.rng; ends = []
    for x in np.linspace(.06, .94, n) * w:
        free = r.random() < .6; k = np.array([np.clip(x + r.normal(0, 12), 8, w - 8), r.uniform(26, 150) ** r.uniform(.94, 1)]); reach = k[1] * r.uniform(.12, .42)
        for _ in range(r.integers(2, 7)):
            up = np.array([np.clip(k[0] + r.normal(0, reach), 2, w - 2), 0]); T.draw(T.sag(k, up, 0, 1.8) + 0, (.22, .3), (.6, .5))
        if free:
            long = r.uniform(.25, 1) * (226 - k[1]); y = np.linspace(0, long, 25); lean = r.normal(0, .05) * y + np.interp(y, np.linspace(0, long, 6), np.r_[0, r.normal(0, 1.6, 5)]); T.draw(np.stack([k[0] + lean, k[1] + y], -1), (.34, .26, .14), (.7, .55, .15))
        ends.append(k)
    ends.sort(key=lambda k: k[0])
    for a, b in list(zip(ends, ends[1:])) + list(zip(ends, ends[2:])):
        for _ in range(r.integers(0, 4)): T.draw(T.sag(a + [0, r.uniform(-20, 45)], b + [0, r.uniform(-20, 45)], r.uniform(3, 22), 1.5), (.24, .16, .24), (.55, .4, .55))
    upper = lambda p: .03 + .97 * np.clip(1.1 - p[1] / 135, 0, 1); some = patches(r, w, 120, max(3, n // 2), 26); k = w / 290
    T.between(int(60 * k), 18, 80, .16, .4, dense=upper); T.between(int(520 * k), 5, 32, .12, .34, dense=upper); T.between(int(2300 * k), 1.5, 11, .1, .26, dense=lambda p: upper(p) * some(p) ** 1.5)
    T.loose(int(75 * k), 70, .12, .4); T.dust(int(280 * k)); return T.done()

def picture():
    out = np.zeros((SIZE, SIZE, 4)); out[..., :3] = COLOUR; h = SIZE // 2; q = h + h // 2
    out[:h, :, 3], out[h:, :h, 3], out[h:, h:q, 3], out[h:, q:, 3] = (255 * a for a in (spanned(), hung(290, 13, 7), hung(145, 7, 19), hung(145, 6, 23)))
    return out

def wheel(corner, seed):
    """a spider's own web, 1 m across, old and torn. corner: only what fits in the upper right one"""
    T = Threads(100, 100, (SIZE // 2, SIZE // 2), seed); r = T.rng
    hub = np.array([84., 15.]) if corner else np.array([49., 47.]); n = 21 if corner else 19; way = np.sort(np.linspace(0, 2 * np.pi, n, endpoint=False) + r.normal(0, .05, n)); far = []
    for a in way:                                         # spokes, out to where they are fastened
        d = np.array([np.cos(a), np.sin(a)]); t = min(((99 if d[k] > 0 else 1) - hub[k]) / d[k] for k in (0, 1) if abs(d[k]) > 1e-6); far.append(min(t, r.uniform(58, 74) if corner else 1e9)); T.draw(T.sag(hub, hub + d * far[-1], r.uniform(-.5, 1.2)), (.1, .13, .17), (.75, .6, .7))
    if corner:                                           # what the loose ends hold on to, from the ceiling to the wall
        ends = [hub + q * np.array([np.cos(w), np.sin(w)]) for q, w in zip(far, way) if 1.3 < w < 3.4]
        ends = [np.array([99, ends[0][1] - 14])] + ends + [np.array([ends[-1][0] + 6, 1])]
        for a, b in zip(ends, ends[1:]): T.draw(T.sag(a, b, -np.hypot(*(a - b)) * .05 if a[1] > 40 else 1.5), .14, .65)
    inner, outer = 2.2, 50 if corner else 43; turns = 19 if corner else 17; torn = {(int(r.integers(n)), int(k)) for k in r.integers(3, turns, 26)}
    for t in range(turns):                                # the spiral, one piece from spoke to spoke, hanging through
        for j in range(n):
            if (j, t) in torn or (t > turns * .6 and r.random() < .16): continue
            k = (j + 1) % n; R = [inner + (outer - inner) * ((t + q / n) / turns) ** .92 * (1 + .035 * np.sin(3 * way[(j + q) % n] + 1)) for q in (0, 1)]
            if R[0] > far[j] - 1 or R[1] > far[k] - 1: continue
            a, b = (hub + q * np.array([np.cos(w), np.sin(w)]) for q, w in zip(R, (way[j], way[k])))
            if min(*a, *b) < 0 or max(*a, *b) > 100: continue
            T.draw(T.sag(a, b, np.hypot(*(a - b)) * r.uniform(.03, .12), n=9), .085, r.uniform(.3, .55), keep=False)
    T.between(60, 1, 9, .08, .3, dense=lambda p: float(np.exp(-((p - hub) ** 2).sum() / 90))); T.loose(16, 17, .09, .4); T.dust(40); return T.done()

def wheels():
    out = np.zeros((SIZE // 2, SIZE, 4)); out[..., :3] = COLOUR
    out[:, :SIZE // 2, 3], out[:, SIZE // 2:, 3] = 255 * wheel(False, 3), 255 * wheel(True, 11)
    return out

def print_faults():
    """g2render knows the game's webs by the 32 x 32 level of their pictures"""
    import os, re, struct
    s = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'g2render', 'webs.cpp'), encoding='utf-8').read(); known = re.findall(r'\{"(\w+)", 0x([0-9A-F]{8}), \d\}', s); bad = [] if len(known) == 7 else ['webs.cpp: %d webs' % len(known)]
    for n, crc in known:
        if n + '-C.TEX' not in mrm.catalog(): continue
        b = mrm.read(n + '-C.TEX'); w = struct.unpack_from('<2I', b, 12); at = 36
        for k in range(struct.unpack_from('<I', b, 20)[0] - 1, -1, -1):
            size = max(1, (w[0] >> k) + 3 >> 2) * max(1, (w[1] >> k) + 3 >> 2) * 16
            if w[0] >> k == 32 and zlib.crc32(b[at:at + size]) != int(crc, 16): bad.append('webs.cpp does not know the game\'s ' + n)
            at += size
    return bad

def sheets(m):
    """(picture, rows x columns of places) of each of the game's strips; None if they are something else"""
    out = []
    for t, a in m.parts:
        q = np.round(a[..., :3].reshape(-1, 3), 1); u, i = np.unique(q, axis=0, return_inverse=True); i = i.reshape(-1, 3); of = np.arange(len(u))
        while True:                                      # what hangs together by its corners
            low = of.copy(); np.minimum.at(low, i.ravel(), np.repeat(of[i].min(1), 3)); low = low[low]
            if (low == of).all(): break
            of = low
        for k in np.unique(of[i[:, 0]]):
            p = np.unique(a[of[i[:, 0]] == k].reshape(-1, 5).round(2), axis=0); us, vs = np.unique(p[:, 3]), np.unique(p[:, 4])
            if t == HANG and len(us) == 2 and len(p) == 4 * len(vs):       # two in a row, each with the whole picture: where they meet, one has its right side and the other its left
                at = lambda u: {tuple(x) for x in p[p[:, 3] == u][:, [0, 2]]}
                both = at(us[0]) & at(us[1])
                if len(both) != 1: return None
                p = np.unique(np.where(np.array([tuple(x) in both for x in p[:, [0, 2]]])[:, None], p * [1, 1, 1, 0, 1] + [0, 0, 0, us.mean(), 0], p), axis=0); us = np.unique(p[:, 3])
            if len(p) != len(us) * len(vs) or (t, len(us)) not in TILES: return None
            out.append((t, p[np.lexsort((p[:, 3], p[:, 4]))][:, :3].reshape(len(vs), -1, 3)))
    return out

def kind(m):
    """whether it is the game's own, not a mod's of the same name"""
    return m.name in MODELS and {t for t, _ in m.parts} == {SPAN, HANG} and all(np.isfinite(a).all() for _, a in m.parts) and bool(sheets(m))

def spline(P, n):
    """through all rows of P, at n + 1 places"""
    x = np.linspace(0, len(P) - 1, n + 1); i = np.minimum(x.astype(int), len(P) - 2); t = (x - i).reshape((-1,) + (1,) * (P.ndim - 1)); A = np.concatenate([[2 * P[0] - P[1]], P, [2 * P[-1] - P[-2]]])
    a, b, c, d = A[i], A[i + 1], A[i + 2], A[i + 3]; return .5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3)

def build(m):
    """as rock.build"""
    if not kind(m): raise ValueError('a web of another make')
    way = np.sign(sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(m.parts, m.normals))) or 1; versions = []
    for (nu, nv), until in zip(FINE, UNTIL):
        o = odds.Out()
        for k, (t, G) in enumerate(sheets(m)):
            r = np.random.default_rng(zlib.crc32(b'%d' % k)); S = spline(spline(G, nv).transpose(1, 0, 2), nu).transpose(1, 0, 2); u, v = np.meshgrid(np.linspace(0, 1, nu + 1), np.linspace(0, 1, nv + 1))
            flat = unit(np.cross(np.gradient(S, axis=1), np.gradient(S, axis=0)))
            for layer in range(2):
                a = r.uniform(0, 6.28, 6); soft = (np.sin(u * 5 + a[0] + 2 * v) + .6 * np.sin(u * 11 + a[1]) * np.sin(v * 4 + a[2]) + .5 * np.sin(v * 7 + a[3] + u * 3)) * 4
                belly = np.sin(np.pi * u) * (np.sin(np.pi * v) if t == SPAN else .35 + .65 * v)      # it bulges between where it is fastened
                P = S + flat * ((soft + (-7 if layer else 7)) * (.15 + .85 * belly))[..., None]; N = unit(np.cross(np.gradient(P, axis=1), np.gradient(P, axis=0)))
                T = TILES[t, G.shape[1]]; b = T[(k + layer) % len(T)]; x = u if (k + layer) % 2 else 1 - u; y = v
                if layer and t == SPAN: y = v * .8 + .02  # the lower fifth of the picture stays away: no two alike
                uv = np.stack([b[0] + (b[2] - b[0]) * x, b[1] + (b[3] - b[1]) * y], -1); h, w = u.shape; i = np.arange(h * w).reshape(h, w)
                f = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 3); q = P.reshape(-1, 3)
                turned = (np.cross(q[f[0, 1]] - q[f[0, 0]], q[f[0, 2]] - q[f[0, 0]]) @ N.reshape(-1, 3)[f[0, 0]]) * way < 0
                for side in (1, -1): o.put(PART, q, N.reshape(-1, 3) * side, uv.reshape(-1, 2), f[:, ::-1] if turned == (side > 0) else f)   # only one side of a triangle is drawn
        versions.append((until, *o.joined()))
    return versions, 0

def faults(m, versions):
    """what is wrong with it: the game's size, both sides of every sheet, no picture's edge on a sheet, few triangles"""
    bad = []; p = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]); lo, hi = p.min(0), p.max(0)
    if len(versions) != len(UNTIL): return ['%s: versions' % m.name]
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (m.name, k, x))
        x = v[i].reshape(-1, 3, 8).astype(float); f = np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]); w = np.linalg.norm(f, axis=1)
        if not np.isfinite(v).all() or abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals'); continue
        if len(i) // 3 > (24000, 8000, 3000)[k]: say('%d triangles' % (len(i) // 3))
        if max(abs(v[:, :3].min(0) - lo).max(), abs(v[:, :3].max(0) - hi).max()) > 25: say('another size')
        way = np.sign(sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(m.parts, m.normals))) or 1
        if w[(f * x[..., 3:6].sum(1)).sum(1) * way < 0].sum() > .01 * w.sum(): say('sides turned round')
        if np.linalg.norm(f.sum(0)) > .01 * w.sum(): say('seen from one side only')
        if [q for q, _, _ in s] != [PART]: say('parts')
        tile = [b for T in TILES.values() for b in T]; inside = np.zeros(len(x), bool)
        for b in tile: inside |= (x[..., 6:8] >= np.array(b[:2]) - 1e-5).all((1, 2)) & (x[..., 6:8] <= np.array(b[2:]) + 1e-5).all((1, 2))
        if not inside.all(): say('a triangle runs from one picture into the next')
    return bad

def picture_faults(a):
    """threads, not a film; and nothing at any edge of a tile"""
    bad = []; c = a[..., 3] / 255
    for T in TILES.values():
        for u0, v0, u1, v1 in T:
            q = c[round(v0 * SIZE):round(v1 * SIZE), round(u0 * SIZE):round(u1 * SIZE)]
            if max(q[0].max(), q[-1].max(), q[:, 0].max(), q[:, -1].max()) > .004: bad.append('%s: a thread ends at the edge of a picture' % TEX)
            if not .06 < q.mean() < .14 or (q > .02).mean() > .40 or (q > .4).mean() < .003: bad.append('%s: a film, or nothing: covers %.3f, %.2f of it touched' % (TEX, q.mean(), (q > .02).mean()))
    return bad
