"""Builds detailed firs in the place, height and outline of the game's simple ones."""
import math
import numpy as np

UP = np.array([0, 1.0, 0])
# to (cm), at most so many triangles: one tree, a grove
VERSIONS = [(1200, 40000, 90000), (3500, 15000, 48000), (9000, 6500, 22000), (1e9, 1800, 9000)]

def unit(a): return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-9)

class Tree:
    """what a tree of the original looks like: trunk (foot, top, radius), crown (bottom, top, largest radius per height)"""
    def __init__(self, bark, needles, dead, alpha=None):
        p = bark[..., :3].reshape(-1, 3)
        self.bottom, self.top = p[:, 1].min(), max(p[:, 1].max(), needles[..., 1].max())
        low = p[p[:, 1] < self.bottom + 0.1 * (self.top - self.bottom)]
        high = p[p[:, 1] > p[:, 1].max() - 5]
        self.foot, self.lean = low[:, [0, 2]].mean(0), high[:, [0, 2]].mean(0)
        self.thick = np.hypot(*(low[:, [0, 2]] - self.foot).T).max() * 0.72      # three-sided originals: their corners stick out
        self.crown = needles[..., 1].min()
        w = np.array([(i, j, 60 - i - j) for i in range(61) for j in range(61 - i)]) / 60.0
        q = np.einsum('kc,tcd->tkd', w, needles.astype(float)).reshape(-1, 5)
        if alpha is not None:                                # the outline is where needles are painted, not where the sheets end
            h, k = alpha.shape
            seen = q[alpha[np.floor(q[:, 4] % 1 * h).astype(int) % h, np.floor(q[:, 3] % 1 * k).astype(int) % k] >= 128]
            if len(seen) > 200: q = seen; self.crown = np.percentile(q[:, 1], .3)
        r = np.hypot(q[:, 0] - self.axis(q[:, 1])[:, 0], q[:, 2] - self.axis(q[:, 1])[:, 2])
        n = 9
        e = np.linspace(self.crown, self.top, n + 1)
        self.ys = (e[1:] + e[:-1]) / 2
        r = np.array([np.percentile(r[k], 99) if (k := (q[:, 1] >= a) & (q[:, 1] <= b)).any() else 0 for a, b in zip(e, e[1:])])
        r = np.where(r < 0.25 * np.maximum(np.r_[0, r[:-1]], np.r_[r[1:], 0]), 0, r)
        good = r > 0
        r = np.interp(self.ys, self.ys[good], r[good])                           # gaps between the painted cones
        r = np.convolve(np.r_[r[0], r, r[-1]], [.2, .6, .2], 'valid')
        self.ys, self.rs = np.r_[self.ys, self.top], np.r_[np.minimum(r * 1.0, np.maximum(40, (self.top - self.ys) * 1.25)), 12]   # to a point
        self.full, self.low = 1.0, 0.0                       # larger with distance, where single needles are lost between the pixels
        self.dead = dead[..., 1].min() if len(dead) else None
        self.dead_r = np.hypot(dead[..., 0] - self.foot[0], dead[..., 2] - self.foot[1]).max() if len(dead) else 0

    def axis(self, y):
        t = (np.asarray(y, float) - self.bottom) / (self.top - self.bottom)
        c = self.foot + np.multiply.outer(t, self.lean - self.foot)
        return np.stack([c[..., 0], np.asarray(y, float), c[..., 1]], -1)
    def radius(self, y): return np.interp(y, self.ys, self.rs) * self.full
    def under(self, p):
        """how low the crown hangs in the direction of p: people walk below, and it is not cut off at one height"""
        a = self.axis(p[..., 1])
        t = np.arctan2(p[..., 2] - a[..., 2], p[..., 0] - a[..., 0])
        return self.crown - self.low + min(50, .05 * (self.top - self.crown)) * (.5 + .3 * np.sin(3 * t + self.foot[0]) + .2 * np.sin(7 * t + self.foot[1]))
    def within(self, p):
        """what sticks out of the original's outline is pulled in, all but a little"""
        p = p.copy()
        p[:, 1] = np.where(p[:, 1] > self.top, self.top + (p[:, 1] - self.top) * .15, p[:, 1])
        low = self.crown - self.low
        p[:, 1] = np.where(p[:, 1] < low, low - 18 * np.tanh((low - p[:, 1]) / 90), p[:, 1])
        a = self.axis(p[:, 1])
        d = p - a
        r, R = np.hypot(d[:, 0], d[:, 2]), self.radius(p[:, 1])
        k = np.where(r > R, (R + (r - R) * .2) / np.maximum(r, 1), 1)[:, None]
        return a + d * [1, 0, 1] * k

def components(t):
    """triangles that share a corner"""
    p = np.round(t[..., :3].reshape(-1, 3)).astype(int)
    _, k = np.unique(p, axis=0, return_inverse=True)
    k = k.reshape(-1, 3)
    lab = np.arange(k.max() + 1)
    while True:
        m = lab[k].min(1)
        new = lab.copy()
        for c in range(3): np.minimum.at(new, k[:, c], m)
        if (new == lab).all(): return [t[lab[k[:, 0]] == v] for v in np.unique(lab[k[:, 0]])]
        lab = new

def painted(mesh, word):
    """how solid the picture of those sheets is; None if it cannot be read"""
    import mrm
    try: return next(mrm.texture(t)[..., 3] for t, _ in mesh.parts if word in t)
    except Exception: return None

def trees_of(mesh):
    alpha = painted(mesh, 'NEEDLE_03')
    none = np.zeros((0, 3, 5))
    def part(word): return np.concatenate([a for t, a in mesh.parts if word in t] or [none])
    bark, green, dead = part('BARK'), part('NEEDLE_03'), part('NEEDLE_02')
    trunks = [b for b in components(bark) if np.ptp(b[..., 1]) > 0.5 * np.ptp(bark[..., 1])]
    def near(t):
        if not len(t): return np.zeros(0, int)
        d = []
        for b in trunks:
            p = b[..., :3].reshape(-1, 3)
            d.append(np.hypot(t[..., 0].mean(1) - p[:, 0].mean(), t[..., 2].mean(1) - p[:, 2].mean()))
        return np.argmin(d, 0)
    g, d = near(green), near(dead)
    return [Tree(b, green[g == k], dead[d == k], alpha) for k, b in enumerate(trunks) if (g == k).sum() >= 4]

class Out:
    """parts: 0 trunk, 1 twigs, 2 branches (they fade with their twigs right in front of the camera, a trunk does not)"""
    def __init__(self): self.p, self.n, self.u, self.i, self.count = *([[], [], []] for _ in range(4)), [0, 0, 0]
    def put(self, m, p, n, uv, i):
        self.p[m].append(p); self.n[m].append(n); self.u[m].append(uv); self.i[m].append(np.asarray(i) + self.count[m]); self.count[m] += len(p)
    def triangles(self): return sum(len(i) for m in self.i for i in m)
    def joined(self):
        """vertices, indices, [(part, first index, how many)]: the twigs last"""
        vs, ix, subs, base, first = [], [], [], 0, 0
        for m in (0, 2, 1):
            if not self.p[m]: continue
            p, i = np.concatenate(self.p[m]), np.concatenate(self.i[m]).ravel()
            vs.append(np.c_[p, unit(np.concatenate(self.n[m])), np.concatenate(self.u[m])])
            ix.append(i + base); subs.append((m, first, len(i)))
            base += len(p); first += len(i)
        return np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs

def tube(o, c, r, k, vscale, wrap, lobes=1.0, part=2):
    """a round stem along the points c with the radii r"""
    d = unit(np.gradient(c, axis=0))
    s = unit(np.cross(d, np.array([1.0, 0, 0]) if abs(d[0][1]) > .7 else UP))
    t = np.cross(d, s)
    a = np.linspace(0, 2 * math.pi, k + 1)
    q = np.cos(a)[None, :, None] * s[:, None] + np.sin(a)[None, :, None] * t[:, None]
    p = c[:, None] + q * (r[:, None] * lobes * np.ones((1, k + 1)))[..., None]
    l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))]
    uv = np.stack(np.broadcast_arrays(a[None] / (2 * math.pi) * wrap, l[:, None] / vscale), -1)
    n, m = len(c), k + 1
    g = [f for i in range(n - 1) for j in range(k) for f in ((i * m + j, i * m + j + 1, i * m + m + j), (i * m + j + 1, i * m + m + j + 1, i * m + m + j))]
    o.put(part, p.reshape(-1, 3), q.reshape(-1, 3), uv.reshape(-1, 2), g)

def spray(o, tree, b, d, side, L, droop, var, flip, k, broad=1.0):
    """a twig card: two halves folded along the stem, bent downwards in k - 1 steps"""
    w, t = L * 0.5 * broad, np.linspace(0, 1, max(k, 2))
    nrm = unit(np.cross(side, d))
    nrm = nrm if nrm[1] > 0 else -nrm
    flat, k = k == 1, max(k, 2)                             # flat: a single quad
    c = b + np.outer(t * L, d) - np.outer(droop * L * t * t, UP)
    fold = 0.16 * w
    v = np.stack([c - side * w / 2 - nrm * fold, c + nrm * fold * .4, c + side * w / 2 - nrm * fold], 1)
    need = tree.under(c[-1]) - 10 + 70 * (abs(b[0] * .37 + b[2] * .73) % 1)
    v[..., 1] += (np.maximum(0, need - v[-1, :, 1].min()) * t)[:, None]      # its tip bends up, each to its own height
    uu = np.array([0.004, 0.125, 0.246])
    uv = np.stack(np.broadcast_arrays(((uu[::-1] if flip else uu) + 0.25 * var)[None], (1 - t * 0.965 - 0.005)[:, None]), -1)
    q = [f for i in range(k - 1) for j in range(2) for f in ((i * 3 + j, i * 3 + 3 + j, i * 3 + j + 1), (i * 3 + j + 1, i * 3 + 3 + j, i * 3 + 4 + j))]
    if flat: v, uv, q = v[:, ::2], uv[:, ::2], [(0, 2, 1), (1, 2, 3)]
    puff = unit(v - tree.axis(v[..., 1].mean()) + UP * 60)   # as if the light met a full crown, not single cards
    o.put(1, v.reshape(-1, 3), unit(nrm * .55 + puff * .6).reshape(-1, 3), uv.reshape(-1, 2), q)

def grow(o, tree, version, big, seed):
    """big: how much larger, and in proportion fewer, the twigs are than in the nearest version"""
    rng = np.random.default_rng(seed)
    fine = version == 0
    H, high = tree.top, tree.top - tree.crown
    y = np.r_[tree.bottom, [v for v in (-60, -25, 5, 25, 55, 100) if tree.bottom + 5 < v < H * .5 and version < 2], np.linspace(max(170, tree.bottom + 60), H - 25, (12, 8, 4, 3)[version])]
    sides = (16, 9, 5, 3)[version]
    a = np.linspace(0, 2 * math.pi, sides + 1)
    flare = np.exp(-np.maximum(y - 5, 0) / 28 - np.maximum(5 - y, 0) / 150)[:, None]   # roots spread at the ground
    flare = flare * (version < 2)
    lobes = 1 + flare * (0.12 + 0.3 * np.maximum(0, np.cos(a * 5 + 0.7)) + 0.08 * np.cos(a * 2 + 2))      # no wider than the original: things lean on it
    tube(o, tree.axis(y), tree.thick * (1 - np.clip(y, 0, H) / H) ** 0.85 + 1.2, sides, 150, max(1, round(tree.thick / 13)), lobes, 0)
    if version < 2 and tree.dead is not None:                # what is left of dry branches under the crown: broken stubs, no whips without needles
        for i in range(int((tree.crown + 60 - tree.dead) / (13 if fine else 26)) + 4):
            y0 = tree.dead + (tree.crown + 60 - tree.dead) * rng.random()
            az, L = rng.random() * 2 * math.pi, tree.thick * (1 - y0 / H) ** .85 + 8 + 34 * rng.random() ** 2
            s = np.linspace(0, 1, 3)
            out = np.array([math.cos(az), 0, math.sin(az)])
            c = tree.axis(y0) + np.outer(s * L, out) + np.outer(L * (rng.uniform(-.1, .15) * s - .25 * s ** 2), UP) + np.outer(rng.normal(0, .12) * L * s ** 2, np.cross(UP, out))
            tube(o, c, (1 + L * .02) * (1 - .55 * s), 3, 60, 1)
    size_of = lambda L: np.clip(L * .40, 40, 140) * big
    step, levels = big ** .6, 0
    yy, ph = tree.crown + 0.03 * high, 0.0
    while yy < H - 25:
        R, f = tree.radius(yy), (yy - tree.crown) / high
        k = max(3, int(round((9 - 4 * f) / big ** .35)))
        ph += 2.4
        for j in range(k):
            az = ph + 2 * math.pi * j / k + rng.normal(0, .16)
            y0 = yy + rng.uniform(-8, 8) * step
            L = R * rng.uniform(.8, 1.02) * (1.0 if rng.random() > .12 else .7)
            L = max(L - (.42, .42, .36, .36)[version] * min(size_of(L), L), L * .45)     # the twigs at its tip reach the rest
            out, s = np.array([math.cos(az), 0, math.sin(az)]), np.linspace(0, 1, 6 if fine else 4)
            rise = 0.02 + 0.8 * f ** 2 + rng.normal(0, .05)
            sag, tip = 0.62 * (1 - f) + 0.08, 0.24 * (1 - f)
            side0 = np.array([-out[2], 0, out[0]])
            def curve(s): return tree.axis(y0) + np.outer(s * L, out) + np.outer(L * (rise * s - sag * s ** 1.6 + tip * s ** 4), UP) + np.outer(bend * L * s ** 2, side0)
            bend = rng.normal(0, .13)
            c = curve(s)
            low = tree.under(c) + rng.uniform(10, 70)
            c[:, 1] = np.where(c[:, 1] < low, low - 25 * np.tanh((low - c[:, 1]) / 60), c[:, 1])
            if version < 2: tube(o, c, (0.8 + L * .0068) * (1 - .9 * s), 4 if fine else 3, 60, 1)
            at = lambda t: np.array([np.interp(t, s, c[:, q]) for q in range(3)])
            size = size_of(L)
            cards = (3, 3, 2, 1)[version]
            n = max(2 if version < 3 else 1, int(L * .95 / (size * .215)))
            for i in range(n):
                t = .16 + .8 * (i + rng.uniform(-.2, .2)) / n if L > 130 else .04 + .85 * i / n
                t = min(max(t, .02), .97)
                d0 = unit(at(min(t + .05, 1)) - at(max(t - .05, 0)))
                sg, an = (1 if i % 2 else -1), math.radians(rng.uniform(42, 62) - 22 * t)
                d = unit(d0 * math.cos(an) + side0 * sg * math.sin(an) + UP * rng.uniform(-.5, .02))
                sd, roll = unit(np.cross(UP, d)), sg * math.radians(rng.uniform(22, 58))
                sd = unit(sd * math.cos(roll) + np.cross(d, sd) * math.sin(roll))
                spray(o, tree, at(t), d, sd, min(size, L * 1.1) * rng.uniform(.8, 1.15) * (1.1 - .36 * t), rng.uniform(.12, .34) * (1.2 - f), rng.integers(4), rng.random() < .5, cards)
            n = int(L * .8 / (size * .42))
            for i in range(n):                                # twigs hanging from the branch, as spruces have
                t = .2 + .76 * (i + rng.random()) / n
                d = unit(-UP + out * rng.uniform(.25, .95) + side0 * rng.uniform(-.45, .45))
                az2 = rng.uniform(-1.2, 1.2)
                sd = unit(np.cross(d, side0 * math.sin(az2) + out * math.cos(az2) + UP * .01))
                spray(o, tree, at(t), d, sd, size * rng.uniform(.5, .78) * (1.1 - .45 * t), -.12, rng.integers(4), rng.random() < .5, cards)
            if version < 3 or f > .5: spray(o, tree, c[-2] * .35 + c[-1] * .65, unit(c[-1] - c[-2]), side0, min(size, L) * .8, .06, rng.integers(4), False, cards)
        yy += (50 - 20 * f) * step
    ph, gap = 0.0, max((38, 46, 60, 85)[version], high / (26, 22, 18, 13)[version])    # inside, layer upon layer of wide boughs: no sky between the branches, as in the original's cones
    for yy in np.arange(tree.crown + .1 * high, H - 40, gap):
        R, f = tree.radius(yy), (yy - tree.crown) / high
        n = (8, 7, 6, 5)[version]; ph += 1.9
        for j in range(n):
            az = ph + 2 * math.pi * j / n + rng.normal(0, .12); out = np.array([math.cos(az), 0, math.sin(az)]); side = np.array([-out[2], 0, out[0]]); L = R * rng.uniform(.8, .97) * 1.05
            spray(o, tree, tree.axis(yy + rng.uniform(-10, 10) + .16 * L), unit(out - UP * rng.uniform(.18, .34)), side, L, .22 * (1 - f), rng.integers(4), rng.random() < .5, (3, 3, 2, 1)[version], 1.5)
    for q in range(3 if version < 3 else 2):                  # the leader
        az = q * math.pi / (3 if version < 3 else 2)
        spray(o, tree, tree.axis(H - 75), UP, np.array([math.cos(az), 0, math.sin(az)]), 82, 0, q, False, (3, 3, 2, 1)[version])

def build(mesh):
    """[(until, vertices as n x 8 (place, normal, uv), indices, [(texture, first, count)])], number of trees"""
    trees, out = trees_of(mesh), []
    for v, (until, one, grove) in enumerate(VERSIONS):
        most, big = one if len(trees) == 1 else grove, (1, 1.35, 1.8, 2.8)[v]
        fuller = v > 0                                      # slim crowns: smaller twigs until the triangles are used
        for _ in range(40):
            o = Out()
            for k, t in enumerate(trees):
                n = len(o.p[1]); t.full, t.low = (1.12, 1.16, 1.22, 1.28)[v] * (1.04 if t.crown > .4 * t.top else 1), ((.04, .05, .055, .06)[v] * (t.top - t.crown) if t.crown > .4 * t.top else 0)
                grow(o, t, v, big, 21 + 7 * k)
                for i in range(n, len(o.p[1])): o.p[1][i] = t.within(o.p[1][i])
            if o.triangles() > most:
                fuller = False
                big *= min(1.3, max(1.02, (o.triangles() / most) ** 0.45))
            elif fuller and o.triangles() < .6 * most and big > 1.25: big = max(1.25, big * max(.7, (o.triangles() / most / .8) ** .5))
            else: break
        out.append((until, *o.joined()))
    return out, len(trees)
