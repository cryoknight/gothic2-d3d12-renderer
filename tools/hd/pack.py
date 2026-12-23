"""Makes the high-detail pack in the game's system folder from the player's own game files. See build.bat.
python pack.py --selftest | --check | --textures <folder> [--out <pack folder>]"""
import argparse, concurrent.futures, glob, hashlib, os, struct, sys, tempfile, zlib
import numpy as np
import fir, leafy, mrm

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(mrm.GAME, 'system', 'gothic_d3d12_hd')
FIRS = ['NW_NATURE_' + n for n in ('TANNE_75P', 'TANNE_100P', 'HOHETANNE_59P', 'HOHETANNE_91P', 'HOHETANNE_MIDDLE_59P',
                                   'HOHETANNE_VERYHIGH_59P', 'HOHETANNEN_01_531P', 'HOHETANNEN_02_531P')]
TEX = ['HD_FIR_BARK', 'HD_FIR_TWIGS']
NEEDLES, CROWN, CROWN_SUNNY = 1, 4, 5                    # src/ipc/g2ipc.h WorldTreePart
# broad-leaved ones: what they carry in the level, textures, the original's leaf picture (its mean colour is ours), branch ends, size of a twig, of a branch
LEAFY = {'NW_NATURE_BIGTREE_356P': (CROWN, ['HD_MAPLE_BARK', 'HD_MAPLE_TWIGS'], 'NW_NATURE_TREE_04', 260, 150, 1.6),
         'NW_NATURE_BIGTREE_SUNNY_356P': (CROWN_SUNNY, ['HD_MAPLE_BARK', 'HD_MAPLE_SUNNY_TWIGS'], 'NW_NATURE_TREE_01', 260, 150, 1.6)}
MODELS = FIRS + list(LEAFY)
TEXTURES = TEX + ['HD_MAPLE_BARK', 'HD_MAPLE_TWIGS', 'HD_MAPLE_SUNNY_TWIGS']
PICTURES = ['NW_NATURE_' + n for n in ('BARK_04', 'TREE_01', 'TREE_04', 'BRANCH_01', 'BRANCH_04')]     # the game's, looked at by these scripts
def without(lacking):
    """models and textures, less those that need a file of the game this version of it does not have"""
    gone = [n for n in MODELS if lacking(n + '.MRM') or n in LEAFY and any(lacking(p + '-C.TEX') for p in PICTURES)]
    models = [n for n in MODELS if n not in gone]
    need = {t for n in models for t in (LEAFY[n][1] if n in LEAFY else TEX)}
    return models, [t for t in TEXTURES if t in need], gone
MODELS, TEXTURES, GONE = without(lambda f: f not in mrm.catalog())
MESH, TEXTURE = 0x44483247, 0x54483247
VERSION = {MESH: 2, TEXTURE: 1}       # g2render/hd_pack.h

def name64(n): return n.encode('ascii').ljust(64, b'\0')
def packed(magic, pay): return struct.pack('<3I', magic, VERSION[magic], len(pay)) + pay + struct.pack('<I', zlib.crc32(pay))
def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + '.new', 'wb') as f: f.write(data)       # never half a file under the real name
    os.replace(path + '.new', path)

def mesh_file(mesh, versions, trees, tex=TEX):
    parts = sorted(mesh.parts, key=lambda p: 'BARK' in p[0])        # what it carries first
    orig = np.concatenate([a for _, a in parts]).astype('<f4')
    kind = LEAFY[mesh.name][0] if mesh.name in LEAFY else NEEDLES
    p = name64(mesh.name) + struct.pack('<8I', mesh.vertices, mesh.indices, trees, kind, sum(len(a) for t, a in parts if 'BARK' not in t), len(orig), len(versions), len(tex)) + b''.join(map(name64, tex)) + orig.tobytes()
    for until, v, i, subs in versions:
        p += struct.pack('<f3I', until, len(v), len(i), len(subs)) + v.tobytes() + i.tobytes()
        p += b''.join(struct.pack('<4I2f', part % 2 + 1, part > 0, first, n, 1, 0) for part, first, n in subs)   # 1: with holes, fades near the camera
    return packed(MESH, p)

def read_mesh_file(b):
    magic, version, size = struct.unpack_from('<3I', b)
    p = b[12:12 + size]
    assert (magic, version, len(b)) == (MESH, VERSION[MESH], size + 16) and struct.unpack_from('<I', b, 12 + size)[0] == zlib.crc32(p)
    name, (ov, oi, trees, kind, carried, tris, lods, nt) = p[:64].rstrip(b'\0').decode(), struct.unpack_from('<8I', p, 64)
    assert 0 < carried < tris
    q = 96
    tex = [p[q + 64 * k:q + 64 * k + 64].rstrip(b'\0').decode() for k in range(nt)]
    q += 64 * nt
    orig = np.frombuffer(p, '<f4', tris * 15, q)
    q += tris * 60
    out = []
    for _ in range(lods):
        until, v, i, s = struct.unpack_from('<f3I', p, q)
        q += 16
        out.append((until, np.frombuffer(p, '<f4', v * 8, q).reshape(-1, 8), np.frombuffer(p, '<u4', i, q + v * 32), [struct.unpack_from('<4I2f', p, q + v * 32 + i * 4 + 24 * k) for k in range(s)]))
        q += v * 32 + i * 4 + s * 24
    assert q == size
    return name, ov, oi, trees, tex, orig, out, kind, carried

def png(path):
    with open(path, 'rb') as f: b = f.read()
    i, z = 8, b''
    while i < len(b):
        n, t = struct.unpack('>I4s', b[i:i + 8])
        if t == b'IHDR': w, h, depth, kind = struct.unpack('>IIBB', b[i + 8:i + 18])
        if t == b'IDAT': z += b[i + 8:i + 8 + n]
        i += 12 + n
    ch = {2: 3, 6: 4}[kind]
    bpp = ch * depth // 8
    r = np.frombuffer(zlib.decompress(z), np.uint8).reshape(h, 1 + w * bpp)
    o = np.zeros((h, w * bpp), np.uint8)
    for y in range(h):
        f, l = r[y, 0], r[y, 1:].astype(int)
        u = o[y - 1].astype(int) if y else np.zeros(w * bpp, int)
        if f == 0: o[y] = l
        elif f == 2: o[y] = (l + u) & 255
        elif f == 1: o[y] = (np.cumsum(l.reshape(w, bpp), 0) & 255).ravel()
        else:
            c, l, u = [0] * (w * bpp), l.tolist(), u.tolist()
            for x in range(w * bpp):
                a, q = (c[x - bpp], u[x - bpp]) if x >= bpp else (0, 0)
                if f == 3: e = (a + u[x]) // 2
                else:
                    g = a + u[x] - q
                    pa, pb, pc = abs(g - a), abs(g - u[x]), abs(g - q)
                    e = a if pa <= pb and pa <= pc else u[x] if pb <= pc else q
                c[x] = (l[x] + e) & 255
            o[y] = c
    o = o.reshape(h, w, bpp)
    o = (o if depth == 8 else o[..., ::2]).astype(float)
    return o if ch == 4 else np.dstack([o, np.full((h, w), 255.0)])

CUT = 176                                                # the game draws no leaf texel below this alpha

def levels(a, cut):
    """mip levels; with holes: colour spread under them, and as much of the picture covered in every level"""
    out = []
    if cut:
        al = a[..., 3:] / 255
        c, w = a[..., :3] * al, al
        for _ in range(7):
            c2, w2 = c, w
            for ax in (0, 1):
                for s in (-1, 1): c2, w2 = c2 + np.roll(c, s, ax), w2 + np.roll(w, s, ax)
            c, w = np.where(w > .02, c, c2 / 5), np.where(w > .02, w, w2 / 5)
        mean = (a[..., :3] * al).sum((0, 1)) / al.sum()
        a[..., :3] = np.where(w > 1e-4, c / np.maximum(w, 1e-4), mean)
        want = (a[..., 3] >= 128).mean()
    while True:
        q = a.copy()
        if cut:
            t = np.sort(q[..., 3].ravel())[max(0, int((1 - want) * q[..., 3].size) - 1)]
            q[..., 3] = np.clip(q[..., 3] * ((CUT + .5) / max(t, 8)), 0, 255)
        out.append(np.clip(q + .5, 0, 255).astype(np.uint8)[..., [2, 1, 0, 3]].tobytes())
        if a.shape[0] == 1 or a.shape[1] == 1: return out
        a = (a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2]) / 4

def texture_file(name, a, cut):
    h, w = a.shape[:2]
    l = levels(a, cut)
    b = b''.join(l)
    return packed(TEXTURE, struct.pack('<8I', 0, w, h, len(l), 0, len(b), 0, 0) + name64(name) + b)

TWIG_TINT = np.array([.82, .84, .50])                      # Gothic's warm green; compared in the game with its own firs

def picture(name, folder):
    if name == 'HD_MAPLE_BARK': return mrm.texture('NW_NATURE_BARK_04').astype(float)     # the trunk keeps its look
    t = png(os.path.join(folder, name.replace('_SUNNY', '') + '.png')).astype(float)
    if name in ('HD_MAPLE_TWIGS', 'HD_MAPLE_SUNNY_TWIGS'):
        for k in range(4): t[:, k * 512:k * 512 + 3, 3] = t[:, k * 512 + 509:k * 512 + 512, 3] = 0   # nothing of the next twig
        mean = lambda a: ((a[..., :3][a[..., 3] >= 128] / 255) ** 2.2).mean(0)
        game = mrm.texture(next(v[2] for v in LEAFY.values() if v[1][1] == name))
        t[..., :3] = np.clip(t[..., :3] * 1.2 * (mean(game) / mean(t)) ** (1 / 2.2), 0, 255)     # single leaves let less light through than its flat pictures
    elif 'TWIG' in name: t[..., :3] *= TWIG_TINT
    return t

def one(name):
    m = mrm.Mesh(name)
    if name in LEAFY: versions, trees = leafy.build(m, *LEAFY[name][3:])
    else: versions, trees = fir.build(m)
    return name, m, versions, trees

def outline(name, m, versions):
    """how far each version's height and width are from the original's, and triangle counts within their limits"""
    p = np.concatenate([a[..., :3].reshape(-1, 3) for t, a in m.parts if 'NEEDLE_02' not in t])
    bad = []
    if name in LEAFY:
        lowest = leafy.shown(m)[:, 1].min()
        for k, (_, v, i, s) in enumerate(versions):
            for c, what in enumerate(('width', 'height', 'depth')):
                lo, hi = leafy.shown(m)[:, c].min(), leafy.shown(m)[:, c].max()
                d = max(hi - np.percentile(v[:, c], 99.9), np.percentile(v[:, c], 99.9) - hi) if c == 1 else max(lo - v[:, c].min(), v[:, c].max() - hi)
                if abs(d) > .08 * (hi - lo): bad.append('%s version %d: %s off by %d cm' % (name, k, what, d))
            low = v[i[s[-1][1]:], 1].min()
            if low < lowest - 40: bad.append('%s version %d: twigs hang %d cm below the crown' % (name, k, lowest - low))
            if len(i) // 3 > leafy.VERSIONS[k][1]: bad.append('%s version %d: %d triangles' % (name, k, len(i) // 3))
        return bad
    grove = 'TANNEN' in name
    for k, (_, v, i, _) in enumerate(versions):
        h = v[:, 1].max() / p[:, 1].max() - 1
        w = (np.ptp(v[:, 0]) + np.ptp(v[:, 2])) / (np.ptp(p[:, 0]) + np.ptp(p[:, 2])) - 1
        if abs(h) > .06 or not -(.12, .12, .15, .25)[k] < w < .12: bad.append('%s version %d: height %+.0f %%, width %+.0f %%' % (name, k, h * 100, w * 100))
        low = np.concatenate([a[..., 1].ravel() for t, a in m.parts if 'NEEDLE_03' in t]).min()
        if v[i[len(i) - versions[k][3][-1][2]:], 1].min() < low - 20: bad.append('%s version %d: twigs hang %d cm below the crown' % (name, k, low - v[i[len(i) - versions[k][3][-1][2]:], 1].min()))
        y = v[np.unique(i[len(i) - versions[k][3][-1][2]:]), 1] - low
        flat = np.histogram(y[y < 80], np.arange(-40, 81, 8))[0]     # a crown cut off at one height
        if k < 3 and not grove and flat.max() > .3 * flat.sum(): bad.append('%s version %d: flat underside, %d %% of the lowest corners at one height' % (name, k, 100 * flat.max() / flat.sum()))
        if len(i) // 3 > fir.VERSIONS[k][2 if grove else 1]: bad.append('%s version %d: %d triangles' % (name, k, len(i) // 3))
    return bad

def selftest():
    bad = []
    with concurrent.futures.ProcessPoolExecutor(min(8, os.cpu_count() or 1)) as ex:
        for name, m, versions, trees in ex.map(one, MODELS):
            bad += outline(name, m, versions)
            n, ov, oi, t, tex, orig, back, kind, carried = read_mesh_file(mesh_file(m, versions, trees, LEAFY[name][1] if name in LEAFY else TEX))
            same = (n, ov, oi, t, tex) == (name, m.vertices, m.indices, trees, LEAFY[name][1] if name in LEAFY else TEX) and len(orig) * 3 == oi * 15 and len(back) == 4
            same = same and all((a[1] == b[1]).all() and (a[2] == b[2]).all() and b[2].max() < len(b[1]) and np.isfinite(b[1]).all() for a, b in zip(versions, back))
            if not same: bad.append(name + ': does not come back as written')
            pics = {t for t, a in m.parts if 'BARK' not in t}
            want = CROWN_SUNNY if 'NW_NATURE_TREE_01' in pics else CROWN if 'NW_NATURE_TREE_04' in pics else NEEDLES
            if kind != want or carried != sum(len(a) for t, a in m.parts if 'BARK' not in t): bad.append('%s: kind %d, carries %d' % (name, kind, carried))
            if trees != (9 if 'TANNEN' in name else 1): bad.append('%s: %d trees' % (name, trees))
            print('%-40s %d trees, triangles %s' % (name, trees, [len(v[2]) // 3 for v in versions]))
    with tempfile.TemporaryDirectory() as d:
        for n in MODELS: write(os.path.join(d, 'meshes', n + '.g2hd'), packed(MESH, b'x' * 99))
        for n in TEXTURES: write(os.path.join(d, 'textures', n + '.g2t'), packed(TEXTURE, b'x' * 99))
        with open(os.path.join(d, 'made-from.txt'), 'w') as f: f.write(stamp(d))
        now = [up_to_date(d)]
        with open(os.path.join(d, 'textures', TEX[0] + '.g2t'), 'r+b') as f: f.seek(40); f.write(b'y')
        now.append(up_to_date(d))
        write(os.path.join(d, 'textures', TEX[0] + '.g2t'), packed(TEXTURE, b'x' * 99))
        os.remove(os.path.join(d, 'meshes', FIRS[3] + '.g2hd'))
        now.append(up_to_date(d))
        if now != [True, False, False]: bad.append('a damaged or missing file is not noticed: %s' % now)
    models, textures, gone = without(lambda f: f == 'NW_NATURE_TREE_01-C.TEX' or f == FIRS[0] + '.MRM')
    if FIRS[0] not in gone or any(n in models for n in LEAFY) or FIRS[1] not in models or textures != TEX: bad.append('missing game files: %s' % gone)
    a = np.zeros((8, 16, 4))
    a[2:5, 3:9] = [10, 200, 30, 255]
    l = levels(a.copy(), True)
    if len(l) != 4 or l[0][(2 * 16 + 3) * 4:][:4] != bytes([30, 200, 10, 255]) or any(np.frombuffer(x, np.uint8)[3::4].max() < CUT for x in l[:3]): bad.append('texture levels')
    print('\n'.join(['FAIL ' + b for b in bad] or ['SELFTEST PASSED']))
    return bool(bad)

def stamp(out):
    """what the pack was made from: these scripts and the game's archives"""
    h = hashlib.sha1()
    for f in sorted(glob.glob(os.path.join(HERE, '*.py'))):
        if os.path.basename(f) == 'enlarge.py': continue     # has marks of its own
        with open(f, 'rb') as x: h.update(x.read())
    for n in MODELS: h.update(mrm.read(n + '.MRM'))
    if any(n in LEAFY for n in MODELS):
        for n in PICTURES: h.update(mrm.read(n + '-C.TEX'))
    return h.hexdigest()

def up_to_date(out):
    try:
        with open(os.path.join(out, 'made-from.txt')) as f:
            if f.read() != stamp(out): return False
        for p in [('meshes', n + '.g2hd') for n in MODELS] + [('textures', n + '.g2t') for n in TEXTURES]:
            with open(os.path.join(out, *p), 'rb') as f: b = f.read()
            if len(b) < 16 or struct.unpack_from('<I', b, len(b) - 4)[0] != zlib.crc32(b[12:-4]): return False
        return True
    except OSError: return False

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--selftest', action='store_true')
    a.add_argument('--check', action='store_true')
    a.add_argument('--textures')
    a.add_argument('--out', default=OUT)
    a = a.parse_args()
    if a.selftest: return selftest()
    mark = os.path.join(a.out, 'made-from.txt')
    if a.check:                                             # 0: nothing to do
        return not up_to_date(a.out)
    for n in GONE: print('Your game does not have all the files for %s: it stays as it is.' % n)
    if os.path.exists(mark): os.remove(mark)
    for n in TEXTURES:
        t = picture(n, a.textures)
        write(os.path.join(a.out, 'textures', n + '.g2t'), texture_file(n, t, 'TWIG' in n))
        print(n)
    with concurrent.futures.ProcessPoolExecutor(min(8, os.cpu_count() or 1)) as ex:
        for name, m, versions, trees in ex.map(one, MODELS):
            write(os.path.join(a.out, 'meshes', name + '.g2hd'), mesh_file(m, versions, trees, LEAFY[name][1] if name in LEAFY else TEX))
            print(name)
    with open(mark, 'w') as f: f.write(stamp(a.out))
    return 0

if __name__ == '__main__': sys.exit(int(main()))
