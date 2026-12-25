"""Real hair and beards for what the game only paints. Strands for each head shape, and for each face picture a map of where its hair grows,
how long it is and which way the painted lines run. See docs/2026-12-24-hair-design.md; g2render/hd_pack.h has the formats."""
import re, struct, zlib
import numpy as np
import mrm, bow, fur

S = 128                                                     # a map's side
MOST = 24000                                                # strands a head
BALD, SCARF, BONNET = (9, 19, 31), (160, 161), (143,)       # tattoos and folds that look like hair; under a scarf only the beard grows
WOMEN = range(137, 159)
LONG = 5.5                                                  # cm, as in models.hlsl
STRAND = np.dtype([('rest', '<f4', 3), ('at', '<u2', 3), ('share', '<u2', 2), ('nrm', '<i2', 3), ('tu', '<f2', 3), ('tv', '<f2', 3), ('uv', '<f2', 2),
                   ('most', '<f2'), ('rank', '<u2'), ('bulge', '<f2'), ('spare', '<u2')])
unit = lambda v: v / (np.linalg.norm(v, axis=-1, keepdims=True) + 1e-9)
Y, X = np.mgrid[:S, :S] / S
ell = lambda x, y, a, b: ((X - x) / a) ** 2 + ((Y - y) / b) ** 2 < 1
SKIN = ((abs(X - .5) < .12) & (Y > .27) & (Y < .40)) | ((abs(abs(X - .5) - .13) < .035) & (Y > .55) & (Y < .68))      # forehead, cheeks
SCALP = (Y < .16) | ((abs(X - .5) > .40) & (Y < .55))
EARS = ell(.2, .52, .055, .13) | ell(.8, .52, .055, .13)
LIPS, NOSE = ell(.5, .80, .105, .05), ell(.5, .655, .075, .055)
FACE = ell(.5, .55, .20, .27) & (Y < .68)                   # eyes, nose
BEARD = (Y > .62) & (abs(X - .5) < .34)

def faces(): return sorted((n[:-6] for n in mrm.catalog() if re.match(r'HUM_HEAD_V\d+_C0-C\.TEX$', n)), key=number)
def number(face): return int(re.search(r'_V(\d+)_', face)[1])
def heads(): return sorted(n[:-4] for n in mrm.catalog() if re.match(r'HUM_HEAD_\w+\.MMB$', n))

def blur(a, r):
    for ax in (0, 1):
        c = np.cumsum(np.pad(a, [(r + 1, r) if k == ax else (0, 0) for k in (0, 1)], 'edge'), ax)
        a = (np.take(c, range(2 * r + 1, c.shape[ax]), ax) - np.take(c, range(c.shape[ax] - 2 * r - 1), ax)) / (2 * r + 1)
    return a

def small(face):
    a = mrm.texture(face)[..., :3].astype(float)
    h, w = a.shape[:2]
    if h < S or w < S: a = a.repeat(-(-S // h), 0).repeat(-(-S // w), 1); h, w = a.shape[:2]
    return a[:h // S * S, :w // S * S].reshape(S, h // S, S, w // S, 3).mean((1, 3))

def pieces(low):
    """number of each joined patch, and its size"""
    lab, size = np.zeros(low.shape, int), [0]
    for y, x in zip(*np.nonzero(low)):
        if lab[y, x]: continue
        todo, k = [(y, x)], len(size)
        lab[y, x] = k; size.append(0)
        while todo:
            a, b = todo.pop(); size[k] += 1
            for c, d in ((a + 1, b), (a - 1, b), (a, b + 1), (a, b - 1)):
                if 0 <= c < S and 0 <= d < S and low[c, d] and not lab[c, d]: lab[c, d] = k; todo.append((c, d))
    return lab, np.array(size)

def mask(face, tex=None):
    """0..1: hair. A spot is hair if it is nearer to the scalp's look than to the cheeks'"""
    n, tex = number(face), small(face) if tex is None else tex
    if n in BONNET: return np.zeros((S, S))
    s = np.log(tex + 12)
    own = lambda q: (q - q.mean(-1, keepdims=True)) * 2.5
    grey = tex.mean(-1)
    f = np.concatenate([s.mean(-1, keepdims=True), own(s), blur(np.hypot(*np.gradient(grey)) / (grey + 12), 3)[..., None] * 6], -1)
    k = np.concatenate([np.median(s[SKIN], 0).mean(keepdims=True), own(np.median(s[SKIN], 0)), [np.median(f[SKIN][:, 4])]])
    h = np.median(f[SCALP], 0)
    top = np.zeros((S, S))
    if np.linalg.norm(h - k) >= .42 and n not in BALD and n not in SCARF:
        top = np.minimum(blur(((f - k) * (h - k)).sum(-1) / ((h - k) ** 2).sum(), 1), 1)
    beard = blur(np.maximum(k[0] - f[..., 0] - .42, 0) * 1.3 + np.clip(f[..., 4] - k[4] - .05, 0, .5) * 1.5 + np.maximum(np.linalg.norm(f[..., 1:4] - k[1:4], axis=-1) - .35, 0) * .5, 1)
    d = np.clip((np.where(BEARD, beard, top) - .38) / .25, 0, 1) * ~EARS * ~LIPS * ~NOSE * ~FACE
    if n in WOMEN: return np.where((abs(X - .5) < .17) & (Y > .5), 0, d)
    lab, size = pieces(BEARD & (d > .5))                    # a beard is large; the shadow under a lip is not
    for a in np.flatnonzero(size < 170):
        if a: 
            y, x = np.nonzero(lab == a); d[max(y.min() - 2, 0):y.max() + 3, max(x.min() - 2, 0):x.max() + 3] = 0
    return d

def cropped(face):
    """how long the hair of the scalp is: 1; .28 if it is cropped, which is painted as speckles, no spot like the next; 0: that is skin"""
    if number(face) in WOMEN: return 1.
    t = small(face); s, grey = np.log(t + 12), np.log(t.mean(-1) + 12)
    g = grey - blur(grey, 3); rough = g[SCALP].std()
    d = np.median(s[SCALP], 0) - np.median(s[SKIN], 0);
    if rough < .03 and abs(d.mean()) < .5: return 0.
    side = (Y > .05) & (Y < .45) & (abs(X - .5) > .38)
    return .28 if np.corrcoef(g[side], np.roll(g, 1, 0)[side])[0, 1] < .15 else 1.

def face_map(face):
    """S x S x 4 bytes: length, angle of the painted line (0..pi), how sure, beard"""
    m, tex = mask(face), small(face)
    log = lambda c: np.log(c + 12)
    f = log(tex) - np.median(log(tex)[SKIN], 0)
    hair = np.median(f[m > .8], 0) if (m > .8).any() else np.full(3, -1.)
    beard = BEARD & (number(face) not in WOMEN)
    m = np.where(beard, m * np.clip(((f * hair).sum(-1) / ((hair ** 2).sum() + 1e-9) - .3) / .25, 0, 1), m)
    lines, sure = fur.flow(face)
    h, w = sure.shape
    i, j = ((np.arange(S) + .5) / S * h).astype(int), ((np.arange(S) + .5) / S * w).astype(int)
    lines, sure = lines[i][:, j] / [w, h], sure[i][:, j]    # in parts of the picture, which need not be square
    long_ = np.where(beard, np.where(ell(.5, .80, .17, .12), .38, .62), cropped(face))
    long_ *= np.where((abs(X - .5) < .2) & (Y < .5), np.clip((.40 - Y) / .22, .25, 1), 1)      # the nearer to the eyes the shorter
    angle = np.arctan2(lines[..., 1], lines[..., 0]) % np.pi / np.pi
    return np.round(np.stack([m * long_, angle, np.clip(sure * 1.5, 0, .85), beard], -1) * 255).astype(np.uint8)

def spot(P, U, u):
    """where the picture's place u lies on the head: the foremost"""
    e, f = U[:, 1] - U[:, 0], U[:, 2] - U[:, 0]
    det = e[:, 0] * f[:, 1] - e[:, 1] * f[:, 0]
    det = np.where(abs(det) < 1e-9, 1e9, det)
    q = u - U[:, 0]
    a, b = (q[:, 0] * f[:, 1] - q[:, 1] * f[:, 0]) / det, (e[:, 0] * q[:, 1] - e[:, 1] * q[:, 0]) / det
    k = np.flatnonzero((a >= -.01) & (b >= -.01) & (a + b <= 1.01))
    if not len(k): return None
    x = P[k, 0] + a[k, None] * (P[k, 1] - P[k, 0]) + b[k, None] * (P[k, 2] - P[k, 0])
    return x[np.argmax(x[:, 2])]

def grow(m, ever=None):
    """the strands of a head (bow.Morph): x up, z to the front. ever: where any picture has hair"""
    a, n, ids = m.parts[0][1].astype(float), unit(m.normals[0].astype(float)), m.ids[0]
    P, U, rng = a[..., :3], a[..., 3:5], np.random.default_rng(zlib.crc32(m.name.encode()))
    area = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) / 2
    ever = np.full((S, S), 255) if ever is None else ever
    density = 16.
    for _ in range(2):                                      # first to see how many of them ever grow
        rng = np.random.default_rng(zlib.crc32(m.name.encode()))
        r = np.repeat(np.arange(len(a)), rng.poisson(area * density))
        b = rng.random((len(r), 2)); b = np.where(b.sum(1)[:, None] > 1, 1 - b, b); b = np.c_[1 - b.sum(1), b]
        uv = (U[r] * b[..., None]).sum(1)
        q = np.minimum((uv % 1 * S).astype(int), S - 1)
        keep = ever[q[:, 1], q[:, 0]] > 0
        if keep.sum() <= MOST: break
        density *= .97 * MOST / keep.sum()
    r, b, uv = r[keep], b[keep], uv[keep]
    x, nn = fur.round_(P[r], n[r], b)
    du, dv = U[r, 1] - U[r, 0], U[r, 2] - U[r, 0]
    det = du[:, 0] * dv[:, 1] - du[:, 1] * dv[:, 0]
    det = np.where(abs(det) < 1e-7, 1e-7, det)[:, None]
    e, f = P[r, 1] - P[r, 0], P[r, 2] - P[r, 0]
    o = np.zeros(len(r), STRAND)
    flat = (P[r] * b[..., None]).sum(1)
    o['bulge'] = ((x - flat) * nn).sum(1)
    o['rest'], o['at'], o['share'], o['nrm'] = flat, ids[r], np.floor(b[:, :2] * 65535), np.round(nn * 32767)
    lim = lambda v: v * np.minimum(1, 6e4 / (abs(v).max(1) + 1e-9))[:, None]
    o['tu'], o['tv'] = lim((e * dv[:, 1:] - f * du[:, 1:]) / det), lim((f * du[:, :1] - e * dv[:, :1]) / det)
    o['uv'], o['most'] = uv % 1, 60
    eye = spot(P, U, np.array([.43, .53]))
    if eye is not None:
        front = (x[:, 2] > eye[2] - 6) & (abs(x[:, 1]) < 8.5) & (x[:, 0] > eye[0] - 3)
        o['most'] = np.where(front, np.clip((x[:, 0] - eye[0] - 1.8) / .8, .5, 60), 60)
    o = o[rng.permutation(len(o))]
    o['rank'] = np.round((np.arange(len(o)) + .5) / len(o) * 65535)
    return o

def faults(m, o):
    """what must not go into the pack"""
    out = []
    if not 2000 < len(o) <= MOST: out.append('%d strands' % len(o))
    if not len(o): return out
    for f in o.dtype.names:
        if not np.isfinite(o[f].astype(float)).all(): return ['invalid numbers']
    a, ids = m.parts[0][1].astype(float), m.ids[0]
    if o['at'].max() >= m.vertices: return ['corners it does not have']
    place, picture = np.zeros((m.vertices, 3)), np.zeros((m.vertices, 2)); place[ids], picture[ids] = a[..., :3], a[..., 3:5]
    s = o['share'] / 65535.; s = np.c_[s, 1 - s.sum(1)]
    if s.min() < -1e-3: out.append('shares of more than one')
    off = np.linalg.norm((place[o['at']] * s[..., None]).sum(1) - o['rest'], axis=1)
    if off.max() > .05: out.append('strands %.1f cm off the head' % off.max())
    d = (picture[o['at']] * s[..., None]).sum(1) - o['uv']; d -= np.round(d)
    if (abs(d).max(1) > .01).mean() > .01: out.append('strands that do not fit the picture')
    n, w = o['nrm'] / 32767., place[o['at']]
    if (abs(np.linalg.norm(n, axis=1) - 1) > .01).any(): out.append('directions of the wrong length')
    normal = np.zeros((m.vertices, 3)); normal[ids] = unit(m.normals[0].astype(float))
    if ((normal[o['at']] * s[..., None]).sum(1) * n).sum(1).min() <= 0: out.append('strands that grow inwards')
    e, f, u, v = w[:, 1] - w[:, 0], w[:, 2] - w[:, 0], picture[o['at'][:, 1]] - picture[o['at'][:, 0]], picture[o['at'][:, 2]] - picture[o['at'][:, 0]]
    for x, y in ((e, u), (f, v)):                           # the picture's ways lead from corner to corner
        z = o['tu'] * y[:, :1] + o['tv'] * y[:, 1:]
        if (np.linalg.norm(z - x, axis=1) > .05 * np.linalg.norm(x, axis=1) + .05).mean() > .02: out.append('ways that do not fit the picture'); break
    if (np.diff(o['rank'].astype(int)) < 0).any() or o['rank'][0] > 99 or o['rank'][-1] < 65400: out.append('not in the order of their ranks')
    if np.linalg.norm(o['rest'][:len(o) // 8].mean(0) - o['rest'].mean(0)) > .06 * np.linalg.norm(np.ptp(o['rest'], axis=0)): out.append('thins out from one side')
    if abs(o['bulge']).max() > 2.5: out.append('strands above the head')
    if o['most'].min() < .4 or o['most'].max() > 60: out.append('invalid lengths')
    eye = spot(a[..., :3], a[..., 3:5], np.array([.43, .53]))
    if eye is not None:
        low = (o['rest'][:, 2] > eye[2] - 5) & (abs(o['rest'][:, 1]) < 6.5) & (o['rest'][:, 0] > eye[0] + 1) & (o['rest'][:, 0] < eye[0] + 6)
        if (o['most'][low] > np.maximum((o['rest'][:, 0] + o['bulge'] * n[:, 0])[low] - eye[0], .5) + .1).any(): out.append('strands that hang over the eyes')
    return out

def map_faults(maps):
    out = []
    for f in faces():
        if f not in maps: out.append(f + ' has no map'); continue
        t, n = maps[f], number(f)
        if t.shape != (S, S, 4): out.append(f + ': a map of the wrong size'); continue
        grown = t[..., 0] > 60
        if n in BALD + BONNET and (grown & ~BEARD).any(): out.append(f + ': hair on a bald head')
        if n in SCARF and (grown & SCALP).any(): out.append(f + ': hair on a scarf')
        if (grown & (FACE | LIPS | NOSE)).sum() > 9: out.append(f + ': hair on the eyes, the nose or the lips')
        if n in WOMEN and (t[..., 3] > 0).any(): out.append(f + ': a beard on a woman')
    if maps and sum((t[..., 0] > 60).sum() > 300 for t in maps.values()) < .7 * len(maps): out.append('too few faces have hair')
    return out

def damaged(name, maps):
    """made-up damages, each with what is found"""
    m = bow.Morph(name); o = grow(m, union(maps)); out = [('as it is', faults(m, o) + map_faults(maps))]
    def off(o): o['rest'][::3] += 2
    def corner(o): o['at'][7, 1] = 60000
    def picture(o): o['uv'][:] = np.roll(o['uv'], 99, 0)
    def inwards(o): o['nrm'] *= -1
    def ways(o): o['tu'], o['tv'] = o['tv'].copy(), o['tu'].copy()
    def order(o): o['rank'][:] = o['rank'][::-1].copy()
    def side(o): r = o['rank'].copy(); o[:] = o[np.argsort(o['rest'][:, 0])]; o['rank'] = r
    def fringe(o): o['most'] = 60
    def nothing(o): o['most'][3] = np.nan
    def shares(o): o['share'][5] = 65535
    for how in (off, corner, picture, inwards, ways, order, side, fringe, nothing, shares):
        x = o.copy(); how(x); out.append((how.__name__, faults(m, x)))
    def with_(f, t): x = dict(maps); x[f] = t; return x
    full = np.full((S, S, 4), 200, np.uint8); f = list(maps)
    out.append(('a face too few', map_faults({k: maps[k] for k in f[1:]})))
    for n in (BALD[0], WOMEN[0], 10):
        if 'HUM_HEAD_V%d_C0' % n in maps: out.append(('hair everywhere, %d' % n, map_faults(with_('HUM_HEAD_V%d_C0' % n, full))))
    out.append(('no hair at all', map_faults({k: maps[k] * 0 for k in f})))
    return out

def union(maps): return np.max([t[..., 0] for t in maps.values()], 0) if maps else None
def a_map(face):
    try: return face, face_map(face)
    except Exception as e: return face, repr(e)             # a mod's picture
def make(what):
    """(head, union): its label, payload and number of strands, or what is wrong with it"""
    name, ever = what
    try:
        m = bow.Morph(name); o = grow(m, ever); bad = faults(m, o)
        return name, bad[0] if bad else ('HAIR_' + name, payload(m, o), len(o))
    except Exception as e: return name, repr(e)

def payload(m, o):
    p = ('HAIR_' + m.name).encode().ljust(64, b'\0') + struct.pack('<8I', m.vertices, m.indices, 0, 0, 0, 0, 0, 0)
    return p + struct.pack('<2I', 0x52494148, len(o)) + o.tobytes()
def map_payload(maps):
    p = b'HAIR_MAPS'.ljust(64, b'\0') + struct.pack('<8I', 0, 0, 0, 0, 0, 0, 0, 0) + struct.pack('<2I', 0x5350414D, len(maps))
    return p + b''.join(k.encode().ljust(64, b'\0') for k in maps) + b''.join(v.tobytes() for v in maps.values())
