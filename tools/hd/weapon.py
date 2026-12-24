"""Weapons, rebuilt from their parts: a part is told by the strip of the game's picture it uses, else by its shape. Blades get ground edges and a groove,
grips and shafts become round, heads get curved edges, and what the picture shows raised is raised."""
import numpy as np
import mrm, rock
from leafy import unit

UNTIL = (350, 900, 2200, 1e9)                                # cm
MOST = (9000, 3000, 1100, 0)                                 # triangles; 0: the game's own
# grooves of the blades in ITMELEEBLADES, in 1024ths: left, right, top, bottom
GROOVES = [(200,255,20,335),(292,352,15,265),(388,445,15,512),(482,538,15,512),(588,620,52,500),(678,713,52,500),(760,822,12,275),(886,898,120,430),(957,1000,130,512),(39,49,560,860),(292,340,530,740)]
def blur(a, s):
    fy, fx = np.fft.fftfreq(a.shape[0]), np.fft.rfftfreq(a.shape[1])
    return np.fft.irfft2(np.fft.rfft2(a) * np.exp(-2 * np.pi ** 2 * s * s * (fy[:, None] ** 2 + fx[None] ** 2)), a.shape)
def at(img, uv):
    h, w = img.shape; x = uv[:, 0] * w - .5; y = uv[:, 1] * h - .5; i, j = np.floor(x).astype(int), np.floor(y).astype(int); f, g = x - i, y - j
    return (img[j % h, i % w] * (1 - f) + img[j % h, (i + 1) % w] * f) * (1 - g) + (img[(j + 1) % h, i % w] * (1 - f) + img[(j + 1) % h, (i + 1) % w] * f) * g
_r = {}
def relief(name, fine):
    """-1 to 1, light is high; fine: widest detail that counts, in 512ths"""
    if (name, fine) not in _r:
        l = mrm.texture(name)[..., :3] @ np.array([.3, .59, .11]) / 255; k = l.shape[1] / 512
        d = blur(l, .9 * k) - blur(l, fine * k)
        _r[name, fine] = np.tanh(d / .16)
    return _r[name, fine]
def step(x): x = np.clip(x, 0, 1); return x * x * (3 - 2 * x)
def role(tex, uv):
    if tex == 'ITFLAMEDBLADE': return 'blade'
    """uv: all corners of a piece"""
    u, v = uv.mean(0) * 1024; du = np.ptp(uv[:, 0]) * 1024
    if tex == 'ITMELEEBLADES': return 'blade' if v < 512 or u < 368 else 'head'
    if tex == 'ITMELEEREST':
        if u > 780: return 'shaft'
        if v < 485: return 'grip' if u < 495 else 'horn'
        return 'bar' if v < 830 or u < 280 else 'knob'
    return 'other'
def segs(x, a, b):
    far = np.full(len(x), 1e9)
    for p, q in zip(a, b):
        d = q - p; far = np.minimum(far, np.linalg.norm(x - p - np.clip(((x - p) @ d) / max(d @ d, 1e-9), 0, 1)[:, None] * d, axis=1))
    return far
def weapon(names, parts, normals, most):
    """as weapon_, with at most that many triangles"""
    size = most
    for _ in range(6):
        r, log = weapon_(names, parts, normals, size); n = sum(map(len, r))
        if n <= most: break
        size *= .9 * most / n
    return r, log
def closed(p, t, uv):
    """halves that nearly touch become one: their points are brought together where they gape"""
    e, c = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
    i = np.unique(e[c == 1]); p = p.copy(); to = np.arange(len(p))
    for x in i:
        d = np.linalg.norm(p[i] - p[x], axis=1); y = i[(d < .32)].min()
        to[x] = to[y]
    t = to[t]; ok = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])
    t, uv = t[ok], uv[ok]; moved = np.isin(t, to[to != np.arange(len(p))]).any(1)
    # faces that now lie back to back inside go; a sheet with two sides keeps them
    _, k, n = np.unique(np.sort(t, 1), axis=0, return_inverse=True, return_counts=True); use = ~(moved & (n[k.reshape(-1)] > 1))
    return t[use], uv[use]
def weapon_(names, parts, normals, most):
    a = np.concatenate(parts); of = np.concatenate([np.full(len(x), k) for k, x in enumerate(parts)]); nr = np.concatenate(normals)
    sign = 1 if (np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * nr.sum(1)).sum() >= 0 else -1
    if sign < 0: a = a[:, ::-1]
    out = [[] for _ in parts]; log = []
    size = np.linalg.norm(np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]), axis=1).sum() / 2
    p, w = np.unique(a[..., :3].reshape(-1, 3).round(2), axis=0, return_inverse=True); t = w.reshape(-1, 3)
    if not size > 1 or not np.isfinite(a).all() or not np.isfinite(size): raise ValueError('nothing to build from')
    ok = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2]); t, uv, of = t[ok], a[ok][..., 3:], of[ok]
    groups = []                                                  # role, part, corners, uv, part of each triangle
    for k in range(len(parts)):
        # pieces that share points only through different strips of the picture are parts of their own
        ro = np.array([role(names[k], x) for x in uv[of == k]])
        for r in sorted(set(ro)):
            tr, ur = t[of == k][ro == r], uv[of == k][ro == r]
            if r == 'bar': tr, ur = closed(p, tr, ur)            # guards of two halves
            pc = rock.pieces(tr, len(p))[tr[:, 0]]
            for c in np.unique(pc): groups.append([r, k, tr[pc == c], ur[pc == c], np.full((pc == c).sum(), k)])
    for g in groups: out[g[1]].append(np.zeros((0, 3, 8)))
    for r, k, tr, ur, kr in capped(p, groups):
        x, face = shape(names, kr, names[k], r, p, tr, ur, np.sqrt(size / most * 2.3) * 1.2)
        log.append((r, len(tr), len(x)))
        for j in np.unique(kr): out[j].append(x[kr[face] == j])
    out = [np.concatenate(x) for x in out]
    return [x[:, ::-1] if sign < 0 else x for x in out], log
def capped(p, groups):
    """flat ends become part of the piece that they close, so that they stay joined when it is made round"""
    def rim(t):
        e, n = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True); return {tuple(x) for x in e[n == 1]}
    def flat(t):
        f = unit(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]) + 1e-12); return len(t) <= 16 and (f @ f[0]).min() > .97
    rims, caps, gone = [rim(g[2]) for g in groups], [flat(g[2]) for g in groups], set()
    for i, g in enumerate(groups):
        if not caps[i] or not rims[i]: continue
        n = [len(rims[i] & rims[j]) if j != i and not caps[j] and groups[j][0] not in ('blade', 'head') else 0 for j in range(len(groups))]; j = int(np.argmax(n))
        if n[j] < .6 * len(rims[i]): continue
        h = groups[j]; gone.add(i)
        for c in (2, 3, 4): h[c] = np.concatenate([h[c], g[c]])
    return [g for i, g in enumerate(groups) if i not in gone]
def section(tri, ax, p):
    """the original cut across its long axis at each point of p: centre, half sizes, how much larger an oval of the same bulk is, how far out the point lies (0 to 1), and how often a ray out meets the surface"""
    o = [k for k in range(3) if k != ax]; best = None
    for eps in (-.02, .02):
        x = p[:, ax] + eps; a = tri[..., ax][None] - x[:, None, None]; b = tri[..., o][None]             # points, triangles, corners
        a1, b1 = np.roll(a, -1, 2), np.roll(b, -1, 2); hit = a * a1 < 0
        q = b + (a / np.where(hit, a - a1, 1))[..., None] * (b1 - b)                                       # points, triangles, edges, 2
        lo = np.where(hit[..., None], q, 1e9).min((1, 2)); hi = np.where(hit[..., None], q, -1e9).max((1, 2)); some = hit.any((1, 2))
        c = np.where(some[:, None], (lo + hi) / 2, 0); R = np.where(some[:, None], np.maximum((hi - lo) / 2, .03), 1)
        i = hit.argmax(2); j = 2 - hit[..., ::-1].argmax(2); two = hit.sum(2) == 2
        q0 = np.take_along_axis(q, i[..., None, None], 2)[:, :, 0] - c[:, None]; q1 = np.take_along_axis(q, j[..., None, None], 2)[:, :, 0] - c[:, None]
        v = p[:, o] - c; l = np.linalg.norm(v, axis=1); d = v / np.maximum(l, 1e-6)[:, None]; e = q1 - q0
        det = d[:, None, 0] * e[..., 1] - d[:, None, 1] * e[..., 0]; ok = two & (abs(det) > 1e-9); det = np.where(ok, det, 1)
        far = (q0[..., 0] * e[..., 1] - q0[..., 1] * e[..., 0]) / det; along = (q0[..., 0] * d[:, None, 1] - q0[..., 1] * d[:, None, 0]) / det
        ok &= (far > 0) & (along >= -1e-3) & (along <= 1.001)
        T = np.where(ok, far, 0).max(1); near = np.where(ok, far, 1e9).min(1); many = ok.any(1) & (near < .93 * T)
        off = np.where(T > 0, abs(l - T), 1e6) - 1e-3 * T
        m = np.where(two[..., None], q0 / R[:, None], 0); m = np.sqrt(np.clip(np.linalg.norm(m, axis=2).max(1), 1, 1.5))
        r = [c, R, m, np.clip(l / np.maximum(T, 1e-6), 0, 1), many, T > 0, off]
        if best is None: best = r
        else:
            # on a surface: the section it lies on; inside an end face: the wider one
            on0, on1 = best[6] < .05, off < .05; use = np.where(on0 | on1, off < best[6], T > 0) & (T > 0) & (~best[5] | on1 | ~on0)
            best = [np.where(use.reshape(-1, *[1] * (y.ndim - 1)), z, y) for y, z in zip(best, r)]
    return o, *best[:6]
def soft(P, t, times, hold):
    """evens a surface out; hold: points that stay"""
    e = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0); n = np.bincount(e.reshape(-1), minlength=len(P))[:, None] + 1e-9
    for _ in range(times):
        s = np.zeros_like(P); np.add.at(s, e[:, 0], P[e[:, 1]]); np.add.at(s, e[:, 1], P[e[:, 0]]); P = np.where(hold[:, None], P, .35 * P + .65 * s / n)
    return P
def bent(p, o, orig, rim, t):
    """the outline drawn as curves through its corners, but for the pointed ones; the inside follows"""
    a, b = orig[[x[0] for x in rim]][:, o], orig[[x[1] for x in rim]][:, o]; nb = {}
    for i, j in rim: nb.setdefault(i, []).append(j); nb.setdefault(j, []).append(i)
    tan = {}
    for i, l in nb.items():
        if len(l) != 2: continue
        d0, d1 = (orig[i] - orig[l[0]])[o], (orig[l[1]] - orig[i])[o]; l0, l1 = np.linalg.norm(d0), np.linalg.norm(d1)
        if l0 > 1e-3 and l1 > 1e-3 and d0 @ d1 / l0 / l1 > .72: q = d0 / l0 * l1 + d1 / l1 * l0; tan[i] = (q / np.linalg.norm(q), l[1], min(l0, l1))
    x = p[:, o]; move = np.zeros((len(p), 2)); near = np.full(len(p), 1e9)
    for (i, j), q0, q1 in zip(rim, a, b):
        d = q1 - q0; L = np.linalg.norm(d)
        if L < 1e-3: continue
        s = np.clip((x - q0) @ d / (L * L), 0, 1); far = np.linalg.norm(x - q0 - s[:, None] * d, axis=1); k = far < np.minimum(near, 1e-3)
        m0 = tan[i][0] * (1 if tan[i][1] == j else -1) * min(L, 1.2 * tan[i][2]) if i in tan else d; m1 = tan[j][0] * (-1 if tan[j][1] == i else 1) * min(L, 1.2 * tan[j][2]) if j in tan else d
        u = s[k][:, None]; w = (u**3-2*u**2+u)*m0 + (u**3-u**2)*m1; w -= (w @ d)[:, None] * d / (L * L); move[k] = w; near[k] = far[k]        # only sideways, and no farther than the short side of a corner reaches
    P = p.copy(); P[:, o] += soft(move, t, 80, near < 1e-3)
    return P
def curved(orig, t0, face, p, t):
    """the flat triangles bulged as their neighbours suggest (Phong tessellation); corners on a sharp edge pull nothing"""
    f = np.cross(orig[t0[:, 1]] - orig[t0[:, 0]], orig[t0[:, 2]] - orig[t0[:, 0]]); n = np.zeros_like(orig); np.add.at(n, t0.reshape(-1), np.repeat(f, 3, 0)); n = unit(n + 1e-12)
    low = np.ones(len(orig)); np.minimum.at(low, t0.reshape(-1), (n[t0] * unit(f + 1e-12)[:, None]).sum(2).reshape(-1)); soft_ = low > .6
    e, k = np.unique(np.sort(np.stack([t0, np.roll(t0, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True); soft_[e[k == 1].reshape(-1)] = False      # an open rim: another piece joins there
    of = np.zeros(len(p), int); of[t.reshape(-1)] = np.repeat(face, 3); c = t0[of]                      # any triangle a point lies in
    a, e0, e1, d = orig[c[:, 0]], orig[c[:, 1]] - orig[c[:, 0]], orig[c[:, 2]] - orig[c[:, 0]], p - orig[c[:, 0]]
    d00, d01, d11, x, y = (e0 * e0).sum(1), (e0 * e1).sum(1), (e1 * e1).sum(1), (d * e0).sum(1), (d * e1).sum(1); det = np.maximum(d00 * d11 - d01 * d01, 1e-12)
    u, v = (d11 * x - d01 * y) / det, (d00 * y - d01 * x) / det; b = np.clip(np.stack([1 - u - v, u, v], 1), 0, 1); b /= b.sum(1)[:, None]
    pull = ((p[:, None] - orig[c]) * n[c]).sum(2) * b * soft_[c]
    move = .75 * (pull[..., None] * n[c]).sum(1); far = np.linalg.norm(move, axis=1)[:, None]
    return p - move * np.minimum(1, .9 / np.maximum(far, 1e-9))
def shape(names, part, tex, r, p, t, uv, longest):
    """one piece, turned so that its own directions lie along the axes. names, part: the picture of each triangle; tex: of most; -> corners, which triangle each came from"""
    c = p[np.unique(t)]; A = np.eye(3); e = np.sort(np.ptp(c, axis=0))
    dense = r == 'other' and (len(t) > 70 or tex == 'ITMISC_01' or tex.startswith('NW_'))       # baskets of thin sheet, chains; wood
    if r in ('head', 'blade', 'other'):
        g = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); w = np.linalg.norm(g, axis=1); k = int(np.argmin(np.ptp(c, axis=0)))
        n = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)[1]
        if (n == 1).mean() > .2 and not (r == 'blade' and e[2] > 8 * e[1]): r, dense = 'sleeve', True
        elif r == 'blade' and w[abs(g[:, k]) < .3 * w].sum() > .21 * w.sum(): r, dense = 'sleeve', True         # with a guard of its own
    if r in ('head', 'blade', 'other') and not dense:
        q = c - c.mean(0); w, V = np.linalg.eigh(q.T @ q); V = V[:, ::-1]                      # long, wide, thin
        if np.linalg.det(V) < 0: V[:, 2] *= -1
        s = np.ptp(q @ V, axis=0)
        if s[2] < .8 * e[0]: A = V.T
        s = np.sort(s if s[2] < .8 * e[0] else np.ptp(c, axis=0))
        if s[0] > .55 * s[1]: r = ('shaft' if s[2] > 1.6 * s[1] else 'bar') if r != 'other' or s[2] > 1.6 * s[1] else 'other'                   # as thick as wide: a core, a spike, a ball
        elif r == 'other':
            q = p @ A.T; g = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]]); w = np.linalg.norm(g, axis=1); k = int(np.argmin(np.ptp(q[np.unique(t)], axis=0)))
            if tex == 'ITMISC' or w[abs(g[:, k]) < .5 * w].sum() < .3 * w.sum(): r = 'head'                        # else a ring, a collar, a block
        if r == 'head' and s[0] > max(4, .3 * s[1]): r = 'other'                               # far too thick for a blade
    if r == 'shaft' and tex == 'ITMELEEORCWEAPONS': r = 'other'            # of rough shapes joined every which way: only smoothed
    x, face = shape_(names, part, tex, r, p @ A.T, t, uv, longest)
    x[..., :3] = x[..., :3] @ A; x[..., 3:6] = x[..., 3:6] @ A
    return x, face
def shape_(names, part, tex, r, p, t, uv, longest):
    used, t = np.unique(t, return_inverse=True); t = t.reshape(-1, 3); p = p[used]; orig = p.copy(); t0 = t
    f0 = unit(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]) + 1e-12)
    ext = np.ptp(orig, axis=0); thin = int(np.argmin(ext)); long_ = int(np.argmax(ext))
    attr = np.concatenate([uv, np.repeat(np.arange(len(t))[:, None, None], 3, 1)], 2)
    p, attr, t = rock.split(p, attr, t, longest * {'blade': 2.4, 'shaft': 2.6, 'head': 1.5}.get(r, 1.05))
    P = p.copy(); face = attr[:, 0, 2].astype(int)
    m = np.zeros(len(p)); H = np.zeros(len(p)); G = np.zeros(len(p)); q = attr[..., :2].reshape(-1, 2)
    np.add.at(m, t.reshape(-1), 1); pic = np.repeat(part[face], 3)
    for k in np.unique(pic): np.add.at(H, t.reshape(-1)[pic == k], at(relief(names[k], {'blade': 5, 'grip': 7, 'shaft': 5}.get(r, 9)), q[pic == k]))
    H /= m
    e0, cnt = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
    rand = np.zeros(len(p), bool); rand[e0[cnt == 1].reshape(-1)] = True; H[rand] = 0                    # where pieces meet nothing moves
    e1 = np.sort(ext); done = False
    if r == 'shaft' and tex == 'ITMELEEBLADES' and e1[0] > 5:       # a hammer's block with four sides stays one
        w = np.linalg.norm(np.cross(orig[t0[:, 1]] - orig[t0[:, 0]], orig[t0[:, 2]] - orig[t0[:, 0]]), axis=1); g = f0[abs(f0[:, long_]) < .3]; all_ = w.sum(); w = w[abs(f0[:, long_]) < .3]
        if len(g) and w.sum() > .6 * all_ and w[abs(g @ g[w.argmax()]) > .97].sum() + w[abs(g @ g[w.argmax()]) < .25].sum() > .9 * w.sum(): r = 'bar'
    if len(t0) <= 6 and r in ('head', 'bar', 'other', 'shaft') and tex != 'ITMELEEREST': done = True      # a small spike: as it is
    elif r == 'sleeve' and tex in ('ITMELEEBLADES', 'ITMELEEREST') and not any(x.startswith('NW_') for x in names) or r in ('grip', 'shaft', 'horn') and ext[long_] > 1.6 * e1[1]:
        if r == 'sleeve': long_ = 0                               # around the shaft, however short
        o, c, R, wide, share, many, found = section(orig[t0], long_, p)
        if tex == 'ITMELEEREST':                                  # a shaft must stay inside its sleeves, and a grip meet the shaft
            wide = 1 + (wide - 1) * (np.clip(np.minimum(p[:, long_] - orig[:, long_].min(), orig[:, long_].max() - p[:, long_]) / 1.2, 0, 1) if r == 'grip' else 0)
        R = R * wide[:, None]
        y = (p[:, o] - c) / R; d = unit(y + 1e-9); Q = p.copy()
        fat = 1 + (.08 * np.sin(np.pi * (p[:, long_] - orig[:, long_].min()) / ext[long_]) if r == 'grip' else 0)
        Q[:, o] = c + d * (share * fat)[:, None] * R; far = np.linalg.norm(Q - p, axis=1) / R.min(1)
        if found.mean() > .97 and many.mean() < .04 and np.median(R.max(1) / R.min(1)) < 2.6 and np.quantile(far, .97) < .6:
            Q[~found] = p[~found]; P = Q; done = True
            P[:, o] += np.where((share > .9) & found, H, 0)[:, None] * unit(d / R) * {'grip': .16, 'shaft': .05, 'horn': .1, 'sleeve': .08}[r]
        else: r = 'other'
    if not done and r == 'bar' and tex != 'ITMELEEREST' and e1[2] < 1.5 * e1[0]:                          # a ball
        c = (orig.max(0) + orig.min(0)) / 2; h = ext / 2; y = (p - c) / h; l = np.linalg.norm(y, axis=1)
        if l.min() > .6: P = c + y / l[:, None] * h; done = True
        else: r = 'other'
    if r in ('sleeve', 'shaft', 'horn') and not done: r = 'other'
    if done: pass
    elif r in ('knob', 'bar', 'grip'):                          # evened out, then brought back to its size
        e, cnt = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
        hold = np.zeros(len(p), bool); hold[e[cnt != 2].reshape(-1)] = True
        step_ = np.linalg.norm(p[e[:, 0]] - p[e[:, 1]], axis=1).mean(); wide = min(.3, .2 * e1[0]) if r == 'bar' and ext[long_] > 5 else (.35 if r == 'knob' else .7) * np.sort(ext)[0]
        P = soft(p, t, int(min(3 * (wide / step_) ** 2, 250)), hold)
        c = (orig.max(0) + orig.min(0)) / 2; P = c + (P - (P.max(0) + P.min(0)) / 2) * (ext / np.maximum(np.ptp(P, axis=0), .2 * ext + 1e-6))
        f1 = np.cross(P[t[:, 1]] - P[t[:, 0]], P[t[:, 2]] - P[t[:, 0]]); N = np.zeros_like(P); np.add.at(N, t.reshape(-1), np.repeat(f1, 3, 0)); N = unit(N + 1e-12)
        P += N * (H * min(.07 if r == 'bar' else .04, .04 * e1[0]) * (step((abs(N[:, thin]) - .6) / .3) if r == 'bar' else 1) * ~hold)[:, None]
    elif r == 'other':                                          # round already, or of a shape of its own: only its relief
        f1 = np.cross(P[t[:, 1]] - P[t[:, 0]], P[t[:, 2]] - P[t[:, 0]]); N = np.zeros_like(P); np.add.at(N, t.reshape(-1), np.repeat(f1, 3, 0)); N = unit(N + 1e-12)
        P = curved(orig, t0, face, p, t) + N * (H * (0 if tex == 'ITMISC_01' else min(.08, .03 * e1[0])))[:, None]
    else:                                                        # flat: blade or head
        half0 = np.sort(ext)[1]; o = [k for k in range(3) if k != thin]; mid = (orig[:, thin].max() + orig[:, thin].min()) / 2
        e = np.stack([t0, np.roll(t0, -1, 1)], -1); own = {}
        for j, tri in enumerate(e):
            for i0, i1 in tri: own.setdefault((min(i0, i1), max(i0, i1)), []).append(j)
        rim = [x for x, l in own.items() if len(l) == 2 and f0[l[0], thin] * f0[l[1], thin] < 0]
        if r == 'blade':                                         # a flat bar: its narrow sides become the edge, but not where it ends in the guard
            wall = abs(f0[:, thin]) < .3; hilt = min(orig[:, long_].min(), orig[:, long_].max(), key=abs)
            rim = [x for x, l in own.items() if len(l) == 2 and (wall[l[0]] != wall[l[1]] or not wall[l].any() and f0[l[0], thin] * f0[l[1], thin] < 0) and not (max(abs(orig[x[0], long_] - hilt), abs(orig[x[1], long_] - hilt)) < .05 * ext[long_] and np.linalg.norm(orig[x[0]] - orig[x[1]]) > .6 * half0)]
        if rim: P = bent(p, o, orig, rim, t)
        # each side has points of its own, also where the game has two sides of a sheet in one place; such a sheet lies a little lower
        n, side, sheet = len(p), f0[face, thin], (abs(orig[t0][..., thin] - mid) < .06).all(1)[face]
        low = np.where(abs(side)[:, None] < .3, p[t, thin] < mid, side[:, None] < 0)
        key, t = np.unique(t + n * low + 2 * n * sheet[:, None], return_inverse=True); t = t.reshape(-1, 3)
        was_at, up, flat = key % n, np.where(key // n % 2, -1, 1), np.where(key // (2 * n), .8, 1); ridge = sheet.any() and not sheet.all()
        p, P, count = p[was_at], P[was_at], np.bincount(t.reshape(-1))
        H, G, m = np.bincount(t.reshape(-1), np.concatenate([at(relief(names[k], {'blade': 5}.get(r, 9)), q[pic == k]) for k in np.unique(pic)])[np.argsort(np.concatenate([np.flatnonzero(pic == k) for k in np.unique(pic)]))]) / count, np.zeros(len(p)), count
        d = segs(p[:, o], orig[[x[0] for x in rim]][:, o], orig[[x[1] for x in rim]][:, o]) if rim else np.full(len(p), 9.)
        T = ext[thin] / 2; half = np.sort(ext)[1] / 2
        if r == 'blade':
            bev = .42 * half; y = T * .92 * np.minimum(1, d / bev)
            x = q * 1024; g = np.zeros(len(x)); 
            for l0, r0, t1, b1 in GROOVES:
                wide = r0 - l0; g = np.maximum(g, step((wide / 2 - abs(x[:, 0] - (l0 + r0) / 2)) / (.38 * wide) ) * step((x[:, 1] - t1) / 12 + .5) * step((b1 - x[:, 1]) / 12 + .5))
            np.add.at(G, t.reshape(-1), g); y = y - .45 * T * G / m + .04 * H * np.minimum(1, d / bev)
        elif tex == 'ITMISC': y = abs(P[:, thin] - mid)                                 # a pick: only its curve
        else:
            was = abs(p[:, thin] - mid); y = np.maximum(was, T * .45) * np.minimum(1, d / 1.3) + .16 * H * np.minimum(1, d / 1.6)
        if ridge: y = np.where(flat < 1, .35 * T * np.minimum(1, d / 1.3), abs(p[:, thin] - mid) + .04 * H * (abs(p[:, thin] - mid) > .4 * T))     # a sheet with a ridge on it, which keeps its slopes
        P[:, thin] = mid + up * (1 if ridge else flat) * np.maximum(y, 0)
    g = np.cross(P[t[:, 1]] - P[t[:, 0]], P[t[:, 2]] - P[t[:, 0]]); gn = unit(g + 1e-12)
    # smooth, but for real edges
    cv = t.reshape(-1); cf = np.repeat(np.arange(len(t)), 3); s = np.argsort(cv, kind='stable'); st = np.searchsorted(cv[s], np.arange(len(P) + 1)); val = np.diff(st); N = np.zeros((len(cv), 3))
    for j in range(val.max()):
        has = val[cv] > j; f = cf[s[st[cv[has]] + j]]; N[has] += g[f] * ((gn[f] * gn[cf[has]]).sum(1) > (.3 if r == 'other' else .72))[:, None]
    N = np.where((np.linalg.norm(N, axis=1) > 1e-7)[:, None], N, gn[cf]); real = np.linalg.norm(g, axis=1) > 1e-6      # an edge's two sides may meet in nothing
    return np.concatenate([P[t], unit(N + 1e-12).reshape(-1, 3, 3), attr[..., :2]], 2)[real], face[real]

def kind(mesh):
    """whether this can make it: a model of the game's kind, every part with a picture"""
    return bool(mesh.parts) and all(t and len(a) for t, a in mesh.parts)
def pictures(mesh): return sorted({t for t, _ in mesh.parts})
def version(until, parts):
    vs, ix, subs, base, first = [], [], [], 0, 0
    for j, c in enumerate(parts):
        u, back = np.unique(c.reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
        vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + j, first, back.size))
        base += len(u); first += back.size
    return until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs
def build(mesh):
    """as rock.build"""
    names, parts = [t for t, _ in mesh.parts], [a for _, a in mesh.parts]
    own = [np.concatenate([a[..., :3], n, a[..., 3:]], 2) for a, n in zip(parts, mesh.normals)]
    n = sum(map(len, parts))
    return [version(u, weapon(names, parts, mesh.normals, most)[0] if most > 2.5 * n else own) for u, most in zip(UNTIL, MOST)], 0
