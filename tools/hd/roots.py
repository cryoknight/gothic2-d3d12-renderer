"""Roots that the game paints on flat cards: the middle and the thickness of each are taken from the picture, and it grows there as a round one that also
leaves the card a little. The small dead tree carries its branches on the same cards."""
import functools
import numpy as np
import fir, mrm, rock
from grass import cards
from leafy import rounded, unit

TEX = 'NW_NATURE_ROOTS_01'
MODELS = {'NW_CAVEWEBS_V201': 'HD_OLD_ROOT_BARK', 'NW_NATURE_SMALL_ROOTS_30P': 'HD_OLD_ROOT_BARK', 'OW_NATURE_SMALLTREE_01': 'HD_MAPLE_BARK'}     # and their bark
UNTIL = [(700, 10, 7, .12), (1600, 19, 5, .35), (3500, 38, 3, 1.1)]       # to (cm), length of a step, sides of a thick one, how thick the thinnest is that is drawn (radius)

def thinned(on):
    """what is left when a shape is peeled from all sides as long as it stays in one (Zhang and Suen)"""
    on = np.pad(on, 1).astype(np.uint8)
    while True:
        gone = 0
        for turn in (0, 1):
            n = [np.roll(np.roll(on, a, 0), b, 1) for a, b in ((1, 0), (1, -1), (0, -1), (-1, -1), (-1, 0), (-1, 1), (0, 1), (1, 1))]
            many = sum(n); steps = sum((n[i] == 0) & (n[(i + 1) % 8] == 1) for i in range(8)); a, b, c, d = n[0], n[2], n[4], n[6]
            off = (on == 1) & (many >= 2) & (many <= 6) & (steps == 1) & ((a * b * c == 0) & (b * c * d == 0) if turn == 0 else (a * b * d == 0) & (a * c * d == 0)); gone += off.sum(); on[off] = 0
        if not gone: return on[1:-1, 1:-1].astype(bool)

@functools.lru_cache(4)
def lines(name):
    """[(points in the picture n x 2, radius at each, whether each end is a tip)], thick ones first"""
    on = mrm.texture(name)[..., 3] > 110; h, w = on.shape; mid = thinned(on); at = {tuple(q) for q in np.argwhere(mid)}
    rim = np.argwhere(on & ~(np.roll(on, 1, 0) & np.roll(on, -1, 0) & np.roll(on, 1, 1) & np.roll(on, -1, 1)))
    def around(q):                                                # cornerwise only where one cannot go round the corner
        s = [(q[0] + a, q[1] + b) for a, b in ((0, 1), (1, 0), (0, -1), (-1, 0)) if (q[0] + a, q[1] + b) in at]
        return s + [(q[0] + a, q[1] + b) for a in (-1, 1) for b in (-1, 1) if (q[0] + a, q[1] + b) in at and (q[0] + a, q[1]) not in at and (q[0], q[1] + b) not in at]
    deg = {q: len(around(q)) for q in at}; knots = {q for q in at if deg[q] != 2}; done, out = set(), []
    for q in sorted(knots):
        for r in around(q):
            if (q, r) in done: continue
            way = [q, r]
            while way[-1] not in knots:
                go = [s for s in around(way[-1]) if s != way[-2]]
                if not go: break
                way.append(go[0])
            done |= {(way[0], way[1]), (way[-1], way[-2])}; p = np.array(way, float); r_ = np.array([np.sqrt(((rim - q) ** 2).sum(1).min()) + .5 for q in p])
            tip = deg[way[0]] == 1, deg[way[-1]] == 1; L = np.linalg.norm(np.diff(p, axis=0), axis=1).sum()
            if any(tip) and L < 1.6 * r_.max() + 2: continue                                      # only a bump on a thick one
            out.append((np.c_[(p[:, 1] + .5) / w, (p[:, 0] + .5) / h], r_ / w, tip))
    return sorted(out, key=lambda x: -x[1].mean())

def even(p, r, step):
    """points at even distances, smoothed; its ends stay"""
    l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(p, axis=0), axis=1))]; n = max(2, int(round(l[-1] / step)) + 1); q = p.copy()
    for _ in range(4): q[1:-1] = (q[:-2] + 2 * q[1:-1] + q[2:]) / 4
    t = np.linspace(0, l[-1], n); return np.c_[np.interp(t, l, q[:, 0]), np.interp(t, l, q[:, 1])], np.interp(t, l, r)

def waves(q, seed):
    """a smooth height over the picture, -1..1: roots that meet there meet in space too"""
    rng = np.random.default_rng(seed); k, a = rng.normal(0, 1, (7, 2)) * np.array([5, 5, 9, 9, 16, 16, 24])[:, None], rng.uniform(0, 6.3, 7); g = np.array([1, 1, .6, .6, .3, .3, .15])
    return (np.sin(q @ k.T + a) * g).sum(1) / 2.2

def grown(o, card, seed, step, sides, thin):
    """the roots painted on one card"""
    uv, p = card[..., 3:].astype(float), card[..., :3].astype(float); e = np.stack([uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]], 2); inv = np.linalg.inv(e); f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]); area = np.linalg.norm(f, axis=1)
    size = np.sqrt(area / abs(np.linalg.det(e))); n = unit(f); n *= np.sign((n @ n[0]) + 1e-9)[:, None]; n = unit(n.sum(0)[None])[0]; lo, hi = np.floor(uv.min((0, 1)) + 1e-3).astype(int), np.ceil(uv.max((0, 1)) - 1e-3).astype(int)
    for i in range(lo[0], hi[0]):
        for j in range(lo[1], hi[1]):
            for q, r, tip in lines(TEX):
                if any(tip) and r.max() * size.mean() < thin: continue                       # one between two others stays, or they would come apart
                q, r = even(q, r, min(step / size.mean(), .0025 * step) * (1 if r.mean() > .004 else 1.4)); q = q + [i, j]; b = np.einsum('tij,tnj->tni', inv, q[None] - uv[:, None, 0]); out = np.maximum(np.maximum(-b[..., 0], -b[..., 1]), b.sum(2) - 1)      # triangles x points
                t = out.argmin(0); on = out[t, np.arange(len(q))] < 1e-3; b = b[t, np.arange(len(q))]
                c = p[t, 0] + (p[t, 1] - p[t, 0]) * b[:, :1] + (p[t, 2] - p[t, 0]) * b[:, 1:]; s = size[t]; c = c + n * (waves(q, seed) * s * .045)[:, None]
                for run in np.split(np.arange(len(q)), np.flatnonzero(np.diff(on.astype(int))) + 1):
                    if not on[run[0]] or len(run) < 2: continue
                    rad = r[run] * s[run]
                    if run[0] > 0 or tip[0]: rad[0] *= .25                                       # a tip, or cut off by the card's end
                    if run[-1] < len(q) - 1 or tip[1]: rad[-1] *= .25
                    k = max(3, min(sides, int(round(sides * (.4 + 50 * r[run].mean()))))); wrap = 1 if rad.max() < 9 else 2
                    lobes = 1 + .13 * np.sin(np.linspace(0, 2 * np.pi, k + 1)[None] * 2 + np.cumsum(np.ones(len(run)))[:, None] * 1.7) * (sides > 5)
                    fir.tube(o, c[run], rad, k, max(30, 2 * np.pi * rad.max()) , wrap, lobes)

def painted(m, n=1200):
    """places where the cards show a root, and how large one picture is"""
    rng = np.random.default_rng(9); C = [c.astype(float) for t, c in cards(m) if t == TEX]; T = np.concatenate(C); a = mrm.texture(TEX)[..., 3] > 128; h, w = a.shape; A = np.linalg.norm(np.cross(T[:, 1, :3] - T[:, 0, :3], T[:, 2, :3] - T[:, 0, :3]), axis=1)
    q = (T[rng.choice(len(T), n * 40, p=A / A.sum())] * rng.dirichlet((1, 1, 1), n * 40)[..., None]).sum(1); q = q[a[(q[:, 4] * h).astype(int) % h, (q[:, 3] * w).astype(int) % w], :3][:n]
    e = T[..., 3:]; return q, np.sqrt(A.sum() / abs(np.linalg.det(np.stack([e[:, 1] - e[:, 0], e[:, 2] - e[:, 0]], 2))).sum())

def kind(m): return any(t == TEX for t, _ in m.parts) and all(t == TEX or 'BARK' in t for t, _ in m.parts)

def build(m):
    """as fir.build; from afar the game's own cards"""
    C = [c for t, c in cards(m) if t == TEX]; bark = [a for t, a in m.parts if t != TEX]; versions = []
    for v, (until, step, sides, thin) in enumerate(UNTIL):
        o = fir.Out()
        for a in bark: o.put(0, *rounded(a, (4, 2, 1)[v]))
        for k, c in enumerate(C): grown(o, c, k + 1, step, sides, thin)
        versions.append((until, *o.joined()))
    vs, ix, subs, base, first = [], [], [], 0, 0
    for k, ((_, a), n) in enumerate(zip(m.parts, m.normals)):
        u, back = np.unique(np.concatenate([a[..., :3], n, a[..., 3:]], 2).reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True); vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + k, first, back.size)); base += len(u); first += back.size
    versions.append((1e9, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs)); return versions, 0
