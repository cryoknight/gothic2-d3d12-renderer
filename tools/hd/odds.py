"""What fits no other builder: heaps, sacks, stones, straw, carpets, coiled rope, bare bushes."""
import copy
import numpy as np
import fir, leafy, mrm, plants, rock, soft
from fern import sheet
from leafy import UP, rounded, unit

UNTIL = [(700, 14000), (1800, 5000), (4000, 1800), (1e9, 0)]

class Out:
    """triangles by part, any number of parts: as fir.Out"""
    def __init__(self): self.d, self.at = {}, {}
    def put(self, part, p, n, uv, i):
        x = self.d.setdefault(part, ([], [])); k = self.at.get(part, 0); x[0].append(np.c_[np.asarray(p, float), n, uv]); x[1].append(np.asarray(i) + k); self.at[part] = k + len(p)
    def joined(self):
        V, I, S, k, f = [], [], [], 0, 0
        for part, (v, i) in sorted(self.d.items()): v, i = np.concatenate(v), np.concatenate(i).reshape(-1); V.append(v); I.append(i + k); S.append((part, f, i.size)); k += len(v); f += i.size
        return np.concatenate(V).astype('<f4'), np.concatenate(I).astype('<u4'), S

def height(t, soft):
    """-1..1: how far the picture stands out, dark is deep; without its slow changes of light"""
    if t in LOST and t + '-C.TEX' not in mrm.catalog(): return np.zeros((2, 2))          # the game has no such picture: the shape alone
    a = mrm.texture(t).astype(float)[..., :3].mean(2); h, w = a.shape; fy, fx = np.fft.fftfreq(h)[:, None] * h, np.fft.fftfreq(w)[None] * w; r = np.hypot(fx, fy)
    f = np.real(np.fft.ifft2(np.fft.fft2(a) * (np.exp(-(r / soft) ** 2) - np.exp(-(r / 1.5) ** 2)))); s = f.std(); return np.clip(f / max(s * 2, 1e-6), -1, 1)

def at(pic, uv):
    h, w = pic.shape; x, y = uv[:, 0] % 1 * w - .5, uv[:, 1] % 1 * h - .5; i, j = np.floor(x).astype(int), np.floor(y).astype(int); fx, fy = x - i, y - j
    g = lambda a, b: pic[b % h, a % w]; return (g(i, j) * (1 - fx) + g(i + 1, j) * fx) * (1 - fy) + (g(i, j + 1) * (1 - fx) + g(i + 1, j + 1) * fx) * fy

def plain(A, n):
    """as leafy.rounded, but everything stays where it is"""
    W = np.array([(n - i - j, i, j) for i in range(n + 1) for j in range(n + 1 - i)]) / n; at = {(i, j): q for q, (i, j) in enumerate((i, j) for i in range(n + 1) for j in range(n + 1 - i))}
    f = [(at[i, j], at[i + 1, j], at[i, j + 1]) for i in range(n) for j in range(n - i)] + [(at[i + 1, j], at[i + 1, j + 1], at[i, j + 1]) for i in range(n - 1) for j in range(n - 1 - i)]
    x = np.einsum('kc,tcd->tkd', W, A); q = unit(np.cross(A[:, 1, :3] - A[:, 0, :3], A[:, 2, :3] - A[:, 0, :3])); return x[..., :3].reshape(-1, 3), np.repeat(q, len(W), 0), x[..., 3:].reshape(-1, 2), (np.array(f)[None] + np.arange(len(A))[:, None, None] * len(W)).reshape(-1, 3)

def reach(m): return min(max(np.ptp(np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]), axis=0).max() / 100, .3), 2)       # small things are left sooner

def relief(m, deep, fine=24, bend=True):
    """deep: cm; fine: how small the parts of the picture are; bend: whether its few sides are rounded, None: only where it is round"""
    A = np.concatenate([a for _, a in m.parts]).astype(float); total = len(A); G = np.concatenate(m.normals); part = np.repeat(np.arange(len(m.parts)), [len(a) for _, a in m.parts]); versions = []; pics = [np.zeros((2, 2)) if plants.holed(t) else height(t, fine) for t, _ in m.parts]; wet = [t.startswith('WAT_') for t, _ in m.parts]
    for until, most in UNTIL:
        n = max(1, min(8, int((most / total) ** .5))) if most else 1
        until = 1e9 if versions and n == 1 else until * reach(m) if until < 1e9 else until
        p, q, t, F, still = gently(A, G, n, deep) if bend is None else (*(rounded if bend else plain)(A, n), layers(A, G, n, np.full(total, 3. * deep))); one = (n + 1) * (n + 2) // 2; P, Q, T, F = p.reshape(-1, one, 3), q.reshape(-1, one, 3), t.reshape(-1, one, 2), F[:n * n]
        way = np.sign((Q.mean(1) * G.mean(1)).sum(1)); Q *= np.where(way == 0, 1, way)[:, None, None]
        if n > 1:
            x, q = P.reshape(-1, 3), Q.reshape(-1, 3); w = np.unique(np.round(x * 20).astype(int), axis=0, return_inverse=True)[1].reshape(-1); d, z, c = np.zeros((w.max() + 1, 3)), np.zeros(w.max() + 1), np.zeros(w.max() + 1); lift = np.zeros((total, one))
            for k, pic in enumerate(pics): lift[part == k] = -1 if wet[k] else at(pic, T[part == k].reshape(-1, 2)).reshape(-1, one)
            calm = np.ones(w.max() + 1); np.minimum.at(calm, w, still)
            np.add.at(d, w, q); np.add.at(z, w, lift.reshape(-1)); np.add.at(c, w, 1); P = P + (unit(d) * (np.linalg.norm(d, axis=1) > .3 * c)[:, None] * ((z / c + 1) / 2 * deep * calm)[:, None])[w].reshape(P.shape)       # what meets moves together; a leaf with two sides stays
            H = (F[None] + np.arange(total)[:, None, None] * one).reshape(-1, 3); x = P.reshape(-1, 3); fn = np.cross(x[H[:, 1]] - x[H[:, 0]], x[H[:, 2]] - x[H[:, 0]]); fn *= np.sign((fn * q[H[:, 0]]).sum(1))[:, None]; own = np.zeros_like(x)
            for r in range(3): np.add.at(own, H[:, r], fn)
            key = np.unique(np.c_[w, np.round(q * 3).astype(int)], axis=0, return_inverse=True)[1].reshape(-1); e = np.zeros((key.max() + 1, 3)); np.add.at(e, key, own); Q = unit(unit(e[key]) * .7 + q * .3).reshape(P.shape)
        else: Q = np.stack([g for g in G]).astype(float); P, T, F = A[..., :3], A[..., 3:], np.array([[0, 1, 2]]); one = 3
        V, I, S, k0, f0 = [], [], [], 0, 0
        for k in range(len(m.parts)):
            on = part == k; v = np.concatenate([P[on], Q[on], T[on]], 2).reshape(-1, 8); i = (F[None] + np.arange(on.sum())[:, None, None] * one).reshape(-1); V.append(v); I.append(i + k0); S.append((rock.GAME + k, f0, i.size)); k0 += len(v); f0 += i.size
        versions.append((until, np.concatenate(V).astype('<f4'), np.concatenate(I).astype('<u4'), S))
        if len(versions) > 1 and len(versions[-1][2]) == len(versions[-2][2]): versions[-2:] = [(until, *versions[-2][1:])]      # the same again
        if until == 1e9: break
    return versions

def layers(A, G, n, far):
    """0 or 1 for each point of plain(A, n): 0 on triangles that lie closer than far (cm, for each triangle) under or over another that faces the same way, such as a ribbon on a lid: neither may come through the other"""
    total = len(A); a, b, c = A[:, 0, :3], A[:, 1, :3] - A[:, 0, :3], A[:, 2, :3] - A[:, 0, :3]; f = np.cross(b, c); area = np.linalg.norm(f, axis=1); f = f / np.maximum(area, 1e-9)[:, None]; f *= np.where((f * G.mean(1)).sum(1) < 0, -1, 1)[:, None]; bb, bc, cc = (b * b).sum(1), (b * c).sum(1), (c * c).sum(1); det = np.maximum(bb * cc - bc * bc, 1e-9)
    w = np.unique(np.round(A[..., :3].reshape(-1, 3) * 20).astype(int), axis=0, return_inverse=True)[1].reshape(-1, 3); lo, hi = A[..., :3].min(1), A[..., :3].max(1); still = np.zeros(total, bool); fine = max(n, min(16, int((60000 / total) ** .5))); x = plain(A, fine)[0].reshape(total, -1, 3)
    for t in range(total):
        r = np.maximum(far, far[t]); k = np.flatnonzero((lo - r[:, None] < hi[t]).all(1) & (hi + r[:, None] > lo[t]).all(1) & (f @ f[t] > .3) & (area > 1e-6) & (w[:, :, None] != w[t]).all((1, 2)))
        if area[t] < 1e-6 or not len(k): continue
        d = x[t][:, None] - a[k]; h = np.abs((d * f[k]).sum(2)); u, v = (d * b[k]).sum(2), (d * c[k]).sum(2); s, q = (u * cc[k] - v * bc[k]) / det[k], (v * bb[k] - u * bc[k]) / det[k]; hit = ((s > 0) & (q > 0) & (s + q < 1) & (h > .02) & (h < r[k])).any(0); still[k[hit]] = True; still[t] |= hit.any()
    at_ = plain(A, n)[0]; w = np.unique(np.round(at_ * 20).astype(int), axis=0, return_inverse=True)[1].reshape(-1); calm = np.ones(w.max() + 1); np.minimum.at(calm, w, np.where(np.repeat(still, len(at_) // total), 0., 1.)); return calm[w]

def gently(A, G, n, deep):
    """bent as g2render/shape.cpp does it: round things only, a box stays a box"""
    x, _, uv, f = plain(A, n); W = np.array([(n - i - j, i, j) for i in range(n + 1) for j in range(n + 1 - i)]) / n; c = soft.curves(A[..., :3], G); m = 6 * W.prod(1)[None, :, None] * (c.sum((1, 2)) / 4)[:, None]
    for k in range(3): a, b = W[:, k][None, :, None], W[:, (k + 1) % 3][None, :, None]; m = m + 3 * a * a * b * c[:, k, 0][:, None] + 3 * a * b * b * c[:, k, 1][:, None]
    f_ = unit(np.cross(A[:, 1, :3] - A[:, 0, :3], A[:, 2, :3] - A[:, 0, :3])); f_ *= np.where((f_ * G.mean(1)).sum(1) < 0, -1, 1)[:, None]; m = m * min(1, 6 / max(-(m * f_[:, None]).sum(2).min(), 1e-6))      # at most 6 cm inwards: the rays meet the simple shape
    calm = layers(A, G, n, 3 * deep + np.linalg.norm(m, axis=2).max(1)); return x + m.reshape(-1, 3) * calm[:, None], unit(np.einsum('kc,tcd->tkd', W, G.astype(float))).reshape(-1, 3), uv, f, calm

def auto(m):
    """anything: round pieces curved, square ones as they are, both with a little depth"""
    size = np.ptp(np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]), axis=0).max(); return relief(m, min(.012 * size, 1.5), 24, None)

def carpet(m):
    """a woven piece with a little thickness, lying in shallow waves, with fringes at its short ends"""
    if len(m.parts) > 1: raise ValueError('a carpet with a second part')
    t, a = max(m.parts, key=lambda p: len(p[1])); k = [t for t, _ in m.parts].index(t); g = rock.GAME + k; n = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]); flat = np.abs(unit(n)[:, 1]) > .9; up = np.array([(q @ UP) for q in m.normals[k].mean(1)]) > 0; top = a[flat & up]; at = sheet(top)
    uv = top[..., 3:].reshape(-1, 2).astype(float); lo, hi = uv.min(0), uv.max(0); P = lambda u, v: at((lo[0] + (hi[0] - lo[0]) * u, lo[1] + (hi[1] - lo[1]) * v)); a0, b0, c0 = P(0, 0), P(1, 0), P(0, 1); du, dv = b0 - a0, c0 - a0; lu, lv = np.linalg.norm(du), np.linalg.norm(dv); versions = []
    for lv_, ((until, _), (nu, nv)) in enumerate(zip(UNTIL, ((70, 50), (35, 25), (12, 8), (0, 0)))):
        if not nu: versions.append((until, *plants_last(m))); continue
        o = Out(); U, V = np.meshgrid(np.linspace(0, 1, nu + 1), np.linspace(0, 1, nv + 1), indexing='ij'); edge = np.minimum(np.minimum(U, 1 - U) * lu, np.minimum(V, 1 - V) * lv)
        w = lambda u, v: .5 * np.sin(u * lu / 31 + 1.3 * np.sin(v * lv / 47)) + .4 * np.sin(v * lv / 23 + u * lu / 60) + .9
        h = 1 + 3.2 * (1 - np.exp(-edge / 9)) + w(U, V) * np.minimum(edge / 12, 1) * .5; X = a0 + U[..., None] * du + V[..., None] * dv + UP * h[..., None]; q = unit(np.cross(np.gradient(X, axis=1), np.gradient(X, axis=0))); q = np.where(q[..., 1:2] < 0, -q, q); T = lo + np.stack([U, V], -1) * (hi - lo); I = np.arange(U.size).reshape(U.shape)
        f = np.stack([I[:-1, :-1], I[1:, :-1], I[:-1, 1:], I[1:, :-1], I[1:, 1:], I[:-1, 1:]], -1).reshape(-1, 3); o.put(g, X.reshape(-1, 3), q.reshape(-1, 3), T.reshape(-1, 2), f)
        rng = np.random.default_rng(5); long = lu >= lv
        for e in (0, 1):
            for s in np.linspace(.006, .994, int((lv if long else lu) / (1.6, 2.6, 6)[lv_])):
                p = (e, s) if long else (s, e); out = unit((du if long else dv) * (1 if e else -1)); b = P(*p) + UP * .9; L = rng.uniform(4, 6.5); d = unit(out - UP * .12 + rng.normal(0, .18, 3) * [1, 0, 1]); side = unit(np.cross(d, UP)) * (.55, .9, 2.2)[lv_]
                i = np.array([(1 if e else 0) * .97 + .015, s]) if long else np.array([s, (1 if e else 0) * .97 + .015]); i = lo + i * (hi - lo); o.put(g, np.array([b - side, b + side, b + d * L - side * .6, b + d * L + side * .6]), np.tile(UP, (4, 1)), np.tile(i, (4, 1)), [(0, 1, 2), (1, 3, 2)])
        versions.append((until, *o.joined()))
    return versions

def plants_last(m):
    """the game's own shape, as the last version"""
    V = [np.concatenate([a[..., :3], n, a[..., 3:]], 2).reshape(-1, 8) for (_, a), n in zip(m.parts, m.normals)]; S, f = [], 0
    for k, v in enumerate(V): S.append((rock.GAME + k, f, len(v))); f += len(v)
    return np.concatenate(V).astype('<f4'), np.arange(f, dtype='<u4'), S

def round_carpet(m):
    """as carpet, of a round one: rings about its middle, fringes all around"""
    (t, a), = m.parts; q = a.astype(float).reshape(-1, 5); n = unit(np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3])).sum(0); up = np.sign(n[1]) or 1
    lo, hi = q[:, :3].min(0), q[:, :3].max(0); r = np.full(3, np.hypot(q[:, 0], q[:, 2]).max()); c = np.array([0, hi[1], 0]); versions = []
    if len(a) != 10 or abs(np.hypot(q[:, 0], q[:, 2]) / r[0] - .5).min() < .49: raise ValueError('a carpet of another make')
    (u0, _), (u1, v1) = q[:, 3:].min(0), q[:, 3:].max(0); mid = q[np.hypot(q[:, 0], q[:, 2]) < 1][0, 3]
    def uv(p):                                              # ten slices, every second one the other way round
        s, w = np.hypot(p[:, 0], p[:, 2]) / r[0], np.arctan2(p[:, 2], p[:, 0]) / (2 * np.pi) * 10; k = abs((w + 1) % 2 - 1)
        return np.c_[mid + (u1 + (u0 - u1) * k - mid) * s.clip(0, 1), v1 * (1 - s.clip(0, 1))]
    for (until, _), (rings, k) in zip(UNTIL, ((26, 100), (12, 60), (4, 30), (0, 0))):
        if not rings: versions.append((until, *plants_last(m))); continue
        o = Out(); s, w = np.meshgrid(np.linspace(0, 1, rings + 1), np.arange(k) / k * 2 * np.pi, indexing='ij'); x, z = c[0] + s * r[0] * np.cos(w), c[2] + s * r[2] * np.sin(w)
        h = .6 + 1.7 * (1 - np.exp(-(1 - s) * r[0] / 7)) + (.45 * np.sin(x / 33 + 1.2 * np.sin(z / 41)) + .35 * np.sin(z / 27) + .8) * np.minimum((1 - s) * 9, 1) * .5; P = np.stack([x, hi[1] + h, z], -1)
        f = [(i * k + j, i * k + (j + 1) % k, (i + 1) * k + j, i * k + (j + 1) % k, (i + 1) * k + (j + 1) % k, (i + 1) * k + j) for i in range(rings) for j in range(k)]; f = np.array(f).reshape(-1, 3); p = P.reshape(-1, 3)
        g = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]); f = f[np.linalg.norm(g, axis=1) > 1e-6]; g = np.cross(p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]])
        if g[:, 1].sum() < 0: f, g = f[:, ::-1], -g
        nor = np.zeros_like(p); [np.add.at(nor, f[:, j], g) for j in range(3)]; nor[:k] = nor[:k].sum(0); o.put(rock.GAME, p, unit(nor), uv(p), f)
        rng = np.random.default_rng(6); e = np.linspace(0, 2 * np.pi, (900, 420, 0)[len(versions)], endpoint=False)
        for w in e:
            d = np.array([np.cos(w), 0, np.sin(w)]); b = c * [1, 0, 1] + d * r * [1, 0, 1] + [0, hi[1] + .8, 0]; L = rng.uniform(4, 6.5); go = unit(d + rng.normal(0, .15, 3) * [1, 0, 1] - [0, .1, 0]); s = np.array([-d[2], 0, d[0]]) * .55
            p = np.array([b - s, b + s, b + go * L - s * .5, b + go * L + s * .5]); i = np.array([(0, 1, 2), (1, 3, 2)]); i = i if np.cross(p[1] - p[0], p[2] - p[0])[1] > 0 else i[:, ::-1]; o.put(rock.GAME, p, np.tile([0., 1, 0], (4, 1)), uv(np.tile(c + (b - c) * .95, (4, 1))), i)
        v, i, subs = o.joined()
        if (np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * m.normals[0].sum(1)).sum() < 0: i = i.reshape(-1, 3)[:, ::-1].reshape(-1)      # as the game counts round
        versions.append((until, v, i, subs))
    return versions

def patched(f):
    """for models with stray triangles without a picture: they get that of the corners beside them, and f makes all of it"""
    def g(m):
        k = [i for i, (t, _) in enumerate(m.parts) if t]; r = copy.copy(m); r.parts, r.normals = [m.parts[i] for i in k], [m.normals[i] for i in k]; t0, a0 = r.parts[0]; q = a0.reshape(-1, 5)
        for (t, a), n in zip(m.parts, m.normals):
            if t: continue
            a = a.copy()
            for tri in a:
                d = np.linalg.norm(q[None, :, :3] - tri[:, None, :3], axis=2); one = q[d.min(0).argmin(), 3:]      # of several places in the picture that nearest to the others of this triangle
                for c, e in zip(tri, d): on = np.flatnonzero(e < e.min() + .01); c[3:] = q[on[np.linalg.norm(q[on, 3:] - one, axis=1).argmin()], 3:]
            r.parts[0] = (t0, np.concatenate([r.parts[0][1], a])); r.normals[0] = np.concatenate([r.normals[0], n])
        return [(u, v, i, [(rock.GAME + k[p - rock.GAME], a, n) for p, a, n in subs]) for u, v, i, subs in f(r)[:-1]] + [(1e9, *plants_last(m))]
    return g

def straw(m):
    """bales: the game's body, and stalks that stand out of it"""
    rng = np.random.default_rng(7); S = []
    for k, (t, a) in enumerate(m.parts):
        a = a.astype(float); high, broad = mrm.texture(t).shape[:2]; broad = broad > high; n = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]); area = np.linalg.norm(n, axis=1); n = unit(n) * np.sign((n * m.normals[k].mean(1)).sum(1))[:, None]
        for x in rng.choice(len(a), min(int(area.sum() / 2 / 90), 9000), p=area / area.sum()):
            r = rng.dirichlet((1, 1, 1)); p = r @ a[x]; e = np.linalg.lstsq(np.c_[a[x][1, 3:] - a[x][0, 3:], a[x][2, 3:] - a[x][0, 3:]], np.array([1., 0]) if broad else np.array([0, 1.]), rcond=None)[0]
            along = unit(e[0] * (a[x][1, :3] - a[x][0, :3]) + e[1] * (a[x][2, :3] - a[x][0, :3])); d = unit(along * rng.choice((-1, 1)) + np.cross(n[x], along) * rng.normal(0, .35) + n[x] * rng.uniform(.02, .35)); S.append((k, p[:3], d, n[x], p[3:], rng.uniform(5, 16)))
    rng.shuffle(S); versions = []
    for (until, _), base, share in zip(UNTIL, relief(m, 1.2, 40, bend=False), (1, .5, .2, 0)):
        o = Out(); wide = .42 / max(share, .1) ** .5
        for k, p, d, n, uv, L in S[:int(len(S) * share)]:
            s = unit(np.cross(d, n)) * wide; c = np.array([p - n * .4, p + d * L * .5 + n * .3, p + d * L - UP * L * .06]); o.put(rock.GAME + k, np.concatenate([c - s, c + s]), np.tile(n, (6, 1)), np.tile(uv, (6, 1)) + np.repeat(np.array([[0, 0], [0, .004]]), 3, 0), [(0, 3, 1), (3, 4, 1), (1, 4, 2), (4, 5, 2)])
        if not share: versions.append(base); continue
        v, i, sub = o.joined(); V, I, B = base[1:]; at = len(V); V = np.concatenate([V, v]); parts = {p: [I[f:f + c]] for p, f, c in B}
        for p, f, c in sub: parts[p].append(i[f:f + c] + at)
        J, sub, f = [], [], 0
        for p, x in parts.items(): x = np.concatenate(x); J.append(x); sub.append((p, f, len(x))); f += len(x)
        versions.append((until, V.astype('<f4'), np.concatenate(J).astype('<u4'), sub))
    return versions

def twigs(m, ends=520, thick=.3):
    """a bush without leaves: branches to the places its flat pictures show"""
    rng = np.random.default_rng(4); cloud = leafy.leaf_points(m.parts, 4000, rng); lo, hi = cloud.min(0), cloud.max(0); mid = (lo + hi) / 2; foot = np.array([mid[0], lo[1] - 4, mid[2]]) + rng.normal(0, .05 * (hi - lo)[0], (4, 3)) * [1, 0, 1]
    cloud = cloud[cloud[:, 1] > lo[1] + .12 * (hi - lo)[1]]; wood = leafy.branches(foot, leafy.spread(cloud, ends, rng), rng); versions = []
    for (until, _), k, least, wide in zip(UNTIL, (5, 4, 3, 3), (0, 0, 3, 8), (1, 1.1, 1.7, 2.6)):
        o = Out()
        for l, w in wood:
            if w[0] < least: continue
            r = thick * w ** .5 * wide; fir.tube(o, l, np.r_[r[:-1], r[-1] * .3], k, 60, 1, part=0)
        versions.append((until, *o.joined()))
    return versions

def heap(deep, soft): return lambda m: relief(m, deep, soft)
def square(deep, soft): return lambda m: relief(m, deep, soft, False)
BARE = ['HD_THIN_BARK']
OWN = {**{n: (heap(2.5, 10), []) for n in 'OC_SAECKE_01 OC_SAECKE_02 OC_SACK_V02 OC_SACK_V03'.split()}, 'ORC_SKULLSONFLOOR': (heap(3, 16), []),
       **{'NW_CITY_FIREPLACE_' + n: (square(3.5, 16), []) for n in ('NORMAL_01', 'LARGE_01', 'LARGE_02', 'LARGE_021')}, 'NW_MISC_GRAVESTONE_02': (square(2, 16), []), 'ADDON_DUNGEON_BROKENSTONE_03': (square(2.5, 12), []),
       **{'NW_MISC_STRAW_' + n: (straw, []) for n in ('GROUP_01', '01', '02')}, **{'NW_CITY_CARPET_0%d' % n: (carpet, []) for n in (1, 3)}, 'DT_CARPET_ROUND_01': (round_carpet, []), **{n: (auto, []) for n in ('NW_CITY_KNIGHT_ARMOR_01', 'ITAR_PAL_H', 'ITAR_PAL_M', 'ITAT_WARGFUR', 'NW_MISC_FIELDGRAVE_01')}, 'OC_MOB_BRAKER': (square(.7, 12), []), **{n: (patched(auto), []) for n in ('ITFO_BEER', 'ITFOMUTTON', 'ITFO_FISHSOUP')}, 'OW_NATURE_BUSH_01': (twigs, BARE), 'OW_LOB_BUSH_V5': (twigs, BARE)}
LOST = {'HELM', 'BDOG_BODY_V0'}            # named by the game's models, but in none of its archives: drawn plain
LEFT = {'ITFO_HONEY', 'ITMI_MOLERATLUBRIC', 'ITMI_ROCKCRYSTAL', 'ITMI_QUARTZ', 'ITMI_RUNEBLANK', 'EVT_WALLMOVER_01', 'EVT_SPAWN_01', 'COLDUMMY', 'VOBBOX', 'SPHERE', 'ICELANCE', 'MFX_FEAR4', 'DEMON_DIE', 'THUNDERSTORM_DOME', 'MAGICFRONTIER_OUT'}      # the honey pot's cloth is several layers with holes in one place: bent, they show through each other
SECRET = ('HIDDENDOOR', 'SECRETWALL', 'SECRETSTONE', 'MONASTERYWALL', 'LIFTGATEWALL', 'WHEELWALL')      # any relief would give them away
HARD = ('_CRYSTAL_', 'SPIKE', 'METALTHORNS', 'SHIPWRECK')                    # they lose their points, and hulls their planks
UNREAL = ('SKYDOME', 'PARTICEL', 'INVISIBLE', 'STAIRSALPHA')
def left(n): return n in LEFT or any(w in n for w in SECRET + HARD + UNREAL)
def kind(m):
    """whether there is anything to refine: few enough triangles, more than a flat sheet"""
    return not left(m.name) and bool(m.parts) and (m.name in OWN or 12 <= sum(len(a) for _, a in m.parts)) and sum(len(a) for _, a in m.parts) <= UNTIL[0][1] // 4 and all((t + '-C.TEX' in mrm.catalog() or not t and m.name in OWN or t in LOST and m.name in OWN) and np.isfinite(a).all() for t, a in m.parts)
def build(m):
    import rope                                             # which needs this one
    return rope.build(m) if rope.known(m) else (OWN.get(m.name, (auto, []))[0](m), 0)
def textures(n): return OWN[n][1] if n in OWN else []
