"""Furniture whose doors, straps, handles, mouldings and books the game only painted: they stand out where the picture shows them.
The game's own surface stays; everything here lies on it. Places are pixels of the picture, heights cm."""
import functools, re, zlib
import numpy as np
import bevel, board, mrm, rock, soft
from soft import unit

UNTIL = (700, 1600, 3500, 1e9)
MOST = (12000, 8000, 5000)                                    # triangles added; a whole library: LIBRARY
LIBRARY = 30000
FLAT = .5                                                     # things stand on a table top: no more than this on what looks up

def doors(x0, y0, x1, y1): return [('leaf', x0, y0, x1, y1, [(0, 0), (.35, 1.3), (2.2, 1.3), (3.2, .45), (4.2, .45), (6.5, 1.25)])]
def frame(x0, y0, x1, y1, wide, h=.9): return [('ring', x0, y0, x1, y1, wide, h)]
def slats(x0, x1, ys, h=.35): return [('leaf', x0, a + .5, x1, b - .5, [(0, 0), (.3, h)]) for a, b in zip(ys, ys[1:])]
def strap(x0, y0, x1, y1, h=.45, nails=()): return [('leaf', x0, y0, x1, y1, [(0, 0), (.15, h)])] + [('nail', *n, h) for n in nails]

def table(top):
    s = slats(1, 425, (16, 58, 111, 163, 208), .25)
    for x in (32, 392): s += strap(x - 4, 16, x + 4, 208, .5, [(x, y) for y in (20, 45, 66, 99, 120, 152, 171, 201)])
    return s + top

BOOKS = [(37.8, '35 85 72 92 150 45 160 225 68 238 312 45 330 402 48 418 468 72 480 530 72 535 583 72 598 650 70 660 708 72 720 768 72 786 842 48 852 906 48 915 968 52 1240 1308 65 1322 1398 48 1412 1488 48',
          '1100 205 1155 228 1235 90 1185 65'),
         (80, '230 283 325 293 342 325 358 432 302 452 502 325 512 563 325 582 630 325 640 692 328 708 780 300 800 872 300 888 952 325 965 1020 300 1152 1207 300 1212 1267 300 1280 1333 300 1350 1402 325 1410 1458 325 1468 1518 325',
          '28 480 78 480 122 335 85 330 180 480 228 470 170 330 125 340 1085 480 1128 470 1065 325 1025 345'),
         (123.3, '38 112 560 128 195 580 466 523 558 526 583 558 593 650 560 668 716 585 724 772 585 893 968 558 983 1057 560 1068 1140 582 1150 1207 560 1212 1262 585 1412 1482 582',
          '275 740 330 722 255 578 203 605 775 728 822 740 895 600 850 585 1275 720 1335 740 1412 600 1352 580'),
         (166.7, '198 246 835 258 306 832 322 390 808 410 462 832 470 520 832 530 580 832 592 645 832 660 732 800 745 815 805 832 890 830 905 957 808 1085 1145 808 1152 1200 808 1210 1262 808 1280 1328 832 1340 1388 835 1395 1442 835 1455 1518 832',
          '3 988 45 1000 90 845 45 832 145 1000 190 985 145 835 100 848 1015 1000 1060 985 1008 832 965 850'),
         (208, '10 55 1062 65 115 1085 125 190 1085 198 270 1062 285 342 1085 348 420 1065 790 840 1088 1037 1087 1088 1097 1146 1088 1160 1230 1065 1252 1312 1085 1408 1455 1065 1465 1515 1088',
          '428 1215 455 1248 630 1145 600 1110 578 1235 620 1248 728 1085 685 1072 683 1240 730 1250 800 1075 755 1062 845 1245 885 1250 937 1100 893 1088 990 1248 1035 1240 978 1085 938 1100 1350 1248 1390 1240 1358 1085 1320 1098'),
         (250.5, '14 85 1318 105 163 1318 190 258 1318 275 335 1340 598 650 1315 660 712 1315 720 773 1315 792 840 1340 855 897 1340 905 953 1340 970 1018 1340 1028 1073 1340 1085 1135 1340 1150 1220 1315 1235 1305 1315 1318 1382 1340 1395 1445 1315 1455 1500 1340',
          '410 1504 468 1490 392 1335 340 1355')]
def books():
    out = []
    for floor, stand, lean in BOOKS:
        q = np.array(stand.split(), float).reshape(-1, 3) / 6; l = np.array(lean.split(), float).reshape(-1, 4, 2) / 6
        out += [('book', np.array([[a, floor], [b, floor], [b, t], [a, t]])) for a, b, t in q] + [('book', x) for x in l]
    return out

CUPBOARD = (doors(112, 273, 206, 398) + doors(141, 403, 254, 508) + frame(2, 269, 76, 398, 3) + frame(2, 401, 108, 511, 4)
            + slats(6, 72, (273, 286.5, 305, 346, 365.5, 385, 394)) + slats(8, 102, (405, 432.5, 448.5, 467.5, 484, 501, 508))
            + [('grip', 186.5, 324, 193.5, 348), ('grip', 233.5, 450, 241, 475)]
            + frame(0, 48, 130, 134, 4) + frame(131, 65, 273, 148, 4) + frame(131, 178, 273, 256, 6.5, 1.1)
            + strap(4, 145, 128, 158, .4) + strap(133, 159, 268, 169, .4)
            + [q for x, y0, y1 in ((20.5, 178, 246), (95.5, 178, 246), (155, 186, 241), (245.5, 186, 241)) for q in strap(x - 2.5, y0, x + 2.5, y1, .6)]
            + [('grip', 46, 245.5, 71.5, 253), ('grip', 190, 241, 216, 249)])
FITTINGS = {'OBJ_CITY_CUPBOARDPOORICH_01': CUPBOARD,
            'OBJ_CITY_TABLERICH_01': table([q for a, b in ((4, 70), (268, 336), (345, 377), (475, 508)) for q in strap(a, 225, b, 228.5, .5)]),
            'OBJ_CITY_TABLENORMAL_01': table(strap(426, 74, 461, 82, .5) + strap(426, 163, 461, 172, .5)),
            'MODIBOOKS01': books()}

MODELS = """DT_BOOKSHELF_V1 DT_BOOKSHELF_V2 NW_CITY_BOOKSHELF_01 NW_CITY_CUPBOARD_POOR_01 NW_CITY_CUPBOARD_POOR_02 NW_CITY_CUPBOARD_RICH_01 NW_CITY_CUPBOARD_RICH_02
NW_CITY_TABLE_NORMAL_01 NW_CITY_TABLE_RICH_01 NW_CITY_TABLE_RICH_02 NW_CITY_TABLE_WAR_01 NW_DRAGONISLE_TORTURE_01 NW_DRAGONISLE_TORTURE_02 NW_DRAGONISLE_TORTURE_03 NW_DRAGONISLE_TORTURE_04""".split()

def across(a, b): return a[0] * b[1] - a[1] * b[0]
def faces(t):
    """flat pieces of one part with one straight picture on them: (their triangles, place of picture 0 0, along u, along v, outwards)"""
    left = list(range(len(t))); f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); big = np.linalg.norm(f, axis=1); left.sort(key=lambda k: -big[k])
    while left:
        a = t[left[0]]; e = a[1:, 6:8] - a[0, 6:8]; d = across(e[0], e[1])
        if big[left[0]] < 1e-3 or abs(d) < 1e-9: left.pop(0); continue
        M = np.linalg.inv(e) @ (a[1:, :3] - a[0, :3]); O = a[0, :3] - a[0, 6:8] @ M
        n = board.unit(f[left[0]][None])[0]; n = n * (1 if (n * a[:, 3:6].sum(0)).sum() >= 0 else -1)
        on = [k for k in left if np.abs(O + t[k][:, 6:8] @ M - t[k][:, :3]).max() < .3]
        yield t[on], O, M[0], M[1], n
        left = [k for k in left if k not in on]

def inside(p, tri):
    """which picture places lie in one of these triangles"""
    out = np.zeros(len(p), bool)
    for a, b, c in tri:
        s = [(q[0] - r[0]) * (p[:, 1] - r[1]) - (q[1] - r[1]) * (p[:, 0] - r[0]) for r, q in ((a, b), (b, c), (c, a))]
        out |= (np.min(s, 0) > -1e-5) | (np.max(s, 0) < 1e-5)
    return out

class Face:
    """turns picture places and heights into triangles, all of them looking outwards"""
    def __init__(s, O, U, V, n, size): s.O, s.U, s.V, s.n, s.size, s.out = O, U, V, n, size, []
    def at(s, px, h):
        uv = np.asarray(px, float) / s.size; return np.concatenate([s.O + uv[..., :1] * s.U + uv[..., 1:] * s.V + np.asarray(h, float)[..., None] * s.n, uv], -1)
    def quad(s, a, b, c, d, look=None, soft=None):
        """places a..d around; look: about where it faces; soft: their normals"""
        p = np.stack([a, b, c, d]); f = np.cross(p[2, :3] - p[0, :3], p[3, :3] - p[1, :3])
        if np.linalg.norm(f) < 1e-6: return
        if f @ (s.n if look is None else look) < 0: p = p[::-1]; f = -f; soft = None if soft is None else soft[::-1]
        q = np.concatenate([p[:, :3], np.repeat(board.unit(f[None]), 4, 0) if soft is None else soft, p[:, 3:]], 1); s.out.append(q[[0, 1, 2]]); s.out.append(q[[0, 2, 3]])
    def rings(s, corners, steps, cap):
        """corners: the outline in the picture; steps: (cm inwards, height)"""
        k = np.linalg.norm([s.U, s.V], axis=1) / s.size; c = np.asarray(corners, float) * k; mid = c.mean(0); L = []          # cm on the surface
        e = board.unit(np.roll(c, -1, 0) - c); w = np.stack([-e[:, 1], e[:, 0]], 1); w *= np.sign(((mid - c) * w).sum(1))[:, None]
        for r, h in steps:
            p = []
            for i in range(4):
                A = np.stack([w[i - 1], w[i]]); p.append(c[i] + np.linalg.solve(A, [r, r]))
            L.append(s.at(np.array(p) / k, np.full(4, h)))
        for a, b in zip(L, L[1:]):
            for i in range(4):
                j = (i + 1) % 4; s.quad(a[i], a[j], b[j], b[i], s.n * 1e-3 + (a[i, :3] + a[j, :3] - b[i, :3] - b[j, :3]) + s.n * np.linalg.norm(a[i, :3] - b[i, :3]) * .1 if b[0, :3] @ s.n >= a[0, :3] @ s.n else None)
        if cap: s.quad(*L[-1])

def add(F, what, level, rng):
    kind, *a = what; up = abs(F.n[1]) > .7; k = np.linalg.norm([F.U, F.V], axis=1) / F.size; low = lambda h: min(h, FLAT) if up else h
    if kind == 'book':
        q = a[0]; deep = rng.uniform(3.5, 7); n = (6, 4, 2)[level]; t = np.linspace(0, 1, n + 1); high = deep - 1.1 * (2 * t - 1) ** 2
        low_, top = q[0] + (q[1] - q[0]) * t[:, None], q[3] + (q[2] - q[3]) * t[:, None]; A, B = F.at(low_, high), F.at(top, high); side = board.unit((A[-1, :3] - A[0, :3])[None])[0]
        N = board.unit(F.n + side * (1.5 * (2 * t - 1))[:, None])
        for i in range(n): F.quad(A[i], A[i + 1], B[i + 1], B[i], None, np.stack([N[i], N[i + 1], N[i + 1], N[i]]))
        up_ = board.unit((B[0, :3] - A[0, :3])[None])[0]
        for P, look, i in ((A, -side, 0), (A, side, n)):
            a0, b0 = F.at(low_[i], 0.), F.at(top[i], 0.); a0[3:], b0[3:] = A[i, 3:], B[i, 3:]; F.quad(a0, A[i], B[i], b0, look)
        for P, q_, look in ((B, top, up_),):                           # they stand on the shelf: nobody sees them from below
            z = F.at(q_, np.zeros(n + 1)); z[:, 3:] = P[:, 3:]
            for i in range(n): F.quad(P[i], P[i + 1], z[i + 1], z[i], look)
        return
    if level > 1: return
    if kind == 'nail':
        if level: return
        x, y, h = a; r = .55; w = np.linspace(0, 2 * np.pi, 7)[:-1]; ring = F.at(np.stack([x + r / k[0] * np.cos(w), y + r / k[1] * np.sin(w)], 1), np.full(6, low(h))); top = F.at([x, y], low(h) + (.12 if up else .45))
        for i in range(6): F.out.append(tri(F, ring[i], ring[(i + 1) % 6], top))
        return
    x0, y0, x1, y1 = a[:4]; box = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]; small = min((x1 - x0) * k[0], (y1 - y0) * k[1])
    if kind == 'leaf':
        steps = [(r, low(h)) for r, h in a[4]]
        if steps[-1][0] > small * .3: steps = [(r * small * .3 / steps[-1][0], h) for r, h in steps]
        F.rings(box, steps if level == 0 else [steps[0], steps[1]], True)
    if kind == 'ring':
        w = min(a[4] * k.mean(), small * .3); h = low(a[5]); F.rings(box, [(0, 0), (.3 * w, .8 * h), (.6 * w, h), (w, 0)] if level == 0 else [(0, 0), (.5 * w, h), (w, 0)], False)
    if kind == 'grip':
        long_ = (x1 - x0) * k[0] > (y1 - y0) * k[1]; n, m = ((12, 8), (5, 5))[level]; mid = np.array([(x0 + x1) / 2, (y0 + y1) / 2]); L = np.array([x1 - x0, 0] if long_ else [0, y1 - y0]) / 2; W = np.array([0, y1 - y0] if long_ else [x1 - x0, 0]) / 2
        half = np.linalg.norm(L * k); r = min(np.linalg.norm(W * k) * .5, .9); s = np.linspace(-1, 1, n + 1); w = np.linspace(0, 2 * np.pi, m + 1); high = 2.6 * (1 - np.abs(s) ** 4); along = board.unit(((L / F.size)[0] * F.U + (L / F.size)[1] * F.V)[None])[0]; over = np.cross(F.n, along)
        slope = np.gradient(high, s * half); G = []; H = []
        for i in range(n + 1):
            c = F.at(mid + L * s[i] * .92, high[i]); T = board.unit((along + F.n * slope[i])[None])[0]; N = np.cross(over, T); N = N * np.sign(N @ F.n if abs(N @ F.n) > .05 else 1); d = np.cos(w)[:, None] * over + np.sin(w)[:, None] * N; thick = r * (1.25 - .35 * (1 - s[i] ** 2))
            p = np.repeat(c[None], m + 1, 0); p[:, :3] += d * thick; p[:, 3:] += (np.cos(w) * .3)[:, None] * W / F.size; G.append(p); H.append(d)
        for i in range(n):
            for j in range(m): F.quad(G[i][j], G[i + 1][j], G[i + 1][j + 1], G[i][j + 1], H[i][j] + H[i][j + 1], np.stack([H[i][j], H[i + 1][j], H[i + 1][j + 1], H[i][j + 1]]))

def tri(F, a, b, c):
    p = np.stack([a, b, c]); f = np.cross(p[1, :3] - p[0, :3], p[2, :3] - p[0, :3])
    if f @ F.n < 0: p = p[::-1]; f = -f
    return np.concatenate([p[:, :3], np.repeat(board.unit(f[None]), 3, 0), p[:, 3:]], 1)

def kind(m): return any(t in FITTINGS for t, _ in m.parts)
def corners(m): return [np.concatenate([a[..., :3], n, a[..., 3:]], 2).astype(float) for (_, a), n in zip(m.parts, m.normals)]

@functools.lru_cache(8)
def ground(m, v):
    """the game's own triangles of each part, rounded where they are round, and how far fittings go with them. A piece with doors or books on it
    keeps its sides, or it would swallow them: only its edges are rounded"""
    game = corners(m); flat = bears(m); x = np.concatenate([np.concatenate([t, np.full(t.shape[:2] + (1,), k)], 2) for k, t in enumerate(game)])
    y, go = bevel.bevelled(x[flat], (2, 1, 1, 0)[v]) if flat.any() else (x[flat], None)
    x = np.concatenate([y, soft.rounded(x[~flat], (4, 2, 1, 1)[v])])
    return [x[x[:, 0, 8].round() == k][..., :8] for k in range(len(game))], go

def spots(t, name):
    """where fittings stand on these triangles: (face, its place of picture 0 0, what, repeats of the picture along u and v, the face's triangles)"""
    size = np.array(mrm.texture(name).shape[1::-1], float)
    for on, O, U, V, n in faces(t):
        F = Face(O, U, V, n, size); uv = on[..., 6:8]; a, b = uv.min((0, 1)), uv.max((0, 1))
        for q in FITTINGS[name]:
            px = q[1] if q[0] == 'book' else np.array([[q[1], q[2]]]) if q[0] == 'nail' else np.array([[q[1], q[2]], [q[3], q[2]], [q[3], q[4]], [q[1], q[4]]], float)
            lo, hi = px.min(0) / size, px.max(0) / size
            for i in range(int(np.floor(a[0] - hi[0])) + 1, int(np.ceil(b[0] - lo[0]))):
                for j in range(int(np.floor(a[1] - hi[1])) + 1, int(np.ceil(b[1] - lo[1]))):
                    c = px / size + [i, j]; mid = c.mean(0); test = np.concatenate([mid + (c - mid) * .96, mid[None], (mid + (c - mid) * .5)])
                    if inside(test, uv).all(): yield F, O, q, i, j, on

def bears(m):
    """which triangles, all parts in order, belong to a connected piece that carries something"""
    al, of, piece = board.pieces(m); out = np.zeros(len(al), bool); key = lambda t: t[..., :3].round(2).tobytes()
    for k, (name, _) in enumerate(m.parts):
        if name not in FITTINGS: continue
        t = corners(m)[k]; on = {key(x) for *_, f in spots(t, name) for x in f}
        out |= np.isin(piece, np.unique(piece[of == k][[key(x) in on for x in t]]))
    return out

def build(m):
    """as rock.build"""
    versions = []; game = corners(m)
    al = np.concatenate(game); way = (np.cross(al[:, 1, :3] - al[:, 0, :3], al[:, 2, :3] - al[:, 0, :3]) * al[..., 3:6].sum(1)).sum()
    large = np.ptp(al[..., :3], axis=(0, 1)).max() > 600
    for v, until in enumerate(UNTIL):
        level = v if not large else 2 if v < 2 else 3
        out = []; own, go = ground(m, v); rng = np.random.default_rng(zlib.crc32(m.name.encode()))
        for (name, _), t, own in zip(m.parts, game, own):
            made = []
            if level < 3 and name in FITTINGS:
                for F, O, q, i, j, _ in spots(t, name):
                    F.O = O + i * F.U + j * F.V; F.out = []; add(F, q, level, np.random.default_rng(rng.integers(1 << 30)))
                    if F.out: made += list(bevel.laid(np.stack(F.out), F.O, unit(F.n), go) + np.array([0] * 6 + [i, j]))
            out.append(np.concatenate([own] + ([np.stack(made) if way >= 0 else np.stack(made)[:, ::-1]] if made else [])))
        vs, ix, subs, base, first = [], [], [], 0, 0
        for k, x in enumerate(out):
            u, back = np.unique(x.reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
            vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + k, first, back.size)); base += len(u); first += back.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
