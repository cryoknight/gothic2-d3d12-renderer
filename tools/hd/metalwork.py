"""The iron stove, the alchemist's table and the rune table: things of metal, glass and stone, with their own pictures where the game has none that fits."""
import zlib
import numpy as np
import cupboard, mrm, odds, parts, rock
from cupboard import Frame, HERE, PX, RICH, Shop
from hearth import block, fold, put, unit
from kettle import rod
from odds import Out
from rope import smooth

UNTIL = (380, 900, 2000, 1e9)
BRASS, GLASS, BREW = 'HD_BRASS', 'HD_GLASS', 'HD_BREW'
cupboard.SIZE.update({BRASS: (512, 512), GLASS: (256, 256), BREW: (64, 512)})
BLEND = 2                                                    # g2ipc.h: WORLD_BLEND
METAL = dict(plain=[(8, 8, 504, 300)], runes=[(0, 320, 512, 384)], dark=[(8, 400, 504, 504)])

# ---- pictures of ours: nothing of the game in them
def spread(h, w, size, seed):
    """soft noise that closes at the edges, 0..1"""
    r = np.random.default_rng(seed); a = np.fft.fft2(r.normal(size=(h, w))); y, x = np.fft.fftfreq(h)[:, None], np.fft.fftfreq(w)[None]; b = np.real(np.fft.ifft2(a * np.exp(-(x * x + y * y) * (size * 3.2) ** 2))); return (b - b.min()) / np.ptp(b)

def brass():
    """old brass with tarnish in it; below, a band of cut runes; below that, blackened metal"""
    n = 512; big, mid, fine = spread(n, n, 60, 1), spread(n, n, 14, 2), spread(n, n, 1.2, 3); brush = np.repeat(spread(n, 1, .8, 4), n, 1)
    base = np.array([196., 152, 84]); old = np.array([104., 82, 52]); green = np.array([92., 112, 88]); t = np.clip((mid * .6 + big * .6 - .52) * 2.6, 0, 1)[..., None]; a = base * (1 - t) + old * t
    g = np.clip((spread(n, n, 22, 6) - .68) * 5, 0, 1)[..., None] * .55; a = a * (1 - g) + green * g; a *= (.86 + .18 * fine + .12 * brush)[..., None]
    y, x = np.mgrid[0:n, 0:n].astype(float); cut = np.zeros((n, n)); r = np.random.default_rng(12)
    def line(x0, y0, x1, y1, wide):
        d = np.array([x1 - x0, y1 - y0]); t = np.clip(((x - x0) * d[0] + (y - y0) * d[1]) / (d @ d), 0, 1); l = np.hypot(x - x0 - t * d[0], y - y0 - t * d[1]); np.maximum(cut, np.clip(wide + .7 - l, 0, 1), out=cut)
    for k in range(16):                                     # letters of straight strokes, as one cuts them
        cx = k * 32 + 16; stem = cx + r.integers(-6, 7); line(stem, 334, stem, 370, 1.7)
        for _ in range(r.integers(2, 4)): u, v = r.uniform(336, 368, 2); e = stem + r.choice([-1, 1]) * r.uniform(7, 11); line(stem, u, np.clip(e, cx - 13, cx + 13), np.clip(u + r.choice([-9, 9]), 335, 369), 1.5)
    for v in (325, 379): line(0, v, 512, v, 1.2)
    a *= (1 - .72 * cut)[..., None]; dark = np.array([66., 62, 58]) * (.7 + .5 * mid + .2 * fine)[..., None]; a[392:] = dark[392:]; return np.dstack([np.clip(a, 0, 255), np.full((n, n), 255.)])

def glass():
    n = 256; s = spread(n, n, 26, 8)[..., None]; return np.dstack([np.array([196., 214, 204]) * (.9 + .16 * s), np.full((n, n), 255.)])

COLOURS = {'green': ((40, 190, 70), (150, 235, 60)), 'violet': ((120, 30, 190), (225, 70, 200)), 'amber': ((215, 110, 20), (255, 205, 70)), 'blue': ((30, 110, 215), (70, 225, 230)), 'red': ((180, 20, 30), (250, 90, 60)), 'teal': ((15, 150, 140), (120, 240, 190)), 'milk': ((205, 205, 170), (240, 240, 220)), 'black': ((20, 24, 30), (60, 90, 70))}
def brew():
    """a strip of 64 pixels for each liquid, from one of its two colours to the other"""
    a = np.zeros((64, 512, 4)); a[..., 3] = 255
    for k, (p, q) in enumerate(COLOURS.values()): t = np.linspace(0, 1, 64)[None, :, None]; a[:, k * 64:k * 64 + 64, :3] = np.array(p) * (1 - t) + np.array(q) * t
    return a
PICTURES = {BRASS: brass, GLASS: glass, BREW: brew}

# ---- the workshop
class Bench:
    """shops for each material that put into the same model"""
    def __init__(self, m, level, seed): self.m, self.level, self.seed, self.o, self.names = m, level, seed, Out(), [t for t, _ in m.parts]
    def shop(self, look, tex, part=None, px=PX): return Shop(look, self.level, self.seed + len(tex), tex, rock.GAME + self.names.index(tex) if part is None else part, px, self.o)

def lathe(o, part, at, rows, k, uv, tilt=None):
    """rows of (radius, height); uv(way around in cm, along in cm)"""
    rows = np.array(rows, float); a = np.linspace(0, 2 * np.pi, k + 1); n = len(rows); d = np.gradient(rows, axis=0); no = unit(np.stack([d[:, 1], -d[:, 0]], 1)); C, S = np.cos(a), np.sin(a)
    p = np.stack([rows[:, None, 0] * C, np.broadcast_to(rows[:, None, 1], (n, k + 1)), rows[:, None, 0] * S], -1).reshape(-1, 3); q = np.stack([no[:, None, 0] * C, np.broadcast_to(no[:, None, 1], (n, k + 1)), no[:, None, 0] * S], -1).reshape(-1, 3)
    if tilt is not None: p, q = p @ tilt, q @ tilt
    p = p + np.array(at, float); i = np.arange(n * (k + 1)).reshape(n, k + 1); f = np.concatenate([np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3)])
    along = np.r_[0, np.cumsum(np.linalg.norm(np.diff(rows, axis=0), axis=1))]; e = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]); f = f[np.linalg.norm(e, axis=1) > 1e-7]; e = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]); bad = (e * q[f].sum(1)).sum(1) < 0; f[bad] = f[bad][:, ::-1]
    o.put(part, p, q, uv(np.tile(a, n) * max(rows[:, 0].max(), 1), np.repeat(along, k + 1)), f)

def on(tex, rect, px=3.):
    h, w = cupboard.SIZE.get(tex) or mrm.texture(tex).shape[:2]; x0, y0, x1, y1 = rect; return lambda a, l: np.stack([(x0 + (x1 - x0) * fold(np.asarray(a) * px / (x1 - x0))) / w, (y0 + (y1 - y0) * fold(np.asarray(l) * px / (y1 - y0))) / h], -1)
def one(tex, x, y): h, w = cupboard.SIZE[tex]; return lambda a, l: np.stack([np.full(np.shape(a), x / w), np.full(np.shape(a), y / h)], -1)

def torus(o, part, R, section, k, uv, frame=np.eye(3)):
    """a ring around the local z axis; section: closed outline of (out from R, along z)"""
    s = np.array(section, float); s = np.r_[s, s[:1]]; n = len(s); a = np.linspace(0, 2 * np.pi, k + 1); d = np.roll(s[:-1], -1, 0) - np.roll(s[:-1], 1, 0); d = unit(np.r_[d, d[:1]]); no = np.stack([d[:, 1], -d[:, 0]], 1); area = (s[:-1, 0] * s[1:, 1] - s[1:, 0] * s[:-1, 1]).sum(); no = no if area > 0 else -no
    C, S = np.cos(a), np.sin(a); r = R + s[:, 0]; p = np.stack([r[:, None] * C, r[:, None] * S, np.broadcast_to(s[:, None, 1], (n, k + 1))], -1).reshape(-1, 3); q = np.stack([no[:, None, 0] * C, no[:, None, 0] * S, np.broadcast_to(no[:, None, 1], (n, k + 1))], -1).reshape(-1, 3)
    i = np.arange(n * (k + 1)).reshape(n, k + 1); f = np.concatenate([np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3)]); p, q = p @ frame, q @ frame
    e = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]); bad = (e * q[f].sum(1)).sum(1) < 0; f[bad] = f[bad][:, ::-1]; o.put(part, p, q, uv(np.tile(a, n), np.repeat(np.arange(n), k + 1)), f)

def capped(v, i):
    """the tip of a tube has no direction of its own: that of the faces there"""
    f = np.cross(v[i[:, 1], :3] - v[i[:, 0], :3], v[i[:, 2], :3] - v[i[:, 0], :3]); g = np.zeros((len(v), 3)); [np.add.at(g, i[:, c], f) for c in range(3)]
    none = np.linalg.norm(v[:, 3:6], axis=1) < 1e-3; v[none, 3:6] = g[none]; v[:, 3:6] /= np.linalg.norm(v[:, 3:6], axis=1)[:, None] + 1e-9; return v
def finished(m, versions, until=UNTIL):
    A = np.concatenate([a for _, a in m.parts]).astype(float); N = np.concatenate(m.normals); turn = (np.cross(A[:, 1, :3] - A[:, 0, :3], A[:, 2, :3] - A[:, 0, :3]) * N.sum(1)).sum() < 0; out = []
    for u, (v, i, s) in zip(until, versions): i = i.reshape(-1, 3); v = capped(v.copy(), i); out.append((u, v, (i[:, ::-1] if turn else i).reshape(-1).astype('<u4').copy(), s))
    v = np.concatenate([A[..., :3], N, A[..., 3:]], 2).reshape(-1, 8).astype('<f4'); subs, at = [], 0
    for k, (_, a) in enumerate(m.parts): subs.append((rock.GAME + k, at, len(a) * 3)); at += len(a) * 3
    out.append((until[-1], v, np.arange(len(v), dtype='<u4'), subs)); return out, 0

def kept(o, m, which, level):
    """parts of the game's that stay, a little rounder"""
    import soft
    for k, (t, a) in enumerate(m.parts):
        on_ = which(t, a)
        if on_ is None or not on_.any(): continue
        x = np.concatenate([a, m.normals[k]], 2)[on_][..., [0, 1, 2, 5, 6, 7, 3, 4]].astype(float)
        if level < 2: x = soft.rounded(np.concatenate([x, np.zeros(x.shape[:2] + (1,))], 2), (3, 2)[level])[..., :8]
        x = x.reshape(-1, 8); f = np.arange(len(x)).reshape(-1, 3); e = np.cross(x[f[:, 1], :3] - x[f[:, 0], :3], x[f[:, 2], :3] - x[f[:, 0], :3]); bad = (e * x[f, 3:6].sum(1)).sum(1) < 0; f[bad] = f[bad][:, ::-1]; o.put(rock.GAME + k, x[:, :3], x[:, 3:6], x[:, 6:], f)

# ---- the rune table
def section(level):
    """a band 5 x 5 with a bead on each side and a flat for the runes, in and out"""
    if level == 2: return [(-2.4, -1.6), (-1.6, -2.4), (1.6, -2.4), (2.4, -1.6), (2.4, 1.6), (1.6, 2.4), (-1.6, 2.4), (-2.4, 1.6)]
    n = 7 if level == 0 else 4; t = np.linspace(-.5 * np.pi, .5 * np.pi, n); half = []
    for z, r in ((-1.75, .75), (1.75, .75)): half += [(1.75 + r * np.cos(a), z + r * np.sin(a)) for a in t] if z < 0 else [(1.75 + r * np.cos(a), z + r * np.sin(a)) for a in t]
    m = len(half) // 2; half = half[:m] + [(2.05, -.98), (2.05, .98)] + half[m:]; return half + [(-a, -b) for a, b in half]

def runes(level):
    s = np.array(section(level)); flat = len(s); at = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.r_[s, s[:1]], axis=0), axis=1))]
    def uv(a, j):
        j = j.astype(int); z = np.r_[s, s[:1]][j]; out = np.empty((len(a), 2)); out[:, 0] = a / (2 * np.pi) * 6; band = (abs(abs(z[:, 0]) - 2.05) < .01); out[:, 1] = np.where(band, (352 + z[:, 1] * 24) / 512, .02 + .5 * fold(at[j] / 12)); return out
    return uv

def ring(m, k):
    """one of the three rings: round, of brass, runes cut into it, pins where it turns"""
    q = np.concatenate([a for _, a in m.parts])[..., :3].reshape(-1, 3).astype(float); thin = int(np.argmin(np.ptp(q, axis=0))); other = [i for i in range(3) if i != thin]; R = np.median(np.ptp(q, axis=0)[other]) / 2 - 2.5; M = np.zeros((3, 3)); M[0, other[0]] = M[1, other[1]] = M[2, thin] = 1; versions = []
    for level in range(3):
        o = Out(); torus(o, 1, R, section(level), (96, 48, 28)[level], runes(level), M); pin = np.array([[1, 0, 0], [0, 0, 1], [0, 1, 0.]])
        for axis in range(2):
            for e in (-1, 1):
                if level == 2: continue
                c = np.zeros(3); c[other[axis]] = e * (R + 2.2); T = np.zeros((3, 3)); T[1, other[axis]] = e; T[0, other[1 - axis]] = 1; T[2, thin] = 1
                lathe(o, 1, c, [(0, -.6), (2.3, -.6), (2.5, 0), (2.1, .7), (1.3, 1.1), (1.2, 1.6), (0, 1.9)] if axis == 0 or k else [(0, -.6), (1.7, -.6), (1.8, .1), (1.2, .6), (0, .8)], (14, 8)[level], on(BRASS, METAL['plain'][0]), T)
        versions.append(o.joined())
    m.looks = {1: (1, 0, 1., .85)}; return finished(m, versions)

STONE = 'MOSTSTONES02'
STONES = dict(wood=[(132, 132, 252, 186)], dark=[(66, 66, 124, 124)], edge=(130, 4, 254, 27))
def stand(m):
    """four curved legs of dressed stone under a slab with a carved edge, a brass bearing on it; up is +z here"""
    versions = []; up = np.array([[1, 0, 0], [0, 0, 1], [0, -1, 0.]])                    # made with y up
    for level in range(3):
        b = Bench(m, level, 77); s = b.shop(STONES, STONE, px=1.6); o = b.o; F = HERE
        for q in range(4):
            c, k = np.cos(q * np.pi / 2), np.sin(q * np.pi / 2); L = Frame((0, 0), (1, 0)); L.R = np.array([[c, 0, k], [0, 1, 0], [-k, 0, c]])      # x: outwards
            spine = smooth(np.array([(57, 5, 0), (56, 16, 0), (57, 27, 0), (59.5, 38, 0), (57, 47.5, 0), (48, 53, 0), (34, 55, 0.)]), (6, 3, 1)[level]); way = unit(np.gradient(spine, axis=0)); l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(spine, axis=0), axis=1))]
            wide = np.interp(l / l[-1], (0, .25, .5, .8, 1), (8.5, 7.5, 8.5, 10.5, 11)); deep = np.interp(l / l[-1], (0, .3, .7, 1), (4.6, 3.4, 3.8, 4.4)); n = (28, 12, 8)[level]; a = np.linspace(0, 2 * np.pi, n + 1); sx, sy = np.sign(np.cos(a)) * abs(np.cos(a)) ** .45, np.sign(np.sin(a)) * abs(np.sin(a)) ** .45
            sy = sy * (1 - .13 * np.exp(-(sx / .22) ** 2)) if level == 0 else sy                 # a groove down its face
            out = np.stack([way[:, 1], -way[:, 0], 0 * way[:, 0]], 1); p = spine[:, None] + wide[:, None, None] * sx[None, :, None] * np.array([0, 0, 1.]) + (deep[:, None] * sy[None])[..., None] * out[:, None]
            if level < 2: p = p + (out[:, None] * ((rock.noise(p.reshape(-1, 3) + q * 50, 6, 3).reshape(p.shape[:2]) - .5) * .7)[..., None]); p[:, -1] = p[:, 0]
            N, M_ = p.shape[:2]; i = np.arange(N * M_).reshape(N, M_); f = np.concatenate([np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3)]); P = L(p.reshape(-1, 3)); w = i.copy(); w[:, -1] = w[:, 0]
            away = (p - spine[:, None]).reshape(-1, 3) @ L.R; put(o, s.part, P, f, on(STONE, STONES['wood'][0], 1.6)(np.tile(a * 9, N), np.repeat(l, M_)), away, w.reshape(-1))
            s.board(L, (49, 0, -10), (64, 7, 10), 0, 'dark', 1., 1.5, .3); s.board(L, (50.5, 7, -8.8), (62.6, 9.5, 8.8), 0, 'wood', .8, 1.2, .2)
        s.board(F, (-39, 52, -39), (39, 55.2, 39), 0, 'dark', .9, 1.5, .3, loose=0); s.board(F, (-36.5, 55, -36.5), (36.5, 60, 36.5), 0, 'wood', .5, 1.2, .2, loose=0); s.board(F, (-39, 59.6, -39), (39, 62.4, 39), 0, 'wood', 1.1, 1.6, .3, loose=0)
        P4 = [(-36.5, -36.5), (36.5, -36.5), (36.5, 36.5), (-36.5, 36.5)]
        for e in range(4): G = Frame(P4[e], P4[(e + 1) % 4]); s.carved(G, (.6, 55.3, .1), (G.wide - .6, 59.5, 0), STONES['edge'], False, .6)
        k = (56, 28, 14)[level]; u = on(BRASS, METAL['plain'][0]); lathe(o, 1, (0, 62.2, 0), [(33, 0), (33, .7), (32.3, 1), (29.6, 1), (29, .7), (29, 0)], k, u); lathe(o, 1, (0, 62.2, 0), [(13, 0), (13, 1), (11.5, 1.8), (9, 2.2), (8, 3.2), (0, 3.2)] if level < 2 else [(13, 0), (12, 1.8), (0, 3)], k, u)
        v, i, subs = o.joined(); v = v.copy(); v[:, :3] = v[:, :3] @ up; v[:, 3:6] = v[:, 3:6] @ up; versions.append((v, i, subs))
    m.looks = {1: (1, 0, 1., .8)}; return finished(m, versions)

# ---- the alchemist's table
ROUND = lambda r, neck, high: [(0, .3), (r * .35, .1)] + [(r * np.sin(a), r - r * np.cos(a)) for a in np.linspace(.5, np.pi - np.arcsin(neck / r), 11)] + [(neck, r * 2 + (high - 2 * r) * .4), (neck, high - .8), (neck + .9, high - .4), (neck + .8, high), (neck - .3, high)]
CONE = lambda r, neck, high: [(0, 0), (r - .8, 0), (r, .9), (r * .93, 3), (neck + .4, high * .72), (neck, high * .8), (neck, high - .8), (neck + .8, high - .3), (neck + .7, high), (neck - .3, high)]
CUP = lambda r, _, high: [(0, 0), (r - .8, 0), (r, .9), (r, high - .9), (r + .8, high - .1), (r + .4, high), (r - .3, high - .4)]
def within(rows, top, room=.35):
    """the liquid in a glass: its outline up to a height"""
    r = np.array([p for p in rows], float); keep = [(max(a - room, 0), b + (room if a < 1e-6 or b < .5 else 0)) for a, b in r if b < top]; j = next(i for i, (a, b) in enumerate(r) if b >= top); a, b = r[j - 1], r[j]; w = a[0] + (b[0] - a[0]) * (top - a[1]) / max(b[1] - a[1], 1e-6) - room; return keep + [(w, top)], w

def lab(m):
    versions = []; colours = list(COLOURS)
    for level in range(3):
        b = Bench(m, level, 5); s = b.shop(RICH, cupboard.TEX); o = b.o; look = METAL; iron = b.shop(dict(iron=(20, 410, 490, 500), brass=(20, 20, 490, 290), wood=look['plain']), BRASS, 1, 3.); k = (28, 14, 8)[level]
        # the table: panels in frames, carved edges
        s.board(HERE, (-92, 0, -62), (92, 10, 40), 0, 'dark', .8, 1.6, .2, loose=0); s.board(HERE, (-92, 85, -62), (92, 95, 40), 0, 'wood', .8, 1.6, .15, loose=0)
        P = [(-85, 32), (-85, -54), (85, -54), (85, 32)]
        for e in range(4):
            a, c = P[e], P[(e + 1) % 4]; F = Frame(a, c)
            if e % 2: 
                n = 3; w = (F.wide - 26) / n
                for x in (0, F.wide - 13): s.board(F, (x, 10, -3), (x + 13, 85, .2), 1, 'wood'); s.carved(F, (x + 1.5, 12, .3), (x + 11.5, 83, 0), RICH['pilaster'], True)
                for q in range(n): G = Frame(tuple(np.array(a) + (np.array(c) - a) * (13 + q * w) / F.wide), tuple(np.array(a) + (np.array(c) - a) * (13 + (q + 1) * w) / F.wide)); cupboard.panelled(s, G, 10, 85, 5)
            else: cupboard.panelled(s, F, 10, 85, 7)
        out = [(-92.3, 40.3), (-92.3, -62.3), (92.3, -62.3), (92.3, 40.3)]
        for y0, y1 in ((1, 9), (86, 94)):
            for e in range(4): F = Frame(out[e], out[(e + 1) % 4]); s.carved(F, (1, y0, 0), (F.wide - 1, y1, 0), RICH['edge'], False)
        kept(o, m, lambda t, a: np.ones(len(a), bool) if t in ('ITWRITTEN', 'ITFOOD', 'ITMISC', 'IT_POTIONS_01') else None, level)
        # glass
        T = 95.; clear = on(GLASS, (4, 4, 252, 252), 6.)
        def vessel(at, rows, colour, top, foot=0.):
            c = (at[0], T + foot, at[1]); full, w = within(rows, top); n = colours.index(colour); lathe(o, 3, c, rows, k, clear); u = one(BREW, n * 64 + 32, 32)
            lathe(o, 2, c, full, k, u); lathe(o, 2, (c[0], T + foot + top, c[2]), [(w, 0), (w * .85, -.12), (w * .4, -.18), (0, -.18)], k, u)
        def tube(points, r=.75, fill=None):
            line = smooth(np.array(points, float), (8, 4, 2)[level]); g = (10, 6, 4)[level]; rod(o, 3, line, r, g, clear)
            if fill: n = colours.index(fill); rod(o, 2, line, r * .55, max(4, g - 2), one(BREW, n * 64 + 32, 32))
        def cork(x, y, z, r): lathe(o, s.part, (x, y, z), [(0, -1.8), (r * .85, -1.8), (r * 1.1, .9), (r * .95, 1.3), (0, 1.3)], k // 2, on(cupboard.TEX, RICH['dark'][0], 2.))
        def turned(x, y, z, rows, dark=False): lathe(o, 1, (x, y, z), rows, k, on(BRASS, look['dark'][0] if dark else look['plain'][0]))
        A, B, C, D, E = (-26, 4), (3, 12), (25, 27), (74, -6), (74, -42)
        for a in range(3):                                      # the first flask over a burner, on three legs
            w = a * 2 * np.pi / 3 + .4; x, z = np.cos(w), np.sin(w); iron.metal(HERE, [(A[0] + 11.5 * x, T, A[1] + 11.5 * z), (A[0] + 9.2 * x, T + 6, A[1] + 9.2 * z), (A[0] + 8 * x, T + 12.6, A[1] + 8 * z)], .5)
        q = np.linspace(0, 2 * np.pi, 25 if level == 0 else 13); iron.metal(HERE, np.stack([A[0] + 7.6 * np.cos(q), 0 * q + T + 12.6, A[1] + 7.6 * np.sin(q)], 1), .6)
        turned(A[0], T, A[1], [(0, 0), (5, 0), (5.3, .6), (4.8, 1.2), (5.2, 3), (4.2, 5), (2, 5.8), (1.6, 7), (1.1, 7.2), (1, 6.4), (0, 6.4)])
        ball = ROUND(10.5, 2.6, 33); vessel(A, ball, 'green', 12.5, 11.4); cork(A[0], T + 44.4, A[1], 2.4)
        # the cooler: a coil in a tall glass, in a holder
        tall = [(0, 0), (4.6, 0), (5.4, 1), (5.4, 27), (4.4, 28.6), (1.6, 29.4), (1.5, 31)]; vessel(B, tall, 'blue', 23, 9); cork(B[0], T + 40, B[1], 1.5)
        w = np.linspace(0, 6 * 2 * np.pi, (90, 44, 12)[level]); coil = np.stack([B[0] + 3 * np.cos(w), T + 33.5 - 21 * w / w[-1], B[1] + 3 * np.sin(w)], 1); rod(o, 1, coil, .5, (7, 4, 3)[level], on(BRASS, look['plain'][0]))
        sx, sz = B[0] - 1, B[1] - 13; s.board(HERE, (sx - 8, T, sz - 5), (sx + 8, T + 2, sz + 9), 0, 'dark', .5); iron.metal(HERE, [(sx, T + 1.5, sz), (sx, T + 46, sz)], .7); turned(sx, T + 45.6, sz, [(0, 0), (1.1, .1), (1.4, 1.2), (.8, 2.2), (0, 2.5)])
        for y in (17, 31): q = np.linspace(-.5 * np.pi, 1.5 * np.pi, 21 if level == 0 else 9); iron.metal(HERE, [(sx, T + y, sz), (B[0], T + y, B[1] - 5.8)], .55); iron.metal(HERE, np.stack([B[0] + 5.8 * np.cos(q), 0 * q + T + y, B[1] + 5.8 * np.sin(q)], 1), .5); turned(sx, T + y - 1, sz, [(0, 0), (1.3, .1), (1.3, 1.9), (0, 2)])
        cone = CONE(9.5, 2.4, 21); vessel(C, cone, 'violet', 9.5); cork(C[0], T + 21, C[1], 2.2)
        globe = ROUND(11, 3, 27); vessel(D, globe, 'amber', 13.5, 1.6); cork(D[0], T + 28.6, D[1], 2.7); q = np.linspace(0, 2 * np.pi, 25 if level == 0 else 13); s.metal(HERE, np.stack([D[0] + 6.5 * np.cos(q), 0 * q + T + 1.2, D[1] + 6.5 * np.sin(q)], 1), 1.3, 'iron')
        vessel(E, CUP(8, 0, 15), 'teal', 9)
        tube([(A[0], T + 40, A[1]), (A[0], T + 50, A[1]), (A[0] + 4, T + 57, A[1] + 1), (A[0] + 15, T + 58, A[1] + 4), (B[0] - 4, T + 54, B[1] - 1), (B[0], T + 47, B[1]), (B[0], T + 34, B[1])], fill='green')
        tube([(B[0], T + 12.5, B[1]), (B[0] + .5, T + 6.5, B[1] + 1), (B[0] + 5, T + 4.5, B[1] + 5), (B[0] + 10, T + 9, B[1] + 10), (B[0] + 13, T + 20, B[1] + 13), (C[0] - 5, T + 28, C[1]), (C[0] - 1, T + 27, C[1]), (C[0] - .8, T + 13, C[1])], fill='violet')
        tube([(C[0] + 1, T + 16, C[1]), (C[0] + 1.2, T + 27, C[1]), (C[0] + 6, T + 34, C[1] - 3), (C[0] + 24, T + 36, C[1] - 16), (D[0] - 7, T + 38, D[1] + 4), (D[0] - .6, T + 35, D[1]), (D[0] - .6, T + 17, D[1])], fill='amber')
        tube([(D[0] + 1, T + 22, D[1]), (D[0] + 1.2, T + 34, D[1] - 1), (D[0] + 1, T + 37, D[1] - 8), (E[0], T + 33, E[1] + 8), (E[0], T + 24, E[1] + 1), (E[0], T + 11, E[1])], fill='teal')
        s.board(HERE, (58, T, 18), (88, T + 1.6, 29), 0, 'dark', .4); s.board(HERE, (58, T + 9, 19), (88, T + 10.4, 28), 0, 'dark', .4)       # a rack of small glasses
        for x in (59, 85.4): s.board(HERE, (x, T, 20), (x + 1.6, T + 13, 27), 1, 'dark', .4)
        for j, (c, h) in enumerate((('red', 9), ('blue', 6), ('green', 11), ('milk', 7), ('violet', 8))): vessel((64.5 + 4.6 * j, 23.5), [(0, 0), (1, .2), (1.6, 1.1), (1.7, 2), (1.7, 15.4), (2.2, 15.9), (1.9, 16.1), (1.4, 16)], c, h, 1.9)
        versions.append(o.joined())
    m.looks = {1: (1, 0, 1., .7), 2: (3, BLEND, 3.3, .3), 3: (2, BLEND, .16, .9)}; return finished(m, versions)

# ---- the stove
STOVE, FIRE = 'OBJ_CITY_STOVE_02', 'OBJ_CITY_STOVE_01'
IRON = dict(wood=[(50, 66, 205, 185)], dark=[(100, 100, 190, 170)], iron=(12, 60, 244, 200), brass=(4, 2, 250, 6), edge=(20, 3, 230, 14))
def disc(o, part, F, c, rows, k, uv):
    """rows of (radius, out of the wall) around a place on a wall"""
    T = np.stack([F.R[0], F.R[2], -F.R[1]]); lathe(o, part, F(np.array([[*c, 0.]]))[0], rows, k, uv, T)

def stove(m):
    """plates of iron on a frame, a raised ring with bars over the fire, a round door that stands out and turns on a hinge; its front is +z"""
    versions = []; m.hinges = []; X, Y, R = 0., 56., 25.
    for level in range(3):
        b = Bench(m, level, 9); s = b.shop(IRON, STOVE, px=2.2); f = b.shop(dict(wood=[(20, 8, 236, 30)]), FIRE, px=2.); o = b.o; w = b.shop(dict(wood=[(50, 34, 186, 160)]), 'OBJ_CITY_GALLOW_01'); k = (48, 24, 12)[level]; plate = on(STOVE, IRON['wood'][0], 2.2); rim = on(STOVE, (60, 20, 200, 60), 2.2)
        P = [(-50, 50), (-50, -50), (50, -50), (50, 50)]
        for x in (-1, 1):
            for z in (-1, 1): lathe(o, s.part, (40 * x, 0, 40 * z), [(0, 0), (4.6, 0), (5.6, 1.5), (4.4, 4), (3.2, 7), (4.6, 11), (7, 15.4)], k // 2, plate); s.board(HERE, (x * 50.6 - 2.6, 15, z * 50.6 - 2.6), (x * 50.6 + 2.6, 97, z * 50.6 + 2.6), 1, 'dark', .7, 1, .1, loose=0)
        for e in range(3): F = Frame(P[e], P[e + 1]); s.carved(F, (1, 16, -.6), (F.wide - 1, 98, 0), (1, 1, 254, 255), False, .9, 20)
        F = Frame(P[3], P[0]); a = np.arange(k + 1) * 2 * np.pi / k                     # the front: a plate with a round hole
        q = np.array([(np.cos(t), np.sin(t)) for t in a]); hole = 21.; edge = np.array([(X + 50 + c * min(49 / max(abs(c), 1e-9), (97 - Y if d > 0 else Y - 16) / max(abs(d), 1e-9)), Y + d * min(49 / max(abs(c), 1e-9), (97 - Y if d > 0 else Y - 16) / max(abs(d), 1e-9))) for c, d in q]); n = (12, 5, 1)[level]
        for x, y in ((1, 16), (99, 16), (99, 97), (1, 97)): edge[np.argmin(np.hypot(edge[:, 0] - x, edge[:, 1] - y))] = x, y
        edge[-1] = edge[0]; inner = q * hole + [50 + X, Y]; t = np.linspace(0, 1, n + 1)[:, None, None]; g = (inner[None] * (1 - t) + edge[None] * t).reshape(-1, 2); u = np.stack([(g[:, 0] / 100 * 254 + 1) / 512, 1 - (g[:, 1] - 15) / 85], 1); s.pic = odds.height(STOVE, 20) if s.pic is None else s.pic
        T = np.repeat(np.linspace(0, 1, n + 1), k + 1); d = odds.at(s.pic, u) * .8 * np.clip(T * 6, 0, 1) * np.clip((1 - T) * 8, 0, 1) if level < 2 else 0 * T; i = np.arange((n + 1) * (k + 1)).reshape(n + 1, k + 1); tri = np.concatenate([np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:]], -1).reshape(-1, 3), np.stack([i[:-1, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 3)])
        put(o, s.part, F(np.c_[g, d]), tri, u, F.R[2], np.arange(len(g)))
        disc(o, s.part, F, (50 + X, Y), [(hole, -9), (hole, .2), (hole + .6, 1.4), (hole + 5.4, 1.4), (hole + 6.4, .4), (hole + 6.4, -.4)], k, rim)           # a frame around the hole
        s.board(HERE, (-46, 17, -46), (46, 94, -44), 1, 'dark', loose=0)
        for x in (-46, 44): s.board(HERE, (x, 17, -46), (x + 2, 94, 46), 1, 'dark', loose=0)
        s.board(HERE, (-46, 24, -46), (46, 26, 47), 0, 'dark', loose=0); r = np.random.default_rng(3)
        fire = lambda h: (lambda a_, l: np.stack([.36 + .28 * fold(np.asarray(a_) / 9 + h), .43 + .09 * fold(np.asarray(l) / 9 + h * 2)], -1))
        if level < 2:                                          # what burns in it
            for j in range(26 if level == 0 else 10):
                x, z, h = r.uniform(-24, 24), r.uniform(0, 40), r.uniform(3.4, 6); p, no_, ab, side, tr = block((x - h, 26 + r.uniform(0, 3), z - h), (x + h, 26 + h * 1.5, z + h), (4, 0)[level], h * .5 * (level == 0), 1., 1.2, j); put(o, f.part if j % 2 else s.part, p, tr, fire(j * .37)(ab[:, 0], ab[:, 1]) if j % 2 else plate(ab[:, 0], ab[:, 1]), unit(p - p.mean(0)), (p * 40).round()[:, 0], (p * 40).round()[:, 1], (p * 40).round()[:, 2])
        s.board(HERE, (-53, 97, -53), (53, 101.5, 53), 0, 'wood', 1.3, 1., .12, loose=0); s.board(HERE, (-52, 14, -52), (52, 17.5, 52), 0, 'wood', 1., 1., .12, loose=0)
        # the burner: a raised ring, bars over the painted fire where the painted bars are
        c = (0, 101.4, 10); fr = lambda a_, l: np.stack([.5 + (.49 - .075 * fold(np.asarray(l) / 9)) * np.cos(np.asarray(a_) / 26.5), .5 + (.49 - .075 * fold(np.asarray(l) / 9)) * np.sin(np.asarray(a_) / 26.5)], -1); lathe(o, f.part, c, [(26.5, 0), (26.5, 2.6), (25.8, 3.6), (24.4, 4), (22.6, 4), (21.6, 3.4), (21.2, 2.4), (21.2, .3)], k, fr)
        z = np.array([(p * 21.4 * np.cos(t), p * 21.4 * np.sin(t)) for p in (0, 1) for t in a]); ii = np.arange(2 * (k + 1)).reshape(2, -1); tri = np.stack([ii[0, :-1], ii[1, :-1], ii[1, 1:]], 1); put(o, f.part, np.stack([z[:, 0], np.full(len(z), 101.8), z[:, 1] + 10], 1), tri, np.stack([.5 + z[:, 0] / 25 * .49, .5 + z[:, 1] / 25 * .49], 1), np.array([0, 1., 0]), np.arange(len(z)))
        bar = lambda lo, hi: f.board(HERE, lo, hi, 0 if hi[0] - lo[0] > hi[2] - lo[2] else 2, 'wood', .4, .6, .05, loose=0)
        for x in (np.array((88, 122, 155, 188, 220, 253, 286, 319, 352, 385, 418)) / 512 - .5) * 51: h = np.sqrt(max(21.3 ** 2 - x * x, 0)); bar((x - .55, 102.4, 10 - h), (x + .55, 104.4, 10 + h))
        for y in (np.array((125, 212, 292, 362)) / 512 - .5) * 51: h = np.sqrt(21.3 ** 2 - y * y); bar((-h, 102.2, 10 + y - .7), (h, 104.1, 10 + y + .7))
        # shelf at the wall, hood
        w.board(HERE, (-46, 126, -50), (46, 130, -20), 0, 'wood', .7, 1.6, .2)
        for x in (-34, 34): s.metal(HERE, [(x, 112, -49.5), (x, 125.4, -49.5)], .9, 'iron'); s.metal(HERE, [(x, 125.4, -49.5), (x, 125.4, -23)], .9, 'iron'); s.metal(HERE, smooth(np.array([(x, 113, -49), (x, 116, -40), (x, 121, -31), (x, 125, -27.)]), 5), .7, 'iron')
        j = b.names.index(STOVE); kept(o, m, lambda t, a: a[..., 1].min(1) > 160 if t == STOVE else None, 2)
        lo, hi = [(-50, 165, -50), (-50, 165, 35), (50, 165, 35), (50, 165, -50)], [(-25, 230, -50), (-25, 230, -15), (25, 230, -15), (25, 230, -50)]
        s.metal(HERE, lo, 1.7, 'iron', 1, 10); s.metal(HERE, hi, 1.2, 'iron', 1, 10); s.metal(HERE, [lo[0], lo[3]], 1.7, 'iron', 1, 10)
        for a_, b_ in zip(lo[1:3], hi[1:3]):
            s.metal(HERE, [a_, b_], 1.3, 'iron', 1, 8)
        if level == 0:                                         # rivets along the hood's seams and the body's frame
            for y in np.linspace(.12, .88, 6):
                for a_, b_, off in ((lo[1], hi[1], (4, 0, .5)), (lo[2], hi[2], (-4, 0, .5))): p = np.array(a_) * (1 - y) + np.array(b_) * y + off; lathe(o, s.part, p, [(1.1, -.6), (1, .2), (.6, .7), (0, .9)], 8, plate, np.array([[1, 0, 0], [0, .36, .93], [0, -.93, .36]]))
            for e in range(4):
                G = Frame(P[e], P[(e + 1) % 4])
                for x, y in ((4.5, 20), (95.5, 20), (4.5, 93), (95.5, 93)): disc(o, s.part, G, (x, y), [(1.6, 0), (1.5, .8), (.9, 1.4), (0, 1.6)], 10, plate)
        v, i, subs = o.joined()
        # the door, by itself: its middle at (X, Y), turning at x = -29
        o = b.o = s.o = s.into = f.o = f.into = Out(); face = lambda a_, l: np.stack([np.full(np.shape(a_), .2), np.full(np.shape(a_), .5)], -1); G = Frame((50, 52.2), (-50, 52.2)); hx = 50 + 29.
        disc(o, s.part, G, (50, Y), [(0, 0), (R - .4, 0), (R, .5), (R, 2.6), (R - .8, 3.6), (R - 3, 3.6), (R - 3.8, 2.8), (R - 4.4, 2.2), (15, 2.6), (0, 2.9)], k, plate)
        if level < 2:
            for x, y in ((0, 13), (-6.8, 6.6), (6.8, 6.6), (-13.6, 0), (0, 0), (13.6, 0), (-6.8, -6.6), (6.8, -6.6), (0, -13)): h = 2.9 - .3 * np.hypot(x, y) / 15; disc(o, s.part, G, (50 + x, Y + y), [(2.5, h - .3), (2.3, h + .45), (1.8, h + .5), (1.5, h + .1)], (14, 8)[level], rim); disc(o, f.part, G, (50 + x, Y + y), [(1.6, h + .12), (0, h + .12)], (10, 6)[level], fire(x * .3 + y))
            s.metal(G, smooth(np.array([(32, Y - 8, 3), (32, Y - 7, 5.4), (32, Y, 6.2), (32, Y + 7, 5.4), (32, Y + 8, 3.)]), 6), .9, 'iron', 1, 8)
        for y in (-6.5, 6.5): s.metal(G, [(68, Y + y, 2.4), (hx, Y + y, 2.2)], 1.7, 'iron', .4)
        s.metal(G, [(hx, Y - 10, 1.6), (hx, Y + 10, 1.6)], 1.5, 'iron', 1, 10)
        v2, i2, subs2 = o.joined(); V = np.concatenate([v, v2]); I, S, at = [], [], 0
        for p in sorted({p for p, *_ in subs + subs2}):
            n0 = at
            for q_, ii_, off in ((subs, i, 0), (subs2, i2, len(v))):
                for p_, a_, n_ in q_:
                    if p_ == p: I.append(ii_[a_:a_ + n_] + off); at += n_
            S.append((p, n0, at - n0))
        m.hinges.append([(-29., 53.8, -115., len(v), len(v2))]); versions.append((V, np.concatenate(I), S))
    m.hinges.append([]); return finished(m, versions)

# ---- the armchair: two triangles of its armrest reached across the whole picture
def mended(m):
    q = parts.Part.__new__(parts.Part); q.__dict__.update(m.__dict__); q.parts = []; n = 0
    for t, a in m.parts:
        a = a.copy()
        for x in a[..., 3:5]:
            if np.ptp(x, axis=0).max() < .8: continue
            best = min((np.ptp(x + s, axis=0).max(), j) for j, s in enumerate(SHIFTS)); 
            if best[0] < .55: x += SHIFTS[best[1]].astype(x.dtype); n += 1
        q.parts.append((t, a))
    return q, n
SHIFTS = [np.array([[0, 0], [a, b], [c, d]]) for a in (-1, 0, 1) for b in (-1, 0, 1) for c in (-1, 0, 1) for d in (-1, 0, 1)]
