"""The water plant, which the game bends in the current: four flat strips with a painted stem become stems with curved leaves. Each corner
goes with a spot of its strip: the stem with the middle, a leaf from there towards the edge that it reaches for, as the current moves the two edges apart."""
import zlib
import numpy as np
import mrm, rock, bow
from fern import sheet
from leafy import unit

UNTIL = (1400, 4000, 1e9)                                   # cm
# a turn of the picture: where each leaf leaves the stem, where its tip is
LEAVES = [((.47, .20), (.385, .05)), ((.47, .53), (.385, .38)), ((.47, .87), (.375, .74)), ((.53, .14), (.655, .02)), ((.53, .37), (.655, .26)), ((.53, .61), (.68, .43)), ((.53, .87), (.665, .72))]
STEM = (.475, .525)

def strips(m):
    a = m.parts[0][1].astype(float)
    p, w = np.unique(a[..., :3].reshape(-1, 3).round(2), axis=0, return_inverse=True); w = w.reshape(-1, 3)
    pc = rock.pieces(w, len(p))[w[:, 0]]
    return [(a[pc == k], m.ids[0][pc == k]) for k in np.unique(pc)]

def spot(a, ids, u, v):
    """the three corners of the strip round (u, v) of the picture, and their shares"""
    uv = a[..., 3:].astype(float); p, e, f = uv[:, 0], uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    det = e[:, 0] * f[:, 1] - e[:, 1] * f[:, 0]; ok = np.flatnonzero(abs(det) > 1e-6)
    d, det = np.array([u, v]) - p[ok], det[ok]
    s, r = (d[:, 0] * f[ok, 1] - d[:, 1] * f[ok, 0]) / det, (e[ok, 0] * d[:, 1] - e[ok, 1] * d[:, 0]) / det
    k = np.argmin(np.maximum(0, -s) + np.maximum(0, -r) + np.maximum(0, s + r - 1))
    w = np.clip([1 - s[k] - r[k], s[k], r[k]], 0, None)
    return ids[ok[k]], w / w.sum()

def follow(p, height, a, ids, rest):
    """as bow.follow"""
    out = np.zeros(len(p), bow.BIND)
    for u, v in np.unique(height, axis=0):
        k = (height == [u, v]).all(1); at, w = spot(a, ids, u, v)
        q = np.round(w * 8192).astype(int); q[q.argmax()] += 8192 - q.sum()
        out['at'][k, :3], out['w'][k, :3], out['rest'][k] = at, q, p[k] - q @ rest[at] / 8192
    return out

def shaped(m, k):
    """[(corner points, normals, uv, triangles, what they follow)]"""
    out, rest = [], bow.poses(m)[0]
    for n, (a, ids) in enumerate(strips(m)):
        rng, at = np.random.default_rng(zlib.crc32(('%s %d' % (m.name, n)).encode())), sheet(a)
        lo, hi = a[..., 4].min(), a[..., 4].max()
        P, N, U, T, H = [], [], [], [], []
        def add(p, nn, uv, t, height):
            T.append(np.asarray(t) + sum(map(len, P))); P.append(p); N.append(nn); U.append(uv); H.append(height)
        line = lambda v: np.array([at((.5, x)) for x in np.atleast_1d(v)])
        def frame(v):
            along = unit(line(v - .04) - line(v + .04))[0]      # up the stem: v grows downwards
            side = unit((at((.62, v)) - at((.38, v)))[None])[0]; side = unit((side - along * (side @ along))[None])[0]
            return along, side, np.cross(along, side)
        wide = np.linalg.norm(at((.62, (lo + hi) / 2)) - at((.38, (lo + hi) / 2))) / .24        # cm per unit of u
        tall = np.linalg.norm(np.diff(line(np.linspace(lo, hi, 40)), axis=0), axis=1).sum() / (hi - lo)
        # the stem
        v, s = np.linspace(lo + .01, hi - .01, (46, 20)[k]), (6, 3)[k]
        c, r = line(v), .022 * wide * np.clip((v - lo) / (hi - lo) * 1.6 + .25, .25, 1)
        f, ang = [frame(x) for x in v], np.arange(s + 1) / s * 2 * np.pi
        d = np.stack([np.cos(ang)[:, None] * f[i][1] + np.sin(ang)[:, None] * f[i][2] for i in range(len(v))])
        uv = np.stack([np.broadcast_to(STEM[0] + (STEM[1] - STEM[0]) * abs(np.linspace(-1, 1, s + 1)), (len(v), s + 1)), np.broadcast_to(v[:, None], (len(v), s + 1))], -1)
        g = np.arange(len(v) * (s + 1)).reshape(len(v), s + 1)
        q = np.stack([g[:-1, :-1], g[1:, :-1], g[1:, 1:], g[:-1, 1:]], -1).reshape(-1, 4)
        add((c[:, None] + d * r[:, None, None]).reshape(-1, 3), d.reshape(-1, 3), uv.reshape(-1, 2), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), np.c_[np.full(len(v) * (s + 1), .5), np.repeat(v, s + 1)])
        # the leaves: the painted one, and one more turned round the stem
        steps = (4, 2)[k]
        for turn_ in np.floor(np.arange(np.floor(lo), np.ceil(hi))):
            for base, tip in LEAVES:
                v0 = base[1] + turn_
                if not lo + .12 < v0 < hi - .02: continue
                along, side, out_ = frame(v0)
                for extra in range((3, 2)[k]):
                    z = rng.normal(0, .35) + (0, 1.5, -1.6)[extra]; sg = np.sign(tip[0] - .5)
                    away = unit((side * sg * np.cos(z) + out_ * np.sin(z))[None])[0]
                    long_ = np.hypot((tip[0] - base[0]) * wide, (tip[1] - base[1]) * tall) * rng.uniform(1.15, 1.5) * (1, .9, .9)[extra]
                    rise = np.arctan2((base[1] - tip[1]) * tall, abs(tip[0] - base[0]) * wide)
                    t = np.linspace(0, 1, steps + 1); bend = rise + .35 - .8 * t
                    step_ = np.stack([np.cos(bend), np.sin(bend)], 1); path = np.concatenate([[[0, 0]], np.cumsum((step_[1:] + step_[:-1]) / 2, 0)]) * long_ / steps
                    mid = line(v0)[0] + path[:, :1] * away + path[:, 1:] * along
                    w = (.27, .32)[k] * long_ * np.sin(np.pi * np.clip(t * .86 + .10, 0, 1)) ** .8; w[-1] = .01
                    flat, face_ = -step_[:, 1:] * away + step_[:, :1] * along, np.cross(along, away); roll = rng.normal(0, .45)
                    over, nn = flat * np.cos(roll) + face_ * np.sin(roll), face_ * np.cos(roll) - flat * np.sin(roll)     # its broad side to the front, as painted
                    p = np.stack([mid - over * w[:, None] + nn * (w * .3)[:, None], mid, mid + over * w[:, None] + nn * (w * .3)[:, None]], 1)
                    dn = np.stack([unit(nn + over * .35), nn, unit(nn - over * .35)], 1)
                    a0, a1 = np.array(base), np.array(tip); ln = a1 - a0; cr = np.array([-ln[1], ln[0]]); s_ = .1 + .72 * t
                    uv = np.stack([a0 + ln * s_[:, None] + cr * (x * .16 * np.sin(np.pi * np.clip(t * .8 + .12, 0, 1)))[:, None] for x in (-1, 0, 1)], 1) + [0, turn_]
                    g = np.arange(3 * (steps + 1)).reshape(-1, 3); q = np.stack([g[:-1, :-1], g[1:, :-1], g[1:, 1:], g[:-1, 1:]], -1).reshape(-1, 4); tr = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])
                    for face in (1, -1): add(p.reshape(-1, 3), dn.reshape(-1, 3) * face, uv.reshape(-1, 2), tr if face > 0 else tr[:, ::-1], np.c_[np.repeat(.5 + .21 * sg * np.cos(z) * t, 3), np.full(3 * (steps + 1), v0)])
        out.append((np.concatenate(P), np.concatenate(N), np.concatenate(U), np.concatenate(T), follow(np.concatenate(P), np.concatenate(H), a, ids, rest)))
    return out

def one_mesh(m, k):
    S, at, V, T, B = shaped(m, k), 0, [], [], []
    for p, n, u, t, b in S: V.append(np.c_[p, n, u]); T.append(t + at); B.append(b); at += len(p)
    v, t = np.concatenate(V), np.concatenate(T)
    # the way round of the game's own triangles
    a, g = m.parts[0][1][..., :3].astype(float), m.normals[0].astype(float)
    own = np.sign((np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]) * g.sum(1)).sum()) or 1
    f = (np.cross(v[t[:, 1], :3] - v[t[:, 0], :3], v[t[:, 2], :3] - v[t[:, 0], :3]) * v[t, 3:6].sum(1)).sum(1) * own < 0
    t[f] = t[f][:, ::-1]
    return v, t, np.concatenate(B)

def build(m):
    V = []; m.binds = []
    for k in (0, 1):
        v, t, b = one_mesh(m, k)
        V.append((UNTIL[k], v.astype('<f4'), t.reshape(-1).astype('<u4'), [(rock.GAME, 0, t.size)])); m.binds.append(b)
    v = bow.version(UNTIL[2], bow.own(m)); m.binds.append(v[4])
    return V + [v[:4]], 0
def kind(m): return len(m.parts) == 1 and m.parts[0][0] == 'MOWOBUSH05' and all(np.ptp(a[..., 4]) > 1 and len(a) > 9 for a, _ in strips(m))
MODELS = [n for n in ('WATERPLANT_1',) if n + '.MMB' in mrm.catalog()]
mrm.MADE.update({n: bow.Morph for n in MODELS})

def covered(p, t, uv=None):
    """how many cells it covers from the front, 1.5 cm each"""
    if uv is None: solid = None
    else: al = mrm.texture('MOWOBUSH05')[..., 3]; h, w = al.shape
    q = np.random.default_rng(1).random((len(t), 120, 2)); q = np.where(q.sum(2)[..., None] > 1, 1 - q, q); q = np.concatenate([1 - q.sum(2, keepdims=True), q], 2)
    x = np.einsum('nsk,nkc->nsc', q, p[t]).reshape(-1, 3)
    if uv is not None:
        u = np.einsum('nsk,nkc->nsc', q, uv[t]).reshape(-1, 2)
        x = x[al[(u[:, 1] % 1 * h).astype(int) % h, (u[:, 0] % 1 * w).astype(int) % w] >= 128]
    return len(np.unique(np.floor(x[:, :2] / 1.5), axis=0))
def faults(m, versions):
    """what is wrong with it, at rest and as the current bends it"""
    bad, P, ids = [], bow.poses(m), np.concatenate(m.ids)
    (_, a), = m.parts; was = covered(a[..., :3].reshape(-1, 3).astype(float), np.arange(a.size // 5).reshape(-1, 3), a[..., 3:].reshape(-1, 2).astype(float))
    for k, ((_, v, i, _), b) in enumerate(zip(versions, m.binds)):
        def say(x): bad.append('%s version %d: %s' % (m.name, k, x))
        t = i.reshape(-1, 3).astype(int)
        if len(b) != len(v) or t.max() >= len(v) or not np.isfinite(v).all() or not np.isfinite(b['rest']).all() or (b['w'].astype(int).sum(1) != 8192).any() or b['at'].max() >= m.vertices: say('what it follows'); continue
        if len(t) > (14000, 4500, 200)[k]: say('%d triangles' % len(t))
        if np.linalg.norm(bow.followed(b, P[0]) - v[:, :3], axis=1).max() > .01: say('at rest it lies elsewhere')
        if (abs(np.linalg.norm(v[:, 3:6], axis=1) - 1) > .02).any(): say('sides that face nowhere')
        if k == 2: continue
        f = np.cross(v[t[:, 1], :3] - v[t[:, 0], :3], v[t[:, 2], :3] - v[t[:, 0], :3]); g = np.cross(P[0][ids[:, 1]] - P[0][ids[:, 0]], P[0][ids[:, 2]] - P[0][ids[:, 0]])
        size = np.linalg.norm(f, axis=1)
        if size[(f * v[t, 3:6].sum(1)).sum(1) * (g * m.normals[0].sum(1)).sum() < 0].sum() > .03 * size.sum(): say('sides turned round')
        now = covered(v[:, :3].astype(float), t, v[:, 6:].astype(float))
        if now < .9 * was: say('covers %.2f of the painted one' % (now / was))
        near = []                                           # each corner of the strips and what stands next to it, nearer the calm middle: about half as far off; a stiff plant is as far off as they go
        for c in np.unique(ids): d = np.linalg.norm(v[:, :3] - P[0][c], axis=1); near.append(d.argmin())
        near = np.array(near); c = np.unique(ids)
        for q in P[1:]:
            x = bow.followed(b, q)
            went, want = x[near] - v[near, :3], q[c] - P[0][c]
            if np.linalg.norm(went - want, axis=1).mean() > .65 * np.linalg.norm(want, axis=1).mean() + .3: say("it does not go with the game's"); break
            if max(abs(x[t].min((0, 1)) - q[ids].min((0, 1))).max(), abs(x[t].max((0, 1)) - q[ids].max((0, 1))).max()) > 12: say("it does not bend with the game's"); break
            if (np.linalg.norm(x[t] - x[np.roll(t, -1, 1)], axis=2) - 1.6 * np.linalg.norm(v[t, :3] - v[np.roll(t, -1, 1), :3], axis=2)).max() > 1.5: say('torn apart when it bends'); break
    return bad
def damaged(m, versions):
    """[what was done to it, versions, binds] for the self-test"""
    b = [x.copy() for x in m.binds]; heavy = [x.copy() for x in b]; heavy[0]['w'][5, 0] += 50
    stiff = [x.copy() for x in b]
    for x, v in zip(stiff, versions): x['w'] = 0; x['w'][:, 0] = 8192; x['at'] = 0; x['rest'] = v[1][:, :3] - bow.poses(m)[0][0]
    def but(change): return [(u, *change(v.copy(), i.copy().reshape(-1, 3)), s) for u, v, i, s in versions]
    def holes(v, i): v[:, 6] = .1; return v, i.reshape(-1)
    def unlit(v, i): v[:, 3:6] = 0; return v, i.reshape(-1)
    return [('stiff', versions, stiff), ('too heavy', versions, heavy), ('turned inside out', but(lambda v, i: (v, i[:, ::-1].reshape(-1))), b), ('moved', but(lambda v, i: (v + [3, 0, 0, 0, 0, 0, 0, 0], i.reshape(-1))), b),
            ('thinned out', but(lambda v, i: (v, i[:len(i) * 2 // 3].reshape(-1))), b), ('holes of the picture', but(holes), b), ('without directions', but(unlit), b)]
