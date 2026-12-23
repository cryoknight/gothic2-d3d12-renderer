"""Rocks, stumps and logs: the game's own shape, cut finer and roughened. Only outwards: light rays meet the game's simple one, and
people stand on it. The texture and where it lies stay the game's."""
import re
import numpy as np
from leafy import unit

STAND = 5.0                                                  # cm at most where someone can stand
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

def split(p, uv, tris, longest):
    """halves every edge longer than that, both sides of it alike, until there is none. p: points, uv and tris: per corner"""
    while True:
        e = np.stack([tris, np.roll(tris, -1, 1)], -1)
        length = np.linalg.norm(p[e[..., 0]] - p[e[..., 1]], axis=-1)
        cut = length > longest
        if not cut.any(): return p, uv, tris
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

def build(mesh):
    """as fir.build, with the part numbers of the game"""
    leaves = [bool(re.search('LEAVE|PILZ|GRASS|MOOS', t)) for t, _ in mesh.parts]
    wood = any('BARK' in t for t, _ in mesh.parts)
    solid = [k for k, l in enumerate(leaves) if not l]
    p0, uv0, t0, of0 = welded([mesh.parts[k][1] for k in solid])
    # which corner order points out: the game's normals are not in the file, the closed shape tells
    size = np.sort(np.ptp(p0, axis=0))
    f = np.cross(p0[t0[:, 1]] - p0[t0[:, 0]], p0[t0[:, 2]] - p0[t0[:, 0]])
    area = np.linalg.norm(f, axis=1).sum() / 2
    c = p0[t0].mean(1)
    sign = 1 if (f * (c - (np.average(c, axis=0, weights=np.linalg.norm(f, axis=1) + 1e-9) - [0, .2 * size[0], 0]))).sum() >= 0 else -1
    seed = sum(map(ord, mesh.name))
    big = min(size[1], 1500)
    deep = min(.05 * big, 22) if not wood else min(.022 * big, 3.5)
    out = []
    axis = np.array([0, 1., 0])
    if wood:                                                 # along the trunk: the direction the bark lies in
        q = p0[np.unique(t0)] - p0.mean(0)
        val, vec = np.linalg.eigh(q.T @ q)
        axis = vec[:, 2] if 'STAMM' in mesh.name else axis
    for v, (until, most, coarse) in enumerate(VERSIONS):
        longest = max(np.sqrt(area / most * 2.31) * 1.3, (4 if wood else 7) * coarse)
        while True:
            a = np.concatenate([uv0, np.repeat(of0[:, None, None], 3, 1)], 2)
            p, a, t = split(p0, a, t0, longest)
            if len(t) <= most or longest > 4 * size[2]: break
            longest *= 1.12
        n = normals(p, t) * sign
        if wood:
            h = bark(p, p0.mean(0), axis, seed)
        else:
            s = min(max(big * .33, 40), 170)
            h = .5 * chips(p, s, seed) + .3 * chips(p + 3 * noise(p, 20, seed)[:, None], s * .42, seed + 20) + .2 * noise(p, s * .3, seed + 40)
        h = np.clip(h, 0, 1)
        flat = np.clip((n[:, 1] - .45) / .35, 0, 1)          # someone can stand there
        d = h * (deep * (1 - flat) + min(deep, STAND) * flat)
        e, times = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
        d[e[times == 1]] = 0                                 # an open rim is in the ground or against something
        q = p + n * d[:, None]
        nn = normals(q, t) * sign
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
        for k in (k for k, l in enumerate(leaves) if l):     # what grows on it moves out with it
            lp, luv, lt, _ = welded([mesh.parts[k][1]])
            near = np.argmin(((lp[:, None] - p[None]) ** 2).sum(-1), 1) if len(lp) * len(p) < 4e7 else np.array([np.argmin(((x - p) ** 2).sum(-1)) for x in lp])
            put(k, lp + n[near] * (d[near] + .5)[:, None], n[near], luv, lt)
        out.append((until * max(1, size[2] / 600) if v < 3 else until, np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs))
    return out, 0
