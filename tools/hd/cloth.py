"""Curtains: the game's flat strips become cloth with soft folds. Their corners are a grid of rows and columns; a smooth surface goes
through all of them, with small folds that grow towards the hem. The other pieces stay the game's, rounded where they are round."""
import zlib
import numpy as np
import board, mrm, rock, soft

MODELS = 'NW_CITY_WINDOW_WOOD_IN_01 NW_CITY_WINDOW_WOOD_IN_02'.split()
CLOTH = 'OBJ_CITY_WINDOWOODIN_01'
UNTIL = (700, 1600, 3500, 1e9)
FINE = ((5, 4), (3, 2), (2, 1))                                  # parts between two columns and between two rows of the game's; at least 20, 8, 4 rows
MOST = (12000, 4000, 1500)

def grid(tri):
    """rows x columns x (place, picture place) of the corners, or None"""
    p = tri[..., :5].reshape(-1, 5); y = np.sort(np.unique(p[:, 1].round(1)))[::-1]; cut = np.flatnonzero(np.diff(y) < -2) + 1; rows = []
    for part in np.split(y, cut):
        r = p[(p[:, 1] >= part.min() - .1) & (p[:, 1] <= part.max() + .1)]; _, i = np.unique(r.round(1)[:, :3], axis=0, return_index=True); r = r[i]; rows.append(r[np.argsort(r[:, 0])])
    if len(rows) < 2 or len({len(r) for r in rows}) != 1 or len(rows[0]) < 3: return None
    G = np.array(rows); return G if 2 * (G.shape[0] - 1) * (G.shape[1] - 1) == len(tri) else None

def spline(P, n):
    """Catmull-Rom through all of P, n steps between two"""
    A = np.concatenate([[2 * P[0] - P[1]], P, [2 * P[-1] - P[-2]]]); out = []
    for i in range(1, len(A) - 2):
        a, b, c, d = A[i - 1:i + 3]
        for t in np.arange(n) / n: out.append(.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t * t + (3 * b - a - 3 * c + d) * t ** 3))
    return np.array(out + [P[-1]])

def normals(S):
    return board.unit(np.cross(np.gradient(S[..., :3], axis=1), np.gradient(S[..., :3], axis=0)))

def hang(G, level, seed):
    across, down = FINE[level]; S = spline(G.transpose(1, 0, 2), across).transpose(1, 0, 2); S = spline(S, max(down, -(-(20, 8, 4)[level] // (len(G) - 1))))
    u = np.linspace(0, 1, S.shape[1])[None]; y = S[..., 1]; v = (y.max() - y) / np.ptp(y); a, b, c = np.random.default_rng(seed).uniform(0, 6.28, 3); n = normals(S)
    fold = .5 * np.sin(u * 41 + a + 2.2 * np.sin(v * 3 + b)) * (.35 + .65 * v) + .7 * np.sin(v * 7 + u * 9 + c) * v * (1 - v)
    S = S.copy(); S[..., :3] += n * fold[..., None]; S[..., 1] += (.6 * np.sin(u * 23 + b) + .2) * np.clip((v - .9) * 10, 0, 1); return S

def sheet(S, look, way, thick=.12):
    """front, back and rim of the cloth; look: about where the front faces"""
    n = normals(S); n = n * (1 if (n * look).sum() >= 0 else -1); h, w = S.shape[:2]; out = []
    X = {s: np.concatenate([S[..., :3] + n * s * thick, n * s, S[..., 3:]], -1) for s in (1, -1)}
    def quads(a, b, c, d, to):
        for q in ((a, b, c), (a, c, d)):
            t = np.stack(q, 1).copy(); f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); o = (f * to).sum(1) < 0; t[o] = t[o][:, ::-1]
            if way < 0: t = t[:, ::-1]
            out.append(t)
    for s in (1, -1):
        x = X[s]; q = x[:-1, :-1].reshape(-1, 8), x[1:, :-1].reshape(-1, 8), x[1:, 1:].reshape(-1, 8), x[:-1, 1:].reshape(-1, 8); quads(*q, sum(k[:, 3:6] for k in q))
    for front, back, inner in ((X[1][0], X[-1][0], S[1]), (X[1][-1], X[-1][-1], S[-2]), (X[1][:, 0], X[-1][:, 0], S[:, 1]), (X[1][:, -1], X[-1][:, -1], S[:, -2])):
        to = board.unit((front[:, :3] + back[:, :3]) / 2 - inner[:, :3]); f, b = front.copy(), back.copy(); f[:, 3:6] = b[:, 3:6] = to; quads(f[:-1], f[1:], b[1:], b[:-1], to[:-1])
    return np.concatenate(out)

def kind(m):
    """whether the model is what the builder knows"""
    return any(t == CLOTH for t, _ in m.parts) and bool(build(m)[0])

def build(m):
    """as rock.build; nothing if a curtain is not the grid it is in the game"""
    al, of, piece = board.pieces(m); al = al[..., [0, 1, 2, 5, 6, 7, 3, 4]].astype(float); names = [t for t, _ in m.parts]; cloth = np.array([names[k] == CLOTH for k in of])
    way = 1 if (np.cross(al[:, 1, :3] - al[:, 0, :3], al[:, 2, :3] - al[:, 0, :3]) * al[..., 3:6].sum(1)).sum() >= 0 else -1; G = {}
    for c in np.unique(piece[cloth]):
        G[c] = grid(al[piece == c][..., [0, 1, 2, 6, 7]])
        if G[c] is None or not cloth[piece == c].all(): return [], 0
    if not G: return [], 0
    versions = []
    for v, until in enumerate(UNTIL):
        rest = np.concatenate([al, np.repeat(of, 3).reshape(-1, 3, 1)], 2); rest = rest if v == 3 else soft.rounded(rest[~cloth], (4, 2, 1)[v]); vs, ix, subs, base, first = [], [], [], 0, 0
        new = [] if v == 3 else [sheet(hang(g, v, zlib.crc32(('%s %d' % (m.name, c)).encode())), al[piece == c][..., 3:6].mean((0, 1)), way) for c, g in G.items()]
        for k, name in enumerate(names):
            x = np.concatenate([rest[rest[:, 0, 8].round() == k][..., :8]] + (new if name == CLOTH else []))
            u, back = np.unique(x.reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True); vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + k, first, back.size)); base += len(u); first += back.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
