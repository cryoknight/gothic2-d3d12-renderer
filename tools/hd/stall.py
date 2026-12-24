"""The market stall's food: painted flat on a board by the game, here bodies in the same places with the same picture.
Places in texels of the 512 x 512 picture: across, down, half length, half width, degrees turned (clockwise)."""
import numpy as np
import rock
from leafy import unit

PICTURE = 'OBJ_CITY_MARKETSTALLS_01'
# across, down, half sizes, and what lies in it
BASKETS = [
 (56.5, 53, 55, 48, 5.5, [(57,57,39,9,30),(45,25,14,5,95),(55.5,32,14,4.5,85),(73,37,17,5.5,92),(31,27,9,3,120),(92,46,10,5,105)]),
 (175.5, 60.5, 48.5, 43.5, 5, [(141,58,10,6,90),(160,61,12,9,35),(151,79,11,8.5,25),(169,38,9.5,9,90),(190,39,10,8,0),(187,59.5,11,10.5,90),
   (209,41,11,6,50),(207,63,10,6.5,55),(175.5,75,10,9.5,0),(197.5,77,11,7,100),(165.5,90,6.5,6.5,0),(184,92,8,8,0),(153,47,5.5,4,0)]),
 (270.5, 42, 44.5, 40, 4.5, [(264,17,7.5,6,0),(253,25,6,5,0),(255,33,6,5,0),(278,31,10.5,9.5,0),(287,20,7,6,0),(299,29.5,6.5,6,90),(242,31,5,4,0),
   (235,38,5,5,0),(248,45,8.5,7,0),(265,41,8,7.5,90),(285,45.5,9,8,0),(301,42,7,6,0),(259,60.5,9,8,0),(277.5,60,8,7.5,0),(270,71,9,7.5,0),
   (299,57,7,7,0),(244,54,5,4,0),(286,73,5,3.5,0)]),
 (391.5, 57, 55.5, 49.5, 5, [(373,32,13,11,-30),(400,28,16,9,-20),(358,46,11,8,40),(386,48,10.5,9,0),(402,43,8,6,35),(412,57,20,10,-22),
   (372,70,22,12.5,-28),(393,85,17,9,-27),(424,75,11,11,0),(424,37,11,6,-15),(386,17,9,3,0)]),
 (477, 30.5, 33, 29.5, 4, [])]
LOOSE = [(107,19,26,6.5,33),(117,67,11,5,110),(93,104,18,5,-38),(17,104,14,6,45),(118,91,10.5,10,90),(124,77,4.5,3,0),(133,96,4,3,0),
 (109.5,110,10.5,10,90),(127.5,109,8.5,7.5,90),(147,112,10,6.5,-5),(164.5,113.5,4.5,3,0),(178,114.5,5,4,0),(195,113,7,6,0),(211.5,108,8,8,0),
 (233,102,17,12,45),(256,106.5,10.5,10.5,0),(231,78,8,8,0),(249,89,7,6.5,0),(270,94,6.5,6.5,0),(273.5,106,6,5.5,0),(288,99,10,7,15),
 (287,112,8,6,15),(301,90,7,6,0),(304,105.5,8.5,7,0),(319,91,11,9.5,0),(339,95,9.5,9,90),(322,110,10.5,10,0),(336,114,5,5,0),(322.5,70,11,7.5,15),
 (350.5,108,9.5,8.5,0),(367,113,6.5,5.5,0),(386,113,7.5,6.5,0),(409,114,10.5,7,0),(441.5,103,21,9,-34),(470,108.5,10.5,9.5,90),(453,113,6,6,0),
 (488,113,5.5,5,90)]
FLOOR = 4.5                                                  # cm the goods in a basket lie above the board
UNTIL = (700, 1800, 4500, 1e9)                               # cm, times the size

def grid(P, U, closed=True):
    """rings x around -> triangles, points and picture; a ring's points run clockwise in the picture"""
    n = P.shape[1]; T = []
    for r in range(len(P) - 1):
        for k in range(n if closed else n - 1):
            a, b, c, d = (r, k), (r, (k + 1) % n), (r + 1, (k + 1) % n), (r + 1, k)
            T += [(a, b, c), (a, c, d)]
    T = np.array(T); i = T[..., 0] * n + T[..., 1]
    return P.reshape(-1, 3)[i], U.reshape(-1, 2)[i], i

def smooth(p, i, n):
    f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]); a = np.zeros((n, 3))
    for c in range(3): np.add.at(a, i[:, c], f)
    return (a / np.maximum(np.linalg.norm(a, axis=1), 1e-9)[:, None])[i]

def goods(v):
    """-> n x 3 x (across, down, height, normal, picture across, down), all but the height in texels"""
    seg, rings = ((16, 5), (10, 3), (6, 2))[v]; out = []
    def add(P, U):
        p, u, i = grid(P, U); keep = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) > 1e-6
        nn = smooth(p, i, P.shape[0] * P.shape[1]); out.append(np.concatenate([p, nn, u], 2)[keep])
    def body(x, y, l, w, turn, z, high):
        a = np.arange(seg) / seg * 2 * np.pi; t = np.linspace(0, np.pi / 2, rings + 1)[:, None]
        c, s = np.cos(np.radians(turn)), np.sin(np.radians(turn))
        def at(r): X, Y = r * l * np.cos(a), r * w * np.sin(a); return np.stack([x + X * c - Y * s, y + X * s + Y * c], -1)
        P = np.concatenate([at(np.cos(t)), np.broadcast_to(z + high * np.sin(t), (rings + 1, seg))[..., None]], -1)
        add(P, at(.93 * np.cos(t)))
    for x, y, l, w, turn in LOOSE: body(x, y, l, w, turn, -.3, .95 * w)
    for x, y, rx, ry, wide, l in BASKETS:
        n = (40, 24, 12)[v]; a = np.arange(n) / n * 2 * np.pi; e = np.stack([np.cos(a), np.sin(a)], -1)
        ring = lambda d: np.array([x, y]) + e * (np.array([rx, ry]) - d)
        top = FLOOR + 3.5; s = np.linspace(0, 1, (6, 4, 3)[v])
        # wall outside, from the board up: the picture of the rim, once more
        P = [np.c_[ring(3.5 * (1 - q)), np.full(n, -.3 + q * (top + .3 - 1.2))] for q in (0, .5, 1)]; U = [ring(wide * (1 - .8 * abs(2 * q - 1))) for q in (0, .5, 1)]
        for q in s: P.append(np.c_[ring(wide * q), np.full(n, top - 1.2 + 1.6 * np.sin(np.pi * q))]); U.append(ring(wide * (.12 + .8 * q)))
        P.append(np.c_[ring(wide + .4), np.full(n, FLOOR)]); U.append(ring(wide + .3))
        if not l:                                            # the bowl of grain: heaped up
            for q in (.75, .5, .25, .02): P.append(np.c_[np.array([x, y]) + (ring(wide + .4) - [x, y]) * q, np.full(n, FLOOR + 3.5 * (1 - q * q))]); U.append(P[-1][:, :2])
        else: P.append(np.c_[np.array([x, y]) + (ring(wide + .4) - [x, y]) * .02, np.full(n, FLOOR)]); U.append(P[-1][:, :2])
        add(np.array(P), np.array(U))
        for q in l: body(*q, FLOOR - .3, .95 * q[3])
    return np.concatenate(out)

def frame(board):
    """how the picture lies on the board: texels across and down and one more -> cm; which way is up is not known yet"""
    q = board.reshape(-1, 5)
    M = np.c_[q[:, 3:] * 512, np.ones(len(q))]
    return np.linalg.lstsq(M, q[:, :3], rcond=None)[0], np.abs(M @ np.linalg.lstsq(M, q[:, :3], rcond=None)[0] - q[:, :3]).max()

def kind(mesh):
    """the number of the part that is the board with the food; None: no such stall"""
    for k, (t, a) in enumerate(mesh.parts):
        if t != PICTURE or len(a) != 2: continue
        u = a[..., 3:].reshape(-1, 2)
        F, off = frame(a)
        size = np.linalg.norm(F[:2], axis=1) * 512           # cm the whole picture would be
        if off < .1 and np.ptp(u[:, 0]) > .98 and abs(u[:, 0] - u[:, 0].round()).max() < .02 and abs(u[:, 1].min()) < .02 and abs(u[:, 1].max() - .25) < .02 and abs(size - (480, 512)).max() < 30: return k

def laid(board, normals, v):
    """the food on the game's board: n x 3 x (place, normal, picture), its outside where the corners go round to the left"""
    F, _ = frame(board)
    up = unit(np.cross(F[0], F[1]))
    if up @ normals.reshape(-1, 3).sum(0) < 0: up = -up
    g = goods(v)
    left = np.array([np.round(board[..., 3].min()) * 512, 0])      # the picture repeats: where this board has it
    xy = g[..., :2] + left
    p = xy[..., :1] * F[0] + xy[..., 1:] * F[1] + F[2] + g[..., 2:3] * up
    n = unit(g[..., 3:4] * F[0] / (F[0] @ F[0]) + g[..., 4:5] * F[1] / (F[1] @ F[1]) + g[..., 5:6] * up)
    if (n @ up).sum() < 0: n = -n
    c = np.concatenate([p, n, (g[..., 6:8] + left) / 512], 2)
    f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    return c if (f * n.sum(1)).sum() > 0 else c[:, ::-1]

def build(mesh):
    """as rock.build; the game's stall stays, the food comes on top"""
    k = kind(mesh)
    f = sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(mesh.parts, mesh.normals))
    versions = []
    for v, until in enumerate(UNTIL):
        vs, ix, subs, base, first = [], [], [], 0, 0
        for j, ((_, a), n) in enumerate(zip(mesh.parts, mesh.normals)):
            c = np.concatenate([a[..., :3], n, a[..., 3:]], 2)
            if j == k and v < 3:
                g = laid(a, n, v)
                c = np.concatenate([c, g if f >= 0 else g[:, ::-1]])
            u, back = np.unique(c.reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
            vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + j, first, back.size))
            base += len(u); first += back.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
