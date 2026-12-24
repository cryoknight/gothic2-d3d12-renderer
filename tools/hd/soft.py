"""Round things made of few triangles, rounded: as g2render/shape.cpp does it while drawing for what the pack does not replace.
An edge becomes a curve that both of its triangles share, so nothing opens; sharp edges stay, but a sharp rim that goes round is bent."""
import numpy as np

SOFT, SHADED, RIM, MOST, THICK, BEVEL, STRIP = .80, .42, .42, .25, .3, 3, 3
def unit(v): return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)

def curves(p, nrm):
    """p, nrm: n x 3 x 3; how far the points at 1/3 and 2/3 of the edges 0-1, 1-2, 2-0 move: n x 3 x 2 x 3"""
    n = len(p); out = np.zeros((n, 3, 2, 3))
    _, w = np.unique(np.floor(p.reshape(-1, 3) * 50 + .5).astype(np.int64), axis=0, return_inverse=True); w = w.reshape(-1, 3); place = np.zeros((w.max() + 1, 3)); place[w.reshape(-1)] = p.reshape(-1, 3)
    face = unit(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])); E = {}
    for t in range(n):
        if len(set(w[t])) < 3: continue
        for k in range(3):
            a, b = w[t, k], w[t, (k + 1) % 3]; e = E.setdefault((min(a, b), max(a, b)), dict(a=a, b=b, on=[], n=0, soft=False))
            if len(e['on']) < 2: e['on'].append((t, k))
            e['n'] += 2 if e['n'] == 1 and e['a'] == a else 1
    panel = list(range(n))
    def top(g, i):
        while g[i] != i: g[i] = g[g[i]]; i = g[i]
        return i
    for e in E.values():
        if e['n'] == 2 and face[e['on'][0][0]] @ face[e['on'][1][0]] > .9998: panel[top(panel, e['on'][0][0])] = top(panel, e['on'][1][0])
    of = np.array([top(panel, i) for i in range(n)]); corner = {c: p[of == c].reshape(-1, 3) for c in set(of)}
    def width(t, k): return np.abs((corner[of[t]] - p[t, k]) @ np.cross(face[t], unit(p[t, (k + 1) % 3] - p[t, k]))).max()
    any_ = False
    for e in E.values():
        if e['n'] != 2: continue
        (t, k), (s, j) = e['on']; turn = face[t] @ face[s]
        shaded = all(unit(nrm[t, (k + i) % 3]) @ unit(nrm[s, (j + 1 - i) % 3]) > .98 for i in range(2))
        e['soft'] = turn > SOFT or shaded and turn > SHADED
        if e['soft'] and turn < .9998:
            a, b, l = width(t, k), width(s, j), np.linalg.norm(p[t, (k + 1) % 3] - p[t, k]); e['soft'] = a < b * BEVEL and b < a * BEVEL and min(a, b) < l * STRIP
            any_ |= bool(e['soft'])
    if not any_: return out
    group = list(range(n * 3)); sharp = {}
    for q, e in E.items():
        if e['soft']:
            (t, k), (s, j) = e['on']
            for i in range(2): group[top(group, t * 3 + (k + i) % 3)] = top(group, s * 3 + (j + 1 - i) % 3)
        else:
            for x in (e['a'], e['b']): sharp.setdefault(x, []).append(q)
    total = np.zeros((n * 3, 3))
    for t in range(n):
        if len(set(w[t])) < 3: continue
        for k in range(3): total[top(group, t * 3 + k)] += face[t] * np.arccos(np.clip(unit(p[t, (k + 1) % 3] - p[t, k]) @ unit(p[t, (k + 2) % 3] - p[t, k]), -1, 1))
    for q, e in E.items():
        if e['n'] > 2: continue
        along = place[e['b']] - place[e['a']]; l = np.linalg.norm(along); most = min([l * MOST] + [np.linalg.norm(np.cross(p[t, 1] - p[t, 0], p[t, 2] - p[t, 0])) / max(l, 1e-6) * THICK for t, _ in e['on']]); move = []
        for i in range(2):
            here = e['b'] if i else e['a']; to = -along if i else along; d = np.zeros(3)
            if e['soft']:
                t, k = e['on'][0]; m = unit(total[top(group, t * 3 + (k + i) % 3)]); d = m * (-(to @ m) / 3)
            elif len(sharp[here]) == 2:
                o = E[sharp[here][1] if sharp[here][0] == q else sharp[here][0]]; back = unit(place[here] - place[o['b'] if o['a'] == here else o['a']]); on = unit(to)
                if o['n'] == e['n'] and back @ on > RIM: d = unit(back + on) * (l / 3) - to / 3
            h = np.linalg.norm(d); move.append(d * (most / h) if h > most else d)
        for t, k in e['on']:
            same = w[t, k] == e['a']
            for i in range(2): out[t, k, i] = move[i if same else 1 - i]
    return out

def rounded(tri, n):
    """tri: triangles x 3 x (place, normal, picture place); each side of a bent one in n parts"""
    if n < 2 or not len(tri): return tri
    tri = np.asarray(tri, float); c = curves(tri[..., :3], tri[..., 3:6]); bent = np.abs(c).max((2, 3)) > .02; out = [tri[~bent.any(1)]]
    G = [(i, j) for i in range(n + 1) for j in range(n + 1 - i)]; at = {q: k for k, q in enumerate(G)}
    T = [(at[i, j], at[i + 1, j], at[i, j + 1]) for i in range(n) for j in range(n - i)] + [(at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]) for i in range(n - 1) for j in range(n - 1 - i)]
    W = np.array([(n - i - j, i, j) for i, j in G]) / n
    for t in np.flatnonzero(bent.any(1)):
        U = W.copy()                                              # a straight side is not divided: its points go to its ends, here and next door
        for k in range(3):
            if not bent[t, k]:
                a, b = k, (k + 1) % 3; on = (W[:, 3 - a - b] == 0) & (W[:, a] > 0) & (W[:, b] > 0); near = W[on, a] > W[on, b] + 1e-9; near |= (abs(W[on, a] - W[on, b]) < 1e-9) & (tuple(tri[t, a, :3].round(2)) < tuple(tri[t, b, :3].round(2)))
                U[on] = 0; q = np.flatnonzero(on); U[q[near], a] = 1; U[q[~near], b] = 1
        x = U @ tri[t]; m = np.zeros((len(U), 3)); mid = c[t].sum((0, 1)) / 4                              # as a curved PN triangle: the middle by the sides
        for k in range(3):
            a, b = U[:, k], U[:, (k + 1) % 3]; m += 3 * (a * a * b)[:, None] * c[t, k, 0] + 3 * (a * b * b)[:, None] * c[t, k, 1]
        x[:, :3] += m + 6 * U.prod(1)[:, None] * mid; x[:, 3:6] = unit(x[:, 3:6]); y = x[np.array(T)]
        d = [np.abs(y[:, i, :3] - y[:, j, :3]).max(1) > 1e-6 for i, j in ((0, 1), (1, 2), (2, 0))]; out.append(y[d[0] & d[1] & d[2]])
    return np.concatenate(out)

if __name__ == '__main__':                                      # self-test: a barrel of 8 sides, closed
    a = np.arange(8) * np.pi / 4; ring = lambda r, y: np.stack([r * np.cos(a), np.full(8, y), r * np.sin(a)], 1); R = [ring(30, 0.), ring(40, 50.), ring(30, 100.)]; tris = []
    for A, B in zip(R, R[1:]):
        for i in range(8): j = (i + 1) % 8; tris += [(A[i], B[i], B[j]), (A[i], B[j], A[j])]
    for y, f in ((0., 1), (100., -1)):
        c = R[0] if y == 0 else R[2]
        for i in range(1, 7): tris.append((c[0], c[i], c[i + 1])[::f])
    p = np.array(tris); side = np.arange(len(p)) < 32; q = np.where(side[:, None, None], unit(p * [1, 0, 1]), np.sign(p[..., 1:2] - 50) * [0, 1, 0]); t = np.concatenate([p, q, p[..., :2]], 2)
    o = rounded(t, 4); r = np.linalg.norm(o[..., [0, 2]], axis=-1); w = np.unique(o[..., :3].reshape(-1, 3).round(3), axis=0, return_inverse=True)[1].reshape(-1, 3)
    e, n = np.unique(np.sort(np.stack([w, np.roll(w, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True); mid = np.abs(o[..., 1] - 50) < .5
    bad = [m for m, ok in (('not closed', (n == 2).all()), ('not rounder', r[mid].min() > 38.5 and r.max() < 41.5), ('the lid is no longer flat', o[..., 1].max() < 100.6), ('a box is changed', len(rounded(t[32:38], 4)) >= 6)) if not ok]
    print('triangles', len(t), '->', len(o), 'radius at the middle', r[mid].min().round(2), r[mid].max().round(2), 'lid', o[..., 1].max().round(2)); print('\n'.join('FAIL ' + b for b in bad) or 'SELFTEST PASSED'); raise SystemExit(bool(bad))
