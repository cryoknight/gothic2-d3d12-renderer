"""Detailed ferns: every sheet of the original shows three fronds; single ones follow the same curves."""
import numpy as np
import fir
from leafy import UP, rounded, unit

FERN = [(900, 7, 1), (2500, 4, 1), (6000, 3, 1), (1e9, 2, 1)]     # to (cm), steps along a frond, sets
FRONDS = [((.43, .03), (.43, .5), (.41, .97)), ((.42, .06), (.22, .16), (.03, .40)), ((.46, .05), (.72, .10), (.96, .30)), ((.42, .06), (.30, .35), (.16, .66)), ((.46, .06), (.62, .32), (.74, .60))]

def sheet(t):
    """the surface of a piece: texture coordinates -> places"""
    uv, p = t[..., 3:].astype(float), t[..., :3].astype(float)
    a, b, c = uv[:, 0], uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    det = b[:, 0] * c[:, 1] - b[:, 1] * c[:, 0]
    ok = abs(det) > 1e-6
    def at(q):
        d = np.asarray(q) - a[ok]
        s, r = (d[:, 0] * c[ok, 1] - d[:, 1] * c[ok, 0]) / det[ok], (b[ok, 0] * d[:, 1] - b[ok, 1] * d[:, 0]) / det[ok]
        k = np.argmin(np.maximum(0, -s) + np.maximum(0, -r) + np.maximum(0, s + r - 1))
        s, r, f = np.clip(s[k], -.2, 1.2), np.clip(r[k], -.2, 1.2), p[ok][k]
        return f[0] + (f[1] - f[0]) * s + (f[2] - f[0]) * r
    return at

def frond(o, line, wide, var, flip, steps, fold):
    t = np.linspace(0, 1, steps + 1)
    s = np.linspace(0, 1, len(line))
    c = np.stack([np.interp(t, s, line[:, k]) for k in range(3)], 1)
    d = unit(np.gradient(c, axis=0))
    side = np.cross(UP, d)
    side = unit(np.where(np.linalg.norm(side, axis=1)[:, None] > .05, side, np.cross(UP, line[-1] - line[0]) + [1e-3, 0, 0]))   # straight up: as the whole frond
    n = unit(np.cross(d, side))
    n = np.where(n[:, 1:2] < 0, -n, n)
    w = wide / 2
    v = np.stack([c - side * w - n * fold * w, c + n * fold * w * .3, c + side * w - n * fold * w], 1)
    uu = np.array([.004, .125, .246])
    uv = np.stack(np.broadcast_arrays(((uu[::-1] if flip else uu) + .25 * var)[None], (1 - t * .985 - .005)[:, None]), -1)
    q = [f for i in range(steps) for j in range(2) for f in ((i * 3 + j, i * 3 + 3 + j, i * 3 + j + 1), (i * 3 + j + 1, i * 3 + 3 + j, i * 3 + 4 + j))]
    if steps == 1: v, uv, q = v[:, ::2], uv[:, ::2], [(0, 2, 1), (1, 2, 3)]
    nn = unit(np.repeat(n[:, None], v.shape[1], 1) * 1.0 + UP * .25)
    o.put(1, v.reshape(-1, 3), nn.reshape(-1, 3), uv.reshape(-1, 2), q)

def build(mesh):
    """as fir.build"""
    pieces = fir.components(np.concatenate([a for t, a in mesh.parts if 'BARK' not in t]))
    roots = [a for t, a in mesh.parts if 'BARK' in t]
    out = []
    for v, (until, steps, sets) in enumerate(FERN):
        o, rng = fir.Out(), np.random.default_rng(3)
        for t in pieces:
            for k0 in range(max(1, len(t) // 12)):           # one with six pictures: its sheets hang together
                at = sheet(t[k0 * 12:k0 * 12 + 12] if len(t) > 12 else t)
                for set_ in range(sets):
                    for k, (a, m, b) in enumerate(FRONDS[:4] if v < 2 else FRONDS[:3]):
                        if set_ and k > 2: continue
                        j = rng.normal(0, .035 + .07 * set_, (3, 2)) * [[.3], [.7], [1]]
                        s = np.linspace(0, 1, 6)[:, None]
                        path = (np.array(a) + j[0]) * (1 - s) ** 2 + (np.array(m) * 2 - (np.array(a) + np.array(b)) / 2 + j[1]) * 2 * s * (1 - s) + (np.array(b) + j[2]) * s * s
                        line = np.array([at(np.clip(q, 0, 1)) for q in path]) + UP * (rng.uniform(-3, 5) + 9 * set_)
                        L = np.linalg.norm(np.diff(line, axis=0), axis=1).sum()
                        if L < 25: continue
                        line = line[0] + (line - line[0]) * rng.uniform(.85, 1.03)
                        frond(o, line, L * rng.uniform(.36, .46) * (1.15 if v > 1 else 1), rng.integers(4), rng.random() < .5, steps, .18)
        if v < 2:
            for a in roots: o.put(0, *rounded(a, 1))
        out.append((until, *o.joined()))
    return out, 0
