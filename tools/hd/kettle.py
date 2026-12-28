"""Cauldrons: the one that hangs by chains from three timbers, and the one that stands on the ground. Turned round, with a wall, a lip and an inside: the
broth in them can be seen through (g2render/world.cpp: HasBroth)."""
import numpy as np
import odds, parts, rock
from rope import smooth, unit                             # parts: it knows the names of what is hung on a joint

HANGING, STANDING = 'OC_FIREPLACE_V5', 'PART_10C6F174'
UNTIL = (1400, 3600, 8000, 1e9)
AROUND, STEPS = (72, 40, 24), (3, 2, 1)                  # for each distance: corners around a pot, rings between two places of its outline
# radius, height: up the outside, over the lip, down the inside
HUNG = [(0, -93.6), (20, -93), (32, -91), (39.5, -86.5), (45, -79), (47.6, -71), (46.8, -64), (42.6, -57), (37, -51.5), (34.6, -48), (36, -44.8), (39.5, -41.8), (41.8, -40.3),
        (42.3, -39.2), (41, -38.8), (38, -40.6), (34.8, -43.8), (33, -47), (34, -51), (39, -57), (43, -64), (44, -71), (41, -78.5), (35, -85.5), (20, -89.5), (0, -90)]
STOOD = [(0, 0), (28, .2), (34, 1), (38.5, 6), (43, 17), (45, 28), (44.8, 37), (42, 48), (37, 59), (33.6, 66), (33.4, 70), (35.6, 75), (38.6, 78.8), (39.5, 80),
         (38, 80), (34.6, 77.4), (32, 73.5), (31, 69), (33.8, 61), (38.6, 50), (41.6, 38), (41.8, 28), (39.6, 17), (34, 7), (20, 4), (0, 3.6)]

def grid(o, part, p, uv, closed=False):
    """rows x columns of places, smooth; closed: the last column lies on the first"""
    n, k = p.shape[:2]
    g, h = np.gradient(p, axis=0), np.gradient(p, axis=1)
    if closed: h[:, 0] = h[:, -1] = p[:, 1] - p[:, -2]
    q = np.cross(h, g); bad = np.linalg.norm(q, axis=2) < 1e-6
    q = unit(q)
    for r, near in ((0, 1), (n - 1, n - 2)):
        if bad[r].any(): q[r] = unit(q[near].mean(0))    # the middle of a floor
    i = np.arange(n * k).reshape(n, k)
    f = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 3); x = p.reshape(-1, 3)[f]
    f = f[np.linalg.norm(np.cross(x[:, 1] - x[:, 0], x[:, 2] - x[:, 0]), axis=1) > 1e-6]
    o.put(part, p.reshape(-1, 3), q.reshape(-1, 3), uv.reshape(-1, 2), f)

def turned(o, part, shape, axis, v, picture, dents):
    """a pot; picture(way around 0..1, how far along the outline 0..1, inside) -> its places in the picture"""
    line = smooth(np.c_[shape, np.zeros(len(shape))], STEPS[v])[:, :2]; line[:, 0] = line[:, 0].clip(0)
    lip = STEPS[v] * int(np.argmax([y for _, y in shape])); a = np.linspace(0, 1, AROUND[v] + 1); t = 2 * np.pi * a
    r, y = line[:, :1], np.broadcast_to(line[:, 1:], (len(line), len(a)))
    at = np.stack([r * np.cos(t), y, r * np.sin(t)], -1)
    x = at * [1, 0, 1]; x = at + unit(x) * ((rock.noise(at.reshape(-1, 3), 17, 5).reshape(y.shape) - .5) * dents * (r / 40).clip(0, 1))[..., None]
    x[:, -1] = x[:, 0]
    l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
    s = np.where(l <= l[lip], l / l[lip], 1 - (l - l[lip]) / (l[-1] - l[lip])); inside = l > l[lip]
    grid(o, part, x + [axis[0], 0, axis[1]], picture(*np.broadcast_arrays(a[None], s[:, None], inside[:, None])), True)

def mirrored(x, n): return 1 - abs(x * n % 1 * 2 - 1)     # 0..1..0, n times

def rod(o, part, line, r, k, uv):
    """a bar along line; r: one radius for each place, or one for all; uv(way around 0..1, cm along)"""
    d = unit(np.gradient(line, axis=0)); up = np.array([0, 1., 0]) if abs(d[:, 1]).max() < .9 else np.array([.31, .2, .93])
    s = unit(np.cross(d, up)); t = np.cross(s, d); a = np.linspace(0, 1, k + 1); w = 2 * np.pi * a
    q = np.cos(w)[None, :, None] * s[:, None] + np.sin(w)[None, :, None] * t[:, None]
    l = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
    r = np.broadcast_to(np.asarray(r, float).reshape(-1, 1) if np.ndim(r) < 2 else r, (len(line), k + 1))
    grid(o, part, line[:, None] + q * r[..., None], uv(*np.broadcast_arrays(a[None], l[:, None])), True)

def link(o, part, c, way, side, v, long=7.4, wide=4.6, wire=.68):
    """one link of a chain: a bar bent round, in the plane of way and side"""
    n, k = ((12, 6), (8, 4), (6, 3))[v]; t = np.linspace(0, 2 * np.pi, n + 1); w = np.linspace(0, 2 * np.pi, k + 1); h = (long - wide) / 2
    m = c + side * (np.cos(t) * (wide / 2 - wire))[:, None] + way * (np.sin(t) * (wide / 2 - wire) + h * np.tanh(3 * np.sin(t)))[:, None]
    d = np.roll(m[:-1], -1, 0) - np.roll(m[:-1], 1, 0); d = unit(np.r_[d, d[:1]]); z = np.cross(way, side); out = np.cross(d, z)
    p = m[:, None] + wire * (np.cos(w)[None, :, None] * out[:, None] + np.sin(w)[None, :, None] * z)
    a, b = np.meshgrid(mirrored(t / (2 * np.pi), 1), mirrored(w / (2 * np.pi), 1), indexing='ij')
    grid(o, part, p, np.stack([.64 + .08 * b, .3 + .3 * a], -1), True)

def chain(o, part, a, b, v, first=0):
    """links from a to b, each a quarter turn from the one before"""
    way = unit(b - a); s = unit(np.cross(way, [.3, .1, 1.])); t = np.cross(way, s); n = max(1, round(np.linalg.norm(b - a) / 5.6))
    for j in range(n): link(o, part, a + (b - a) * (j + .5) / n, way, s if (j + first) % 2 else t, v, long=np.linalg.norm(b - a) / n + 1.9)

def disc(o, part, axis, y, r, v, uv):
    """the broth, a little higher where it touches the wall"""
    a = np.linspace(0, 2 * np.pi, AROUND[v] + 1); q = np.array([0, .5, .93, 1.])[:, None] * r
    p = np.stack(np.broadcast_arrays(axis[0] + q * np.cos(a), y + .5 * (q / r) ** 24, axis[1] + q * np.sin(a)), -1); grid(o, part, p, uv(p))

def flat(a):
    """the picture on the game's flat broth, for any place"""
    q = a.reshape(-1, 5).astype(float); M = np.linalg.lstsq(np.c_[q[:, 0], q[:, 2], np.ones(len(q))], q[:, 3:], rcond=None)[0]
    return lambda p: np.stack([p[..., 0], p[..., 2], np.ones(p.shape[:2])], -1) @ M

def timber(o, part, legs, v):
    n, k = ((40, 20), (22, 12), (10, 8))[v]
    for j, c in enumerate(legs):
        q = c[..., :3].reshape(-1, 3).astype(float); low, high = q[q[:, 1] < -100].mean(0), q[q[:, 1] > 0].mean(0); way = unit(high - low)
        ends = (q - low) @ way; low, high = low + way * (ends.min() + 3), low + way * (ends.max() - 3); s = np.linspace(0, 1, n)
        bend = unit(np.cross(way, [0, 1, 0])); line = low + (high - low) * s[:, None] + bend * (1.6 * np.sin(np.pi * s) * (-1) ** j)[:, None]
        w = np.linspace(0, 2 * np.pi, k + 1); a, h = np.meshgrid(w, s * np.linalg.norm(high - low), indexing='ij')
        p = np.stack([np.cos(a) * 7, h / 6 + 40 * j, np.sin(a) * 7], -1).reshape(-1, 3); r = (8.1 - 1.2 * s)[:, None] * (.93 + .16 * rock.noise(p, 5, 3).reshape(k + 1, n).T)
        r[:, -1] = r[:, 0]
        for e, d in ((0, 1), (n - 1, -1)): r[e] *= .82
        bark = lambda a, l: np.stack([.715 + .18 * mirrored(a, 1), .995 - .99 * l / l.max()], -1)
        rod(o, part, line, r, k, bark)
        for e, d in ((0, -1), (-1, 1)):                  # its sawn ends
            x = line[e] + way * d * np.array([0, .8])[:, None, None]; t = unit(np.cross(way, [.31, .2, .93])); b = np.cross(t, way)
            ring = (np.cos(w)[:, None] * t + np.sin(w)[:, None] * b) * r[e][:, None]
            p = x + ring * np.array([1.0, 0])[:, None, None]; p = p if d > 0 else p[:, ::-1]
            grid(o, part, p, np.stack([.8 + .06 * np.cos(w) * np.array([1, 0])[:, None], .5 + .03 * np.sin(w) * np.array([1, 0])[:, None]], -1))

def hanging(m, o, v):
    chains, body, broth = m.parts[0][1], m.parts[1][1], m.parts[2][1]; axis = (-.6, -4.9); import fir
    rust = lambda a, s, inside: np.stack([.295 + .31 * mirrored(a, 3), np.where(inside, .69 + .2 * (1 - s), .975 - .305 * s)], -1)
    turned(o, rock.GAME + 1, HUNG, axis, v, rust, 1.1)
    iron = lambda a, l: np.stack([.33 + .1 * mirrored(a, 1), .305 + .07 * mirrored(l / 24, 1)], -1)
    legs = [c for c in fir.components(body) if len(c) == 22]; timber(o, rock.GAME + 1, legs, v)
    n = (72, 36, 18)[v]; w = np.linspace(0, 2 * np.pi, n + 1); hoop = np.stack([axis[0] + 34.9 * np.cos(w), np.full(n + 1, -49.2), axis[1] + 34.9 * np.sin(w)], -1)
    rod(o, rock.GAME + 1, hoop, 1.5, (8, 5, 3)[v], iron)     # an iron hoop round the neck
    eye = np.array([axis[0], 74, axis[1]]); top = eye + [0, 33, 0]
    chain(o, rock.GAME, top, eye, v); w = np.linspace(0, 2 * np.pi, (24, 12, 8)[v] + 1); ring = eye + np.stack([4.6 * np.cos(w), np.zeros(len(w)), 4.6 * np.sin(w)], -1)
    dark = lambda a, l: np.stack([.64 + .08 * mirrored(a, 1), .3 + .3 * mirrored(l / 30, 1)], -1)
    rod(o, rock.GAME, ring, 1.0, (7, 5, 3)[v], dark)
    for c in fir.components(chains):                     # to three ears at the hoop, where the game's chains end
        q = c[..., :3].reshape(-1, 3).astype(float); low = q[q[:, 1] < 0].mean(0) - [axis[0], 0, axis[1]]; d = unit(low * [1, 0, 1]); mid = np.array([axis[0], 0, axis[1]])
        w = np.linspace(-.25 * np.pi, 1.25 * np.pi, (16, 9, 6)[v]); side = np.cross(d, [0, 1., 0])
        ear = mid + d * 36.4 + [0, -46.6, 0] + d * (5.4 * np.cos(np.linspace(-1.2, 1.2, len(w))) + 1.4)[:, None] + np.array([0, 1., 0]) * (5.2 * np.sin(np.linspace(-1.2, 1.2, len(w))))[:, None]
        rod(o, rock.GAME + 1, ear, .85, (7, 5, 3)[v], iron)
        chain(o, rock.GAME, eye + d * 4.6, mid + d * 44.6 + [0, -45.4, 0], v, 1)
    disc(o, rock.GAME + 2, axis, -45.8, 33.6, v, flat(broth))

def standing(m, o, v):
    def plate(a, s, inside):                             # green plates between iron bands: at its foot, round its neck and inside its lip
        return np.stack([.585 + .33 * mirrored(a, 4), np.where(inside, np.interp(1 - s, (0, .075, 1), (.355, .415, .73)), np.interp(s, (0, .75, .82, 1), (.815, .415, .355, .24)))], -1)
    axis = (0, 70.8); turned(o, rock.GAME, STOOD, axis, v, plate, .8)
    disc(o, rock.GAME + 1, axis, 71.5, 31.7, v, flat(m.parts[1][1]))

BUILD = {HANGING: (hanging, [('MOMECHAIN01', 12), ('MOMEBRAZIER', 128), ('WAT_A0', 2)]), STANDING: (standing, [('MOMESMELT01', 64), ('OWODWAT_A0', 2)])}
MODELS = list(BUILD)
def kind(m):
    """whether it is the game's own, not a mod's of the same name"""
    return m.name in BUILD and [(t, len(a)) for t, a in m.parts] == BUILD[m.name][1] and all(np.isfinite(a).all() for _, a in m.parts)

def build(m):
    """as rock.build"""
    if not kind(m): raise ValueError('a cauldron of another make')
    way = sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(m.parts, m.normals)); versions = []
    for v, until in enumerate(UNTIL):
        if v < 3:
            o = odds.Out(); BUILD[m.name][0](m, o, v); x, i, s = o.joined()
            for part, first, n in s:                     # every face looks the way its normals do; the broth looks up
                t = i[first:first + n].reshape(-1, 3); q = x[t].astype(float)
                if part == rock.GAME + len(m.parts) - 1: j = np.unique(t); x[j, 3:6] *= np.where(x[j, 4:5] < 0, -1, 1); q = x[t].astype(float)
                c = (np.cross(q[:, 1, :3] - q[:, 0, :3], q[:, 2, :3] - q[:, 0, :3]) * q[..., 3:6].sum(1)).sum(1) * np.sign(way) < 0; t[c] = t[c][:, ::-1]; i[first:first + n] = t.reshape(-1)
            versions.append((until, x, i, s))
        else:
            vs, ix, s, base, first = [], [], [], 0, 0
            for k, ((_, a), n) in enumerate(zip(m.parts, m.normals)):
                u, back = np.unique(np.concatenate([a[..., :3], n, a[..., 3:]], 2).reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
                vs.append(u); ix.append(back.reshape(-1) + base); s.append((rock.GAME + k, first, back.size)); base += len(u); first += back.size
            versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), s))
    return versions, 0

def faults(m, versions):
    """what is wrong with it: closed walls that look outwards, the game's size, the broth inside the pot and level"""
    bad = []; p = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]); lo, hi = p.min(0), p.max(0)
    if len(versions) != 4: return ['%s: versions' % m.name]
    for k, (_, v, i, s) in enumerate(versions[:3]):
        def say(x): bad.append('%s version %d: %s' % (m.name, k, x))
        x = v[i].reshape(-1, 3, 8).astype(float); f = np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]); w = np.linalg.norm(f, axis=1)
        if not np.isfinite(v).all() or abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals'); continue
        if len(i) // 3 > (30000, 12000, 5000)[k]: say('%d triangles' % (len(i) // 3))
        if max((lo - v[:, :3].min(0)).max(), (v[:, :3].max(0) - hi).max(), (v[:, :3].min(0) - lo).max(), (hi - v[:, :3].max(0)).max()) > 8: say('another size')
        way = np.sign(sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(m.parts, m.normals)))
        if w[(f * x[..., 3:6].sum(1)).sum(1) * way < 0].sum() > .002 * w.sum(): say('sides turned round')
        if [q for q, _, _ in s] != [rock.GAME + j for j in range(len(m.parts))]: say('parts'); continue
        _, a, n = s[-1]; b = v[i[a:a + n]]; _, a, n = s[-2]; pot = v[i[a:a + n]]
        c = (b[:, [0, 2]].min(0) + b[:, [0, 2]].max(0)) / 2; r = np.hypot(*(b[:, [0, 2]] - c).T).max(); near = pot[abs(pot[:, 1] - b[:, 1].mean()) < (3, 4, 6)[k]]
        if np.ptp(b[:, 1]) > 1 or b[:, 4].min() < .5: say('the broth is not level')
        if not len(near) or not np.hypot(*(near[:, [0, 2]] - c).T).min() - 2 < r < np.hypot(*(near[:, [0, 2]] - c).T).max(): say('the broth does not reach the wall, or comes through it')
    return bad
