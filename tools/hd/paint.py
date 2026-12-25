"""Windows that the game only paints on its walls (src/painted_windows.cpp finds them): frame, glass and shutters as bodies, in the wall's own
picture. RICH has one shutter, SHUT has two; _ROOM brings a small room, where the level has nothing behind the wall. x runs along the picture,
y up, z into the wall; the middle of the pane is at 0. Positions as in shade.py."""
import numpy as np
import mrm, rock, shade

RICH, SHUT = 'NW_CITY_WINDOW_PAINTED_RICH', 'NW_CITY_WINDOW_PAINTED_SHUT'
BARE = [n + r + '_BARE' for n in (RICH, SHUT) for r in ('', '_ROOM')]  # in a room: no shutters (g2render: WINDOW_INDOORS)
MODELS = [RICH, RICH + '_ROOM', SHUT, SHUT + '_ROOM'] + BARE
PICTURE = {RICH: 'NW_CITY_RICH_WINDOW_01', SHUT: 'NW_CITY_WINDOW_03'}
PANE = {RICH: (185, 112, 320, 305), SHUT: (120, 94, 383, 322)}    # in 512ths of the picture; the same numbers as in painted_windows.cpp
HALF = {RICH: (27., 49.), SHUT: (45., 45.)}                      # cm; G2PaintedHalf in g2ipc.h
BEAM = {RICH: (6, 40, 22, 480), SHUT: (6, 40, 22, 480)}          # upright timber
PLASTER = {RICH: (28, 100, 78, 300), SHUT: (424, 100, 484, 300)}
SHUTTER = {RICH: [(341, 93, 491, 317)], SHUT: [(121, 95, 250, 321), (253, 95, 382, 321)]}
DEEP = 80                                                        # cm: the small room
UNTIL = shade.UNTIL

def base(name): return name.replace('_BARE', '').replace('_ROOM', '')
def has_room(name): return '_ROOM' in name

def at(name, u, v):
    """where a place of the picture lies"""
    u0, v0, u1, v1 = PANE[name]; w, h = HALF[name]; return (u - (u0 + u1) / 2) * 2 * w / (u1 - u0), ((v0 + v1) / 2 - v) * 2 * h / (v1 - v0)

def quad(p, n, uv):
    """p: four corners around, n: where it faces"""
    q = [np.r_[a, n, b] for a, b in zip(np.array(p, float), uv)]; t = np.array([[q[0], q[1], q[2]], [q[0], q[2], q[3]]]); return turned(t)

def turned(t):
    """front sides the way round that the game has them"""
    f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); o = (f * t[..., 3:6].sum(1)).sum(1) < 0; t = t.copy(); t[o] = t[o][:, ::-1]; return t

def shown(t, box, rect, along='y'):
    """the picture's part rect (in 512ths) laid over the box (x0, y0, x1, y1) that t fills"""
    x = (t[..., 0] - box[0]) / (box[2] - box[0]); y = (box[3] - t[..., 1]) / (box[3] - box[1]); u, v = (x, y) if along == 'y' else (y, x); t = t.copy()
    t[..., 6] = (rect[0] + (rect[2] - rect[0]) * np.clip(u, .01, .99)) / 512; t[..., 7] = (rect[1] + (rect[3] - rect[1]) * np.clip(v, .01, .99)) / 512; return t

def beam(name, x0, y0, x1, y1, z0, z1, edge):
    """a timber along its longer side"""
    lying = x1 - x0 > y1 - y0
    if lying:
        t = shade.bar(y0, y1, x0, x1, z0, z1, lambda w, y: (0, 0), edge); t[..., [0, 1, 3, 4]] = t[..., [1, 0, 4, 3]]
    else: t = shade.bar(x0, x1, y0, y1, z0, z1, lambda w, y: (0, 0), edge)
    r = BEAM[name]; long_ = max(x1 - x0, y1 - y0); return turned(shown(t, (x0, y0, x1, y1), (r[0], r[1], r[2], min(r[3], r[1] + long_ * 2.4)), 'x' if lying else 'y'))

def frame(name, level):
    w, h = HALF[name]; e = (.6, .6, 0, 0)[level]; b = 4.5; z = (-2.5, 7)
    T = [beam(name, -w - b, -h - b, -w, h + b, *z, e), beam(name, w, -h - b, w + b, h + b, *z, e), beam(name, -w, h, w, h + b, *z, e), beam(name, -w, -h - b, w, -h, *z, e)]
    if name == SHUT: T.append(beam(name, -2.5, -h, 2.5, h, 0, 6, e))
    for x, y, v in ((T[0], 0, 0),): pass
    return np.concatenate(T)

def glass(name):
    w, h = HALF[name]; p = [(-w, -h, 4), (w, -h, 4), (w, h, 4), (-w, h, 4)]; t = quad(p, (0, 0, -1), [(x / 42.5, -y / 100) for x, y, _ in p]); return np.concatenate([t, t[:, ::-1]])    # glass is drawn from one side only, and half of the walls are mirrored

def room(name):
    """plaster, a floor of timber, open towards the window"""
    w, h = HALF[name][0] + 8, HALF[name][1] + 8; z0, z1 = 7, 7 + DEEP; P, B = PLASTER[name], BEAM[name]; U = lambda r: [(r[0] / 512, r[3] / 512), (r[2] / 512, r[3] / 512), (r[2] / 512, r[1] / 512), (r[0] / 512, r[1] / 512)]
    T = [quad([(-w, -h, z1), (w, -h, z1), (w, h, z1), (-w, h, z1)], (0, 0, -1), U(P)), quad([(-w, -h, z0), (-w, -h, z1), (-w, h, z1), (-w, h, z0)], (1, 0, 0), U(P)), quad([(w, -h, z0), (w, -h, z1), (w, h, z1), (w, h, z0)], (-1, 0, 0), U(P)),
         quad([(-w, h, z0), (w, h, z0), (w, h, z1), (-w, h, z1)], (0, -1, 0), U(B)), quad([(-w, -h, z0), (w, -h, z0), (w, -h, z1), (-w, -h, z1)], (0, 1, 0), U(B))]
    a, b = HALF[name]                                             # what stands between frame and room
    for x0, y0, x1, y1 in ((-w, -h, -a, h), (a, -h, w, h), (-a, b, a, h), (-a, -h, a, -b)): T.append(quad([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)], (0, 0, 1), U(P)))
    return np.concatenate(T)

def patch(name):
    """plaster over the shutter that is painted on the wall"""
    if name != RICH: return np.zeros((0, 3, 8))
    (u0, v0, u1, v1), = SHUTTER[name]; (x0, y0), (x1, y1) = at(name, u0 - 1, v1 + 1), at(name, u1 + 1, v0 - 1); r = PLASTER[name]
    return quad([(x0, y0, -.35), (x1, y0, -.35), (x1, y1, -.35), (x0, y1, -.35)], (0, 0, -1), [(r[0] / 512, r[3] / 512), (r[2] / 512, r[3] / 512), (r[2] / 512, r[1] / 512), (r[0] / 512, r[1] / 512)])

def leaf(name, k, level):
    """a closed shutter, its hinge at x = 0: boards from the picture, two battens behind"""
    r = SHUTTER[name][k]; w = (2 * HALF[name][0] + 5) / len(SHUTTER[name]); h = HALF[name][1] + 2.5; rng = np.random.default_rng(3 + k); e = (.4, .4, 0, 0)[level]; n = 5; T = []; box = (0, -h, w, h)
    if level == 3: return turned(shown(shade.bar(.2, w - .2, -h, h, 0, 2.6, lambda a, b: (0, 0), 0), box, r))
    for i in range(n):
        lo, hi, z = rng.uniform(-.4, .4), rng.uniform(-.4, .4), rng.uniform(-.1, .1); T.append(shown(shade.bar(i * w / n + .12, (i + 1) * w / n - .12, -h + lo, h + hi, z, 2.6 + z, lambda a, b: (0, 0), e), box, r))
    for y in (-.68 * h, .68 * h): T.append(beam(name, 3, y - 3.5, w - 3, y + 3.5, 2.5, 4, e))
    return turned(np.concatenate(T))

def shutters(name, level, s):
    out = []
    for k in range(len(SHUTTER[name])):
        t = leaf(name, k, level); w = (2 * HALF[name][0] + 5) / len(SHUTTER[name]); right = name == RICH or k == 1; a = np.radians((176 if name == RICH else 172) * (1 - s)); r = t.copy()
        if right:                                                # hinge on the right: the leaf reaches to -x, its picture runs on from left to right
            t = t.copy(); t[..., 0] -= w
        c, q = np.cos(a), np.sin(a)
        for i in (0, 3):
            x, z = t[..., i], t[..., i + 2]; sign = 1 if right else -1; r[..., i], r[..., i + 2] = x * c + sign * -z * q, sign * x * q + z * c
        r[..., 0] += (HALF[name][0] + 2.5) * (1 if right else -1); r[..., 2] -= 7.2; out.append(turned(r))
    return np.concatenate(out)

class Mesh:
    """what stands for it in g2render and for the rays: the pane as it is painted, and the room (world.cpp: PaintedMeshes)"""
    def __init__(self, name):
        full = name.partition('#')[0]; n = base(full); w, h = HALF[n]; u0, v0, u1, v1 = [x / 512 for x in PANE[n]]
        pane = quad([(-w, -h, -.2), (w, -h, -.2), (w, h, -.2), (-w, h, -.2)], (0, 0, -1), [(u0, v1), (u1, v1), (u1, v0), (u0, v0)]); inner = room(n) if has_room(full) else pane[:0]
        wall = inner if len(inner) else quad([(w, -h, 6), (w + .5, -h, 6), (w + .5, h, 6), (w, h, 6)], (0, 0, -1), [(.02, .9), (.03, .9), (.03, .1), (.02, .1)])
        self.name = name; self.parts = [(PICTURE[n], np.concatenate([t[..., :3], t[..., 6:]], 2)) for t in (wall, pane)]; self.normals = [t[..., 3:6] for t in (wall, pane)]; self.indices = 3 * (len(wall) + 2); self.vertices = self.indices

def build(m):
    full, k = shade.split(m.name); n = base(full); versions = []
    for level, until in enumerate(UNTIL):
        solid = [frame(n, level), patch(n)] + ([room(n)] if has_room(full) else []); first, here = (shutters(n, level, 0.), shutters(n, level, k / shade.LAST)) if full not in BARE else (solid[0][:0],) * 2; vs, ix, subs, b, at_ = [], [], [], 0, 0
        for p, blocks in enumerate(([(x, x) for x in solid if len(x)] + [(here, first)] * (len(here) > 0), [(glass(n), glass(n))])):
            c = 0
            for x, f in blocks: v, i = shade.same(x, f); vs.append(v); ix.append(i + b); b += len(v); c += len(i)
            subs.append((rock.GAME + p, at_, c)); at_ += c
        versions.append((until, np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0

for _n in MODELS: mrm.MADE[_n] = Mesh
