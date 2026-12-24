"""Rocks, stumps and logs: the game's own shape, cut finer and roughened. Only outwards: light rays meet the game's simple one, and
people stand on it. The texture and where it lies stay the game's."""
import re
import numpy as np
from leafy import unit

STAND = 1.0                                                  # cm at most where someone can stand or a thing can lie
SHOWN = 5.0                                                  # so rough it is shaded there
VERSIONS = [(1500, 14000, 1), (3500, 4500, 2), (8000, 1400, 4), (1e9, 420, 8)]    # to (cm, times the size), triangles, coarseness
GAME = 0x10000                                               # g2render/hd_pack.h: the game's part k

def hashed(c, seed):
    """n x 3 in 0..1 for whole-numbered cells"""
    c = c.astype(np.int64)
    h = (c[..., 0] * 73856093) ^ (c[..., 1] * 19349663) ^ (c[..., 2] * 83492791) ^ (seed * 2654435761)
    out = []
    for k in range(3):
        h = (h ^ (h >> 13)) * 1274126177 & 0x7fffffffffff
        out.append(((h >> 16) & 0xffff) / 65535)
    return np.stack(out, -1)

def noise(p, size, seed):
    """smooth, 0..1"""
    q = p / size
    c = np.floor(q)
    f = q - c
    f = f * f * (3 - 2 * f)
    v = 0
    for k in range(8):
        o = np.array([k & 1, k >> 1 & 1, k >> 2])
        v = v + hashed(c + o, seed)[..., 0] * np.prod(np.where(o, f, 1 - f), -1)
    return v

def chips(p, size, seed):
    """broken faces, 0..1: every piece of rock slopes its own way"""
    q = p / size
    c = np.floor(q)
    best, val = np.full(len(p), 9e9), np.zeros(len(p))
    for k in range(27):
        o = c + [k % 3 - 1, k // 3 % 3 - 1, k // 9 - 1]
        at = o + hashed(o, seed)
        d = ((q - at) ** 2).sum(-1)
        slope = hashed(o, seed + 7) * 2 - 1
        v = .5 + .55 * ((q - at) * slope).sum(-1) + .35 * (hashed(o, seed + 9)[..., 0] - .5)
        val = np.where(d < best, v, val)
        best = np.minimum(best, d)
    return np.clip(val, 0, 1)

def bark(p, middle, axis, seed):
    """ridges along a trunk, 0..1"""
    a = unit(axis)
    s = unit(np.cross(a, [1., 0, 0] if abs(a[0]) < .8 else [0, 0, 1.]))
    t = np.cross(a, s)
    r = p - middle
    along, x, y = r @ a, r @ s, r @ t
    q = np.stack([x, y, along * .13], -1) + 5 * (noise(p, 35, seed)[:, None] - .5)
    return .6 * (1 - np.abs(2 * noise(q, 7, seed + 1) - 1)) + .4 * noise(q, 16, seed + 2)

def split(p, uv, tris, longest, where=None):
    """halves every edge longer than that, both sides of it alike, until there is none. p: points, uv and tris: per corner;
    where: of an edge's two ends, its share of that length"""
    while True:
        e = np.stack([tris, np.roll(tris, -1, 1)], -1)
        length = np.linalg.norm(p[e[..., 0]] - p[e[..., 1]], axis=-1)
        cut = length > (longest if where is None else longest * where(p[e[..., 0]].reshape(-1, 3), p[e[..., 1]].reshape(-1, 3)).reshape(length.shape))
        if not cut.any(): return p, uv, tris
        if len(tris) > 1000000: raise ValueError('far too many triangles')
        key = np.sort(e, -1)
        k, back = np.unique(key[cut], axis=0, return_inverse=True)
        mid = np.zeros(tris.shape, int)
        mid[cut] = len(p) + back.reshape(-1)
        p = np.concatenate([p, (p[k[:, 0]] + p[k[:, 1]]) / 2])
        muv = (uv + np.roll(uv, -1, 1)) / 2
        T, U = [tris[~cut.any(1)]], [uv[~cut.any(1)]]
        n = cut.sum(1)
        for turn in range(3):                                # bring each case into one position
            t, u, m, w, c = (np.roll(x, -turn, 1) for x in (tris, uv, mid, muv, cut))
            one = (n == 1) & c[:, 0]
            two = (n == 2) & c[:, 0] & c[:, 1]
            def put(sel, *corners):
                for tri in corners:
                    T.append(np.stack([(t if a < 3 else m)[sel, a % 3] for a in tri], 1))
                    U.append(np.stack([(u if a < 3 else w)[sel, a % 3] for a in tri], 1))
            put(one, (0, 3, 2), (3, 1, 2))
            put(two, (3, 1, 4), (0, 3, 4), (0, 4, 2))
            if not turn: put(n == 3, (0, 3, 5), (3, 1, 4), (5, 4, 2), (3, 4, 5))
        tris, uv = np.concatenate(T), np.concatenate(U)

def normals(p, tris):
    n = np.zeros_like(p)
    f = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]])
    for k in range(3): np.add.at(n, tris[:, k], f)
    return unit(n + 1e-9)

def welded(parts):
    """points, uv and point numbers per corner, the part of each triangle"""
    a = np.concatenate(parts)
    p, back = np.unique(np.round(a[..., :3].reshape(-1, 3), 1), axis=0, return_inverse=True)
    tris, of = back.reshape(-1, 3), np.concatenate([np.full(len(x), k) for k, x in enumerate(parts)])
    good = (tris[:, 0] != tris[:, 1]) & (tris[:, 1] != tris[:, 2]) & (tris[:, 0] != tris[:, 2])
    return p, a[good, :, 3:5], tris[good], of[good]

def pieces(tris, n):
    """which connected piece each point belongs to"""
    at = np.arange(n)
    while True:
        low = at.copy()
        m = at[tris].min(1)
        for k in range(3): np.minimum.at(low, tris[:, k], m)
        low = low[low]
        if (low == at).all(): return np.unique(at, return_inverse=True)[1]
        at = low

def grows(t): return bool(re.search('LEAVE|PILZ|GRASS|MOOS', t))     # on the stone or wood, not part of it

def build(mesh):
    """as fir.build, with the part numbers of the game"""
    leaves = [grows(t) for t, _ in mesh.parts]
    wood = any('BARK' in t for t, _ in mesh.parts)
    solid = [k for k, l in enumerate(leaves) if not l]
    p0, uv0, t0, of0 = welded([mesh.parts[k][1] for k in solid])
    size = np.sort(np.ptp(p0, axis=0))
    f = np.cross(p0[t0[:, 1]] - p0[t0[:, 0]], p0[t0[:, 2]] - p0[t0[:, 0]])
    area = np.linalg.norm(f, axis=1).sum() / 2
    g = np.concatenate([np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]) for _, x in mesh.parts])
    sign = 1 if (g * np.concatenate(mesh.normals).sum(1)).sum() >= 0 else -1      # which corner order points out
    seed = sum(map(ord, mesh.name))
    axis = np.array([0, 1., 0])
    if wood and 'STAMM' in mesh.name:                        # a log: the bark lies along it
        q = p0[np.unique(t0)] - p0.mean(0)
        axis = np.linalg.eigh(q.T @ q)[1][:, 2]
    which0 = pieces(t0, len(p0))
    big = np.array([min(np.sort(np.ptp(p0[which0 == k], axis=0))[1], 1500) for k in range(which0.max() + 1)])
    out = []
    for v, (until, most, coarse) in enumerate(VERSIONS):
        longest = max(np.sqrt(area / most * 2.31) * 1.3, (4 if wood else 7) * coarse)
        while True:
            a = np.concatenate([uv0, np.repeat(of0[:, None, None], 3, 1)], 2)
            p, a, t = split(p0, a, t0, longest)
            if len(t) <= most or longest > 4 * size[2]: break
            longest *= 1.12
        n = normals(p, t) * sign
        wide = np.zeros(len(p))
        now = pieces(t, len(p))                              # points of the simple shape come first
        for k in range(which0.max() + 1): wide[now == now[np.argmax(which0 == k)]] = big[k]
        deep = np.minimum(.022 * wide, 3.5) if wood else np.minimum(.05 * wide, 22)
        if wood:
            h = bark(p, p0.mean(0), axis, seed)
        else:
            h = np.zeros(len(p))
            for b in np.unique(wide):
                k, s = wide == b, min(max(b * .33, 12), 170)
                x = p[k]
                h[k] = .5 * chips(x, s, seed) + .3 * chips(x + s * .1 * noise(x, s * .3, seed)[:, None], s * .42, seed + 20) + .2 * noise(x, s * .3, seed + 40)
        h = np.clip(h, 0, 1)
        fn = unit(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]) + 1e-12) * sign
        up = np.full(len(p), -1.)
        for k in range(3): np.maximum.at(up, t[:, k], fn[:, 1])
        flat = np.clip((up - .35) / .25, 0, 1)               # whole from 53 degrees on
        e, times = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
        rim = np.unique(e[times == 1])                       # in the ground or against something: stays
        d, shown = (h * (deep * (1 - flat) + np.minimum(deep, x) * flat) for x in (STAND, SHOWN))
        d[rim] = shown[rim] = 0
        for _ in range(12):                                  # a triangle turned over at a sharp edge: less of it there
            q = p + n * d[:, None]
            r = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]]) * sign
            over = (r * fn).sum(1) <= 0
            if not over.any(): break
            d[np.unique(t[over])] *= .5
        q = p + n * d[:, None]
        nn = normals(p + n * np.maximum(d, np.where(flat > 0, shown, 0))[:, None], t) * sign
        vs, ix, subs, base, first = [], [], [], 0, 0
        def put(k, pos, nrm, uv, tri):
            nonlocal base, first
            corner = np.concatenate([pos[tri], nrm[tri], uv], 2).reshape(-1, 8).astype('<f4')
            u, back = np.unique(corner, axis=0, return_inverse=True)
            vs.append(u); ix.append(back.reshape(-1) + base); subs.append((GAME + k, first, tri.size))
            base += len(u); first += tri.size
        for j, k in enumerate(solid):
            sel = a[:, 0, 2].round() == j
            if sel.any(): put(k, q, nn, a[sel][..., :2], t[sel])
        for k in (k for k, l in enumerate(leaves) if l):     # what grows on it moves out as far as the most around it
            lp, luv, lt, _ = welded([mesh.parts[k][1]])
            away = np.stack([((x - p) ** 2).sum(-1) for x in lp])
            near = away.argmin(1)
            most_d = np.array([d[(r < 40 ** 2) | (r == r.min())].max() for r in away])
            put(k, lp + n[near] * (most_d + .5)[:, None], n[near], luv, lt)
        out.append((until * max(1, size[2] / 600) if v < 3 else until, np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs))
    return out, 0
