"""Shackles that hang from a ceiling: the game has rings painted on crossed boards. Here every link is a forged bar bent round, and at the end hangs an iron
cuff with a hinge, a bolt and a ring, in a picture of our own: black iron with rust in it, worn bright where link rubs on link."""
import numpy as np
import cupboard, metalwork as metal, odds
from kettle import grid
from rope import unit

MODELS = ['NW_MISC_CHAIN_01', 'OC_LOB_CHAIN']
IRON = 'HD_IRON'                                          # 1024 x 512: left 2 x 4 pictures of a quarter of a link (from its bow to its side, from inside to outside), right plain iron, 64 cm wide
cupboard.SIZE[IRON] = (512, 1024)
PITCH, WIRE, WIDE = 11.5, 2.5, 16.8                       # cm: from link to link as painted, half as thick as the bar, across
EYE = 1.7                                                 # half as thick as the ring that goes round the cuff's band
CUFF, BAND, THICK = 16.4, 4.8, 1.8                        # radius, half as wide as the band, half as thick

def iron():
    n = 512; S = metal.spread
    big, mid, fine, dents = S(n, 2 * n, 46, 31), S(n, 2 * n, 12, 32), S(n, 2 * n, 1.1, 33), S(n, 2 * n, 5, 34)
    grain, blows = S(n, 2 * n, .5, 36), S(n, 2 * n, 3.2, 37); gy, gx = np.gradient(blows); relief = np.clip((gx + gy) * .7, -.08, .08)       # hammer marks, lit from one side
    a = np.array([116., 113, 111]) * (.42 + .66 * mid + .16 * fine + .16 * grain + relief)[..., None]
    rust = np.clip((big * .5 + mid * .3 + fine * .2 - .5) * 5, 0, 1) * (.25 + .55 * dents); a = a * (1 - rust[..., None]) + np.array([104., 66, 42]) * (.6 + .7 * fine)[..., None] * rust[..., None]
    pit = np.clip((S(n, 2 * n, 2.2, 35) - .70) * 7, 0, 1)[..., None]; a = a * (1 - .5 * pit)
    y, x = np.mgrid[0:n, 0:n].astype(float); u, v = x % 256 / 256, y % 128 / 128
    rub = np.clip(1.25 - np.hypot(u / .34, v / .5) - .35 * (dents[:, :n] - .5), 0, 1)[..., None]      # the inside of the bow
    grime = np.clip(1 - np.abs(np.hypot(u / .34, v / .5) - 1.45) / .4, 0, 1)[..., None]
    left = a[:, :n] * (1 - .35 * grime); a[:, :n] = left * (1 - rub) + np.array([186., 184, 180]) * (.78 + .3 * fine[:, :n])[..., None] * rub
    edge = np.clip((v - .8) / .2, 0, 1)[..., None] * (dents[:, :n, None] > .45); a[:, :n] *= 1 + .22 * edge
    return np.dstack([np.clip(a, 0, 255), np.full((n, 2 * n), 255.)])
metal.PICTURES[IRON] = iron

def bar(o, line, r, k, uv, flat=(1, 1), side=None):
    """a closed bar along line, last place = first; side: the way its section's first axis points"""
    d = np.roll(line[:-1], -1, 0) - np.roll(line[:-1], 1, 0); d = unit(np.r_[d, d[:1]]); t = np.cross(d, side); t = unit(t); w = np.linspace(0, 2 * np.pi, k + 1)
    p = line[:, None] + (r * flat[0] * np.cos(w))[..., None] * side + (r * flat[1] * np.sin(w))[..., None] * t[:, None]; p[:, -1] = p[:, 0]; p[-1] = p[0]
    grid(o, 1, p, uv, True)

def link(o, c, way, side, v, rng, long=None, wide=WIDE, wire=WIRE):
    """one link: c its middle, way along the chain, side across, both at right angles"""
    long = long or PITCH + 4 * wire - .3; n, k = ((32, 12), (16, 7), (8, 4))[v]; t = np.linspace(0, 2 * np.pi, n + 1); s = wide / 2 - wire; h = long / 2 - wire - s
    m = c + side * (np.cos(t) * s)[:, None] + way * (np.sin(t) * s + h * np.tanh(3.2 * np.sin(t)))[:, None]; z = np.cross(way, side)
    w = np.linspace(0, 2 * np.pi, k + 1); r = wire * (1 + .07 * np.abs(np.sin(t)) ** 6)[:, None] * np.ones(k + 1)              # a little thicker where it was welded
    e = rng.uniform(0, 6, 3)                              # as many in every version, else the links turn when it changes
    if v < 2: r = r * (1 + .05 * np.sin(3 * t + e[0])[:, None] * np.cos(w + e[1])) * (1 + .03 * np.sin(5 * w + e[2]))        # hammered
    a = 1 - np.abs(np.sin(t)); a = np.arcsin(np.clip(1 - a, 0, 1)) / (np.pi / 2); bow = 1 - a      # 0 at the bows, 1 at the sides
    d = np.roll(m[:-1], -1, 0) - np.roll(m[:-1], 1, 0); d = unit(np.r_[d, d[:1]]); out = np.cross(d, z); out *= np.sign((out * (m - c)).sum(1))[:, None]
    inner = np.arccos(np.clip(np.sin(w), -1, 1)) / np.pi  # 0 inside, 1 outside
    p = m[:, None] - (r * np.sin(w))[..., None] * out[:, None] + (r * np.cos(w))[..., None] * z; p[:, -1] = p[:, 0]; p[-1] = p[0]
    col, row = rng.integers(2), rng.integers(4); q = np.stack(np.broadcast_arrays((col * 256 + 12 + 232 * bow[:, None]) / 1024, (row * 128 + 10 + 108 * inner[None]) / 512), -1)
    grid(o, 1, p, q, True)

def plain(x, y): return np.stack([(528 + 480 * (1 - abs(x / 60 % 2 - 1))) / 1024, (8 + 496 * (1 - abs(y / 62 % 2 - 1))) / 512], -1)
def cuff(o, c, v, rng):
    """hangs from its top at c, in the plane of x and y"""
    n, k = ((72, 16), (36, 10), (16, 4))[v]; mid = c - [0, CUFF + THICK, 0]; t = np.linspace(0, 2 * np.pi, n + 1); w = np.linspace(0, 2 * np.pi, k + 1)
    e = lambda x, q: np.sign(x) * np.abs(x) ** q; a, b = e(np.cos(w), .35), e(np.sin(w), .5)       # a flat band with rounded edges, its rims rolled
    R = np.array([1, 0, 0]) * np.cos(t)[:, None] + np.array([0, 1., 0]) * np.sin(t)[:, None]; dent = .10 * (np.sin(5 * t + 1) + .6 * np.sin(11 * t))[:, None] if v < 2 else 0
    p = mid + R[:, None] * (CUFF + dent + THICK * b * (1 + .45 * np.abs(a) ** 8))[..., None] + np.array([0, 0, BAND]) * a[None, :, None]; p[:, -1] = p[:, 0]; p[-1] = p[0]
    along = t * CUFF; rim = np.r_[0, np.cumsum(np.hypot(np.diff(a) * BAND, np.diff(b) * THICK))]; grid(o, 1, p, plain(*np.broadcast_arrays(along[:, None], rim[None] + 9)), True)
    def pin(x, half, r, sides, head=0):                    # upright to the band's edge: along z
        prof = [(0, -half - head), (r * .75, -half - head), (r, -half - head * .5), (r, half + head * .5), (r * .75, half + head), (0, half + head)]
        z = np.array(prof); q = np.linspace(0, 2 * np.pi, sides + 1); z2 = np.repeat(z, 2, 0)[1:-1] if v < 2 else z     # hard edges
        P = np.stack([z2[:, :1] * np.cos(q), z2[:, :1] * np.sin(q), np.broadcast_to(z2[:, 1:], (len(z2), len(q)))], -1) + x
        for j in range(len(P) - 1):
            if np.abs(P[j] - P[j + 1]).max() > 1e-6: grid(o, 1, P[j:j + 2] if np.linalg.norm(P[j + 1, 0] - P[j + 1, 1]) > 1e-6 or np.linalg.norm(P[j, 0] - P[j, 1]) > 1e-6 else P[j:j + 2], plain(*np.broadcast_arrays((q * r)[None], (z2[j:j + 2, 1] + z2[j:j + 2, 0] + 20)[:, None])), True)
    s = (14, 9, 5)[v]; out = CUFF + THICK + 1.0
    for g in (-3.1, 0, 3.1) if v < 2 else (0,): pin(mid + [-out, 0, g], 1.35 if v < 2 else 4.4, 1.9, s)                     # the hinge's knuckles
    if v < 2: pin(mid + [-out, 0, 0], 5.0, .8, s)
    for y in (-1.9, 1.9):                                  # two ears that a bolt holds together
        w2 = np.linspace(0, 2 * np.pi, (16, 10, 6)[v] + 1); f = np.stack([e(np.cos(w2), .6) * 3.0, np.zeros(len(w2)), e(np.sin(w2), .6) * 3.3], -1) + mid + [out + 1.6, y, 0]; h = np.array([0, 1.1, 0])
        ring = [f * 0 + (mid + [out + 1.6, y, 0]) - h, f - h]; top = [f + h, f * 0 + (mid + [out + 1.6, y, 0]) + h]
        for P in (np.stack(ring[::-1]), np.stack([f + h, f - h]), np.stack(top[::-1])): grid(o, 1, P, plain(P[..., 0] + 40, P[..., 1] + P[..., 2] + 30), True)
    q = np.linspace(0, 2 * np.pi, (12, 8, 5)[v] + 1)
    for lo, hi, r in ((-4.6, 4.6, .95), (3.4, 5.4, 1.9), (-4.6, -3.4, 1.7)):
        z = np.array([(0, lo), (r, lo), (r, lo), (r, hi), (r, hi), (0, hi)]); P = np.stack([z[:, :1] * np.cos(q), np.broadcast_to(z[:, 1:], (6, len(q))), z[:, :1] * np.sin(q)], -1) + mid + [out + 2.2, 0, 0]
        for j in (0, 2, 4): Q = P[j:j + 2][::-1]; grid(o, 1, Q, plain(Q[..., 0] + 50, Q[..., 1] + Q[..., 2] + 40), True)

def plate(o, c, v):
    """what the chain is fastened to: round, bevelled, with four nails, against the ceiling at c"""
    k = (40, 20, 10)[v]; q = np.linspace(0, 2 * np.pi, k + 1); C = np.stack([np.cos(q), 0 * q, np.sin(q)], -1); up = np.array([0, 1., 0])
    def turned(rows, at):
        for (r, y), (s, z) in zip(rows, rows[1:]): P = np.stack([at + C * s + up * z, at + C * r + up * y]); grid(o, 1, P, plain(P[..., 0] - c[0] + 30, P[..., 2] - c[2] + P[..., 1] - c[1] + 90), True)
    turned([(0, -2.2), (9.5, -2.2), (10.8, -1.2), (10.8, 1.5)], c)
    for a in np.arange(4) * np.pi / 2 + .8 if v < 2 else (): turned([(0, -3.2), (.8, -3.0), (1.3, -2.1)], c + np.array([np.cos(a), 0, np.sin(a)]) * 7.6)

def kind(m):
    a = m.parts[0][1]
    return m.name in MODELS and [t for t, _ in m.parts] == ['MOMECHAIN02'] and len(a) in (20, 21) and bool(np.isfinite(a).all())

def build(m):
    if not kind(m): raise ValueError('shackles of another make')
    import fir
    C = sorted(fir.components(m.parts[0][1]), key=len); q = C[1][..., :3].reshape(-1, 3); top = float(q[:, 1].max()); low = float(C[0][..., 1].min()); versions = []
    for v in range(3):
        o = odds.Out(); rng = np.random.default_rng(8); end = np.array([0, low + 2 * (CUFF + THICK), 0]); ring = 2 * (BAND + .3 + 2 * EYE); hole = BAND + .3; eye = end + [0, hole - 2 * THICK - .5, 0]      # its lower bar under the band, the band's rims inside it
        cuff(o, end, v, rng)                              # an upright ring round the band, the links above it
        x, y, z = np.eye(3); link(o, eye, y, z, v, rng, long=ring, wide=ring, wire=EYE)
        a = eye + [0, hole - 2 * WIRE + (PITCH + 4 * WIRE - .3) / 2, 0]; n = int(np.ceil((top - a[1]) / PITCH)); turn = np.cumsum(rng.normal(0, .07, n)); lean = np.cumsum(rng.normal(0, .12, (n, 2)), 0) * np.linspace(1, 0, n)[:, None] ** .5
        for j in range(n):
            t = turn[j] + (0 if j % 2 == 0 else np.pi / 2); link(o, a + [lean[j, 0], j * PITCH, lean[j, 1]], y, np.array([np.cos(t), 0, np.sin(t)]), v, rng)
        plate(o, np.array([0, top, 0]), v); versions.append(o.joined())
    m.looks = {1: (1, 0, 1., .3)}; return metal.finished(m, versions)
