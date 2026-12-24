"""Runes, scrolls and books: the game's are boxes of 12 to 20 triangles. New shapes of the same size in the game's own pictures."""
import numpy as np
import mrm, rock
from leafy import unit

SCROLL, RUNE, BOOK = 'scroll', 'rune', 'book'
UNTIL = (250, 600, 1500, 1e9)                                # cm

def kind(mesh):
    """which of the three a model is, by its shape; None: another one"""
    if len(mesh.parts) != 1: return None
    p = mesh.parts[0][1][..., :3]
    size = np.ptp(p.reshape(-1, 3), axis=0).round()
    if len(p) == 12 and tuple(size) == (46, 5, 55): return SCROLL
    if len(p) == 20 and tuple(size) == (27, 9, 27): return RUNE
    if len(p) == 20 and mesh.name.startswith('ITWR_BOOK') and size[2] == 32: return BOOK

def outward(mesh):
    """1 or -1: which way the game's corners go round; the outside of each triangle"""
    a, n = mesh.parts[0][1], mesh.normals[0].sum(1)
    f = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3])
    s = 1 if (f * n).sum() >= 0 else -1
    return s, unit(f * s)

def picture(tris, cu, cv):
    """uv at (p, q): the flat map that the corners of these triangles lie on; cu, cv: which coordinates p and q are"""
    c = tris.reshape(-1, 5)
    m = np.linalg.lstsq(np.c_[c[:, cu], c[:, cv], np.ones(len(c))], c[:, 3:], rcond=None)[0]
    lo, hi = c[:, 3:].min(0), c[:, 3:].max(0)
    return lambda p, q: np.clip(np.stack([p, q, np.ones_like(p)], -1) @ m, lo, hi)

class Shape:
    """grids of points with uv, put together; closed where they meet"""
    def __init__(self): self.p, self.uv, self.t, self.n = [], [], [], 0
    def grid(self, p, uv, flip=False):
        a, b = p.shape[:2]
        i = np.arange(a * b).reshape(a, b)
        q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
        t = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])
        self.p.append(p.reshape(-1, 3)); self.uv.append(uv.reshape(-1, 2)); self.t.append((t[:, ::-1] if flip else t) + self.n)
        self.n += a * b
    def done(self): return np.concatenate(self.p), np.concatenate(self.uv), np.concatenate(self.t)

def melted(p, tris, radius):
    """the points, corners and edges rounded off to about that radius"""
    q, back = np.unique(p.round(2), axis=0, return_inverse=True)
    back = back.reshape(-1)
    t = back[tris]
    area = np.zeros(len(q))
    f = np.linalg.norm(np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]]), axis=1)
    for k in range(3): np.add.at(area, t[:, k], f)
    out = np.empty_like(q)
    for i in range(0, len(q), 500):
        d = ((q[i:i + 500, None] - q[None]) ** 2).sum(-1)
        w = np.exp(-d / (radius * radius) * 2) * (area + 1e-6)
        out[i:i + 500] = w @ q / w.sum(1)[:, None]
    return out[back]

def shaded(p, tris, sign):
    """normals: smooth across points at one place"""
    q, back = np.unique(p.round(2), axis=0, return_inverse=True)
    back = back.reshape(-1)
    n = np.zeros_like(q)
    f = np.cross(p[tris[:, 1]] - p[tris[:, 0]], p[tris[:, 2]] - p[tris[:, 0]]) * sign
    for k in range(3): np.add.at(n, back[tris[:, k]], f)
    return unit(n + 1e-9)[back]

def steps(lo, hi, n, edge):
    """from lo to hi, closer together at both ends"""
    m = np.linspace(lo, hi, max(n, 2))
    if n < 4: return m
    return np.unique(np.r_[m, lo + np.array([.3, .8]) * edge, hi - np.array([.3, .8]) * edge])

def rune(mesh, v):
    """a worn tablet, its sign cut into the stone"""
    tex, a = mesh.parts[0]
    sign, out = outward(mesh)
    top = out[:, 1] > .9
    p0, uv0, t0, _ = rock.welded([a])
    seed, high = sum(map(ord, mesh.name)), p0[:, 1].max() - .01                 # finer where the sign is
    p, uv, t = rock.split(p0, uv0, t0, (.95, 1.9, 3.5, 30)[v], (lambda a, b: np.where((a[:, 1] > high) & (b[:, 1] > high), .5, 1)) if v == 0 else None)
    n = rock.normals(p, t) * sign
    if v < 3:
        q = melted(p, t, 1.6)
        n = rock.normals(q, t) * sign
        side = 1 - np.clip((abs(n[:, 1]) - .6) / .3, 0, 1)
        d = -.45 * side * rock.chips(p, 4.5, seed) - .10 * (rock.noise(p, 2.5, seed + 3) - .5)
        if v < 2:
            img = mrm.texture(tex)[..., :3].mean(-1)
            face = np.unique(t[(p[t][..., 1] > p0[:, 1].max() - .01).all(1)])
            at = np.zeros((len(p), 2)); at[t.reshape(-1)] = uv.reshape(-1, 2)
            hgt, wid = img.shape
            def lum(s):
                x = np.clip(s[:, 0] * wid - .5, 0, wid - 1.001); y = np.clip(s[:, 1] % 1.0001 * hgt - .5, 0, hgt - 1.001)
                i, j = x.astype(int), y.astype(int); fx, fy = x - i, y - j
                return (img[j, i] * (1 - fx) + img[j, i + 1] * fx) * (1 - fy) + (img[j + 1, i] * (1 - fx) + img[j + 1, i + 1] * fx) * fy
            l = lum(at[face])
            inside = np.clip((8.2 - abs(p[face][:, [0, 2]]).max(1)) / .8, 0, 1)
            d[face] -= .4 * inside * np.clip((abs(l - np.median(l)) - 25) / 60, 0, 1)
        p = q + n * d[:, None]
    P, U = p[t].reshape(-1, 3), uv.reshape(-1, 2)
    T = np.arange(len(P)).reshape(-1, 3)
    return P, U, T, sign

def scroll(mesh, v):
    """parchment: curling, rolled up at both ends, its edges uneven"""
    a = mesh.parts[0][1]
    sign, out = outward(mesh)
    seed = sum(map(ord, mesh.name))
    c = a.reshape(-1, 5)
    x0, x1 = c[:, 0].min(), c[:, 0].max()
    line = np.unique(c[:, [2, 1]].round(1), axis=0)          # z, y of the game's bent sheet
    def bent(z):
        k = np.linspace(-6, 6, 7)
        return np.mean([np.interp(z + o, line[:, 0], line[:, 1]) for o in k], 0)
    lo, hi = line[0, 0], line[-1, 0]
    turn, r0 = (1.35, 1.9)
    flat = np.linspace(lo + 1.5, hi - 1.5, (30, 12, 6, 4)[v])
    ang = np.linspace(0, turn * 2 * np.pi, (26, 14, 8, 5)[v])[1:]
    rad = r0 - .55 * ang / ang[-1]
    arc = np.cumsum(np.diff(np.r_[0, ang]) * rad)
    def roll(z, way):                                        # upwards and back over the sheet
        y = bent(np.array([z]))[0]
        return np.c_[z + way * np.sin(ang) * rad, y + r0 - np.cos(ang) * rad]
    zy = np.concatenate([roll(flat[0], -1)[::-1], np.c_[flat, bent(flat)], roll(flat[-1], 1)])
    zp = np.r_[(flat[0] + arc * .8)[::-1], flat, flat[-1] - arc * .8]      # where in the picture: the sheet's end once more
    x = np.linspace(-1, 1, (15, 7, 4, 2)[v])
    along = np.zeros((len(zy), 3)); along[:, 1] = np.arange(len(zy)) * 1.7
    wl, wr = (.7 * (rock.noise(along, 4, seed + k) - .5) for k in (1, 2))
    X = x[None] * (x1 - x0) / 2 + (x0 + x1) / 2 + np.where(x[None] < 0, wl[:, None], wr[:, None]) * abs(x[None]) ** 6 * (v < 2)
    P = np.stack([X, np.repeat(zy[:, 1:], len(x), 1) + .5 * x[None] ** 2, np.repeat(zy[:, :1], len(x), 1)], -1)
    d = np.gradient(zy, axis=0)
    N = unit(np.c_[np.zeros(len(zy)), d[:, 0], -d[:, 1]])    # up on the flat part
    s = Shape()
    for side in (1, -1):
        g = a[(out[:, 1] > 0) == (side > 0)].reshape(-1, 5)
        ends = [np.array(sorted({(round(float(q[2]), 1), float(q[3]), float(q[4])) for q in g if abs(q[0] - e) < .5})) for e in (x0, x1)]
        at = [np.stack([np.interp(zp, e[:, 0], e[:, k]) for k in (1, 2)], -1) for e in ends]
        m = (x[None, :, None] + 1) / 2
        s.grid(P + N[:, None] * side * .09, at[0][:, None] * (1 - m) + at[1][:, None] * m, flip=(side > 0) != (sign > 0))
    p, uv, t = s.done()
    return p, uv, t, sign

def box(s, lo, hi, n, edge, faces):
    """a block; faces: (axis, end) -> function of the points giving uv, or None to leave it out"""
    g = [steps(lo[k], hi[k], n[k], edge) for k in range(3)]
    for (k, end), uv in faces.items():
        if uv is None: continue
        i, j = (k + 1) % 3, (k + 2) % 3
        p = np.empty((len(g[i]), len(g[j]), 3))
        p[..., i], p[..., j], p[..., k] = g[i][:, None], g[j][None], (lo, hi)[end][k]
        s.grid(p, uv(p), flip=not end)

def book(mesh, v):
    """two boards, a rounded back with bands, the pages set in between them"""
    a = mesh.parts[0][1]
    sign, out = outward(mesh)
    c = a.reshape(-1, 5)
    lo, hi = c[:, :3].min(0), c[:, :3].max(0)                # the back is at the low x
    top, low, fore = (picture(a[sel], i, j) for sel, i, j in ((out[:, 1] > .98, 0, 2), (out[:, 1] < -.98, 0, 2), (out[:, 0] > .9, 1, 2)))
    back = picture(a[out[:, 0] < -.98], 1, 2)
    head = picture(a[abs(out[:, 2]) > .9], 0, 1)
    joint, th = lo[0] + 2.0, .75
    fine = (12, 5, 2, 2)[v]
    parts = []
    for y0, y1, pic, outer in ((hi[1] - th, hi[1], top, 1), (lo[1], lo[1] + th, low, 0)):
        s = Shape()
        f = lambda p, pic=pic: pic(p[..., 0], p[..., 2])
        box(s, (joint - .6, y0, lo[2]), (hi[0], y1, hi[2]), (fine, 3 if v < 2 else 2, fine + 4), .5, {(k, e): f for k in range(3) for e in (0, 1)})
        parts.append((s, .35))
    s = Shape()                                              # the back: half an ellipse, raised in four bands
    phi = np.linspace(-np.pi / 2, np.pi / 2, (15, 9, 5, 3)[v])
    z = steps(lo[2], hi[2], (70, 26, 2, 2)[v], .4)
    r = (hi[1] - lo[1]) / 2
    band = sum(np.exp(-((z - lo[2] - (hi[2] - lo[2]) * k) / .55) ** 4) for k in (.16, .39, .61, .84)) * (.38 if v < 2 else 0)
    def shell(inner):
        q = np.empty((len(phi), len(z), 3))
        q[..., 0] = joint - np.cos(phi)[:, None] * (joint - lo[0] + .3 - inner + band[None] * (inner == 0))
        q[..., 1] = (lo[1] + hi[1]) / 2 + np.sin(phi)[:, None] * (r - inner + .4 * band[None] * (inner == 0) * np.cos(phi)[:, None])
        q[..., 2] = z[None]
        return q
    o, i = shell(0), shell(.6)
    pic = lambda p: back(p[..., 1], p[..., 2])
    s.grid(o, pic(o), flip=True)
    s.grid(i, pic(i))
    for e in (0, -1): s.grid(np.stack([o[:, e], i[:, e]], 1), pic(np.stack([o[:, e], i[:, e]], 1)), flip=e == -1)
    parts.append((s, .2 if v < 2 else 0))
    s = Shape()                                              # the pages: a little smaller, hollow at the front
    g = lambda p: head(p[..., 0], p[..., 1])
    box(s, (joint - .9, lo[1] + th - .02, lo[2] + .7), (hi[0] - .8, hi[1] - th + .02, hi[2] - .7), (max(fine // 2, 2), fine, 2), .3,
        {(2, 0): g, (2, 1): g, (0, 1): lambda p: fore(p[..., 1], p[..., 2])})
    for q in s.p:
        m = q[:, 0] > hi[0] - .9
        q[m, 0] -= .45 * np.cos((q[m, 1] - (lo[1] + hi[1]) / 2) / (r - th) * np.pi / 2)
    parts.append((s, 0))
    P, U, T, n = [], [], [], 0
    for s, radius in parts:
        p, uv, t = s.done()
        if radius and v < 2: p = melted(p, t, radius)
        P.append(p); U.append(uv); T.append(t + n); n += len(p)
    t = np.concatenate(T)
    return np.concatenate(P), np.concatenate(U), t if sign > 0 else t[:, ::-1], sign

MAKE = {RUNE: rune, SCROLL: scroll, BOOK: book}
def build(mesh):
    """as rock.build"""
    what, out = kind(mesh), []
    for v, until in enumerate(UNTIL):
        p, uv, t, sign = MAKE[what](mesh, v)
        n = shaded(p, t, sign) if what != BOOK else np.concatenate([shaded(p[a:b], t[(t[:, 0] >= a) & (t[:, 0] < b)] - a, sign) for a, b in pieces(t, len(p))])
        corner = np.concatenate([p, n, uv], 1).astype('<f4')
        q, back = np.unique(corner[t.reshape(-1)], axis=0, return_inverse=True)
        out.append((until, q, back.reshape(-1).astype('<u4'), [(rock.GAME, 0, t.size)]))
    return out, 0

def pieces(t, n):
    """runs of points that belong together: boards, back and pages are shaded each by itself"""
    w = rock.pieces(t, n)
    cut = np.flatnonzero(np.diff(w)) + 1
    return list(zip(np.r_[0, cut], np.r_[cut, n]))
