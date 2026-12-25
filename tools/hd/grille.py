"""Iron grilles that the game paints on one flat sheet: gates, a well's cover. Here each painted bar is one of iron, those that stand in front of
those that lie, a rivet where they cross."""
import copy
import numpy as np
import mrm, rock
from board import unit

UNTIL = (700, 1800, 4000, 1e9)
MOST = (12000, 4500, 2500)                                       # triangles of the bars
# where the bars lie in the picture (middle, width): those along v, those along u
BARS = {'OCODFLGATELI': ([(.211, .072), (.461, .072), (.709, .066), (.956, .062)], [(.036, .06), (.285, .062), (.541, .062), (.795, .062)]),
        'OCODFLGATEMI': ([(.211, .08), (.459, .08), (.709, .08), (.953, .08)], [(.040, .066), (.289, .08), (.535, .066), (.793, .08)])}

def sheets(a):
    """[(which triangles, what turns (1, u, v) into a place, outline in (u, v), turned the way it goes round)] of the flat grilles among them (n x 3 x (x y z u v)); of two back to back the first"""
    if not np.isfinite(a).all(): raise ValueError('its game file holds invalid numbers')
    a = a.astype(float); size = np.linalg.norm(np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]), axis=1); n = unit(np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3])); left_, out = [j for j in range(len(a)) if size[j] > 1e-3], []       # what has no area is no sheet
    one = lambda q: np.c_[np.ones(q.size // 5), q.reshape(-1, 5)[:, 3:]]
    while left_:
        i = left_[0]; uv = a[i, :, 3:]
        if abs(np.linalg.det(np.c_[np.ones(3), uv])) < 1e-3: left_.remove(i); continue                      # its rim: one colour
        M = np.linalg.solve(one(a[i]), a[i, :, :3])
        on = [j for j in left_ if j == i or n[j] @ n[i] > .99 and abs(one(a[j]) @ M - a[j, :, :3]).max() < 1.5]; left_ = [j for j in left_ if j not in on]
        if abs(unit(M[1]) @ unit(M[2])) > .08: continue
        q = a[on][..., 3:].reshape(-1, 2); H = hull(q); area = lambda p: abs(cross2(p[1:-1] - p[0], p[2:] - p[0]).sum()) / 2
        if len(H) < 3 or area(H) > 1.05 * sum(area(t) for t in a[on][..., 3:]): continue                    # not one piece
        out.append((on, M, H))
    def place(s): x = np.c_[np.ones(len(s[2])), s[2]] @ s[1]; return x.mean(0), np.sort(x, 0)
    kept, behind = [], []
    for s in out:
        c, x = place(s); twin = [k for k in kept if abs(n[k[0][0]] @ n[s[0][0]]) > .99 and np.linalg.norm(place(k)[0] - c) < 9 and len(place(k)[1]) == len(x) and abs(place(k)[1] - x).max() < 9]
        (behind if twin else kept).append(s)
    return kept, sorted(j for s in kept + behind for j in s[0])

def cross2(a, b): return a[..., 0] * b[..., 1] - a[..., 1] * b[..., 0]

def hull(q):
    """the convex outline"""
    q = np.unique(q.round(4), axis=0); half = []
    for P in (q, q[::-1]):
        h = []
        for p in P:
            while len(h) > 1 and cross2(h[-1] - h[-2], p - h[-2]) <= 1e-7: h.pop()
            h.append(p)
        half += h[:-1]
    return np.array(half)

def within(H, a, c):
    """from where to where the line with coordinate a = c runs inside the outline"""
    x = []
    for p, q in zip(H, np.roll(H, -1, 0)):
        if (p[a] - c) * (q[a] - c) <= 0 and p[a] != q[a]: x.append(p[1 - a] + (q[1 - a] - p[1 - a]) * (c - p[a]) / (q[a] - p[a]))
    return (min(x), max(x)) if x else (0, 0)

def flat(m): return [(k, *sheets(a)) for k, (t, a) in enumerate(m.parts) if t in BARS]
def kind(m): return any(s for _, s, _ in flat(m))

def rest(m):
    """the model without them, and which of its parts are left"""
    r = copy.copy(m); r.parts, r.normals, at = [], [], []; off = {k: set(j) for k, _, j in flat(m)}
    for k, ((t, a), n) in enumerate(zip(m.parts, m.normals)):
        stay = [j for j in range(len(a)) if j not in off.get(k, ())]
        if stay: r.parts.append((t, a[stay])); r.normals.append(n[stay]); at.append(k)
    return r, at

def bar(o, g, M, N, along, c, w, H, side, level, rng):
    """one bar: along 0: its length runs along v; c: middle; side: +1 in front"""
    a, b = (1, 2) if along == 0 else (2, 1); lo, hi = H.min(0), H.max(0); x0, x1 = max(c - w / 2, lo[a - 1]), min(c + w / 2, hi[a - 1])
    if x1 - x0 < .3 * w: return
    y0, y1 = within(H, a - 1, (x0 + x1) / 2)
    if (y1 - y0) * np.linalg.norm(M[b]) < 1: return
    X, Y = unit(M[a]), unit(M[b]); lx, ly = np.linalg.norm(M[a]), np.linalg.norm(M[b]); h = (x1 - x0) / 2 * lx; thick = .3 * w * lx; mid = M[0] + M[a] * (x0 + x1) / 2 + N * side * thick * .5
    if level < 3: e = min(.22 * h, .4 * thick); P = np.array([(-h, -thick / 2 + e), (-h + e, -thick / 2), (h - e, -thick / 2), (h, -thick / 2 + e), (h, thick / 2 - e), (h - e, thick / 2), (-h + e, thick / 2), (-h, thick / 2 - e)])
    else: P = np.array([(-h, -thick / 2), (h, -thick / 2), (h, thick / 2), (-h, thick / 2)])
    k = max(1, int((y1 - y0) * ly / 22)) if level == 0 else 1; Q = np.roll(P, -1, 0); F = np.stack([P, Q], 1); D = Q - P; fn = np.c_[D[:, 1], -D[:, 0]]; fn /= np.linalg.norm(fn, axis=1)[:, None]
    s = np.linspace(y0, y1, k + 1); worn_ = rng.normal(0, .02 * h, (k + 1, 2)) if k > 1 else np.zeros((k + 1, 2)); worn_[[0, -1]] = 0
    at = mid + M[b] * s[:, None]; at = at + worn_[:, :1] * X + worn_[:, 1:] * N
    place = at[:, None, None] + F[None, ..., :1] * X + F[None, ..., 1:] * N                                    # length x faces x 2 x 3
    nor = np.broadcast_to((fn[:, :1] * X + fn[:, 1:] * N)[None, :, None], place.shape)
    across = (x0 + x1) / 2 + F[..., 0] / lx * .8 + np.where(abs(np.diff(F[..., 0], axis=1)) < 1e-6, -np.sign(F[..., :1][:, 0]) * np.array([[0, .22 * h / lx]]), 0)      # its narrow side shows the edge of the bar
    uv = np.zeros(place.shape[:3] + (2,)); uv[..., a - 1] = across[None]; uv[..., b - 1] = s[:, None, None]
    n = len(F); i0 = (np.arange(k)[:, None] * n + np.arange(n)[None]) * 2; one = np.stack([i0, i0 + 1, i0 + 2 * n + 1, i0, i0 + 2 * n + 1, i0 + 2 * n], -1).reshape(-1, 3)
    V, U, W = place.reshape(-1, 3), nor.reshape(-1, 3), uv.reshape(-1, 2); f = np.cross(V[one[0, 1]] - V[one[0, 0]], V[one[0, 2]] - V[one[0, 0]])
    o.put(g, V, U, W, one if f @ U[one[0, 0]] > 0 else one[:, ::-1])
    for end, way in ((0, -1), (-1, 1)):                      # its two ends
        E = at[end] + P[:, :1] * X + P[:, 1:] * N; I = np.array([(0, j, j + 1) for j in range(1, len(P) - 1)]); f = np.cross(E[1] - E[0], E[2] - E[0]); uv = np.zeros((len(P), 2)); uv[:, a - 1] = (x0 + x1) / 2 + P[:, 0] / lx * .7; uv[:, b - 1] = s[end] - way * (P[:, 1] + thick / 2) / ly
        o.put(g, E, np.tile(way * Y, (len(P), 1)), uv, I if f @ Y * way > 0 else I[:, ::-1])

def rivet(o, g, at, N, X, Y, r, uv, du, k):
    """a flat round head"""
    t = np.arange(k) / k * 2 * np.pi; ring = np.cos(t)[:, None] * X + np.sin(t)[:, None] * Y; V = [at + N * r * .55]; n = [N]; W = [uv]
    for q, hgt, up in ((.62, .42, .75), (1, -.05, .15)): V += list(at + ring * r * q + N * r * hgt); n += list(unit(ring * (1 - up) + N * up)); W += list(uv + np.c_[np.cos(t), np.sin(t)] * du * q)
    I = [(0, 1 + j, 1 + (j + 1) % k) for j in range(k)] + [x for j in range(k) for x in ((1 + j, 1 + k + j, 1 + k + (j + 1) % k), (1 + j, 1 + k + (j + 1) % k, 1 + (j + 1) % k))]; I = np.array(I); V = np.array(V)
    o.put(g, V, np.array(n), np.array(W), I if np.cross(V[1] - V[0], V[2] - V[0]) @ N > 0 else I[:, ::-1])

def inside(H, c, d): x = within(H, 0, c); return x[0] < d < x[1]

def iron(o, k, t, M, H, level):
    N = unit(np.cross(M[1], M[2])); g = rock.GAME + k; up, lying = BARS[t]; lx, ly = np.linalg.norm(M[1]), np.linalg.norm(M[2]); lo, hi = H.min(0), H.max(0); rng = np.random.default_rng(8)
    every = lambda B, a: [(c + z, w) for z in range(int(np.floor(lo[a])) - 1, int(np.ceil(hi[a])) + 1) for c, w in B if lo[a] - w / 2 < c + z < hi[a] + w / 2]
    for c, w in every(up, 0): bar(o, g, M, N, 0, c, w, H, 1, level, rng)
    for c, w in every(lying, 1): bar(o, g, M, N, 1, c, w, H, -1, level, rng)
    if level > 1: return                                    # 0: worn bars and round rivets, 1: simpler ones, 2: bare bars, 3: without bevels
    for c, w in every(up, 0):
        for d, x in every(lying, 1):
            if not inside(H, c, d): continue
            r = .2 * w * lx; at = M[0] + M[1] * c + M[2] * d
            for way, th in ((1, .3 * w * lx), (-1, .3 * x * ly)): rivet(o, g, at + N * way * th, N * way, unit(M[1]), unit(M[2]), r, np.array([c, d]), np.array([r / lx, r / ly]), (8, 5)[level])

def frame(r):
    """what is not grille, as it would be made without it"""
    import odds, worn
    for f in (lambda: worn.build(r)[0] if r.name in worn.MODELS else 0, lambda: odds.build(r)[0] if sum(len(a) for _, a in r.parts) >= 12 else 0):
        try: V = f()
        except Exception: V = 0
        if V: return V
    return [(1e9, *odds.plants_last(r))]

def build(m):
    import odds
    r, at = rest(m); V = frame(r) if r.parts else []; versions = []
    for far, until in enumerate(UNTIL[:3]):
        for level in range((0, 1, 3)[far], 4):               # as fine as the budget allows
            o = odds.Out()
            for k, S, _ in flat(m):
                for _, M, H in S: iron(o, k, m.parts[k][0], M, H, level)
            if sum(len(x) for _, i in o.d.values() for x in i) <= MOST[far]: break
        if V:
            _, v, i, subs = next(x for x in V if until <= x[0])
            for p, f, n in subs:
                if not n: continue
                j, back = np.unique(i[f:f + n], return_inverse=True); o.put(rock.GAME + at[p - rock.GAME] if p >= rock.GAME else p, v[j, :3], v[j, 3:6], v[j, 6:], back.reshape(-1, 3))
        versions.append((until, *o.joined()))
    return versions + [(1e9, *odds.plants_last(m))], 0

def faults(m, versions):
    """what is wrong with it: seen from the front each version covers what the picture does"""
    bad = []; r, at = rest(m); g = np.concatenate([a[..., :3] for _, a in m.parts]).reshape(-1, 3)
    for v, (_, x, i, subs) in enumerate(versions[:-1]):
        def say(t): bad.append('%s version %d: %s' % (m.name, v, t))
        if not np.isfinite(x).all() or abs(np.linalg.norm(x[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals'); continue
        if max((g.min(0) - x[:, :3].min(0)).max(), (x[:, :3].max(0) - g.max(0)).max()) > 14: say('it bulges out')
        for k, S, _ in flat(m):
            t = [x[i[f:f + n]].reshape(-1, 3, 8) for p, f, n in subs if p == rock.GAME + k and n]
            if not S: continue
            if not t: say('shows 0 % of the picture'); continue
            t = np.concatenate(t).astype(float); pic = mrm.texture(m.parts[k][0])[..., 3] > 127; h, w = pic.shape
            t = t[abs(cross2(t[:, 1, 6:] - t[:, 0, 6:], t[:, 2, 6:] - t[:, 0, 6:])) > 1e-7]                      # not its rim of one colour
            if not len(t): say('shows 0 % of the picture'); continue
            f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3])
            if ((f * t[..., 3:6].sum(1)).sum(1) < 0).mean() > .001: say('sides turned round')
            uv = (t[..., 6:].mean(1) % 1 * [w, h]).astype(int)
            if not pic[uv[:, 1].clip(0, h - 1), uv[:, 0].clip(0, w - 1)].mean() > .97: say('holes of the picture on the bars')
            for _, M, H in S:
                N = unit(np.cross(M[1], M[2])); q = np.random.default_rng(3).uniform(H.min(0), H.max(0), (700 if len(S) < 4 else 300, 2)); q = q[[all(cross2(b - a, p - a) >= 0 for a, b in zip(H, np.roll(H, -1, 0))) or all(cross2(b - a, p - a) <= 0 for a, b in zip(H, np.roll(H, -1, 0))) for p in q]]
                P = np.linalg.pinv(np.c_[M[1], M[2]]); near = abs((t[..., :3] - M[0]) @ N).max(1) < 20; c = (t[near][..., :3] - M[0]) @ P.T; c = c[abs(cross2(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0])) > 1e-9]
                d = cross2(c[:, 1] - c[:, 0], c[:, 2] - c[:, 0]); on = np.array([(((cross2(c[:, 1] - c[:, 0], p - c[:, 0]) * d >= 0) & (cross2(c[:, 2] - c[:, 1], p - c[:, 1]) * d >= 0) & (cross2(c[:, 0] - c[:, 2], p - c[:, 2]) * d >= 0))).any() for p in q])
                p = (q % 1 * [w, h]).astype(int); want = pic[p[:, 1].clip(0, h - 1), p[:, 0].clip(0, w - 1)]
                if (on == want).mean() < .86: say('shows %d %% of the picture' % (100 * (on == want).mean()))
        for (t, a), k in zip(r.parts, at):                   # and what holds it is there
            if t in BARS: continue
            y = [x[i[f:f + n], :3].reshape(-1, 3, 3) for p, f, n in subs if p == rock.GAME + k and n]; was, now = whereabouts(a[..., :3].astype(float)), whereabouts(np.concatenate(y).astype(float)) if y else None; big = max(np.ptp(a[..., :3].reshape(-1, 3), axis=0).max(), 1)
            if now is None or abs(now[0] - was[0]).max() > min(1.5 + .01 * big, 4) or not .75 < now[1] / max(was[1], 1e-6) < 1.6: say('%s is not where it was' % (t or 'a part without a picture'))
    return bad

def whereabouts(t):
    """the middle of these triangles and how much surface they have"""
    w = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1); return (t.mean(1) * w[:, None]).sum(0) / max(w.sum(), 1e-9), w.sum()

def damaged(m, versions):
    """[what was done to it, what is said of it, versions] for the self-test"""
    def but(change): return [(u, *change(v.copy(), i.copy().reshape(-1, 3)), s) for u, v, i, s in versions[:-1]] + versions[-1:]
    def aside(v, i): v[:, :3] += 9 * unit(np.ptp(v[:, :3], axis=0) > 5); return v, i.reshape(-1)
    def picture(v, i): v[:, 6:] += .37; return v, i.reshape(-1)
    def away(v, i): v[i[::2, 1]] = v[i[::2, 0]]; return v, i.reshape(-1)
    grid = {rock.GAME + k for k, *_ in flat(m)}; k, S, _ = flat(m)[-1]; _, M, H = S[-1]; N = unit(np.cross(M[1], M[2])); P = np.linalg.pinv(np.c_[M[1], M[2]])
    def panel(v, i, s):                                      # the last of its sheets
        i = i.copy()
        for p, f, n in s:
            t = v[i[f:f + n], :3].reshape(-1, 3, 3) - M[0]; q = t.mean(1) @ P.T
            if p == rock.GAME + k: j = i[f:f + n].reshape(-1, 3); j[(abs(t @ N).max(1) < 9) & (q > H.min(0) - .05).all(1) & (q < H.max(0) + .05).all(1)] = j[0, 0]
        return v, i
    def others(change):
        def f(v, i, s):
            v, i = v.copy(), i.copy()
            for p, a, n in s:
                if p not in grid: change(v, i, a, n)
            return v, i
        return f
    def gone(v, i, a, n): i[a:a + n] = i[a]
    def shifted(v, i, a, n): v[np.unique(i[a:a + n]), :3] += 6
    part = lambda f: [(u, *f(v, i, s), s) for u, v, i, s in versions[:-1]] + versions[-1:]; more = [('one panel gone', 'of the picture', part(panel))]
    if any(p not in grid for p, _, n in versions[0][3] if n): more += [('what holds it gone', 'not where it was', part(others(gone))), ('what holds it moved', 'not where it was', part(others(shifted)))]
    return more + [('moved', 'of the picture', but(aside)), ('turned inside out', 'sides turned', but(lambda v, i: (v, i[:, ::-1].reshape(-1)))), ('another place in the picture', 'holes', but(picture)), ('half of it gone', 'of the picture', but(away))]
