"""Cupboards of boards, old and used but whole: hollow, a shelf inside, every door on hinges of its own.
Seen from the front they stand towards -z.  build() leaves in m.hinges how each door turns (pack.py writes it, g2render turns it)."""
import zlib
import numpy as np
import kettle, mrm, odds, rock
from hearth import block, fold, unit, put
from odds import Out

UNTIL = (380, 900, 2000, 1e9)
TEX = 'OBJ_CITY_CUPBOARDPOORICH_01'
PX = 1.44                                                    # pixels of the picture to a cm
RICH = dict(wood=[(278, 6, 420, 178), (426, 6, 508, 180)], dark=[(275, 184, 318, 226)], plank=[(278, 6, 420, 178), (426, 60, 508, 246)], edge=(2, 1, 234, 15), pilaster=(1, 131, 130, 175), iron=(19, 196, 21, 232), brass=(54, 248, 64, 250))
POOR = dict(wood=[(260, 262, 508, 508)], dark=[(80, 275, 105, 395), (110, 405, 137, 508)], plank=[(8, 276, 70, 394), (8, 408, 102, 508)], panel=[(150, 412, 184, 500)], edge=(2, 258, 204, 270), pilaster=None, iron=(150, 330, 152, 332), brass=(188, 326, 191, 342))

class Frame:
    """a wall: x along it, y up, z out of it"""
    def __init__(self, a, b, y=0): a, b = np.array(a, float), np.array(b, float); w = unit(b - a); self.o = np.array([a[0], y, a[1]]); self.R = np.array([[w[0], 0, w[1]], [0, 1, 0], [w[1], 0, -w[0]]]); self.wide = np.linalg.norm(b - a)
    def __call__(self, p): return self.o + p @ self.R

SIZE = {}                                                    # of pictures that are not the game's: height, width

class Shop:
    """what boards are made from, at one level of detail"""
    def __init__(self, look, level, seed, tex=TEX, part=rock.GAME, px=PX, into=None): self.o, self.look, self.level, self.rng, self.pic, self.tex, self.part, self.px = into or Out(), look, level, np.random.default_rng(seed), None, tex, part, px; self.h, self.w = SIZE.get(tex) or mrm.texture(tex).shape[:2]; self.into = self.o
    def board(self, F, lo, hi, grain, wood='wood', r=.55, wear=1.7, rough=.16, more=(), shape=None, loose=.12):
        """a board between two corners of the frame F; grain: the way it runs"""
        g, lv = self.rng, self.level; R = self.look[wood][g.integers(len(self.look[wood]))]; lo, hi = np.minimum(lo, hi).astype(float), np.maximum(lo, hi).astype(float); s = g.uniform(-loose, loose, 3) if loose else 0; seed = int(g.integers(1 << 20))
        cell = (7, 24, 0)[lv]; r = min(r, (hi - lo).min() * .4) if lv < 2 else 0
        warp = (lambda x: F(shape(x) + s)) if shape else lambda x: F(x + s)
        x, n, ab, side, f = block(lo, hi, cell, r, (wear, wear * .6, 0)[lv], (rough, 0, 0)[lv], seed, warp, more=more); uv = np.zeros((len(x), 2)); o = g.uniform(0, 1.6, 2)
        for k in range(6):
            on = side == k; a, b = [i for i in range(3) if i != k // 2]; A, B = ab[on, 0], ab[on, 1]
            if b == grain: along, across = B, A
            else: along, across = A, B                       # end grain: whichever
            uv[on, 0] = (R[0] + (R[2] - R[0]) * fold(across * self.px / (R[2] - R[0]) + o[0])) / self.w; uv[on, 1] = (R[1] + (R[3] - R[1]) * fold(along * self.px / (R[3] - R[1]) + o[1])) / self.h
        self.into.put(self.part, x, n, uv, f)
    def carved(self, F, lo, hi, rect, turned, deep=.55, soft=30):
        """a face with the game's carving standing out of it; turned: the picture lies on its side (its x runs up)"""
        (x0, y0, z), (x1, y1, _) = lo, hi; c = (1.1, 4, 1e9)[self.level]; n, m = max(1, int((x1 - x0) / c)), max(1, int((y1 - y0) / c)); X, Y = np.meshgrid(np.linspace(0, 1, n + 1), np.linspace(0, 1, m + 1), indexing='ij'); A, B = X.reshape(-1), Y.reshape(-1)
        repeat = max(1, round((x1 - x0) * self.px / (rect[2] - rect[0]))) if not turned else 1; u = (rect[0] + (rect[2] - rect[0]) * (B if turned else A * repeat % 1.0001)) / self.w; v = (rect[1] + (rect[3] - rect[1]) * (A if turned else 1 - B)) / self.h
        if self.pic is None: self.pic = odds.height(self.tex, soft)
        rim = np.clip(np.minimum.reduce([A * (x1 - x0), (1 - A) * (x1 - x0), B * (y1 - y0), (1 - B) * (y1 - y0)]) / 1.2, 0, 1); d = odds.at(self.pic, np.stack([u, v], 1)) * deep * rim if self.level < 2 else 0
        p = F(np.stack([x0 + (x1 - x0) * A, y0 + (y1 - y0) * B, z + deep + d + 0 * A], 1)); i = np.arange((n + 1) * (m + 1)).reshape(n + 1, m + 1); f = np.concatenate([np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3)])
        put(self.into, self.part, p, f, np.stack([u, v], 1), F.R[2], np.arange(len(p)))
    def metal(self, F, line, r, what='iron', flat=1., k=6):
        """a rod along a line in the frame; flat: how thick it is across the wall"""
        line = np.array(line, float); n = len(line); k = (k, 4, 3)[self.level]; way = unit(np.gradient(line, axis=0)); side = unit(np.cross(way, [0, 0, 1.])); up = np.cross(side, way); a = np.arange(k) * 2 * np.pi / k; R = np.broadcast_to(np.asarray(r, float), n)
        q = (line[:, None] + R[:, None, None] * (np.cos(a)[None, :, None] * side[:, None] + flat * np.sin(a)[None, :, None] * up[:, None])).reshape(-1, 3); c = np.repeat(line, k, 0); i = np.arange(n * k).reshape(n, k); j = np.roll(i, -1, 1)
        f = np.concatenate([np.stack([i[:-1], j[:-1], j[1:]], -1).reshape(-1, 3), np.stack([i[:-1], j[1:], i[1:]], -1).reshape(-1, 3), [[i[0, 0], i[0, t], i[0, t + 1]] for t in range(1, k - 1)], [[i[-1, 0], i[-1, t], i[-1, t + 1]] for t in range(1, k - 1)]])
        e = np.cross(q[f[:, 1]] - q[f[:, 0]], q[f[:, 2]] - q[f[:, 0]]); m = q[f].mean(1) - line.mean(0); m[:len(f) - 2 * (k - 2)] = (q[f].mean(1) - c[f].mean(1))[:len(f) - 2 * (k - 2)]; f[(e * m).sum(1) < 0] = f[(e * m).sum(1) < 0][:, ::-1]
        R_ = self.look[what]; g = self.rng.random((len(q), 2)); uv = np.stack([(R_[0] + (R_[2] - R_[0]) * g[:, 0]) / self.w, (R_[1] + (R_[3] - R_[1]) * g[:, 1]) / self.h], 1); n_ = unit((q - c) / np.array([1, 1, max(flat, .05)]) ** 2); self.into.put(self.part, F(q), n_ @ F.R, uv, f)
    def turned(self, at, rows, wood='wood', k=18):
        """something from the lathe: rows of (radius, height) from its foot, over the rim, to the inside of its bottom"""
        rows = np.array(rows, float); k = (k, 8, 5)[self.level]; a = np.linspace(0, 2 * np.pi, k + 1); n = len(rows); d = np.gradient(rows, axis=0); no = unit(np.stack([d[:, 1], -d[:, 0]], 1)); C, S = np.cos(a), np.sin(a); at = np.array(at, float)
        p = at + np.stack([rows[:, None, 0] * C, np.broadcast_to(rows[:, None, 1], (n, k + 1)), rows[:, None, 0] * S], -1).reshape(-1, 3); q = np.stack([no[:, None, 0] * C, np.broadcast_to(no[:, None, 1], (n, k + 1)), no[:, None, 0] * S], -1).reshape(-1, 3); i = np.arange(n * (k + 1)).reshape(n, k + 1)
        f = np.concatenate([np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3)]); R = self.look[wood][0]; along = np.r_[0, np.cumsum(np.linalg.norm(np.diff(rows, axis=0), axis=1))]; o = self.rng.uniform(0, 1.5, 2)
        uv = np.stack([(R[0] + (R[2] - R[0]) * fold(np.tile(a, n) * rows[:, 0].max() * self.px / (R[2] - R[0]) + o[0])) / self.w, (R[1] + (R[3] - R[1]) * fold(np.repeat(along, k + 1) * self.px / (R[3] - R[1]) + o[1])) / self.h], 1)
        e = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]); bad = (e * q[f].sum(1)).sum(1) < 0; f[bad] = f[bad][:, ::-1]; self.into.put(self.part, p, q, uv, f)

HERE = Frame((0, 0), (1, 0)); HERE.R = np.eye(3)

def top(s, outline, y0, y1, carved, wood='wood'):
    """a board with its front corners cut off; outline: (half width, front of its sides), (half width of its front, front), back"""
    (w, z1), (c, z0), back = outline; cut = lambda x: np.interp(abs(x), (c, w), (z0, z1))
    def shape(p): q = p.copy(); t = (p[:, 2] - z0) / (back - z0); q[:, 2] = cut(p[:, 0]) * (1 - t) + back * t; return q
    s.board(HERE, (-w, y0, z0), (w, y1, back), 0, wood, .9, 1.6, .2, ((0, (-c, c)),), shape, 0)
    if carved:
        for a, b in (((-w, back), (-w, z1)), ((-w, z1), (-c, z0)), ((-c, z0), (c, z0)), ((c, z0), (w, z1)), ((w, z1), (w, back))): F = Frame(a, b); s.carved(F, (1., y0 + 1.1, .25), (F.wide - 1, y1 - 1.1, 0), s.look['edge'], False)

def panelled(s, F, y0, y1, rail, wood='wood', panel='wood', thick=3, boards=0):
    """a frame of four boards around a panel (or upright boards)"""
    w = F.wide; s.board(F, (0, y0, -thick), (rail, y1, 0), 1, wood); s.board(F, (w - rail, y0, -thick), (w, y1, 0), 1, wood); s.board(F, (rail, y0, -thick), (w - rail, y0 + rail, -.25), 0, wood); s.board(F, (rail, y1 - rail, -thick), (w - rail, y1, -.25), 0, wood)
    n = boards or 1; c = (w - 2 * rail) / n
    for k in range(n): s.board(F, (rail + k * c + (.12 if n > 1 else 0) - (0 if k else .5), y0 + rail - .5, -thick + .4), (rail + (k + 1) * c - (.12 if n > 1 else 0) + (0 if k < n - 1 else .5), y1 - rail + .5, -1.4 + s.rng.uniform(-.15, .15)), 1, panel, .5, 1.4, .25)

def handle(s, F, x, y, z):
    t = np.linspace(0, np.pi, 9 if s.level == 0 else 5); s.metal(F, np.stack([0 * t + x, y - 5.5 * np.cos(t), z + 2.6 * np.sin(t) ** .6], 1), .55, 'brass')
    if s.level < 2:
        for e in (-1, 1): s.metal(F, [(x, y + e * 5.5, z - .1), (x, y + e * 5.5, z + .5)], 1.15, 'brass', 1, 8)

def strap(s, F, y, w, z):
    """an iron strap from the hinge at x = 0 along the door, its end forked, with nails"""
    q = s.level; s.metal(F, [(-.6, y, z + .1), (2, y, z + .1), (w * .72, y, z + .1), (w * .8, y, z + .1)], (1.5, 1.6, 1.1, .3), 'iron', .22)
    if q == 2: return
    for e in (-1, 1): t = np.linspace(0, 1, 7 if q == 0 else 3); s.metal(F, np.stack([w * .1 + 7.5 * np.sin(t * 2.6), y + e * (1 + 5.2 * t), 0 * t + z + .1], 1), .75 - .5 * t, 'iron', .3); s.metal(F, np.stack([w * .66 + 5 * np.sin(t * 2.4), y + e * (.8 + 3.4 * t), 0 * t + z + .1], 1), .6 - .4 * t, 'iron', .3)
    s.metal(F, [(-.7, y - 3, z - .4), (-.7, y + 3, z - .4)], .8, 'iron', 1, 8)
    if q == 0:
        for x in np.linspace(4, w * .64, 4): s.metal(F, [(x, y, z + .2), (x, y, z + .75)], (.75, .4), 'iron', 1, 6)

def leaf(s, w, y0, y1, kind):
    """a door: its hinge at x = 0, reaching to x = w, its back at z = 0; made on the left, turned about for the right"""
    F = HERE; T = 2.2
    if kind == 'planks':
        n = max(3, int(round(w / 11.5))); c = w / n
        for k in range(n): s.board(F, (k * c + .1, y0 + s.rng.uniform(0, .3), 0), ((k + 1) * c - .1, y1 - s.rng.uniform(0, .35), T + s.rng.uniform(-.15, .15)), 1, 'plank', .5, 1.8, .22)
        for y in (y0 + (y1 - y0) * .16, y1 - (y1 - y0) * .16): s.board(F, (1.5, y - 3, -1.6), (w - 2, y + 3, .1), 0, 'dark'); strap(s, F, y, w, T)
        handle(s, F, w - 4.2, (y0 + y1) / 2, T)
    else:
        e = min(8., w * .2); s.board(F, (0, y0, 0), (e, y1, T), 1, 'dark'); s.board(F, (w - e, y0, 0), (w, y1, T), 1, 'dark'); s.board(F, (e, y0, 0), (w - e, y0 + e, T - .15), 0, 'dark'); s.board(F, (e, y1 - e, 0), (w - e, y1, T - .15), 0, 'dark')
        a, b, c, d = e - .3, w - e + .3, y0 + e - .3, y1 - e + .3; r = 4.5                   # a raised field, sloping to its edge
        def shape(p): q = p.copy(); t = np.clip(np.minimum.reduce([p[:, 0] - a, b - p[:, 0], p[:, 1] - c, d - p[:, 1]]) / r, 0, 1); q[:, 2] = np.where(p[:, 2] > 1, .7 + (T + .25 - .7) * t * (p[:, 2] / 1.6), p[:, 2]); return q
        s.board(F, (a, c, .2), (b, d, 1.6), 1, 'panel', .3, 1.2, .2, ((0, (a + r, b - r)), (1, (c + r, d - r))), shape)
        for y in (y0 + (y1 - y0) * .17, y1 - (y1 - y0) * .17): s.metal(F, [(-.5, y - 3.4, T - .5), (-.5, y + 3.4, T - .5)], .85, 'iron', 1, 8)
        handle(s, F, w - e / 2, (y0 + y1) / 2, T)
        if s.level == 0: s.metal(F, [(w - e / 2, (y0 + y1) / 2 - 11, T), (w - e / 2, (y0 + y1) / 2 - 8, T)], (1.2, .8), 'iron', .3, 8)

def body(s, doors, outline, y0, y1, kind, stile, back=43.):
    """the walls between two of the boards above, and its two doors"""
    (w, z1), (c, z0) = outline; P = [((-w, back + 2), (-w, z1)), ((-w, z1), (-c, z0)), ((c, z0), (w, z1)), ((w, z1), (w, back + 2))]; rich = kind == 'planks'
    for k, (a, b) in enumerate(P):
        F = Frame(a, b)
        if k in (0, 3): panelled(s, F, y0, y1, 6 if rich else 5, 'wood' if rich else 'dark', 'wood' if rich else 'plank', boards=0 if rich else 4)
        else:
            s.board(F, (-.4, y0, -3), (F.wide + .4, y1, 0), 1, 'dark' if not rich else 'wood', .6)
            if rich: s.carved(F, (4, y0 + 2, .2), (F.wide - 4, y1 - 2, 0), s.look['pilaster'], True)
    F = Frame((-c, z0), (c, z0)); W = F.wide; e = stile; wood = 'wood' if rich else 'dark'
    s.board(F, (0, y0, -3), (e, y1, 0), 1, wood); s.board(F, (W - e, y0, -3), (W, y1, 0), 1, wood); s.board(F, (e, y0, -3), (W - e, y0 + 3.5, -.2), 0, wood); s.board(F, (e, y1 - 3.5, -3), (W - e, y1, -.2), 0, wood)
    n = 5; x = np.linspace(-w + 2, w - 2, n + 1)              # the back, a shelf, the floor
    for k in range(n): s.board(HERE, (x[k] - .4, y0, back - 1.5 + .3 * (k % 2)), (x[k + 1] + .4, y1, back + 1.5), 1, 'plank' if not rich else 'wood')
    m = y0 + (y1 - y0) * .5
    def shape(p): q = p.copy(); f = np.interp(abs(p[:, 0]), (c, w), (z0, z1)); t = (p[:, 2] - z0) / (back - z0); q[:, 2] = f * (1 - t) + back * t; return q
    s.board(HERE, (-w + 3, m - 1.2, z0 + 6), (w - 3, m + 1.2, back - 1), 0, 'wood', .6, 1.6, .25, ((0, (-c, c)),), shape)
    bowl = [(0, 0), (4.2, 0), (4.4, .8), (7.5, 3.5), (9.3, 7.2), (8.8, 7.3), (7, 4), (4, 1.4), (0, 1.1)]; cup = [(0, 0), (3.6, 0), (3.9, 1), (3.4, 5), (4.1, 10.5), (3.7, 10.6), (3, 5), (3.2, 1.2), (0, 1.2)]; plate = [(0, 0), (6, 0), (10.5, 1.4), (10.5, 1.8), (6, .7), (0, .6)]
    jug = [(0, 0), (6, 0), (8.6, 5), (8.8, 9.5), (6, 15), (4.2, 18), (5, 21.5), (4.5, 21.6), (3.7, 18), (5.4, 15), (8, 9.5), (0, 3)]
    if s.level < 2:                                            # what is kept in it
        z = (z0 + back) / 2; g = s.rng; room = (y1 - y0) / 2 - 5
        for k in range(4): s.turned((-c * .55 + g.uniform(-1, 1), m + 1.3 + k * 1.3, z + g.uniform(-1, 1)), plate, 'dark')
        for k in range(2): s.turned((-c * .08 + k * .4, m + 1.3 + k * 2.6, z + 4), bowl, 'wood')
        for k in range(3): s.turned((c * (.36 + .2 * k), m + 1.3, z - 4 + 9 * (k % 2)), cup, 'dark' if k % 2 else 'wood')
        s.turned((c * .45, y0 + .3, z), jug, 'dark'); s.turned((-c * .4, y0 + .3, z + 3), [(a * 1.35, b * 1.25) for a, b in bowl], 'wood')
        if room > 24: s.turned((c * .1, y0 + .3, z + 8), [(a * .8, b) for a, b in jug], 'wood')
    w_ = W / 2 - e + .6
    for side in (-1, 1): doors.append((side, side * (c - e + .6), z0, w_ - .15, y0 + 2.6, y1 - 2.6, kind))

def crest(s):
    X, Y = (-36, -28, -15, 0, 15, 28, 36), (108.5, 117, 124, 127, 124, 117, 108.5)
    def shape(p): q = p.copy(); t = (p[:, 1] - 107) / 20; q[:, 1] = 107 + t * (np.interp(p[:, 0], X, Y) - 107); return q
    s.board(HERE, (-36, 107, -26), (36, 127, -20), 0, 'dark', .8, 1.5, .2, ((0, X[1:-1]),), shape, 0)

def rich(s, doors, high):
    for x, z in ((79.5, 15), (45, -35)):
        for e in (-1, 1): s.turned((e * x, -127, z), [(0, 0), (4, 0), (6.6, 2.5), (7.5, 5.5), (6.6, 8.5), (4.6, 10), (4.6, 11)], 'dark')
    top(s, ((90, -5), (50, -45), 45), -117, -107, True); body(s, doors, ((80, -5), (50, -35)), -107, -17, 'planks', 5); top(s, ((85, -5), (50, -40), 45), -17, -12, False, 'dark'); top(s, ((90, -5), (50, -45), 45), -12, -2, True)
    if high: body(s, doors, ((69, -5), (49, -25)), -2, 98, 'planks', 6); top(s, ((74, -10), (54, -30), 45), 98, 108, True); crest(s)

def poor(s, doors, high):
    d = 0 if high else 10
    for (a, b), (c, e) in (((-85, -65), (18, 38)), ((-82, -62), (-35, -15)), ((62, 82), (-35, -15)), ((65, 85), (18, 38))): s.board(HERE, (a, -124, c), (b, -113.5, e), 0, 'dark', .8, 1.8, .2)
    top(s, ((90, -32), (80, -42), 43), -114, -104, False); body(s, doors, ((80, -22), (70, -32)), -104, -9, 'frame', 7, 41); top(s, ((90, -32), (80, -42), 43), -9, 1, False)
    if high: body(s, doors, ((70, -2), (60, -12)), 1, 114, 'frame', 7, 41); top(s, ((78, -12), (68, -22), 43), 114, 124, False)

BASE = 'NW_CITY_CUPBOARD_'
MODELS = {BASE + 'RICH_01': (RICH, rich, True), BASE + 'RICH_02': (RICH, rich, False), BASE + 'POOR_01': (POOR, poor, True), BASE + 'POOR_02': (POOR, poor, False)}
WIDE = 105                                                   # degrees a door opens

def build(m):
    look, make, high = MODELS[m.name]; versions = []; A = np.concatenate([a for _, a in m.parts]).astype(float); N = np.concatenate(m.normals); turn = (np.cross(A[:, 1, :3] - A[:, 0, :3], A[:, 2, :3] - A[:, 0, :3]) * N.sum(1)).sum() < 0; m.hinges = []
    for level, until in enumerate(UNTIL[:3]):
        s = Shop(look, level, zlib.crc32(m.name.encode())); doors = []; make(s, doors, high); v, i, _ = s.o.joined(); V, I, at, ranges = [v], [i], len(v), []
        for side, x, z, w, y0, y1, kind in doors:
            s.into = Out(); leaf(s, w, y0, y1, kind); v, i, _ = s.into.joined(); v = v.copy(); i = i.reshape(-1, 3)
            v[:, 2] *= -1; v[:, 5] *= -1                     # made facing +z
            if side > 0: v[:, 0] *= -1; v[:, 3] *= -1
            else: i = i[:, ::-1]
            v[:, 0] += x; v[:, 2] += z; V.append(v); I.append(i.reshape(-1) + at); ranges.append((at, len(v))); at += len(v)
        m.hinges.append([(x, z, -side * WIDE, *r) for (side, x, z, *_), r in zip(doors, ranges)]); v, i = np.concatenate(V).astype('<f4'), np.concatenate(I).astype('<u4').reshape(-1, 3)
        versions.append((until, v, (i[:, ::-1] if turn else i).reshape(-1).copy(), [(rock.GAME, 0, i.size)]))
    v = np.concatenate([A[..., :3], N, A[..., 3:]], 2).reshape(-1, 8).astype('<f4'); versions.append((UNTIL[3], v, np.arange(len(v), dtype='<u4'), [(rock.GAME, 0, len(v))])); m.hinges.append([]); return versions, 0

def opened(v, hinges, how):
    """as g2render does it: every door opened so far, 0..1"""
    v = v.copy()
    for (x, z, most, first, n), t in zip(hinges, how):
        a = np.radians(most * t); c, k = np.cos(a), np.sin(a); d = v[first:first + n]
        for i, ox, oz in ((0, x, z), (3, 0, 0)): X, Z = d[:, i] - ox, d[:, i + 2] - oz; d[:, i], d[:, i + 2] = ox + X * c + Z * k, oz - X * k + Z * c
    return v
