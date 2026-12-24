"""Barrels and crates: staves, hoops, lids and battens where the game's pictures show them. Each barrel and box of a pile by itself."""
import numpy as np
import mrm, rock
from leafy import unit

BARREL, CRATE, CRATE_LID = 'NW_HARBOUR_BARREL_01', 'NW_HARBOUR_WOODCRATE_01', 'NW_HARBOUR_WOODCRATE_02'     # a model, two pictures
UNTIL = (700, 1800, 4500, 1e9)                               # cm, times the size
IN = .9                                                      # cm under the game's surface at most: light rays start 1 cm out

class Solid:
    """points, uv, corner numbers; the outside is where the corners go round to the left"""
    def __init__(self): self.p, self.uv, self.t, self.n = [], [], [], 0
    def grid(self, p, uv, flip=False):
        a, b = p.shape[:2]
        i = np.arange(a * b).reshape(a, b)
        q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
        self.add(p.reshape(-1, 3), uv.reshape(-1, 2), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), flip)
    def add(self, p, uv, t, flip=False):
        self.p.append(p); self.uv.append(uv); self.t.append((t[:, ::-1] if flip else t) + self.n); self.n += len(p)
    def corners(self):
        """n x 3 x (x y z u v), without the triangles that have no area"""
        p, uv, t = np.concatenate(self.p), np.concatenate(self.uv), np.concatenate(self.t)
        c = np.concatenate([p[t], uv[t]], 2)
        return c[np.linalg.norm(np.cross(c[:, 1, :3] - c[:, 0, :3], c[:, 2, :3] - c[:, 0, :3]), axis=1) > 1e-3]

def creased(c, angle):
    """normals per corner: round where neighbours differ by less than that, an edge elsewhere"""
    f = np.cross(c[:, 1, :3] - c[:, 0, :3], c[:, 2, :3] - c[:, 0, :3])
    u, own = unit(f), np.repeat(np.arange(len(c)), 3)
    _, at = np.unique(c[..., :3].reshape(-1, 3).round(2), axis=0, return_inverse=True)
    at = at.reshape(-1)
    order = np.argsort(at, kind='stable')
    start = np.searchsorted(at[order], np.arange(at.max() + 2))
    most = np.diff(start).max()
    n = np.zeros((len(own), 3))
    for k in range(most):                                    # with the k-th corner at the same place
        j = start[at] + k
        ok = np.flatnonzero(j < start[at + 1])
        o = own[order[j[ok]]]
        near = (u[own[ok]] * u[o]).sum(1) > np.cos(np.radians(angle))
        n[ok[near]] += f[o[near]]
    return unit(n).reshape(-1, 3, 3)

# ---- barrel: 40 cm wide in the middle, axis y, its two ends at -56 and 55
RING = np.array([[-55.9, 1.0], [-26.95, .74], [26.95, .22], [54.9, 0]])     # height, v of the picture
HOOPS = ((0, .078), (.233, .305), (.655, .735), (.93, 1))
ALONG, ACROSS = np.array([.9239, 0, -.3827]), np.array([.3827, 0, .9239])      # how the picture of the lid lies on it
def lid(p): return np.stack([.6 + p @ ALONG * .0125, .5 - p @ ACROSS * .0169], -1)

def barrel(v, seed):
    s = Solid()
    wide = lambda y: 41.2 - .003 * y * y if v < 3 else np.interp(y, RING[:, 0], [32, 40, 40, 32])      # just outside the game's eight sides; at last those
    height = lambda t: np.interp(t, RING[::-1, 1], RING[::-1, 0])
    n = (16, 24, 16, 8)[v]
    if v == 0:                                               # 16 staves with joints
        k = np.arange(17)
        seam = np.where(k % 4 == 1, k + .13, np.where(k % 4 == 3, k - .13, k)) / 16      # every second one is painted beside the middle
        a = (seam[:-1, None] + np.diff(seam)[:, None] * np.array([0, .07, .5, .93])).reshape(-1)
        joint = np.tile(np.array([1, 0, 0, 0.]), 16)
        lift = np.repeat(rock.hashed(np.c_[np.arange(16), np.zeros((16, 2))], seed)[:, 0] * .5, 4)
    else:
        a = np.arange(n) / n
        joint = lift = np.zeros(n)
    a = np.r_[a, 1]
    joint, lift = np.r_[joint, joint[:1]], np.r_[lift, lift[:1]]
    if v < 2:
        rows = []
        for k, (h0, h1) in enumerate(HOOPS):
            e = .003
            rows += ([] if k == 0 else [(h0 - e, 0)]) + [(h0, 1), (h1, 1)] + ([] if k == 3 else [(h1 + e, 0)])
            if k < 3:
                g = np.linspace(h1, HOOPS[k + 1][0], (5 if k == 1 else 3) if v == 0 else (4 if k == 1 else 2))[1:-1]
                rows += [(x, 0) for x in g]
    else: rows = [(x, 0) for x in ((0, .22, .48, .74, 1) if v == 2 else (0, .22, .74, 1))]
    t, hoop = np.array(rows).T
    y = height(t)
    r = wide(y)[:, None] + np.where(hoop[:, None] > 0, .75, lift - .75 * joint)
    ang = a * 2 * np.pi
    eight = np.cos(np.pi / 8) / np.cos(ang % (np.pi / 4) - np.pi / 8)      # the game's barrel and the picture of the lid are octagons
    if v < 3: r = np.maximum(r, np.interp(y, RING[:, 0], [32, 40, 40, 32])[:, None] * eight - IN)
    p = np.stack([r * np.cos(ang), np.repeat(y[:, None], len(a), 1), r * np.sin(ang)], -1)
    tri = abs((a * 8 + 1) % 2 - 1)                           # to and fro, two staves wide
    s.grid(p, np.stack([np.repeat(tri[None] * .2, len(t), 0), np.repeat(t[:, None], len(a), 1)], -1), flip=True)
    c, d = np.cos(ang), np.sin(ang)
    for end in (0, 1):
        y0, out = (RING[0, 0], -1) if end == 0 else (RING[3, 0], 1)
        top = r[-1] if end == 0 else r[0]
        if v < 3:
            inner, low = 29.3, y0 - out * IN
            rr = np.stack([top, np.full(len(a), 31.2), np.full(len(a), inner + .2), np.full(len(a), inner)])
            yy = np.array([y0, y0 + out * .5, y0 + out * .5, low])
            q = np.stack([rr * c, np.repeat(yy[:, None], len(a), 1), rr * d], -1)
            share = np.array([.985, .97, .93, .91])[:, None] * 31.95 * eight
            s.grid(q, lid(np.stack([share * c, 0 * share * c, share * d], -1)), flip=end == 0)
        else: inner, low = top[:-1], y0
        q = np.stack([inner * c[:-1], np.full(len(a) - 1, low), inner * d[:-1]], -1)
        q = np.r_[q, [[0, low, 0]]]
        k = np.arange(len(a) - 1)
        scale = 1 if v < 3 else eight[:-1].min()
        s.add(q, lid(q * [scale, 1, scale]), np.c_[k, np.full(len(k), len(k)), (k + 1) % len(k)], flip=end == 0)
        if v < 3:
            for z0, z1 in ((7.1, 14.5), (-16.5, -9.7)):      # two battens across the boards
                half = np.sqrt(28.6 ** 2 - max(abs(z0), abs(z1)) ** 2)
                A, B, X, Y = ACROSS, ALONG, (z0, z1), (-half, half)       # A x B points up
                if end == 0: A, B, X, Y = B, A, Y, X
                plank(s, np.array([0, low, 0]), A, B, np.array([0, out * 1., 0]), X, Y, 1.2, .3 if v == 0 else 0, lid)
    return s.corners()

def plank(s, o, a, b, up, along, across, high, edge, uv, under=False):
    """a board lying on a face: a x b points up; edge: broken off by that much, 0: sharp; under: its ends stand out over the face"""
    def ring(d, h): return np.array([o + a * x + b * y + up * h for x, y in ((along[0] + d, across[0] + d), (along[1] - d, across[0] + d), (along[1] - d, across[1] - d), (along[0] + d, across[1] - d))])
    R = [ring(0, 0), ring(0, high - edge)] + ([ring(edge, high)] if edge else [])
    for x, y in zip(R, R[1:]):
        g = np.stack([np.r_[x, x[:1]], np.r_[y, y[:1]]], 1)
        s.grid(g, uv(g), flip=False)
    q = R[-1]
    s.add(q, uv(q), np.array([[0, 1, 2], [0, 2, 3]]))
    if under: s.add(R[0], uv(R[0]), np.array([[0, 2, 1], [0, 3, 2]]))

# ---- crate
CHIP = 250                                                   # twice the area of a corner broken off, at most
BARS = ((.111, .209), (.779, .880))
def box(a, out):
    """axes, the ends along them, which triangles lie on which side (3 x 2 x n); None if it is no box. Corners broken off do not count."""
    big = np.linalg.norm(np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]), axis=1)
    ax = [unit(out[np.argmax(big)])]
    rest = big * (abs(out @ ax[0]) < .1)
    y = unit(out[np.argmax(rest)]); ax.append(unit(y - ax[0] * (y @ ax[0]))); ax.append(np.cross(*ax))
    ax = np.array(ax)
    q = a[..., :3].reshape(-1, 3) @ ax.T
    lo, hi = q.min(0), q.max(0)
    on = np.array([[(out @ ax[k] * way > .98) & (abs(a[..., :3] @ ax[k] - at[k]).max(1) < .6) for way, at in ((-1, lo), (1, hi))] for k in range(3)])
    return (ax, lo, hi, on) if (on.any((0, 1)) | (big < CHIP)).all() and on.any(2).sum() > 4 else None

def crate(a, tex, out, v, seed):
    """a: the triangles of one box, tex: which picture each has, out: its outside"""
    s = {CRATE: Solid(), CRATE_LID: Solid()}
    ax, lo, hi, sides = box(a, out)
    size = (hi - lo).mean() / 107
    e0, e1 = (sides.any(2).T * (IN if v < 3 else 0))         # in from each side that is there: some boxes have no underside
    for k in range(3):
        for end in (0, 1):
            n = ax[k] * (1 if end else -1)
            on = sides[k, end]
            if not on.any(): continue
            c = a[on].reshape(-1, 5)
            name = tex[on][0]
            M = np.linalg.lstsq(np.c_[c[:, :3] @ ax[(k + 1) % 3], c[:, :3] @ ax[(k + 2) % 3], np.ones(len(c))], c[:, 3:], rcond=None)[0]
            i, j = ax[(k + 1) % 3], ax[(k + 2) % 3]
            mn, mx = c[:, 3:].min(0), c[:, 3:].max(0)
            uv = lambda p, M=M, i=i, j=j: np.clip(np.stack([p @ i, p @ j, np.ones(p.shape[:-1])], -1) @ M, mn, mx)
            up = n[1] > .7
            base = (hi if end else lo)[k] * ax[k] - n * IN
            l0, h0, l1, h1 = lo[(k + 1) % 3], hi[(k + 1) % 3], lo[(k + 2) % 3], hi[(k + 2) % 3]
            x0, x1, z0, z1 = l0 + e0[(k + 1) % 3], h0 - e1[(k + 1) % 3], l1 + e0[(k + 2) % 3], h1 - e1[(k + 2) % 3]
            face = np.array([[ax[k] * (hi - e1 if end else lo + e0)[k] + i * x + j * z for z in (z0, z1)] for x in (x0, x1)])
            s[name].grid(face, uv(face), flip=not end)
            if v == 3: continue
            # where the bars of the picture are on this face: the picture's u or v runs along i or j
            K = np.linalg.inv(M[:2].T)                       # uv -> (i, j)
            o2 = -K @ M[2]
            swap = abs(M[0, 0]) < abs(M[1, 0])               # u runs along j
            jit = rock.hashed(np.array([[k, end, 0]]), seed)[0] - .5
            for bar in range(4 if name == CRATE else 2):
                upright = bar < 2                            # over the whole v, or the whole u
                b0, b1 = BARS[bar % 2]
                x = np.array([[b0, 0], [b1, 1]] if upright else [[0, b0], [1, b1]])
                P = x @ K.T + o2
                p0, p1 = P.min(0), P.max(0)
                p0, p1 = np.maximum(p0, [l0, l1]), np.minimum(p1, [h0, h1])
                if (p1 - p0 < 1).any(): continue
                long = 0 if (upright == swap) else 1         # along i or j
                short = .12 * k + .05                        # ends of two bars in one plane would flicker
                p0[long] += short; p1[long] -= short
                p0[1 - long] += .06 * k; p1[1 - long] -= .06 * k      # nor their sides
                h = IN + (.25 + .25 * (not upright) if up else (.8 + .3 * jit[bar % 3] + .45 * (not upright)) * min(1, size))
                A, B, X, Y = (i, j, (p0[0], p1[0]), (p0[1], p1[1]))
                if not end: A, B, X, Y = B, A, Y, X
                plank(s[name], base, A, B, n, X, Y, h, .35 * min(1, size * 1.3) if v < 2 else 0, uv, True)
    return {t: x.corners() for t, x in s.items() if x.n}

def kind(mesh):
    """what to make of it: per part a barrel's or a box's triangles; None: not made of these alone"""
    names, b = {t for t, _ in mesh.parts}, bits(mesh)
    if names == {CRATE, CRATE_LID}: return CRATE if all(len(g) <= 18 and box(*x) for g in b for x in [[y[g] for y in outside(mesh)]]) else None
    if len(names) > 1 or any(len(g) != 60 for g in b) or BARREL + '.MRM' not in mrm.catalog(): return None
    ref = mrm.Mesh(BARREL).parts[0][1]
    p = ref[..., :3].reshape(-1, 3)
    if len(ref) != 60 or abs(np.hypot(p[:, 0], p[:, 2]) - np.interp(p[:, 1], RING[:, 0], [32, 40, 40, 32])).max() > .3 or abs(p[:, 1].min() + 55.9) + abs(p[:, 1].max() - 54.9) > .3: return None
    if all(fitted(mesh.parts[0][1][g], ref)[2] < .5 for g in b): return BARREL

def outside(mesh):
    """all its triangles, and which way each looks"""
    a = np.concatenate([x for _, x in mesh.parts])
    f = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3])
    return a, unit(f * (1 if (f * np.concatenate(mesh.normals).sum(1)).sum() >= 0 else -1))

def bits(mesh):
    """triangle numbers, over all parts, of each connected piece"""
    a = np.concatenate([x for _, x in mesh.parts])
    p, back = np.unique(a[..., :3].reshape(-1, 3).round(1), axis=0, return_inverse=True)
    t = back.reshape(-1, 3)
    w = rock.pieces(t, len(p))[t[:, 0]]
    return [np.flatnonzero(w == k) for k in range(w.max() + 1)]

def marks(a):
    """the points of a barrel's 60 triangles that the picture tells apart: what it says there -> the point"""
    c = a.reshape(-1, 5)
    q, back = np.unique(c[:, :3].round(1), axis=0, return_inverse=True)
    out = {}
    for k in range(len(q)):
        uv = c[back.reshape(-1) == k][:, 3:]
        lid = uv[uv[:, 0] > .22]
        side = uv[(uv[:, 0] < .22) & ((uv[:, 1] < .01) | (uv[:, 1] > .99))]
        if len(lid) and len(side): out[tuple(lid[0].round(1)) + (side[0, 1] > .5,)] = q[k]
    return out

def fitted(a, ref):
    """rotation and scale, place, and by how much the worst point is off"""
    x, y = marks(ref), marks(a)
    both = sorted(set(x) & set(y))
    want, have = np.array([x[k] for k in both]), np.array([y[k] for k in both])
    if len(both) < 12: return np.eye(3), np.zeros(3), 99
    p, q = want - want.mean(0), have - have.mean(0)
    U, S, V = np.linalg.svd(p.T @ q)
    R = U @ V * (S.sum() / (p * p).sum())
    return R, have.mean(0) - want.mean(0) @ R, abs(p @ R - q).max() if np.linalg.det(R) > 0 else 99

def build(mesh):
    """as rock.build"""
    what, seed = kind(mesh), sum(map(ord, mesh.name))
    a = np.concatenate([x for _, x in mesh.parts])
    tex = np.concatenate([[t] * len(x) for t, x in mesh.parts])
    f = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3])
    sign = 1 if (f * np.concatenate(mesh.normals).sum(1)).sum() >= 0 else -1
    out = unit(f * sign)
    ref = mrm.Mesh(BARREL).parts[0][1]
    versions = []
    for v, until in enumerate(UNTIL):
        got = {t: [] for t, _ in mesh.parts}
        for j, g in enumerate(bits(mesh)):
            if what == BARREL:
                R, at, _ = fitted(a[g], ref)
                c = barrel(v, seed + j)
                c[..., :3] = c[..., :3] @ R + at
                got[mesh.parts[0][0]].append(c)
            else:
                for t, c in crate(a[g], tex[g], out[g], v, seed + j).items(): got[t].append(c)
        vs, ix, subs, base, first = [], [], [], 0, 0
        for k, (t, _) in enumerate(mesh.parts):
            c = np.concatenate(got[t])
            n = np.concatenate([creased(x, 50 if what == BARREL and v == 3 else 40) for x in got[t]])      # the last barrel has eight sides
            u, back = np.unique(np.concatenate([c[..., :3], n, c[..., 3:]], 2).reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
            i = back.reshape(-1, 3)
            if sign < 0: i = i[:, ::-1]
            vs.append(u); ix.append(i.reshape(-1) + base); subs.append((rock.GAME + k, first, i.size))
            base += len(u); first += i.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
