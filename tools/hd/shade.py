"""Windows that open and close: curtains inside, wooden shutters outside. Each model in nine positions, from open (0, the model's own name)
to closed (8: NAME#8), all of the same triangles: g2render goes from one to the next by moving their corners."""
import zlib
import numpy as np
import board, cloth, mrm, rock, soft, worn

LAST = 8
INSIDE = cloth.MODELS
OUTSIDE = ['NW_CITY_WINDOW_STONE_OUT_01', 'NW_CITY_WINDOW_WOOD_OUT_01']
WOOD = 'OBJ_CITY_GALLOW_01'
WIDE, HIGH = 56.4, 57                                            # cm: a shutter, and half its height
OPEN = 172                                                       # degrees a shutter turns
UNTIL = (700, 1600, 3500, 1e9)
unit = board.unit

def split(name):
    """model and position"""
    a, _, b = name.partition('#'); return a, int(b or 0)

def drawn(G, s):
    """the curtain's grid of corners (rows x columns x (place, picture)), s: 0 as the game hangs it .. 1 closed: straight down, from its outer edge to the middle"""
    S = G.copy(); top = G[0]; outer = 0 if abs(top[0, 0]) > abs(top[-1, 0]) else -1; edge = top[outer, 0]; far = np.sign(edge) * .8
    share = (top[:, 0] - edge) / (top[-1 if outer == 0 else 0, 0] - edge); y = G[:, outer, 1]
    S[..., 0] = (1 - s) * G[..., 0] + s * (edge + share[None] * (far - edge)); S[..., 1] = (1 - s) * G[..., 1] + s * y[:, None]; S[..., 2] = (1 - s) * G[..., 2] + s * top[None, :, 2]; return S

def same(at, first):
    """triangles (n x 3 x 8) of this position as corners and indices, joined where those of the first position are the same"""
    _, i, back = np.unique(first.reshape(-1, 8).round(4), axis=0, return_index=True, return_inverse=True); return at.reshape(-1, 8)[i], back.reshape(-1)

def sheets(m, level, s):
    """all the cloth of a model as triangles; the same ones in every position"""
    al, of, piece = board.pieces(m); al = al[..., [0, 1, 2, 5, 6, 7, 3, 4]].astype(float); on = np.array([m.parts[k][0] == cloth.CLOTH for k in of])
    way = 1 if (np.cross(al[:, 1, :3] - al[:, 0, :3], al[:, 2, :3] - al[:, 0, :3]) * al[..., 3:6].sum(1)).sum() >= 0 else -1; out = []
    for c in np.unique(piece[on]):
        G = cloth.grid(al[piece == c][..., [0, 1, 2, 6, 7]])
        if G is None: raise ValueError('a curtain of another make')
        G = drawn(G, s); S = cloth.hang(G, level, zlib.crc32(('%s %d' % (split(m.name)[0], c)).encode())) if level < 3 else G
        out.append(sides(S, way * (1 if al[piece == c][..., 3:6].mean((0, 1))[2] < 0 else -1)))
    return np.concatenate(out)

def sides(S, way, thick=.12):
    """front and back of the cloth, turned by the order of rows and columns alone"""
    n = cloth.normals(S); h, w = S.shape[:2]; out = []
    if n[..., 2].sum() > 0: n = -n                              # the front looks into the room: -z
    for s in (1, -1):
        X = np.concatenate([S[..., :3] + n * s * thick, n * s, S[..., 3:]], -1); a, b, c, d = X[:-1, :-1], X[1:, :-1], X[1:, 1:], X[:-1, 1:]; t = np.concatenate([np.stack([a, b, c], 2).reshape(-1, 3, 8), np.stack([a, c, d], 2).reshape(-1, 3, 8)])
        e = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); out.append(t if ((e * t[..., 3:6].sum(1)).sum() > 0) == (way_of(way)) else t[:, ::-1])
    return np.concatenate(out)

def way_of(w): return w > 0

def boards(u): return lambda w, y: ((u + 2.36 * min(w, 30 - w) if w > 15 else u + 2.36 * w) / 512, (195 - 2.3 * y) / 512)      # places in the picture: its panel of upright boards, 97..378 x 57..332
def beam(u): return lambda w, y: ((u + 2.36 * (y + 60)) / 512, (12 + 2.3 * (min(w, 26 - w) if w > 13 else w)) / 512)                # and the beam at its top

def bar(x0, x1, y0, y1, z0, z1, place, edge):
    """an upright board as triangles, its long edges broken by `edge` cm; place(cm around it, y): in the picture, the grain along y"""
    if edge: P = [(x0 + edge, z0), (x1 - edge, z0), (x1, z0 + edge), (x1, z1 - edge), (x1 - edge, z1), (x0 + edge, z1), (x0, z1 - edge), (x0, z0 + edge)]
    else: P = [(x0, z0), (x1, z0), (x1, z1), (x0, z1)]
    P = np.array(P, float); k = len(P); c = P.mean(0); out = []; walk = np.r_[0, np.cumsum(np.linalg.norm(np.diff(np.r_[P, P[:1]], axis=0), axis=1))]
    for i in range(k):
        a, b = P[i], P[(i + 1) % k]; n = np.array([b[1] - a[1], 0, a[0] - b[0]]); n = n / np.linalg.norm(n); n = n if n @ [(a[0] + b[0]) / 2 - c[0], 0, (a[1] + b[1]) / 2 - c[1]] > 0 else -n
        q = [np.r_[p[0], y, p[1], n, place(walk[i + j], y)] for (p, j), y in (((a, 0), y0), ((b, 1), y0), ((b, 1), y1), ((a, 0), y1))]; out += [[q[0], q[1], q[2]], [q[0], q[2], q[3]]]
    for y, up in ((y0, -1.), (y1, 1.)):
        q = [np.r_[p[0], y, p[1], 0, up, 0, place(p[0] - x0, y * .97 + (p[1] - z0) * (-up))] for p in P]; out += [[q[0], q[i], q[i + 1]] for i in range(1, k - 1)]
    return np.array(out)

def leaf(level, seed):
    """one shutter, its hinge at x = 0, z = 0, reaching to x = 56.4; closed, its boards lie at z 0..3 and its battens behind them, towards the pane"""
    rng = np.random.default_rng(seed); edge = (.45, .45, 0, 0)[level]; T = []; w = WIDE / 4; from_ = 100 if seed < 5 else 237
    if level == 3: return bar(.3, WIDE, -HIGH, HIGH, 0, 3, lambda w, y: ((from_ + 2.36 * min(max(w, 0), WIDE)) / 512, (195 - 2.3 * y) / 512), 0)
    for k in range(4): lo, hi, z = rng.uniform(-.5, .5), rng.uniform(-.5, .5), rng.uniform(-.12, .12); T.append(bar(k * w + .25, (k + 1) * w - .1, -HIGH + lo, HIGH + hi, z, 3 + z, boards(from_ + 2.36 * k * w), edge))
    for y in (-35, 35):                                          # battens lie across: a board turned on its side
        t = bar(-4.5, 4.5, 3.5, 46, 2.9, 4.6, beam(rng.uniform(15, 180)), edge); q = t.copy(); q[..., 0], q[..., 1] = t[..., 1], t[..., 0] + y; q[..., 3], q[..., 4] = t[..., 4], t[..., 3]; T.append(q[:, ::-1])
    if level == 0:                                               # nails, where board and batten meet
        for k in range(4):
            for y in (-37.5, -32.5, 32.5, 37.5): x = (k + .5) * w + rng.uniform(-2, 2); a = np.arange(6) * np.pi / 3; c = np.stack([x + .55 * np.cos(a), y + .55 * np.sin(a), np.full(6, -.32)], 1); o = np.array([x, y, -.62]); T.append(np.array([[np.r_[p, unit(p - o + [0, 0, -.5]), .765, .185] for p in (o, c[i], c[(i + 1) % 6])] for i in range(6)]))
    return np.concatenate(T)

def shutters(m, level, s):
    """both leaves turned: s 0 open against the wall .. 1 closed"""
    out = []; g = worn.whole(m)[..., :8]; e = np.cross(g[:, 1, :3] - g[:, 0, :3], g[:, 2, :3] - g[:, 0, :3]); way = (e * g[..., 3:6].sum(1)).sum() > 0
    for side in (-1, 1):
        t = leaf(level, 5 + side); a = np.radians(OPEN * (1 - s)); c, k = np.cos(a), np.sin(a); r = t.copy()
        for i in (0, 3): x, z = t[..., i], t[..., i + 2]; r[..., i], r[..., i + 2] = x * c + z * k, -x * k + z * c     # outwards: towards -z
        r[..., [0, 3]] *= -side; r[..., 0] += side * 57; r[..., 2] -= 16
        if side == 1: r = r[:, ::-1]
        f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); turn = ((f * t[..., 3:6].sum(1)).sum(1) > 0) != way; turn = ~turn if side == 1 and False else turn; r[turn] = r[turn][:, ::-1]; out.append(r)
    return np.concatenate(out)

def still(m, level):
    """the frame: part by part"""
    al, of, _ = board.pieces(m); al = al[..., [0, 1, 2, 5, 6, 7, 3, 4]].astype(float); keep = np.array([m.parts[k][0] != cloth.CLOTH for k in of]); rest = np.concatenate([al, np.repeat(of, 3).reshape(-1, 3, 1)], 2)[keep]
    if split(m.name)[0] in INSIDE: return rest if level == 3 else soft.rounded(rest, (4, 2, 1)[level])
    V = worn.build(m)[0]; _, v, i, subs = V[min(level, len(V) - 1)]; return np.concatenate([np.concatenate([v[i[f:f + n]], np.full((n, 1), p - rock.GAME)], 1).reshape(-1, 3, 9) for p, f, n in subs])

def kind(m):
    """asked in every process at its start: without building the whole window"""
    inner = split(m.name)[0] in INSIDE; return any(t == (cloth.CLOTH if inner else WOOD) for t, _ in m.parts) and len((sheets if inner else shutters)(m, 3, 0.)) > 0

def build(m):
    name, k = split(m.name); s = k / LAST; inner = name in INSIDE; names = [t for t, _ in m.parts]; home = names.index(cloth.CLOTH if inner else WOOD); move = sheets if inner else shutters; versions = []
    for level, until in enumerate(UNTIL):
        first, here, rest = move(m, level, 0.), move(m, level, s), still(m, level); vs, ix, subs, base, at = [], [], [], 0, 0
        for p in range(len(names)):
            x = rest[rest[:, 0, 8].round() == p][..., :8]; blocks = [same(x, x)] if len(x) else []
            if p == home: blocks.append(same(here, first))
            n = 0
            for v, i in blocks: vs.append(v); ix.append(i + base); base += len(v); n += len(i)
            subs.append((rock.GAME + p, at, n)); at += n
        versions.append((until, np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
