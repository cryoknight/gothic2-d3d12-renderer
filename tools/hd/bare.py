"""Bare, old and dead trees. The game gives them an angular trunk and branches painted on flat cards: here the trunk is round and has ridges, and where the
cards show wood it grows as forked round branches that leave the card. Dry needle fans become a dome of twigs, painted foliage leafy twigs."""
import numpy as np
import fir, mrm, rock
from fir import UP, unit
from leafy import Crown, branches, leaf_points, rounded, spread
from plants import holed, once

DRY, GREEN = 'MOWOBUSH03', ('NW_NATURE_BRANCH_02',)                  # pictures that are no wood: dry needles, leaves
B = ['HD_THIN_BARK', 'HD_DRY_TWIGS']; L = ['HD_THIN_BARK', 'HD_SMALLTREE_TWIGS']
# branch ends, radius of one end's wood (cm), length of a side twig, how far the wood leaves the card (of its size), ridges of the bark (cm), textures, twigs on the trunk's own boughs
MODELS = {'OW_LOB_TREE_V11': (560, 2.5, 90, .14, 6, B, 0), 'OW_NATURE_OLDTREE_02': (820, 4.1, 125, .1, 8, L, 50), 'OW_NATURE_SMALLTREE_01': (90, .8, 28, .12, 1.2, B, 32),
          'OW_LOB_DEADTREE_04': (0, .5, 30, 0, 5, B, 0), 'OW_LOB_DEADTREE_07': (0, 1.8, 60, 0, 5, B, 50), 'OW_LOB_TREE_DESTROYED_V2': (0, 1.3, 50, 0, 5, B, 16),
          'OW_LOB_TREE_ROOT_V1': (60, 1.3, 45, .14, 5, B, 14), 'OW_LOB_BUSH_V7': (0, .4, 20, 0, .8, B, 0)}
# to (cm, of a tree 15 m high), steps of the trunk, sides of a branch, thinnest branch as drawn (radius), triangles of the wood at most, share of the needles
VERSIONS = [(1600, 9, 6, .5, 52000, 1), (4200, 5, 4, 1, 17000, .5), (11000, 2, 3, 3.6, 6000, .25), (1e9, 1, 3, 9, 2000, .1)]

def ridges(p, n, deep, seed=3):
    """moves points along their normals, the same place always by the same amount: long ridges upwards, humps across; the normals follow"""
    rng = np.random.default_rng(seed); k = np.concatenate([rng.normal(0, 1, (9, 3)) * [1, .16, 1] * (1 / 9), rng.normal(0, 1, (6, 3)) * (1 / 42)]); k *= np.minimum(1, 3 / deep) ** .5; a = rng.uniform(0, 6.3, 15); g = np.r_[np.full(9, .42), np.full(6, .6)]
    w = p @ k.T + a; h = (np.sin(w) * g).sum(1); d = (np.cos(w) * g) @ k
    return p + n * (h * deep * .55)[:, None], unit(n - (d - (d * n).sum(1, keepdims=True) * n) * deep * .55)

def wood_of(m): return [(k, a) for k, (t, a) in enumerate(m.parts) if not holed(t)]
def skin(m, steps):
    """the wood made round, its normals on the side where the game's are"""
    W = wood_of(m); P, N, T, I = rounded(np.concatenate([a for _, a in W]), steps); g = np.concatenate([m.normals[k] for k, _ in W]).mean(1); one = len(P) // len(g); s = np.sign((N.reshape(len(g), one, 3).mean(1) * g).sum(1))
    s = np.where(s == 0, 1, s); return P, N * np.repeat(s, one)[:, None], T, I
def cards_of(m, *names): return [(t, once(a).astype(float)) for t, a in m.parts if holed(t) and (t in names if names else t != DRY and t not in GREEN)]

def off_card(p, cards, far, rng):
    """the places moved away from their cards, most in the middle of the distance between trunk and tip"""
    T = np.concatenate([a for _, a in cards]); mid = T[..., :3].mean(1); n = unit(np.cross(T[:, 1, :3] - T[:, 0, :3], T[:, 2, :3] - T[:, 0, :3])); size = np.sqrt(np.ptp(T[..., :3].reshape(-1, 3), axis=0).max()) * 14
    near = np.array([np.argmin(((mid - q) ** 2).sum(1)) for q in p]); return p + n[near] * (rng.normal(0, 1, len(p)) * far * size)[:, None]

def fans(m):
    """(middle, two directions in it, radius) of every needle fan"""
    for t, a in cards_of(m, DRY):
        for c in fir.components(a):
            q = c[..., :3].reshape(-1, 3); mid = (q.min(0) + q.max(0)) / 2; _, s, w = np.linalg.svd(np.unique(q.round(1), axis=0) - mid, full_matrices=False); up = w[2] if w[2][1] > 0 else -w[2]
            yield mid, w[0], w[1], up, np.linalg.norm(q - mid, axis=1).max()

def grow(m):
    """(main branches: [(points, radii)], side twigs: [[the twig, its own small ones]])"""
    ends, r0, twig, far, _, _, bare = MODELS[m.name]; rng = np.random.default_rng(6); P, N, _, _ = skin(m, 3); low, high = P[:, 1].min(), P[:, 1].max(); main = []
    cards = cards_of(m); aims = []
    if cards and ends:
        cloud = leaf_points(cards, 12000, np.random.default_rng(5)); aims.append(off_card(spread(cloud, ends, rng), cards, far, rng))
    if bare:                                                     # on boughs: where the wood is thin, or high up
        ok = np.flatnonzero((P[:, 1] > low + .3 * (high - low)) & (N[:, 1] > -.5)); pick = spread(P[ok], bare, rng); near = np.array([ok[np.argmin(((P[ok] - q) ** 2).sum(1))] for q in pick])
        aims.append(P[near] + unit(N[near] + rng.normal(0, .35, (bare, 3)) + UP * .45) * (twig * rng.uniform(1.2, 3, bare))[:, None])
    if aims:
        aims = np.concatenate(aims); stem = P[P[:, 1] > (low + .25 * (high - low) if m.name != 'OW_LOB_TREE_ROOT_V1' else low)]; stem = spread(stem, min(len(stem), 260), rng)
        for l, w in branches(stem, aims, rng):
            n = max(3, int(np.linalg.norm(np.diff(l, axis=0), axis=1).sum() / min(28, .38 * twig))); s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(l, axis=0), axis=1))]; t = np.linspace(0, s[-1], n + 1); c = np.stack([np.interp(t, s, l[:, k]) for k in range(3)], 1)
            for _ in range(2): c[1:-1] = (c[:-2] + 2 * c[1:-1] + c[2:]) / 4
            wob = np.cumsum(rng.normal(0, 1, (n + 1, 3)), 0); wob -= wob[:1] + (wob[-1:] - wob[:1]) * np.linspace(0, 1, n + 1)[:, None]; c = c + wob * s[-1] / n * .16      # it turns a little at every bud, and still gets there
            r = r0 * np.interp(t, s, w) ** .6; r[-1] *= .4; r = np.maximum(r, r0 * .35); main.append((c, r))
    side = []
    for c, r in main:
        d = unit(np.gradient(c, axis=0)); turn = rng.uniform(0, 6.3)
        for k in range(1, len(c)):
            turn += 2.4
            if r[k] > r0 * 3.2 and rng.random() < .55: continue
            e = unit(np.cross(d[k], UP + rng.normal(0, .2, 3))); f = np.cross(e, d[k]); out = unit(d[k] * .75 + (e * np.cos(turn) + f * np.sin(turn)) * .9 + UP * .22); long = twig * rng.uniform(.35, 1); t = np.linspace(0, 1, 5)[:, None]
            q = c[k] + out * long * t + (d[k] * .5 + UP * .3 + rng.normal(0, .25, 3)) * long * .35 * t ** 2 + np.cumsum(rng.normal(0, .03, (5, 3)), 0) * long * (t > 0); thick = min(r[k] * .6, r0 * .75); own = [(q, thick * np.linspace(1, .35, 5))]; side.append(own)
            for j in (2, 3):                                     # each has its own small ones, left and right
                g = unit(unit(q[j + 1] - q[j]) * .8 + unit(np.cross(q[j + 1] - q[j], f)) * (.7 if (j + k) % 2 else -.7) + rng.normal(0, .15, 3)); z = np.linspace(0, 1, 3)[:, None]; own.append((q[j] + g * long * .36 * z + UP * long * .05 * z ** 2, thick * np.array([.5, .4, .22])))
    return main, side

def build(m):
    _, r0, twig, _, deep, tex, _ = MODELS[m.name]; W = wood_of(m); main, side = grow(m); on = max(W, key=lambda w: len(w[1]))[0]; part = rock.GAME + on; size = np.ptp(np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]), axis=0).max(); reach = np.clip(size / 1500, .4, 1.3)
    total = sum(len(a) for _, a in W); order = np.random.default_rng(2).permutation(len(side)); versions = []; leaves = cards_of(m, *GREEN); F = list(fans(m))
    for v, (until, steps, sides, thin, most, needles) in enumerate(VERSIONS):
        o = Out(); steps = max(1, min(steps, int((11000 / max(total, 1)) ** .5))); rng = np.random.default_rng(9); small = np.clip(size / 1500, .35, 1)
        P, N, T, I = skin(m, steps)
        if steps > 2: P, N = ridges(P, N, deep)
        one, f, at = len(P) // total, len(I) // total, 0
        for k, a in W: here = slice(at * one, (at + len(a)) * one); o.put(rock.GAME + k, P[here], N[here], T[here], I[at * f:(at + len(a)) * f] - at * one); at += len(a)
        def sparse(x, twigs):                                    # from afar with fewer points
            c, r = x; n = len(c) if v == 0 else max(2, len(c) // (2 if twigs or v == 1 else 4 if v == 2 else 6)); k = np.unique(np.linspace(0, len(c) - 1, n).round().astype(int)); return c[k], r[k]
        def cost(c, many): return 2 * many * (len(c) - 1)
        M = [(c, r, sides if r[0] > r0 * 1.5 else 3) for c, r in (sparse(x, False) for x in sorted(main, key=lambda x: -x[1][0]))]; left = most; cut = 0
        while cut < len(M) and (left := left - cost(M[cut][0], M[cut][2])) > 0: cut += 1
        S = []; kept = 0
        for j in order:
            group = [sparse(x, True) for x in side[j][:3 if v < 2 else 1]]; left -= sum(cost(c, 3) for c, _ in group)      # never a small one without the twig it hangs on
            if left < 0: break
            S += [(c, r, 3) for c, r in group]; kept += 1
        fuller = min(3.2, (len(side) / max(1, kept)) ** .5) if side else 1      # fewer and thicker: the crown stays as full
        for l, more in ((M[:cut], 1), (S, fuller)):
            for c, r, n in l: fir.tube(o, c, np.maximum(r * more, thin * small * (1 if l is not S else .8)) * np.r_[np.ones(len(c) - 1), .3 if v > 1 else 1], n, 200, max(1, round(r[0] / 10)), part=part)
        for k, a in W:                                           # broken ends: splinters along the trunk, in the colour of the wood
            if 'RING' not in m.parts[k][0] or v > 1: continue
            for e in fir.components(np.concatenate([a, m.normals[k]], 2).astype(float)):
                f = np.cross(e[:, 1, :3] - e[:, 0, :3], e[:, 2, :3] - e[:, 0, :3]); q = e[..., :3].reshape(-1, 3); wide = np.linalg.norm(q - q.mean(0), axis=1).max(); ax = unit((e[..., 5:].mean(1) * np.linalg.norm(f, axis=1)[:, None]).sum(0)[None])[0]
                for j in range((170, 70)[v]):
                    t = e[rng.choice(len(e), p=np.linalg.norm(f, axis=1) / np.linalg.norm(f, axis=1).sum())]; b = rng.dirichlet((1, 1, 1)) @ t[:, :5]; b[3:] = e[..., 3:5].mean((0, 1)) + (b[3:] - e[..., 3:5].mean((0, 1))) * .4; out = (b[:3] - q.mean(0)) / wide
                    if np.linalg.norm(out) < .72: continue        # they stand around the rim, where the bark tore
                    long = wide * (.14 + .6 * rng.random() ** 2.5)
                    way = unit((ax + out * .12 + rng.normal(0, .06, 3))[None])[0]; n0 = o.own.get(rock.GAME + k, [0] * 5)[4]; fir.tube(o, b[:3] + way * long * np.array([-.15, .4, 1])[:, None], long * rng.uniform(.07, .13) * np.array([1, .75, .05]), 3, 1, 1, part=rock.GAME + k)
                    o.own[rock.GAME + k][2][-1] = b[3:] + (o.own[rock.GAME + k][2][-1] % 1 - .5) * .06
        for mid, x, y, up, R in F:                               # dry needles: twigs in a shallow dome, a second storey over it
            n = max(6, int(56 * needles)); wide = (56 / n) ** .5
            for j in range(n):
                a = j * 2.39996 + rng.normal(0, .2); rise = rng.uniform(-.12, .5) if j % 3 else rng.uniform(.5, 1); d = unit(x * np.cos(a) + y * np.sin(a) + up * rise); long = R * rng.uniform(.75, 1.08) * (1 if j % 3 else .7); w = unit(np.cross(d, up + rng.normal(0, .35, 3)))
                if v < 2: fir.tube(o, mid + d * long * np.linspace(0, .9, 3)[:, None], np.array([.012, .009, .004]) * R * .7, 3, 120, 1, part=part)
                fir.spray(o, Crown(mid - up * R), mid + d * long * .02, d, w, long, rng.uniform(.02, .2), rng.integers(4), rng.random() < .5, (4, 2, 1, 1)[v], min(1.25, .42 * wide))
        if leaves:
            cloud = leaf_points(leaves, 4000, np.random.default_rng(5)); n = int(900 * max(needles, .12)); mid = cloud.mean(0); long = 62 * (900 / n) ** .5
            for b in cloud[:n]:
                d = unit(b - mid + rng.normal(0, .5, 3) * 300 + UP * 60); fir.spray(o, Crown(mid), b - d * long * .5, d, unit(np.cross(d, rng.normal(0, 1, 3))), long * rng.uniform(.75, 1.2), rng.uniform(.1, .4), rng.integers(4), rng.random() < .5, (3, 2, 1, 1)[v])
        versions.append((until * reach if v < 3 else until, *o.joined()))
    return versions, 0

class Out(fir.Out):
    """as fir.Out, with the game's own textures too"""
    def __init__(self): self.own = {}; super().__init__()
    def put(self, m, p, n, uv, i):
        if m < rock.GAME: return super().put(m, p, n, uv, i)
        q = self.own.setdefault(m, [[], [], [], [], 0]); q[0].append(p); q[1].append(n); q[2].append(uv); q[3].append(np.asarray(i).reshape(-1, 3) + q[4]); q[4] += len(p)
    def joined(self):
        vs, ix, subs, base, first = [], [], [], 0, 0
        for m, (p, n, u, i, c) in sorted(self.own.items()) + [(m, (self.p[m], self.n[m], self.u[m], self.i[m], self.count[m])) for m in (0, 2, 1)]:
            if not p: continue
            i = np.concatenate(i).reshape(-1, 3); p, n = np.concatenate(p), unit(np.concatenate(n))
            if m >= rock.GAME: f = (np.cross(p[i[:, 1]] - p[i[:, 0]], p[i[:, 2]] - p[i[:, 0]]) * n[i].sum(1)).sum(1) > 0; i = np.where(f[:, None], i[:, ::-1], i)      # the game's corners run against their normals
            i = i.ravel(); vs.append(np.c_[p, n, np.concatenate(u)]); ix.append(i + base); subs.append((m, first, len(i))); base += c; first += len(i)
        return np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs

def kind(m): return bool(wood_of(m)) and all(np.isfinite(a).all() for _, a in m.parts)

MOST, FULL = (70000, 28000, 11000, 3400), (.92, .88, .7, .6)
def way(t):
    """the share of the surface whose corners run the way its normals say"""
    f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); a = np.linalg.norm(f, axis=1); return a[(f * t[..., 3:6].sum(1)).sum(1) > 0].sum() / max(a.sum(), 1e-9)

def faults(m, versions, alpha):
    """as full as the original from all sides, as large, the trunk where it was, nothing inside out; alpha(texture): how solid its picture is"""
    import cover
    bad = []; tex = MODELS[m.name][5]; q = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]); size = np.ptp(q, 0).max(); full = cover.full(m, versions, alpha, lambda k: m.parts[k - rock.GAME][0] if k >= rock.GAME else tex[k % 2]); W = wood_of(m)
    was = [way(np.concatenate([a, m.normals[k]], 2)[..., [0, 1, 2, 5, 6, 7]].astype(float)) for k, a in W]
    for l, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (m.name, l, x))
        if not np.isfinite(v).all() or abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals'); continue
        if len(i) // 3 > MOST[l]: say('%d triangles' % (len(i) // 3))
        if full[l][0] < FULL[l]: say('covers %.2f of the original' % full[l][0])
        now = v[i, :3]; d = np.r_[q.min(0) - now.min(0), now.max(0) - q.max(0)]
        if d.max() > .16 * size + 12 or d.min() < -.1 * size: say('another size: %s' % d.round())
        for (k, a), w in zip(W, was):
            t = np.concatenate([v[i[f:f + n]] for p, f, n in s if p == rock.GAME + k] or [np.zeros((0, 8))]).reshape(-1, 3, 8).astype(float); trunk = a[..., :3].reshape(-1, 3)
            if not len(t) or abs(way(t) - w) > .06: say('sides turned round'); continue
            p = t[..., :3].reshape(-1, 3); p = p[np.random.default_rng(1).permutation(len(p))[:40000]]
            if max(np.sqrt(((p - x) ** 2).sum(1).min()) for x in trunk[::max(1, len(trunk) // 60)]) > .05 * size + 3: say('the trunk is not where it was')
    return bad

def damaged(V):
    """what faults has to notice"""
    def each(f): return [(u, *f(v.copy(), i.reshape(-1, 3).copy(), s)) for u, v, i, s in V]
    def bald(v, i, s): return v, i[:max(f + n for p, f, n in s if p == s[0][0]) // 9].reshape(-1), [(s[0][0], 0, max(f + n for p, f, n in s if p == s[0][0]) // 9 * 3)]
    def turned(v, i, s): return v, i[:, ::-1].reshape(-1), s
    def small(v, i, s): v[:, :3] *= .8; return v, i.reshape(-1), s
    def dark(v, i, s): v[:, 3:6] *= .5; return v, i.reshape(-1), s
    return [(f.__name__, each(f)) for f in (bald, turned, small, dark)]
