"""Grass along walls and in groups: the game's flat pictures on cards become single blades, rooted along the foot of each card, as dense and as high as the
grass painted there. The blades carry a picture of their own, made here in the colours of the game's."""
import numpy as np
import fir, mrm, rock
from fern import sheet
from leafy import UP, unit

MODELS = ['NW_NATURE_' + n for n in ('GRASSGROUP_01', 'SIDEPLANT_01', 'SIDEPLANT_BIG_01', 'SIDEPLANT_CORNER_01')]
TEX = 'HD_GRASS_BLADES'
LIKE = 'NW_NATURE_HOUSEGRASS_DECAL_01'
KINDS = 4                                                        # blades beside each other in our picture
UNTIL = [(700, 4, 1.), (1800, 3, .7), (4000, 2, .4), (1e9, 1, .2)]     # to (cm), steps along a blade, how many of them; fewer are wider
MOST = 700                                                       # blades of one model

def picture(like=None):
    """blades side by side, foot at the bottom: fibres, a pale rib, darker towards the foot, one kind half dry"""
    w, h = 64, 512; rng = np.random.default_rng(11); game = mrm.texture(like or LIKE).astype(float); on = game[..., 3] > 200; green = ((game[on][:, :3] / 255) ** 2.2).mean(0) ** (1 / 2.2) * 255
    out = np.zeros((h, w * KINDS, 4)); y = np.linspace(1, 0, h)[:, None]; x = np.linspace(-1, 1, w)[None]
    for k in range(KINDS):
        fibre = np.interp(np.linspace(0, 24, w), np.arange(25), rng.normal(0, 1, 25))[None]; spots = np.stack([np.interp(np.linspace(0, 40, h), np.arange(41), rng.normal(0, 1, 41))] * w, 1)
        light = (.62 + .75 * y) * (1 + .09 * fibre + .06 * spots) * (1 + .35 * np.exp(-(x / .12) ** 2)) * (1 - .16 * np.abs(x) ** 3)
        dry = np.clip((y - (.8, .9, .72, .35)[k]) * (4, 5, 3, 1.6)[k] + .12 * spots, 0, 1)[..., None]
        c = green * np.array([(1, 1, 1), (.9, 1.02, .9), (1.12, 1.06, .95), (1.2, 1.06, 1)][k])
        out[:, k * w:k * w + w, :3] = light[..., None] * (c * (1 - dry) + np.array([1.45, 1.28, 1.1]) * green.mean() * dry)
    out[..., 3] = 255; return np.clip(out, 0, 255)

def painted(name):
    """per column of the game's picture: how high the grass stands (0..1 of the picture) and how much of it there is"""
    a = mrm.texture(name)[..., 3] > 128; h = a.shape[0]; top = np.where(a.any(0), 1 - a.argmax(0) / h, 0); near = np.array([np.roll(top, s) for s in range(-6, 7)]).max(0)
    much = a[h * 3 // 5:].mean(0); return near, np.convolve(np.r_[much[-8:], much, much[:8]], np.ones(17) / 17, 'same')[8:-8]

def cards(m):
    """(texture, two or more triangles of one card, each once)"""
    for t, a in m.parts:
        seen, one = set(), []
        for q in a:
            k = tuple(sorted(map(tuple, q[:, :3].round(1))))
            if k not in seen: seen.add(k); one.append(q)
        one = np.array(one); _, i = np.unique(one.reshape(-1, 5).round(2), axis=0, return_inverse=True); i = i.reshape(-1, 3)     # two cards may share an edge, but not the picture on it
        own = rock.pieces(i, i.max() + 1)[i[:, 0]]
        for k in np.unique(own): yield t, one[own == k]

def blades(m):
    """foot, tip, width, kind, turn and bend of every blade, all kinds of heights mixed in one order"""
    rng = np.random.default_rng(5); size = np.ptp(np.concatenate([a for _, a in m.parts])[..., :3], axis=(0, 1)).max(); out = []
    for t, c in cards(m):
        at = sheet(c); uv = c[..., 3:].reshape(-1, 2).astype(float); p = c[..., :3].reshape(-1, 3).astype(float); (u0, v0), (u1, v1) = uv.min(0), uv.max(0); high, much = painted(t)
        wide = np.linalg.norm(at((u1, v1)) - at((u0, v1))); n = int(wide / 100 * (34 if t == LIKE else 26)); w = len(high); us = np.linspace(u0, u1, 400); p_ = much[(us * w).astype(int) % w] + .25 * much.mean(); us = rng.choice(us, n, p=p_ / p_.sum()) + rng.normal(0, .004, n)
        for u in us:
            h = min(high[int(u * w) % w], v1 - v0) * rng.triangular(.5, 1, 1.06); u = np.clip(u, u0, u1)
            if h < .04: continue
            foot, tip = at((u, v1)), at((np.clip(u + rng.normal(0, .035), u0, u1), v1 - h)); L = np.linalg.norm(tip - foot); d = rng.normal(0, 1, 3) * [1, 0, 1]
            out.append((foot + d * min(5, size * .012), tip + d * L * .10 + rng.normal(0, L * .05, 3), (1.1 + .017 * L) * rng.uniform(.8, 1.25), rng.integers(KINDS), rng.uniform(0, np.pi), rng.uniform(-.16, .22)))
    rng.shuffle(out); k = max(1, len(out) / MOST); return [(a, b, w * k ** .6, *r) for a, b, w, *r in out[:MOST]]

def solid(m, n=4000):
    """places of the grass that is painted on the cards, and the lowest edge of the cards"""
    rng = np.random.default_rng(9); out = []; low = 1e9
    for t, c in cards(m):
        a = mrm.texture(t)[..., 3] > 128; h, w = a.shape; r = rng.dirichlet((1, 1, 1), (n, 1))[:, 0]; q = (c[rng.integers(len(c), size=n)] * r[..., None]).sum(1)
        out.append(q[a[np.clip((q[:, 4] % 1.0001 * h).astype(int), 0, h - 1), (q[:, 3] * w).astype(int) % w], :3]); low = min(low, c[..., 1].min())
    return np.concatenate(out), low

def kind(m): return any('GRASS_DECAL' in t for t, _ in m.parts)

def build(m):
    """as fir.build"""
    B = blades(m); versions = []
    for until, steps, share in UNTIL:
        o = fir.Out(); t = np.linspace(0, 1, steps + 1)[:, None]
        for foot, tip, w, kind, turn, bend in B[:int(len(B) * share)]:
            d = tip - foot; L = np.linalg.norm(d); a = np.array([np.cos(turn), 0, np.sin(turn)]); side = unit((np.cross(d, a) + 1e-6)[None])[0]; out = unit((np.cross(side, d))[None])[0]
            c = foot + d * t + out * (bend * L * (t * t))+ UP * (-abs(bend) * .5 * L * t ** 3); half = side * w * .5 / share ** .7 * (1 - .92 * t ** 1.7)
            v = np.stack([c - half, c + half], 1).reshape(-1, 3); n = unit(unit(np.cross(np.gradient(c, axis=0), side)) * .55 + UP * .7); u = (kind + np.array([.06, .94])) / KINDS
            o.put(1, v, np.repeat(n, 2, 0), np.stack(np.broadcast_arrays(u[None], 1 - t * .98 - .01), -1).reshape(-1, 2), [f for i in range(steps) for f in ((2 * i, 2 * i + 2, 2 * i + 1), (2 * i + 1, 2 * i + 2, 2 * i + 3))])
        versions.append((until, *o.joined()))
    return versions, 0
