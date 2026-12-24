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
            size = wide * (.52, .6, .72, .85)[v]; k = max(2, int(L[-1] / (size * (.12, .16, .2, .3)[v])))
            for s in np.linspace(0, L[-1], k):
                b = np.array([np.interp(s, L, c[:, q]) for q in range(3)]); f = np.array([np.interp(min(s + 5, L[-1]), L, c[:, q]) - np.interp(max(s - 5, 0), L, c[:, q]) for q in range(3)])
                az = rng.uniform(0, 2 * np.pi); d = unit(np.array([np.cos(az), 0, np.sin(az)]) * (.9, .9, .8, .45)[v] + unit(f + 1e-6) * .6 + UP * rng.uniform(-.3, .2)); side = unit(np.cross(d, rng.normal(0, 1, 3)))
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
        for u in np.linspace(u0, u1, int(wide / 100 * 17)) + rng.normal(0, .01, int(wide / 100 * 17)):
            u = np.clip(u, u0, u1); h = high[int(u * len(high)) % len(high)] * rng.uniform(.8, 1.05); a, b = at((u, v1)), at((u, v1 - max(h, .3) * (v1 - v0))); j = rng.normal(0, 7, 3) * [1, 0, 1]; S.append((a + j, b + j + rng.normal(0, 9, 3) * [1, .3, 1], rng.integers(4), rng.uniform(0, np.pi)))
    rng.shuffle(S); versions = []
    for until, v in UNTIL:
        o = fir.Out(); steps, share, sheets = (4, 2, 1, 1)[v], (1, .9, .6, .3)[v], (2, 2, 1, 1)[v]
        for a, b, K, turn in S[:int(len(S) * share)]:
            t = np.linspace(0, 1, steps + 1)[:, None]; d = b - a; L = np.linalg.norm(d); lean = np.array([np.cos(turn), 0, np.sin(turn)]); c = a + d * t + lean * (L * .10 * t ** 3)
            for k in range(sheets): strip(o, c, np.array([np.cos(turn + k * np.pi / 2), 0, np.sin(turn + k * np.pi / 2)]), L * .085 / share ** .6, 4, K, 0, .5)
        versions.append((until, *o.joined()))
    return versions

def wheat_picture():
    """four stalks beside each other: a thin stem, a leaf, an ear of grains with awns"""
    h, w = 1024, 96; rng = np.random.default_rng(3); game = mrm.texture('NW_NATURE_PLANT_03').astype(float); on = game[..., 3] > 200; g = (game[on][:, :3] / 255) ** 2.2; order = g.sum(1).argsort(); gold = g[order[len(g) // 2:]].mean(0) ** (1 / 2.2) * 255; stem = g[order[len(g) // 6:len(g) * 2 // 3]].mean(0) ** (1 / 2.2) * 255
    out = np.zeros((h, w * 4, 4)); Y, X = np.mgrid[0:h, 0:w].astype(float)
    for k in range(4):
        a = np.zeros((h, w)); c = np.zeros((h, w, 3)); mid = w / 2 + 3 * np.sin(Y / h * 5 + k)
        def lay(on, colour): a[on] = 255; c[on] = colour[on] if colour.ndim == 3 else colour
        e = np.abs(X - mid); lay((e < 4.5) & (Y > 200), stem * (1.05 - .5 * (e / 5) ** 2 + .1 * np.sin(Y / 9))[..., None])
        y0 = 520 + 90 * k; s = (y0 - Y) / 190; x = mid + (1 if k % 2 else -1) * 34 * s; lay((s > 0) & (s < 1) & (np.abs(X - x) < 6 * (1 - s) + 1), stem * (1.1 - .3 * s)[..., None])
        for i in range(26):                                     # awns first, grains over them
            y = 300 - i * 8.2; sg = 1 if i % 2 else -1; s = (y - Y) / 105; lay((s > 0) & (s < 1) & (np.abs(X - (mid + sg * (8 + 26 * s))) < 1.6), gold * 1.05)
        for i in range(26):
            y = 312 - i * 8.2; sg = 1 if i % 2 else -1; cx = mid + sg * 8.5 * (1 - .35 * i / 26); dx, dy = X - cx, Y - y; u, q = (dx * .92 - sg * dy * -.38) / 8.2, (dy * .92 + sg * dx * .38 * -1) / 14.5; r = u * u + q * q
            lay(r < 1, gold * ((1.22 - .55 * r - .12 * q) * rng.uniform(.9, 1.08))[..., None])
        out[:, k * w:k * w + w] = np.dstack([c, a])
    return np.clip(out, 0, 255)

def holed(t): return t.upper() + '-C.TEX' in mrm.catalog() and (mrm.texture(t)[..., 3] < 128).mean() > .05

def curved(m):
    """broad leaves, stems, caps: they keep the game's picture; their few flat pieces become curved ones"""
    total = sum(len(a) for _, a in m.parts); best = next(s for s in (5, 4, 3, 2) if total * s * s <= (14000 if s > 2 else 1e9)); versions = []
    for (until, v), steps in zip(UNTIL, (best, max(2, best - 2), 1)):
        V, I, S, n, f = [], [], [], 0, 0
        for k, (t, a) in enumerate(m.parts):
            pic = mrm.texture(t).astype(float) if holed(t) else None; light = lambda u: pic[int(u[1] % 1 * pic.shape[0]), int(u[0] % 1 * pic.shape[1]), :3].sum()
            p, q, uv, i = rounded(a, steps); seen, keep = {}, []         # both sides together: single ones may be turned any way, and their edges would come apart
            for x, tri in enumerate(a):
                key = tuple(sorted(map(tuple, tri[:, :3].round(1))))
                if pic is None: keep.append(x); continue
                b = light(tri[:, 3:].mean(0))                      # of a leaf's two sides the brighter one
                if key not in seen: seen[key] = (b, len(keep)); keep.append(x)
                elif b > seen[key][0]: keep[seen[key][1]] = x; seen[key] = (b, seen[key][1])
            one = len(p) // len(a); mine = q.reshape(len(a), one, 3); way = np.sign((mine.mean(1) * m.normals[k].mean(1)).sum(1)); q = (mine * np.where(way == 0, 1, way)[:, None, None]).reshape(-1, 3)
            if holed(t): q = unit(np.where(q[:, 1:2] < 0, -q, q) + UP * .15)      # lit alike from both sides
            i = i.reshape(len(a), -1, 3)[keep]; used, i = np.unique(i, return_inverse=True)
            V.append(np.c_[p, q, uv][used]); I.append(i.reshape(-1) + n); S.append((rock.GAME + k, f, i.size)); n += len(used); f += i.size
        versions.append((until if steps > 1 else 1e9, np.concatenate(V).astype('<f4'), np.concatenate(I).astype('<u4'), S))
    return versions

W, K = ['HD_THIN_BARK', 'HD_WHEAT'], ['HD_THIN_BARK', 'HD_SPIKES']
MODELS = {'NW_NATURE_HANGPLANTS_01': (ivy, ['HD_THIN_BARK', 'HD_BUSH_TWIGS']), 'NW_NATURE_HANGPLANTS_02': (ivy, ['HD_THIN_BARK', 'HD_BUSH_TWIGS']), 'NW_NATURE_PLANT_03': (wheat, W), 'OW_NATURE_BUSH_02': (spikes, K), 'OW_LOB_BUSH_V8': (spikes, K)}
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
LIKE = {'HD_SPIKES': 'MOWOBUSH04', 'HD_WHEAT': 'NW_NATURE_PLANT_03'}          # the game's pictures whose colours ours have
def kind(m): return bool(m.parts)
def build(m): return MODELS[m.name][0](m), 0
