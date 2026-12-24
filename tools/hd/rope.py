"""Ropes that the game paints on an angular body: laid here turn by turn, of three twisted strands."""
import numpy as np
import odds, rock

COIL, HOLDER = 'NW_HARBOUR_ROPE_01', 'NW_HARBOUR_IRONROPEHOLDER_WROPE_01'
FINE = ((7, 12), (13, 8), (24, 5))                       # for each distance: cm between rings, sides

def unit(v): return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)

def spaced(c, step):
    """the same line with points at equal distances"""
    l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))]; t = np.linspace(0, l[-1], max(3, int(l[-1] / step) + 1))
    return np.stack([np.interp(t, l, c[:, k]) for k in range(3)], 1), t

def smooth(p, n=24):
    """a curve through the points"""
    p = np.asarray(p, float); q = np.concatenate([2 * p[:1] - p[1:2], p, 2 * p[-1:] - p[-2:-1]]); t = np.linspace(0, 1, n, endpoint=False)[:, None]; r = []
    for a, b, c, d in zip(q, q[1:], q[2:], q[3:]): r.append(.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3))
    return np.concatenate(r + [p[-1:]])

def lay(o, part, line, r, fine, picture):
    """one length of rope with closed ends; picture(way round 0..1..0, cm along) -> its places in the picture"""
    step, k = fine; c, l = spaced(line, step); n = len(c); d = unit(np.gradient(c, axis=0)); s = unit(np.cross(d, [0, 1., 0])); t = np.cross(s, d); a = np.linspace(0, 2 * np.pi, k + 1); turn = a[None] + 0 * l[:, None]
    strands = 1 + (.07 * np.cos(3 * (turn - l[:, None] / 9)) if k > 8 else 0); q = np.cos(turn)[..., None] * s[:, None] + np.sin(turn)[..., None] * t[:, None]; end = np.ones(n); end[[0, -1]] = .35
    p = c[:, None] + q * (r * strands * end[:, None])[..., None]; g = np.gradient(p, axis=0); h = p[:, np.r_[1:k, 0, 1]] - p[:, np.r_[k - 1, 0:k - 1, k - 1]]; nrm = unit(np.cross(h, g)); nrm = np.where((nrm * q).sum(2, keepdims=True) < 0, -nrm, nrm); uv = picture(1 - np.abs(turn / np.pi - 1), l[:, None] + 0 * turn)
    i = np.arange(n * (k + 1)).reshape(n, k + 1); f = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 3)
    caps = np.array([(e[0], e[j], e[j + 1]) for e in (i[0], i[-1]) for j in range(1, k - 1)]); o.put(part, p.reshape(-1, 3), nrm.reshape(-1, 3), uv.reshape(-1, 2), np.concatenate([f, caps]))

def ring(centre, radius, y, turns, first, rng, sway=1.2):
    """turns of rope on one level, from the outer radius inwards; both ends go down into the pile"""
    a = np.linspace(0, turns * 2 * np.pi, int(turns * 60)); w = sum(rng.normal(0, sway / 3) * np.sin(k * a / 2 + rng.uniform(0, 7)) for k in (3, 5, 8)); r = radius - 10 * a / (2 * np.pi) + w; h = y + sum(rng.normal(0, .35) * np.sin(k * a / 2 + rng.uniform(0, 7)) for k in (3, 7)); from_end = np.minimum(a, a[-1] - a)
    h = h - 7 * np.clip(1 - from_end / .5, 0, 1) ** 2; r = r - 5 * np.clip(1 - a / .5, 0, 1) ** 2; return np.stack([centre[0] + r * np.cos(a + first), h, centre[1] + r * np.sin(a + first)], 1)

LEVELS = ((90, -18.4, 3), (81, -9.6, 3), (72, -.8, 3), (63, 8, 6), (53, 16.8, 3))         # outer radius, height, turns; the middle is a hollow
def top_of(r): return np.interp(r, (20, 27, 53, 63, 72, 81, 90, 101), (14, 22, 22, 13.2, 4.4, -4.4, -13.2, -23.4))

def coil(m):
    """a ship's rope laid in rings, one level on the other, with its two ends hanging over it"""
    part = rock.GAME + [t for t, _ in m.parts].index('NW_CITY_ROPE_01'); c = np.array([0., -24.4]); rng = np.random.default_rng(3); r = 4.9; lines = [ring(c, R, y, n, 1.1 + 2.3 * k, rng) for k, (R, y, n) in enumerate(LEVELS)]
    def over(points):
        """an end: the game's course of it, lying on whatever is below"""
        p = smooth([(d * np.cos(np.radians(a)), 0, d * np.sin(np.radians(a))) for d, a in points]); p[:, 1] = top_of(np.hypot(p[:, 0] - c[0], p[:, 2] - c[1])) + r; w = np.ones(9) / 9; y = np.convolve(np.pad(p[:, 1], 4, 'edge'), w, 'valid'); p[:, 1] = np.maximum(y, p[:, 1]); return p
    a = over([(145.5, 92.2), (133.5, 93), (98.8, 96.5), (79.5, 115.5), (81.5, 148.5), (81.5, 172)]); a[:, 1] = np.minimum(a[:, 1], -18.4 + 9 * np.clip((np.arange(len(a)) / len(a) - .5) * 2, 0, 1)); b = over([(152, -69.5), (143, -73), (133, -78.5), (120, -87.5), (93, -96), (77.5, -109), (46, -136), (31, -170)]); b[-16:, 1] -= np.linspace(0, 9, 16) ; lines += [a, b]
    picture = lambda x, l: np.stack([.22 + .68 * x, l / 62], -1); return [(u, *made(lambda o: [lay(o, part, L, r, f, picture) for L in lines])) for (u, _), f in zip(odds.UNTIL, FINE)] + [(1e9, *odds.plants_last(m))]

def holder(m):
    """a rope wound round the bollard"""
    k = [t for t, _ in m.parts].index('NW_HARBOUR_ROPEWALL_01'); a = np.linspace(0, 5.6 * 2 * np.pi, 700); r = 3.35; y = np.linspace(-11.3, 23.9, len(a)); tuck = np.clip(1 - np.minimum(a, a[-1] - a) / .6, 0, 1) ** 2 * 6; w = .4 * np.sin(1.3 * a) + .3 * np.sin(2.7 * a + 1)
    line = np.stack([-.9 + (np.interp(y, (-11, 5, 25), (14.2, 12.8, 10.4)) - tuck + w) * np.cos(a), y + .5 * np.sin(1.7 * a), .3 + (np.interp(y, (-11, 5, 25), (22.8, 20.8, 19.4)) - tuck + w) * np.sin(a)], 1); picture = lambda x, l: np.stack([l / 188, .485 + .066 * x], -1); body = odds.auto(m); versions = []
    for u, *v in body[:-1]:
        fine = FINE[len(versions)]; V, I, S = v; o = odds.Out()
        for p, f, n in S:
            if p != rock.GAME + k: i = I[f:f + n]; w_, at = np.unique(i, return_inverse=True); o.put(p, V[w_, :3], V[w_, 3:6], V[w_, 6:], at.reshape(-1, 3))
        lay(o, rock.GAME + k, line, r, (fine[0] / 2, fine[1]), picture); versions.append((u, *o.joined()))
    return versions + body[-1:]

def made(put): o = odds.Out(); put(o); return o.joined()

def uneven(v, i, s):
    """how angular the coil is seen from above: the largest step of its outline, in parts of its radius, from a smooth one; without the two ends"""
    t = v[i, :3].reshape(-1, 3, 3).astype(float) - [0, 0, -24.4]; f = np.linspace(0, 1, 9)[:, None, None]; x = np.concatenate([t[:, k] * (1 - f) + t[:, (k + 1) % 3] * f for k in range(3)]).reshape(-1, 3); a = (np.degrees(np.arctan2(x[:, 2], x[:, 0])) % 360 // 5).astype(int); out = np.zeros(72); np.maximum.at(out, a, np.hypot(x[:, 0], x[:, 2]))
    c = np.arange(72); good = out < np.median(out) * 1.1; w = 2 * np.pi * c / 72; B = np.stack([g(k * w) for k in range(4) for g in ((np.cos, np.sin) if k else (np.cos,))], 1); return float(np.std((out - B @ np.linalg.lstsq(B[good], out[good], rcond=None)[0])[good]) / np.median(out))

BUILD = {COIL: coil, HOLDER: holder}
SIZES = {COIL: ([115, 62], [-89.1, -23.4, -146.1, 89.1, 23.4, 146.1]), HOLDER: ([64, 98], [-54.9, -48.7, -41.5, 54.9, 48.7, 41.5])}      # triangles of its parts, its box
def known(m):
    """whether it is the game's own model, not a mod's of the same name: ours is laid to its measure"""
    if m.name not in SIZES: return False
    p = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]); count, *box = SIZES[m.name]
    return [len(a) for _, a in m.parts] == count and abs(np.concatenate([p.min(0), p.max(0)]) - box[0]).max() < 1
def build(m): return BUILD[m.name](m), 0
