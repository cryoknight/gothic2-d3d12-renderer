"""More plants: ivy, spiky tufts and broad leaves. Each follows the game's own cards: what is painted there becomes a shape of its own."""
import numpy as np
import fir, mrm, rock
from fern import sheet
from leafy import UP, Crown, rounded, unit

UNTIL = [(900, 0), (2200, 1), (5000, 2), (1e9, 3)]

def once(a):
    """each triangle once, whichever side it shows"""
    seen, out = set(), []
    for q in a:
        k = tuple(sorted(map(tuple, q[:, :3].round(1))))
        if k not in seen: seen.add(k); out.append(q)
    return np.array(out)

def joined(t):
    """pieces that hang together in place and in the picture"""
    _, i = np.unique(t.reshape(-1, 5).round(2), axis=0, return_inverse=True); i = i.reshape(-1, 3); own = rock.pieces(i, i.max() + 1)[i[:, 0]]
    return [t[own == k] for k in np.unique(own)]

def ivy(m):
    """shoots along the middle of every strip, with leafy twigs to all sides"""
    P = [p for t, a in m.parts for p in joined(once(a))]; versions = []
    for until, v in UNTIL:
        o, rng = fir.Out(), np.random.default_rng(4)
        for p in P:
            uv = p[..., 3:].reshape(-1, 2); (u0, v0), (u1, v1) = uv.min(0), uv.max(0); at = sheet(p); mid = (u0 + u1) / 2
            n = max(4, int((v1 - v0) * 8)); c = np.array([at((mid, y)) for y in np.linspace(v0, v1, n)]); wide = np.linalg.norm(at((u0, (v0 + v1) / 2)) - at((u1, (v0 + v1) / 2)))
            L = np.r_[0, np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))]; c += rng.normal(0, .02 * wide, c.shape)
            if c[0, 1] < c[-1, 1]: c = c[::-1]; L = L[-1] - L[::-1]
            if v < 2: fir.tube(o, c, np.linspace(1.6, .6, n), (5, 3)[v], 60, 1)
            size = wide * (.52, .57, .64, .72)[v]; k = max(2, int(L[-1] / (size * (.12, .16, .2, .26)[v])))
            for s in np.linspace(0, L[-1], k):
                b = np.array([np.interp(s, L, c[:, q]) for q in range(3)]); f = np.array([np.interp(min(s + 5, L[-1]), L, c[:, q]) - np.interp(max(s - 5, 0), L, c[:, q]) for q in range(3)])
                az = rng.uniform(0, 2 * np.pi); d = unit(np.array([np.cos(az), 0, np.sin(az)]) * (.9, .9, .85, .65)[v] + unit(f + 1e-6) * .6 + UP * rng.uniform(-.3, .2)); side = unit(np.cross(d, rng.normal(0, 1, 3)))
                fir.spray(o, Crown(b - d * 60), b, d, side, size * rng.uniform(.7, 1.15), rng.uniform(.15, .4), rng.integers(2), rng.random() < .5, (3, 2, 2, 1)[v])
        versions.append((until, *o.joined()))
    return versions

def strip(o, c, side, w, kinds, K, taper, up):
    """a leaf along the points c, w wide, with the K-th of the kinds beside each other in our picture"""
    n = len(c) - 1; t = np.linspace(0, 1, n + 1)[:, None]; half = side * w * .5 * (1 - taper * t ** 1.5); x = np.stack([c - half, c + half], 1).reshape(-1, 3)
    q = unit(unit(np.cross(np.gradient(c, axis=0), side)) * .7 + UP * up); q = np.where(q[:, 1:2] < 0, -q, q)
    o.put(1, x, np.repeat(q, 2, 0), np.stack(np.broadcast_arrays(((K + np.array([.06, .94])) / kinds)[None], 1 - t * .98 - .01), -1).reshape(-1, 2), [f for i in range(n) for f in ((2 * i, 2 * i + 2, 2 * i + 1), (2 * i + 1, 2 * i + 2, 2 * i + 3))])

def spikes(m, thick=9):
    """tufts: stiff narrow leaves from the foot of every funnel to all places of its rim; thick: how many for each of its sides"""
    P = [p for t, a in m.parts if 'BARK' not in t for p in fir.components(once(a))]; versions = []
    for until, v in UNTIL:
        o, rng = fir.Out(), np.random.default_rng(4); steps, share = (4, 3, 2, 1)[v], (1, .55, .3, .17)[v]
        for p in P:
            q = p[..., :3].astype(float); every = q.reshape(-1, 3); foot = every[np.argmin(every[:, 1])]; rim = [x[np.linalg.norm(x - foot, axis=1) > 1] for x in q]; rim = [x for x in rim if len(x) == 2]
            for x in rim:
                for _ in range(max(1, int(round(thick * share)))):
                    tip = x[0] + (x[1] - x[0]) * rng.random(); d = (tip - foot) * rng.triangular(.6, 1, 1.05); L = np.linalg.norm(d); inner = rng.random() ** 2 * .7; d = unit(d * [1 - inner, 1, 1 - inner]) * L
                    t = np.linspace(0, 1, steps + 1)[:, None]; side = unit(np.cross(d, UP + rng.normal(0, .3, 3))); out = unit(np.cross(side, d)); out = out if out[1] > 0 else -out
                    c = foot + rng.normal(0, 1.5, 3) * [1, 0, 1] + d * t + out * (L * .07 * 4 * t * (1 - t)); strip(o, c, side, (1.6 + .03 * L) * rng.uniform(.8, 1.2) / share ** .7, 4, rng.integers(4), .93, .5)
        versions.append((until, *o.joined()))
    return versions

def wheat(m):
    """single stalks along the foot of every card, each with an ear"""
    from grass import cards, painted
    rng = np.random.default_rng(6); S = []
    for t, c in cards(m):
        at = sheet(c); uv = c[..., 3:].reshape(-1, 2).astype(float); (u0, v0), (u1, v1) = uv.min(0), uv.max(0); high, _ = painted(t); wide = np.linalg.norm(at((u1, v1)) - at((u0, v1)))
        for u in np.linspace(u0, u1, int(wide / 100 * 22)) + rng.normal(0, .01, int(wide / 100 * 22)):
            u = np.clip(u, u0, u1); h = high[int(u * len(high)) % len(high)] * rng.uniform(.8, 1.05); a, b = at((u, v1)), at((u, v1 - max(h, .3) * (v1 - v0))); j = rng.normal(0, 7, 3) * [1, 0, 1]; S.append((a + j, b + j + rng.normal(0, 9, 3) * [1, .3, 1], rng.integers(4), rng.uniform(0, np.pi)))
    rng.shuffle(S); versions = []
    for until, v in UNTIL:
        o, r = fir.Out(), np.random.default_rng(8); steps, share = (3, 2, 1, 1)[v], (1, .9, .6, .3)[v]; fat = 1 / share ** .6
        for a, b, K, turn in S[:int(len(S) * share)]:
            d = b - a; L = np.linalg.norm(d); lean = np.array([np.cos(turn), 0, np.sin(turn)]); across = np.array([-lean[2], 0, lean[0]]); ear = min(.2 * L, 26); at = lambda t: a + d * t[:, None] + lean * (L * .10 * t[:, None] ** 3)
            top = 1 - ear / L; strip(o, at(np.linspace(0, top + .02, steps + 1)), across, (1.1, 1.2, 1.6, 2)[v] * fat, 4, 0, .3, .08)
            grow, leaf = r.uniform(.3, .6), r.random() < .6
            if v < 2 and leaf: f = at(np.array([grow]))[0]; out = np.array([np.cos(turn * 3), 0, np.sin(turn * 3)]); strip(o, f + np.array([[0, 0, 0], [.13, .12, .13], [.24, .06, .24]]) * L * (out + UP * [0, 1, 0]), np.cross(out, UP), 1.6, 4, 0, .9, .3)
            c = at(np.array([top, top + .4 * ear / L, 1])); wide = (2, 2.1, 2.5, 3)[v] * fat; ax = unit(c[2] - c[0]); e1 = unit(np.cross(ax, lean + UP * .01)); e2 = np.cross(ax, e1); u0 = (K % 3 + 1) / 4
            if v == 0:                                          # a spindle of three sides, with awns
                ang = np.arange(4) * 2 * np.pi / 3; ring = np.cos(ang)[:, None] * e1 + np.sin(ang)[:, None] * e2
                o.put(1, np.concatenate([c[q] + ring * wide * w for q, w in enumerate((.45, 1, .15))]), unit(np.tile(ring, (3, 1)) + UP * .08), np.array([(u0 + .01 + .23 * j / 3, y) for y in (.99, .6, .01) for j in range(4)]),
                      [f for q in range(2) for j in range(3) for f in ((q * 4 + j, q * 4 + 4 + j, q * 4 + j + 1), (q * 4 + j + 1, q * 4 + 4 + j, q * 4 + j + 5))])
                for j in range(4): f = c[1] + (c[2] - c[1]) * j / 3.5; g = f + unit(ax + ring[j % 3] * .35) * ear * .6; o.put(1, np.array([f - e1 * .22, f + e1 * .22, g]), np.tile(unit(ring[j % 3] + UP * .08), (3, 1)), np.array([(.03, .5), (.1, .5), (.06, .1)]), [(0, 1, 2)])
            else:
                for e, n in ((e1, e2), (e2, e1))[:2 if v == 1 else 1]:
                    n = n if n[1] > 0 else -n; o.put(1, np.array([c[0], c[1] - e * wide, c[1] + e * wide, c[2] + ax * ear * .25]), np.tile(unit(n + UP * .08), (4, 1)), np.array([(u0 + .12, .99), (u0 + .01, .6), (u0 + .24, .6), (u0 + .12, .01)]), [(0, 1, 2), (1, 3, 2)])
        versions.append((until, *o.joined()))
    return versions

def wheat_picture():
    """a stem, and three ears of grains that lie over each other; nothing to be cut out"""
    h, w = 512, 128; rng = np.random.default_rng(3); game = mrm.texture('NW_NATURE_PLANT_03').astype(float); p = game[game[..., 3] > 200][:, :3]; p = p[np.argsort(p[:, 0] - p[:, 2])]
    def colour(a, b): return ((p[int(len(p) * a):int(len(p) * b)] / 255) ** 2.2).mean(0) ** (1 / 2.2) * 255       # sorted from its grey shadows to its orange ears
    gold, stem = colour(.8, 1), colour(.4, .8); Y, X = np.mgrid[0:h, 0:w].astype(float); out = np.full((h, w * 4, 4), 255.)
    out[:, :w, :3] = stem * (1 + .12 * np.sin(X / 3.1 + np.sin(Y / 90)) + .08 * np.sin(Y / 41) + rng.normal(0, .03, (h, w)))[..., None]
    for k in range(1, 4):
        c = np.full((h, w), .5)
        for row in range(27):                                   # from the top down, each over the tip of the lower
            for j in range(-1, 5):
                y, x = 500 - row * 19, (j + .5 * (row % 2)) * 32 + 8; r = ((X - x) / 17) ** 2 + ((Y - y) / 25) ** 2; on = r < 1; c = np.where(on, (1.18 - .6 * r - .22 * (Y - y) / 25) * rng.uniform(.88, 1.1), c)
        out[:, k * w:k * w + w, :3] = gold * (c / c.mean())[..., None]
    return np.clip(out, 0, 255)

def rice_picture():
    """as grass.picture: three green leaves and one of the ears' yellow, each in its colour of the game's picture"""
    import grass
    a = mrm.texture('MOWORICEPLANT01').astype(float); p = a[a[..., 3] > 200][:, :3]; green = p[p[:, 1] > 1.35 * p[:, 0]]; dry = p[(p[:, 0] > .95 * p[:, 1]) & (p.max(1) > 90)]
    out = grass.picture('MOWORICEPLANT01'); w = out.shape[1] // grass.KINDS; light = out[..., :3].mean(2, keepdims=True); y = np.linspace(1, 0, len(out))[:, None, None]
    for k in range(grass.KINDS):
        c = (dry if k == 3 else green).mean(0) * (1, 1.12, .9, 1.1)[k]; l = light[:, k * w:k * w + w]; l = l / l.mean((1, 2), keepdims=True) * (.62 + .55 * y); tip = np.clip((y - .84) * 5, 0, .6) * (k < 3)
        out[:, k * w:k * w + w, :3] = l * (c * (1 - tip) + dry.mean(0) * tip)
    return np.clip(out, 0, 255)

def rice(m):
    """rice and swampweed: from where the game's painted triangles meet, leaves that arch outwards and stalks whose ears hang over, grain by grain; the roots stay the game's"""
    import grass, odds
    if not all(np.isfinite(a).all() for _, a in m.parts): raise ValueError('its game file holds invalid numbers')
    k = [t for t, _ in m.parts].index('MOWORICEPLANT01'); c = once(m.parts[k][1]).astype(float); foot = np.array([t[t[:, 4].argmax(), :3] for t in c]); top = np.array([t[np.argsort(t[:, 4])[:2], :3] for t in c]); left = list(range(len(c))); P = []
    size = np.linalg.norm(top - foot[:, None], axis=2).mean()
    while left: on = [j for j in left if j == left[0] or np.linalg.norm(foot[j] - foot[left[0]]) < .3 * size]; left = [j for j in left if j not in on]; P.append((foot[on].mean(0), top[on].reshape(-1, 3)))
    versions = []
    for until, steps, leaves, ears, grains in ((700, 6, 11, 5, 14), (1800, 4, 11, 5, 6), (4000, 3, 7, 5, 0), (1e9, *((1, 6, 3) if len(P) > 3 else (3, 7, 5)), 0)):
        o = odds.Out(); rng = np.random.default_rng(12)
        for f, q in P:
            mid = q.mean(0); up = mid - f; H = np.linalg.norm(up); up = up / H; R = np.linalg.norm((q - mid) - ((q - mid) @ up)[:, None] * up, axis=1).mean(); x = unit(np.cross(up, [.3, .1, .9])[None])[0]; y = np.cross(up, x); start = rng.uniform(0, 6.28)
            draws = rng.uniform(-1, 1, (16, 6))                     # the same plant at every distance
            for j in range(leaves + ears):
                ear = j >= leaves; e = draws[11 + j - leaves if ear else j]; w = start + (j - leaves + .5) * 2 * np.pi / ears if ear else start + j * 2.39996; w += .25 * e[0]; out = x * np.cos(w) + y * np.sin(w); side = np.cross(up, out)
                far, high, droop = (.52 + .1 * e[1], .93 + .1 * e[2], .5) if ear else ((.72 + .22 * e[1], .84 + .16 * e[2], .42 + .2 * e[3]) if j % 3 else (.3 + .2 * e[1], .95 + .08 * e[2], .08))
                t = np.linspace(0, 1, steps + 1)[:, None]; line = f + out * R * far * (.25 * t + .75 * t ** 2.2) + up * H * high * (1.32 * t - .32 * t ** 2 - droop * t ** 5) + side * R * .06 * e[4] * t
                wide = (.013 if ear else .036) * H * (1 + .2 * e[5]) * (11 / leaves) ** .6; half = side * wide * (1 - (.4 if ear else .93) * t ** 1.8) * (.75 + .5 * np.minimum(t * 4, 1) if not ear else 1)
                v = np.stack([line - half, line + half], 1).reshape(-1, 3); g = np.gradient(line, axis=0); n = unit(unit(np.cross(g, np.broadcast_to(side, g.shape))) * .5 + UP * .7); u = ((3 if ear else j % 3) + np.array([.06, .94])) / grass.KINDS
                bands = [v] + ([np.stack([line - unit(np.cross(side, g)) * np.linalg.norm(half, axis=1)[:, None], line + unit(np.cross(side, g)) * np.linalg.norm(half, axis=1)[:, None]], 1).reshape(-1, 3)] if ear else [])
                for v in bands: o.put(1, v, np.repeat(n, 2, 0), np.stack(np.broadcast_arrays(u[None] if not ear else np.array([[1.06, 1.94]]) / grass.KINDS, 1 - t * .7 - .01), -1).reshape(-1, 2) if ear else np.stack(np.broadcast_arrays(u[None], 1 - t * .98 - .01), -1).reshape(-1, 2), [a for i in range(steps) for a in ((2 * i, 2 * i + 2, 2 * i + 1), (2 * i + 1, 2 * i + 2, 2 * i + 3))])
                if not ear: continue
                a = line[-1] - unit(g[-1:])[0] * .02 * H; d = unit((g[-1] - UP * np.linalg.norm(g[-1]) * .9)[None])[0]; L = .34 * H; h = np.cross(d, side); r = .028 * H
                if not grains:                                       # far off: one long grain
                    G = [(a + d * L * .45, d, L * .55, r * 1.7)]
                else: G = [(a + d * L * z / grains + (side * np.cos(z * 2.4) + h * np.sin(z * 2.4)) * r * (.95 - .5 * z / grains), unit((d + .35 * (side * np.cos(z * 2.4) + h * np.sin(z * 2.4)))[None])[0], r * 1.45, r * .62 * (15 / grains) ** .5) for z in range(grains)]
                for c_, l, long, thick in G:
                    s1 = unit(np.cross(l, [.5, .7, .1])[None])[0]; s2 = np.cross(l, s1); V = np.array([c_ - l * long, c_ + s1 * thick, c_ + s2 * thick, c_ - s1 * thick, c_ - s2 * thick, c_ + l * long]); N = unit(np.array([-l, s1, s2, -s1, -s2, l]) * .7 + UP * .4)
                    I = np.array([(0, 2, 1), (0, 3, 2), (0, 4, 3), (0, 1, 4), (5, 1, 2), (5, 2, 3), (5, 3, 4), (5, 4, 1)]); z = np.cross(V[1] - V[2], V[0] - V[2]) @ (V[[0, 1, 2]].mean(0) - c_)
                    o.put(1, V, N, np.array([(3.5, .02), (3.3, .1), (3.6, .1), (3.7, .1), (3.4, .1), (3.5, .2)]) / [grass.KINDS, 1], I if np.cross(V[2] - V[0], V[1] - V[0]) @ (V[[0, 1, 2]].mean(0) - c_) > 0 else I[:, ::-1])
        for r_, ((t, a), n) in enumerate(zip(m.parts, m.normals)):
            if r_ != k: o.put(rock.GAME + r_, a[..., :3].reshape(-1, 3), n.reshape(-1, 3), a[..., 3:].reshape(-1, 2), np.arange(len(a) * 3).reshape(-1, 3))
        versions.append((until, *o.joined()))
    return versions

def holed(t): return t.upper() + '-C.TEX' in mrm.catalog() and (mrm.texture(t)[..., 3] < 128).mean() > .05

def brightness(t, a):
    """for each triangle of a leaf picture how bright its whole leaf is, where it is painted"""
    pic = mrm.texture(t).astype(float); i = np.unique(a.reshape(-1, 5).round(2), axis=0, return_inverse=True)[1].reshape(-1, 3); own = rock.pieces(i, i.max() + 1)[i[:, 0]]
    r = np.random.default_rng(1).dirichlet((1, 1, 1), 60); u = np.einsum('rc,tcd->trd', r, a[..., 3:].astype(float)) % 1; c = pic[(u[..., 1] * pic.shape[0]).astype(int), (u[..., 0] * pic.shape[1]).astype(int)]; on = c[..., 3] >= 128
    total, n = np.zeros(own.max() + 1), np.zeros(own.max() + 1); np.add.at(total, own, (c[..., :3].sum(2) * on).sum(1)); np.add.at(n, own, on.sum(1)); return (total / np.maximum(n, 1))[own]

def shown(m):
    """which triangles of each part are kept: of a leaf's two sides the brighter one"""
    out = []
    for t, a in m.parts:
        if not holed(t): out.append(np.arange(len(a))); continue
        b, seen = brightness(t, a), {}
        for x, tri in enumerate(a):
            key = tuple(sorted(map(tuple, tri[:, :3].round(1))))
            if key not in seen or b[x] > b[seen[key]]: seen[key] = x
        out.append(np.array(sorted(seen.values())))
    return out

def curved(m):
    """broad leaves, stems, caps: they keep the game's picture; their few flat pieces become curved ones"""
    total = sum(len(a) for _, a in m.parts); best = next(s for s in (5, 4, 3, 2) if total * s * s <= (14000 if s > 2 else 1e9)); versions, keep = [], shown(m)
    for (until, v), steps in zip(UNTIL, (best, max(2, best - 2), 1)):
        P, Q, T, _ = rounded(np.concatenate([a for _, a in m.parts]), steps); one = len(P) // total; F = _[:len(_) // total]; V, I, S, n, f, at = [], [], [], 0, 0, 0       # all at once: parts and sides that touch stay together
        for k, (t, a) in enumerate(m.parts):
            here = slice(at * one, (at + len(a)) * one); at += len(a); q = Q[here].reshape(len(a), one, 3); way = np.sign((q.mean(1) * m.normals[k].mean(1)).sum(1)); q = q * np.where(way == 0, 1, way)[:, None, None]
            if holed(t): q = unit(q * np.where(q.mean(1)[:, 1] < 0, -1, 1)[:, None, None] + UP * .15)      # lit alike from both sides
            i = F[None] + np.arange(len(a))[:, None, None] * one; used, i = np.unique(i[keep[k]], return_inverse=True)
            V.append(np.c_[P[here], q.reshape(-1, 3), T[here]][used]); I.append(i.reshape(-1) + n); S.append((rock.GAME + k, f, i.size)); n += len(used); f += i.size
        versions.append((until if steps > 1 else 1e9, np.concatenate(V).astype('<f4'), np.concatenate(I).astype('<u4'), S))
    return versions

W, K = ['HD_THIN_BARK', 'HD_WHEAT'], ['HD_THIN_BARK', 'HD_SPIKES']
MODELS = {'NW_NATURE_HANGPLANTS_01': (ivy, ['HD_THIN_BARK', 'HD_BUSH_TWIGS']), 'NW_NATURE_HANGPLANTS_02': (ivy, ['HD_THIN_BARK', 'HD_BUSH_TWIGS']), 'NW_NATURE_PLANT_03': (wheat, W), 'OW_NATURE_BUSH_02': (spikes, K), 'OW_LOB_BUSH_V8': (spikes, K)}
MODELS.update({n: (rice, ['HD_THIN_BARK', 'HD_RICE']) for n in ('OW_LOB_RICEPLANT_ONE', 'OW_LOB_RICEPLANT_COUPLE', 'ITPL_WEED', 'ITPL_SWAMPHERB')})
CURVED = """OW_MUSHROOM_V2 OW_LOB_TREE_V11 OW_LOB_BUSH_V7 OW_LOB_BUSH_REED_V1 ADDON_PLANTS_THINTREE_01_200P ADDON_PLANTS_JUNGLETREE_02_163P
NW_NATURE_PLANT_02 NW_NATURE_WATERGRASS_02_100P OW_NATURE_OLDTREE_02 NW_NATURE_LIANA_01_87P NW_NATURE_DUCKWEED_72P ADDON_CANYONPLANT_BUSHES_02_240P
ADDON_CANYONPLANT_CACTUSBIG_02_165P ADDON_PLANTS_TREE_05_239P ADDON_PLANTS_TREE_01_353P ADDON_PLANTS_PALM_SHORT_BENT_01_170P ADDON_VALLEYPLANT_TREE_01_L_357P ADDON_PLANTS_PALM_STRAIGHT_01_151P
ADDON_PLANTS_TREE_04_275P ADDON_VALLEYPLANT_TREE_02_L_191P ADDON_PLANTS_JUNGLETREE_03_163P OW_MUSHROOM_V1 ADDON_VALLEYPLANT_TREE_02_XL_191P OW_LOB_TREE_DESTROYED_V2
ADDON_PLANTS_PALM_BEND_01_199P ADDON_VALLEYPLANT_TREE_01_XL_357P OW_LOB_DEADTREE_04 ADDON_VALLEYPLANT_TREE_04_XL_304P ADDON_PLANTS_WALLFERN_01_117P ADDON_PLANTS_JUNGLETREE_04_163P
ADDON_PLANTS_PALM_LONG_STRAIGHT_01_200P ADDON_CANYONPLANT_CACTUSLONG_02_97P OW_LOB_BUSH_V1 ADDON_PLANTS_PALM_LONG_BENT_02_200P ADDON_CANYONPLANT_CACTUSLONG_01_58P ADDON_PLANTS_PALM_LONG_BENT_01_200P
OW_LOB_BUSH_WATER_V1 OW_LOB_TREE_ROOT_V1 ADDON_VALLEYPLANT_TREE_03_XL_344P ADDON_PLANTS_SMALLPALM_02_73P ADDON_PLANTS_WALLFERN_02_234PP NW_NATURE_LIANA_01_400P
OW_LOB_DEADTREE_07 ADDON_CANYONPLANT_CACTUSBIG_01_165P ADDON_PLANTS_PALM_SHORT_STRAIGHT_01_170P NW_NATURE_WATERLILI_RED_32P ADDON_VALLEYPLANT_TREE_03_L_344P ADDON_PLANTS_WALLFERN_03_468P
ADDON_CANYONPLANT_BUSHES_04_240P ADDON_CANYONPLANT_TREE_01_1010P ADDON_PLANTS_TREE_03_279P NW_NATURE_WATERLILI_WHITE_64P ADDON_PLANTS_LIANA_BEND_01_120P ADDON_PLANTS_LIANA_LONG_01_27P
ADDON_PLANTS_SMALLPALM_01_73P OW_FOREST_HANGHIM_TREE_V3 ADDON_CANYONPLANT_BUSHES_01_120P OW_LOB_TREE_V10 ADDON_PLANTS_PALM_SHORT_BENT_02_170P NW_NATURE_WATERLILI_WHITE_32P
OW_LOB_TREE_V8 OW_LOB_BUSH_V2 OW_LOB_TREEGROUP_V3 OW_LOB_TREE_V5 OW_LOB_TREE_V6 OW_LOB_TREE_V9
ADDON_PLANTS_DEADTREE_01_1713P ADDON_PLANTS_DEADTREE_01_2300P ADDON_PLANTS_JUNGLETREE_01_1845P ADDON_PLANTS_TREE_02_1713P ITPL_BLUEPLANT ITPL_DEX_HERB_01
ITPL_FORESTBERRY ITPL_HEALTH_HERB_01 ITPL_HEALTH_HERB_02 ITPL_HEALTH_HERB_03 ITPL_MANA_HERB_01 ITPL_MANA_HERB_02
ITPL_MANA_HERB_03 ITPL_MUSHROOM_01 ITPL_MUSHROOM_02 ITPL_PERM_HERB ITPL_PLANEBERRY ITPL_SPEED_HERB_01
ITPL_STRENGTH_HERB_01 NW_CITY_FLOWERPOT_01 OW_FOREST_TREE_V1 OW_FOREST_TREE_V2 OW_FOREST_TREE_V3 OW_FOREST_TREE_V4
OW_FOREST_TREE_V5 OW_LOB_DEADTREE_06 OW_LOB_TREEGROUP_V1 OW_LOB_TREEGROUP_V2 OW_LOB_TREE_V12 OW_LOB_TREE_V13
OW_LOB_TREE_V2 OW_LOB_TREE_V3 OW_LOB_TREE_V4 OW_NATURE_OLDTREE_01""".split()
MODELS.update({n: (curved, []) for n in CURVED})
LIKE = {'HD_SPIKES': 'MOWOBUSH04', 'HD_RICE': 'MOWORICEPLANT01', 'HD_WHEAT': 'NW_NATURE_PLANT_03'}          # the game's pictures whose colours ours have
def kind(m): return bool(m.parts)
def build(m): return MODELS[m.name][0](m), 0
