"""The stack of firewood: its log ends are painted on two flat sides by the game; here each stands out a little, bark around it."""
import numpy as np
import rock
from leafy import unit

UNTIL = (700, 1800, 9000, 1e9)                               # cm, times the size
MODEL = 'OC_FIREWOOD_V3'
PICTURE, BARK = 'NW_MISC_HOLZSTAPEL_01', 'NW_NATURE_BARK_04'
# in 1024ths of the picture, which repeats: across, down, half width, half height
ROUND = [(11,13,97,97),(158,53,62,61),(307,11,90,81),(437,134,88,102),(577,95,85,92),(805,22,84,79),(911,175,109,110),(84,172,81,79),(259,187,91,99),
 (733,140,70,61),(664,204,30,38),(557,293,107,111),(751,276,83,72),(368,298,80,65),(-2,298,60,68),(450,410,62,60),(368,491,53,57),(282,485,26,26),
 (549,508,73,83),(676,463,55,56),(430,593,68,62),(753,565,86,72),(932,611,70,80),(111,532,40,36),(55,618,51,53),(235,600,99,93),(581,699,112,112),
 (423,711,46,55),(760,713,71,59),(111,734,74,71),(897,771,84,81),(293,784,100,94),(-6,822,68,70),(-8,705,41,42),(-1,548,37,37),(12,450,53,56),
 (154,910,116,110),(317,919,40,40),(469,902,113,109),(736,881,109,111),(913,931,81,74),(617,974,50,52)]
SPLIT = [[(60,303),(250,305),(300,360),(340,425),(250,452),(190,468),(60,490),(22,380)], [(707,400),(935,292),(966,350),(985,515),(865,520),(800,480)]]

def ends(n):
    """outlines, n points each, clockwise in the picture"""
    a = np.arange(n) / n * 2 * np.pi
    out = [np.array([x, y]) + .985 * np.stack([w * np.cos(a), h * np.sin(a)], -1) for x, y, w, h in ROUND]
    for q in SPLIT:
        q = np.array(q, float); d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.r_[q, q[:1]], axis=0), axis=1))]
        t = np.arange(n) / n * d[-1]; out.append(np.stack([np.interp(t, d, np.r_[q[:, c], q[:1, c]]) for c in (0, 1)], -1))
    return [x / 1024 for x in out]

def on(side, uv):
    """points of the picture -> places on this side of the stack, nan where it does not reach. side: n x 3 x 5"""
    out = np.full((len(uv), 3), np.nan)
    for t in side:
        E = np.stack([t[1, 3:] - t[0, 3:], t[2, 3:] - t[0, 3:]], 1)
        if abs(np.linalg.det(E)) < 1e-9: continue
        w = np.linalg.solve(E, (uv - t[0, 3:]).T)
        ok = (w[0] > -1e-3) & (w[1] > -1e-3) & (w.sum(0) < 1.001)
        out[ok] = t[0, :3] + w.T[ok] @ (t[1:, :3] - t[0, :3])
    return out

def outline(side):
    """the edges of this side in the picture: n x 2 x 2"""
    n = {}
    for t in side[..., 3:].astype(float):
        for c in range(3):
            e = t[[c, (c + 1) % 3]]; n.setdefault(tuple(sorted(map(tuple, e.round(4)))), []).append(e)
    return np.array([e[0] for e in n.values() if len(e) == 1])

def held(w, edges):
    """w moved to the nearest place on an outline, and how far that is"""
    a, d = edges[:, 0], edges[:, 1] - edges[:, 0]
    t = np.clip(((w[:, None] - a) * d).sum(2) / np.maximum((d * d).sum(1), 1e-12), 0, 1)
    q = a + t[..., None] * d; far = np.linalg.norm(q - w[:, None], axis=2); k = far.argmin(1); i = np.arange(len(w))
    return q[i, k], far[i, k]

def standing(side, out, v, seed):
    """-> the ends (in the picture of the logs) and what is around them (bark): n x 3 x (place, normal, picture), corners to the left"""
    n = (20, 12, 7)[v]; caps, bark = [], []
    way = unit(out.sum(0)); u = side[..., 3:].reshape(-1, 2)
    scale = np.sqrt(np.linalg.norm(np.cross(side[:, 1, :3] - side[:, 0, :3], side[:, 2, :3] - side[:, 0, :3]), axis=1).sum() / abs(np.linalg.det(side[:, 1:, 3:] - side[:, :1, 3:])).sum())
    edges, ground = outline(side), side[..., 1].min() + 4
    def reaches(w):                                          # the same logs in every version: asked of a fine outline
        if np.isnan(on(side, w.mean(0)[None])).any(): return False
        w = w[np.isnan(on(side, w)[:, 0])]
        if not len(w): return True
        q, far = held(w, edges)
        return not ((far > .05) & (on(side, q)[:, 1] > ground)).any()
    for j, (q, fine) in enumerate(zip(ends(n), ends(48))):
        for a in range(int(np.floor(u[:, 0].min())) - 1, int(np.ceil(u[:, 0].max())) + 1):
            for b in range(int(np.floor(u[:, 1].min())) - 1, int(np.ceil(u[:, 1].max())) + 1):
                if not reaches(fine + [a, b]): continue
                w = q + [a, b]; middle = (fine + [a, b]).mean(0); p = on(side, w); mid = on(side, middle[None])[0]
                off = np.isnan(p[:, 0])                      # beyond the stack: held at its outline, or where it meets the ground
                if off.any():
                    w[off] = held(w[off], edges)[0]; p[off] = on(side, w[off])
                h = 1.2 + 4.5 * rock.hashed(np.array([[j, a, b]]), seed)[0, 0]
                c = np.r_[p, mid[None]]; wide = np.linalg.norm(p - mid, axis=1).mean()
                edge = min(.6, .12 * wide) if v == 0 else 0
                inner = mid + (p - mid) * (1 - edge / wide)
                R = [p - way * .3, p + way * (h - edge)] + ([inner + way * h] if edge else [])
                radial = unit(p - mid - ((p - mid) @ way)[:, None] * way)
                N = [radial, radial] + ([way * .7 + radial * .7] if edge else [])
                k = np.arange(n); l = (k + 1) % n
                around = np.r_[0, np.cumsum(np.linalg.norm(np.roll(p, -1, 0) - p, axis=1))]; around *= max(1, round(around[-1] / 60)) / around[-1]
                def quad(A, B, NA, NB, ua, ub, into):
                    x = np.concatenate([A, NA, ua[:-1]], 1); y = np.concatenate([B, NB, ub[:-1]], 1); x1 = np.concatenate([A[l], NA[l], ua[1:]], 1); y1 = np.concatenate([B[l], NB[l], ub[1:]], 1)
                    into.append(np.stack([np.stack([x, x1, y1], 1), np.stack([x, y1, y], 1)], 1).reshape(-1, 3, 8))
                quad(R[0], R[1], N[0], N[1], np.c_[around, np.zeros(n + 1)], np.c_[around, np.full(n + 1, (h + .3) / 60)], bark)
                top, face = R[1], np.broadcast_to(way, p.shape); wq = np.r_[w, w[:1]]
                if edge:
                    iq = middle + (wq - middle) * (1 - edge / wide)
                    quad(R[1], R[2], unit(N[2]), face, wq, iq, caps); top, wq = R[2], iq
                m = np.r_[mid + way * h, way, middle]
                x = np.concatenate([top, face, wq[:-1]], 1); caps.append(np.stack([x, x[l], np.broadcast_to(m, x.shape)], 1))
    def left(L):
        c = np.concatenate(L); f = np.cross(c[:, 1, :3] - c[:, 0, :3], c[:, 2, :3] - c[:, 0, :3]); bad = (f * c[..., 3:6].sum(1)).sum(1) < 0
        c[bad] = c[bad][:, ::-1]; return c
    return left(caps), left(bark)

def sides(mesh, k):
    """the triangles of the two painted sides, and which way each triangle looks"""
    a, f = mesh.parts[k][1], np.cross(mesh.parts[k][1][:, 1, :3] - mesh.parts[k][1][:, 0, :3], mesh.parts[k][1][:, 2, :3] - mesh.parts[k][1][:, 0, :3])
    out = unit(f * np.sign((f * mesh.normals[k].sum(1)).sum()))
    return [np.flatnonzero(out[:, 2] * s > .7) for s in (-1, 1)], out

def kind(mesh):
    """the numbers of its parts with the log ends and with bark; None: not that stack"""
    t = [n for n, _ in mesh.parts]
    if mesh.name != MODEL or sorted(t) != sorted((PICTURE, BARK)): return None
    k = t.index(PICTURE)
    g, _ = sides(mesh, k)
    return (k, t.index(BARK)) if sum(map(len, g)) == len(mesh.parts[k][1]) and min(map(len, g)) > 20 else None

def build(mesh):
    """as rock.build; the game's stack stays, the ends stand out from it"""
    k, b = kind(mesh)
    g, out = sides(mesh, k)
    f = sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(mesh.parts, mesh.normals))
    versions = []
    for v, until in enumerate(UNTIL):
        more = {}
        if v < 3:
            two = [standing(mesh.parts[k][1][x], out[x], v, 7 + j) for j, x in enumerate(g)]
            more = {k: np.concatenate([x[0] for x in two]), b: np.concatenate([x[1] for x in two])}
        vs, ix, subs, base, first = [], [], [], 0, 0
        for j, ((_, a), n) in enumerate(zip(mesh.parts, mesh.normals)):
            c = np.concatenate([a[..., :3], n, a[..., 3:]], 2)
            if j in more: c = np.concatenate([c, more[j] if f >= 0 else more[j][:, ::-1]])
            u, back = np.unique(c.reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
            vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + j, first, back.size))
            base += len(u); first += back.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
