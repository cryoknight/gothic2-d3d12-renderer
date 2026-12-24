"""Worn, rounded edges for pieces whose sides must stay where they are, because doors or books lie on them: a ball rolls along the inside of each
edge that sticks out. Sides stay flat up to a strip along the edge; the strip bends round it. Blunt edges, as between the sides of a column, get a large ball."""
import numpy as np
from soft import unit

LARGE, SMALL, BLUNT, NONE = 14., 1.6, .6, .96                 # cm, radius for blunt and for sharp edges; cosines: blunt from here on, no edge from here on
SHARE = .3                                                    # of a side, at most this much on each edge

def edges(p, out, share=SHARE):
    """edges between two sides that stick out: list of (from, to, normal, normal, radius, strip); p: n x 3 x 3, out: n x 3 outwards"""
    n = len(p); w = np.unique(np.floor(p.reshape(-1, 3) * 50 + .5).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1, 3); E = {}
    for t in range(n):
        if len(set(w[t])) == 3:
            for k in range(3): a, b = w[t, k], w[t, (k + 1) % 3]; E.setdefault((min(a, b), max(a, b)), []).append((t, k))
    group = list(range(n))
    def top(i):
        while group[i] != i: i = group[i]
        return i
    for on in E.values():
        if len(on) == 2 and out[on[0][0]] @ out[on[1][0]] > .9998: group[top(on[0][0])] = top(on[1][0])
    of = np.array([top(i) for i in range(n)]); R = []
    for on in E.values():
        if len(on) != 2: continue
        (t, k), (s, _) = on; turn = out[t] @ out[s]; a, b = p[t, k], p[t, (k + 1) % 3]
        if turn > NONE or turn < -.8: continue
        if (p[s].mean(0) - a) @ out[t] > -1e-3 or (p[t].mean(0) - a) @ out[s] > -1e-3: continue        # a corner to the inside
        d = unit(b - a); wide = min(np.linalg.norm((q := p[of == of[x]].reshape(-1, 3) - a) - (q @ d)[:, None] * d, axis=1).max() for x in (t, s))
        h = np.tan(np.arccos(np.clip(turn, -1, 1)) / 2); r = min(LARGE if turn > BLUNT else SMALL, share * wide / h)
        if r * h > .02: R.append((a, b, out[t], out[s], r, r * h, turn > BLUNT))
    return R

def away(p, a, b):
    d = b - a; return np.linalg.norm(p - a - np.clip((p - a) @ d / (d @ d), 0, 1)[:, None] * d, axis=1)

def divided(tri, E, k):
    """the triangles cut along each edge's strip, k parts to a half; an edge of the mesh is cut or not for both its triangles alike"""
    for a, b, m, n, r, w, _ in E:
        d = unit(b - a); half = np.arctan(w / r)
        for o, other in ((m, n), (n, m)):
            into = np.cross(o, d); into *= -np.sign(into @ other)                                   # on this side, away from the edge
            for j in range(k):
                at = w - r * np.tan(half * j / k); s = (tri[..., :3] - a) @ into - at; s[abs(s) < 1e-4] = 0
                A, B, nxt = s, np.roll(s, -1, 1), np.roll(tri, -1, 1); on = abs((tri[..., :3] - a) @ o) < .01; cross = (A * B < 0) & on & np.roll(on, -1, 1)
                turn = np.zeros(cross.shape, bool); tie = np.ones(cross.shape, bool)                    # the same sum for both neighbours: from the lesser end
                for c in range(3): turn |= tie & (tri[..., c] > nxt[..., c]); tie &= tri[..., c] == nxt[..., c]
                A, B, P, Q = np.where(turn, B, A), np.where(turn, A, B), np.where(turn[..., None], nxt, tri), np.where(turn[..., None], tri, nxt)
                x = P + (Q - P) * np.where(cross, A / np.where(cross, A - B, 1), 0)[..., None]
                if not cross.any(): continue
                cross[cross] &= away(x[cross][:, :3], a, b) < 2 * w
                c = cross.sum(1); keep = [tri[c == 0]]
                for i in range(3):
                    f = (c == 1) & cross[:, i]; t, y = tri[f], x[f, i]
                    if len(t): keep += [np.stack([t[:, i], y, t[:, (i + 2) % 3]], 1), np.stack([y, t[:, (i + 1) % 3], t[:, (i + 2) % 3]], 1)]
                    f = (c == 2) & cross[:, i] & cross[:, (i + 2) % 3]; t, y, z = tri[f], x[f, i], x[f, (i + 2) % 3]     # corner i is cut off
                    if len(t): keep += [np.stack([t[:, i], y, z], 1), np.stack([y, t[:, (i + 1) % 3], t[:, (i + 2) % 3]], 1), np.stack([y, t[:, (i + 2) % 3], z], 1)]
                tri = np.concatenate(keep)
    return tri

def moved(p, E):
    """places p (n x 3) on the flat sides -> (where they go, the normal there or 0 0 0)"""
    q = p.copy(); nrm = np.zeros_like(p)
    for blunt in (True, False):
        mine = [e for e in E if e[6] == blunt]
        if not mine: continue
        near = np.array([away(p, e[0], e[1]) < e[5] * 1.001 for e in mine]); some = np.flatnonzero(near.any(0))
        for i in some:
            on = [mine[j] for j in np.flatnonzero(near[:, i])]; r = min(e[4] for e in on); N, D = [], []
            for e in on:
                for m in e[2:4]:
                    if all(m @ o < .9998 or abs(m @ e[0] - x) > .01 for o, x in zip(N, D)): N.append(m); D.append(m @ e[0])
            N, D = np.array(N), np.array(D) - r; c = q[i].copy(); back = np.zeros((len(N), 3))
            for _ in range(60):                                                                      # the nearest place that is r inside of all of them
                old = c.copy()
                for j in range(len(N)): y = c + back[j]; c = y - max(0, y @ N[j] - D[j]) * N[j]; back[j] = y - c
                if abs(c - old).max() < 1e-6: break
            l = np.linalg.norm(q[i] - c)
            if l > 1e-6 and l > r * .999: nrm[i] = (q[i] - c) / l; q[i] = c + nrm[i] * r
    return q, nrm

def inside(p, E): return np.any([away(p, e[0], e[1]) < e[5] * 1.01 for e in E], axis=0)    # on some edge's strip, its border too

def pieces(p):
    """n x 3 x 3 -> lists of triangles that hang together"""
    w = np.unique(np.floor(p.reshape(-1, 3) * 50 + .5).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1, 3); of = np.arange(w.max() + 1)
    while True:
        old = of.copy(); low = of[w].min(1)
        for k in range(3): np.minimum.at(of, w[:, k], low)
        if (of == old).all(): break
    g = of[w[:, 0]]; return [np.flatnonzero(g == x) for x in np.unique(g)]

def bevelled(tri, k, share=SHARE):
    """tri: triangles x 3 x (place, normal, whatever is linear) -> (the same with rounded edges, what `laid` needs)"""
    tri = np.asarray(tri, float); done, how = [], []
    for on in pieces(tri[..., :3]) if k else []: x, E = one(tri[on], k, share); done.append(x); how.append((tri[on][..., :3], E))
    return (np.concatenate(done), (how, k)) if done else (tri, None)

def one(tri, k, share=SHARE):
    """of one connected piece, for no edge may pull at what only touches it"""
    f = unit(np.cross(tri[:, 1, :3] - tri[:, 0, :3], tri[:, 2, :3] - tri[:, 0, :3])); f *= np.where((f * tri[..., 3:6].sum(1)).sum(1) < 0, -1, 1)[:, None]
    E = edges(tri[..., :3], f, share)
    if not E: return tri, E
    # the game's shading stays where it only smooths a slight bend
    x = tri.copy(); x[..., 3:6] = np.where((x[..., 3:6] * f[:, None]).sum(-1, keepdims=True) > .95, x[..., 3:6], f[:, None]); x = divided(x, E, k)
    u, back = np.unique(x[..., :3].reshape(-1, 3), axis=0, return_inverse=True); q, n = moved(u, E); back = back.reshape(-1, 3); x[..., :3] = q[back]; n = n[back]
    whole = inside(u, E)[back].all(1) & inside(u[back].mean(1), E); x[..., 3:6] = unit(np.where((abs(n).sum(-1) > 0)[..., None] & whole[:, None, None], n, x[..., 3:6]))
    g = np.linalg.norm(np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]), axis=1); return x[g > 1e-7], E

def laid(tri, O, n, how):
    """tri (as above) stands on the side through O that looks along n: it goes down with it where its edge is rounded"""
    if how is None or not len(tri): return tri
    how, k = how; h = (tri[..., :3] - O) @ n; x = np.concatenate([tri, h[..., None]], 2); x[..., :3] -= h[..., None] * n; mid = x[..., :3].mean((0, 1))
    def far(p): p = p[(abs((p - O) @ n) < .05).all(1)]; return np.linalg.norm(np.maximum(0, np.maximum(p.min(1) - mid, mid - p.max(1))), axis=1).min() if len(p) else 1e9
    E = min(how, key=lambda y: far(y[0]))[1]                                                             # the piece whose side it is
    if not E: return tri
    x = divided(x, E, k); q, m = moved(x[..., :3].reshape(-1, 3), E); q, m = q.reshape(-1, 3, 3), m.reshape(-1, 3, 3); m = np.where(abs(m).sum(-1, keepdims=True) > 0, m, n)
    x[..., :3] = q + x[..., 8:] * m; x[..., 3:6] = unit(x[..., 3:6] + m - n); f = np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]); s = (f * x[..., 3:6].sum(1)).sum(1)
    return x[(np.linalg.norm(f, axis=1) > 3e-3) & (s > 0)][..., :8]                   # without the slivers that fold over at a corner

def open_edges(x):
    w = np.unique(x[..., :3].reshape(-1, 3).round(3), axis=0, return_inverse=True)[1].reshape(-1, 3); w = w[(w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 2] != w[:, 0])]
    return int((np.unique(np.sort(np.stack([w, np.roll(w, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)[1] % 2).sum())

if __name__ == '__main__':                                    # self-test: a box, and a post of 8 sides
    def prism(ring, h):
        n = len(ring); lo, hi = (np.c_[ring[:, 0], np.full(n, y), ring[:, 1]] for y in (0., h)); T = []
        for i in range(n): j = (i + 1) % n; T += [(lo[i], hi[i], hi[j]), (lo[i], hi[j], lo[j])]
        for i in range(1, n - 1): T += [(hi[0], hi[i + 1], hi[i]), (lo[0], lo[i], lo[i + 1])]
        p = np.array(T); f = unit(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])); mid = p.mean((0, 1)); f *= np.sign(((p.mean(1) - mid) * f).sum(1))[:, None]; return np.concatenate([p, np.repeat(f[:, None], 3, 1), p[..., :2]], 2)
    a = np.arange(8) * np.pi / 4; bad = []
    for what, t in (('box', prism(np.array([[0., 0], [100, 0], [100, 60], [0, 60]]), 40)), ('post', prism(np.c_[np.cos(a), np.sin(a)] * 30, 200))):
        for k in (1, 2):
            x, go = bevelled(t, k); p = x[..., :3].reshape(-1, 3); lost = np.ptp(t[..., :3], axis=(0, 1)) - np.ptp(p, axis=0)
            f = unit(np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3])); s = np.sign((f * x[..., 3:6].sum(1)).sum(1)); print(what, k, len(t), '->', len(x), 'open', open_edges(x), 'smaller by', lost.round(2))
            if open_edges(x): bad.append(what + ': not closed')
            if lost[1] > .01 or what == 'box' and lost.max() > .01: bad.append(what + ': a side has moved')
            size = np.linalg.norm(np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]), axis=1) / 2; over = min(size[s > 0].sum(), size[s < 0].sum()); print('   turned over: %.4f cm2' % over)
            if over > size.sum() * 2e-4: bad.append(what + ': a triangle is turned over')
    x, _ = bevelled(t, 3); r = np.linalg.norm(x[..., [0, 2]], axis=-1); r = r[(x[..., 1] > 20) & (x[..., 1] < 180)]
    x, _ = bevelled(prism(np.array([[0., 0], [100, 0], [100, 60], [0, 60]]), 40), 3); d = np.linalg.norm(x[..., :3].reshape(-1, 3) - 0, axis=1).min(); print('corner of the box worn by', d.round(2))
    if not .7 < d < 1.3: bad.append('corner not round')
    print('\n'.join('FAIL ' + b for b in bad) or 'SELFTEST PASSED'); raise SystemExit(bool(bad))
