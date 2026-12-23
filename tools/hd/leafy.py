"""Builds detailed broad-leaved trees: the original's trunk made round, real branches, and leafy twigs where its leaf pictures are."""
import math
import numpy as np
import fir, mrm
from fir import UP, unit

# to (cm), at most so many triangles, sides of a branch, thinnest branch drawn, steps of a card
VERSIONS = [(1500, 44000, 6, 1.2, 3), (4000, 18000, 4, 4, 2), (10000, 8000, 3, 9, 1), (1e9, 2200, 3, 25, 1)]

def rounded(tris, steps):
    """each triangle in steps x steps, on a smooth surface through the corners (PN triangles); creases over 75 degrees stay"""
    P = tris[..., :3].astype(float)
    fn = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    fu = unit(fn)
    _, k = np.unique(np.round(P.reshape(-1, 3) * 5).astype(int), axis=0, return_inverse=True)
    k = k.reshape(-1, 3)
    around = [[] for _ in range(k.max() + 1)]
    for t in range(len(k)):
        for c in range(3): around[k[t, c]].append(t)
    N = np.zeros_like(P)
    for t in range(len(k)):
        for c in range(3):
            near = [s for s in around[k[t, c]] if fu[s] @ fu[t] > .26]
            N[t, c] = fn[near].sum(0) if near else fu[t]
    N = unit(N)
    n = steps
    w = np.array([(n - i - j, i, j) for i in range(n + 1) for j in range(n + 1 - i)]) / n
    at = {(i, j): q for q, (i, j) in enumerate((i, j) for i in range(n + 1) for j in range(n + 1 - i))}
    f = [(at[i, j], at[i + 1, j], at[i, j + 1]) for i in range(n) for j in range(n - i)] + [(at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]) for i in range(n - 1) for j in range(n - 1 - i)]
    pos = np.einsum('kc,tcd->tkd', w, P)
    move, mid = np.zeros_like(pos), 0
    for a, b in ((0, 1), (1, 2), (2, 0)):
        e = P[:, b] - P[:, a]
        ca = N[:, a] * (-(e * N[:, a]).sum(1) / 3)[:, None]
        cb = N[:, b] * ((e * N[:, b]).sum(1) / 3)[:, None]
        most = np.linalg.norm(e, axis=1)[:, None] * .2
        ca, cb = [c * np.minimum(1, most / np.maximum(np.linalg.norm(c, axis=1, keepdims=True), 1e-6)) for c in (ca, cb)]
        u, v = w[:, a][None, :, None], w[:, b][None, :, None]
        move += 3 * u * v * (u * ca[:, None] + v * cb[:, None])
        mid = mid + ca + cb
    move += 1.5 * (w[:, 0] * w[:, 1] * w[:, 2])[None, :, None] * mid[:, None]
    nrm = unit(np.einsum('kc,tcd->tkd', w, N))
    uv = np.einsum('kc,tcd->tkd', w, tris[..., 3:].astype(float))
    m = len(w)
    i = (np.array(f)[None] + np.arange(len(P))[:, None, None] * m).reshape(-1, 3)
    return (pos + move).reshape(-1, 3), nrm.reshape(-1, 3), uv.reshape(-1, 2), i

def leaf_points(leaves, count, rng):
    """places spread evenly over what the leaf pictures show"""
    pics = {t: mrm.texture(t)[..., 3] >= 128 for t, _ in leaves}
    tri, pic = np.concatenate([a for _, a in leaves]), [t for t, a in leaves for _ in range(len(a))]
    area = np.linalg.norm(np.cross(tri[:, 1, :3] - tri[:, 0, :3], tri[:, 2, :3] - tri[:, 0, :3]), axis=1)
    got = []
    while sum(map(len, got)) < count:
        t = rng.choice(len(tri), count * 3, p=area / area.sum())
        r = rng.random((len(t), 2))
        r = np.where(r.sum(1, keepdims=True) > 1, 1 - r, r)
        q = tri[t, 0] + (tri[t, 1] - tri[t, 0]) * r[:, :1] + (tri[t, 2] - tri[t, 0]) * r[:, 1:]
        ok = np.zeros(len(t), bool)
        names = np.array(pic)[t]
        for n, a in pics.items():
            s = names == n
            ok[s] = a[(q[s, 4] % 1 * a.shape[0]).astype(int) % a.shape[0], (q[s, 3] % 1 * a.shape[1]).astype(int) % a.shape[1]]
        got.append(q[ok, :3])
    return np.concatenate(got)[:count]

def spread(p, n, rng):
    """n of the points, far from each other"""
    c = [int(rng.integers(len(p)))]
    d = np.linalg.norm(p - p[c[0]], axis=1)
    while len(c) < n:
        c.append(int(np.argmax(d)))
        d = np.minimum(d, np.linalg.norm(p - p[c[-1]], axis=1))
    return p[c]

def branches(stem, ends, rng):
    """a tree of lines from the stem's points to all the ends: [(points, how many ends hang on each)]"""
    pos, parent, length = [*stem], [-1] * len(stem), [0.0] * len(stem)
    top = stem[:, 1].max()
    left = list(range(len(ends)))
    best = np.full(len(ends), np.inf)
    who = np.zeros(len(ends), int)
    def offer(i):
        d = ends - pos[i]
        l = np.linalg.norm(d, axis=1)
        cost = l + .35 * length[i] + 1.2 * np.maximum(0, -d[:, 1]) * (l > 1)      # rather upwards and outwards than back down
        better = cost < best
        best[better], who[better] = cost[better], i
    for i in range(len(stem)): offer(i)
    while left:
        j = min(left, key=lambda e: best[e])
        left.remove(j)
        a, b = pos[who[j]], ends[j]
        l, last = np.linalg.norm(b - a), who[j]
        steps = max(1, int(l / 160))
        back = pos[last] - pos[parent[last]] if parent[last] >= 0 else (b - a) * [1, .1, 1] + UP * l * .5
        ctl = a + unit(back) * l * .4                        # it leaves in the direction its bearer has
        for s in range(1, steps + 1):
            t = s / steps
            q = a * (1 - t) ** 2 + ctl * 2 * t * (1 - t) + b * t * t + (rng.normal(0, .035 * l, 3) if s < steps else 0)
            pos.append(q); parent.append(last); length.append(length[last] + l / steps)
            last = len(pos) - 1
            offer(last)
    load = np.zeros(len(pos))
    kids = [[] for _ in pos]
    for i in range(len(pos) - 1, len(stem) - 1, -1):
        load[i] += 0 if kids[i] else 1
        load[parent[i]] += load[i]
        kids[parent[i]].append(i)
    out = []
    todo = [(i, k) for i in range(len(stem)) for k in kids[i]]
    while todo:
        a, i = todo.pop()
        line, w = [pos[a]], [load[i]]
        while True:
            line.append(pos[i]); w.append(load[i])
            if not kids[i]: break
            main = max(kids[i], key=lambda q: load[q])
            todo += [(i, q) for q in kids[i] if q != main]
            i = main
        out.append((np.array(line), np.array(w)))
    return out

class Crown:
    """what fir.spray asks of a tree"""
    def __init__(self, centre): self.c = centre
    def under(self, p): return -1e9
    def axis(self, y): return self.c

def shown(mesh):
    """places spread evenly over what the original's leaf pictures show"""
    return leaf_points([(t, a) for t, a in mesh.parts if 'BARK' not in t], 24000, np.random.default_rng(5))

def build(mesh, tips, twig, branch):
    """tips: number of branch ends; twig: length in cm; branch: how thick one is that bears a single end. As fir.build"""
    bark = np.concatenate([a for t, a in mesh.parts if 'BARK' in t])
    rng = np.random.default_rng(6)
    cloud = shown(mesh)
    p = bark[..., :3].reshape(-1, 3)
    high = p[:, 1] > np.percentile(p[:, 1], 35)
    stem = np.unique(np.round(p[high]), axis=0)              # branches start on the wood there is
    ends = spread(cloud, tips, rng)
    wood = branches(stem, ends, rng)
    # where a leaf grows: outwards from the branch next to it
    line = np.concatenate([np.linspace(a, b, 4) for l, _ in wood for a, b in zip(l, l[1:])])
    out, middle = [], (cloud.min(0) + cloud.max(0)) / 2
    for v, (until, most, sides, thin, steps) in enumerate(VERSIONS):
        o = fir.Out()
        q, n, uv, i = rounded(bark, (4, 2, 1, 1)[v])
        o.put(0, q, n, uv, i)
        for l, w in wood:
            r = branch * w ** .55
            r = np.r_[r[:-1], r[-1] * .4]
            if r[0] < thin: continue
            keep = np.arange(len(l)) if v < 2 else np.unique(np.linspace(0, len(l) - 1, max(2, len(l) // 3)).astype(int))
            fir.tube(o, l[keep], r[keep], sides, 220, max(1, round(r[0] / 12)))
        each = {3: 8, 2: 4, 1: 2}[steps]
        count = (most - o.triangles()) // each
        full = (VERSIONS[0][1] * .85) / 8
        size = twig * (full / count) ** .52
        r2 = np.random.default_rng(9)
        at = cloud[r2.permutation(len(cloud))[:count]]
        for b in at:
            d = line - b
            near = line[np.argmin((d * d).sum(1))]
            c = near * .6 + (middle - UP * 300) * .4
            dirn = unit(unit(b - near) * .8 + unit(b - middle) * .7 + UP * .25 + r2.normal(0, .45, 3))
            side = unit(np.cross(dirn, r2.normal(0, 1, 3)))
            L = size * r2.uniform(.75, 1.2)
            fir.spray(o, Crown(c), b - dirn * L * .5, dirn, side, L, r2.uniform(.1, .35), r2.integers(4), r2.random() < .5, steps)
            low = o.p[1][-1][:, 1].min() - cloud[:, 1].min()
            if low < 0: o.p[1][-1][:, 1] += r2.uniform(0, 90) - low      # people walk below; no two at one height
        vs, ix, subs, base, first = [], [], [], 0, 0
        for m in (0, 1):
            P, I = np.concatenate(o.p[m]), np.concatenate(o.i[m]).ravel()
            vs.append(np.c_[P, unit(np.concatenate(o.n[m])), np.concatenate(o.u[m])])
            ix.append(I + base); subs.append((m, first, len(I)))
            base += len(P); first += len(I)
        out.append((until, np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs))
    return out, 1
