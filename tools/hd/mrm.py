"""Reads the game's own files: names in the VDF archives, meshes (.MRM), textures (-C.TEX)."""
import glob, os, re, struct
import numpy as np

GAME = os.environ.get('GOTHIC2_DIR') or os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..'))
_cat = {}

def catalog():
    """NAME -> (archive, offset, size); of two archives with the same file the newer one counts, as in the game"""
    if not _cat:
        for f in sorted(glob.glob(os.path.join(GAME, 'Data', '*.vdf')) + glob.glob(os.path.join(GAME, 'Data', '*.mod')), key=stamp):
            with open(f, 'rb') as h:
                h.seek(272)
                n, _, _, _, off, _ = struct.unpack('<6I', h.read(24))
                h.seek(off)
                c = h.read(n * 80)
            for i in range(n):
                e = c[i * 80:i * 80 + 80]
                o, s, kind = struct.unpack('<3I', e[64:76])
                if not kind & 0x80000000: _cat[e[:64].decode('latin1').strip().upper()] = (f, o, s)
    return _cat

def stamp(f):
    with open(f, 'rb') as h:
        h.seek(272 + 12)
        return struct.unpack('<I', h.read(4))[0], os.path.basename(f).upper()

def read(name):
    f, o, s = catalog()[name.upper()]
    with open(f, 'rb') as h:
        h.seek(o)
        return h.read(s)

MADE = {}                                                        # models that the game does not have: name -> what makes one with parts, normals, vertices, indices (paint.py)

class Mesh:
    def __new__(cls, name=''):                                   # without a name: a copy from another process
        make = MADE.get(name.partition('#')[0]); return make(name) if make else super().__new__(cls)
    """parts: [(texture name without extension, triangles as n x 3 x (x y z u v))]; vertices, indices: as the game counts them"""
    def __init__(self, name):
        b = read(name.partition('#')[0] + '.MRM')
        _, content = struct.unpack_from('<HI', b, 6)
        base = 12
        q = base + content
        count = b[q]
        q += 1
        pv, pc, _, _ = struct.unpack_from('<4I', b, q)
        q += 16
        pos = np.frombuffer(b, '<f4', pc * 3, base + pv).reshape(-1, 3)
        tex = [t.decode()[:-4] for t in re.findall(rb'[A-Z0-9_]{3,}\.TGA', b[q:])]
        self.name, self.parts, self.normals, self.vertices, self.indices = name, [], [], 0, 0
        for k in range(count):
            s = struct.unpack_from('<20I', b, q)
            q += 80
            t = np.frombuffer(b, '<u2', s[1] * 3, base + s[0]).reshape(-1, 3)
            w = np.frombuffer(b, np.uint8, s[3] * 24, base + s[2]).reshape(-1, 24)
            uv = w[:, 12:20].copy().view('<f4')
            i = w[:, 20:22].copy().view('<u2')[:, 0]
            t_ = tex[k] if k < len(tex) else ''
            if t_ + '-C.TEX' not in catalog() and t_[1:] + '-C.TEX' in catalog(): t_ = t_[1:]   # the byte before the name was a letter too
            self.parts.append((t_, np.concatenate([pos[i[t]], uv[t]], 2)))
            self.normals.append(w[:, :12].copy().view('<f4')[t])  # as parts, x y z
            self.vertices += s[3]
            self.indices += s[1] * 3

def texture(name):
    """h x w x RGBA of the largest level"""
    b = read(name + '-C.TEX')
    _, fmt, w, h, _ = struct.unpack('<5I', b[4:24])
    if fmt not in (10, 12, 14): raise ValueError(name + ': format %d' % fmt)   # DXT1, 3, 5
    bs = 8 if fmt == 10 else 16
    whole = np.frombuffer(b[-(((w + 3) // 4) * ((h + 3) // 4) * bs):], np.uint8).reshape(-1, bs)
    d = whole[:, -8:]
    c = d[:, :4].copy().view('<u2').astype(int)
    ix = d[:, 4:].copy().view('<u4')[:, 0]
    p = np.stack([(c >> 11) * 255 / 31, (c >> 5 & 63) * 255 / 63, (c & 31) * 255 / 31, np.full(c.shape, 255.0)], -1)
    four = ((c[:, 0] > c[:, 1]) | (fmt != 10))[:, None]
    pal = np.stack([p[:, 0], p[:, 1], np.where(four, (2 * p[:, 0] + p[:, 1]) / 3, (p[:, 0] + p[:, 1]) / 2), np.where(four, (p[:, 0] + 2 * p[:, 1]) / 3, 0)], 1)
    px = pal[np.arange(len(d))[:, None], (ix[:, None] >> (2 * np.arange(16))) & 3]
    if fmt == 12:                         # four bits of alpha a texel
        px[..., 3] = np.stack([whole[:, :8] & 15, whole[:, :8] >> 4], -1).reshape(-1, 16) * 17
    if fmt == 14:                         # two alphas and what lies between
        a = whole[:, :2].astype(float)
        k = np.arange(1, 7)
        eight = np.c_[a, (a[:, :1] * (7 - k) + a[:, 1:] * k) / 7]
        k = np.arange(1, 5)
        six = np.c_[a, (a[:, :1] * (5 - k) + a[:, 1:] * k) / 5, np.zeros(len(a)), np.full(len(a), 255.0)]
        bits = np.unpackbits(whole[:, 2:8], axis=1, bitorder='little').reshape(-1, 16, 3) @ [1, 2, 4]
        px[..., 3] = np.where((a[:, 0] > a[:, 1])[:, None], eight[np.arange(len(a))[:, None], bits], six[np.arange(len(a))[:, None], bits])
    bw, bh = (w + 3) // 4, (h + 3) // 4
    return px.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)[:h, :w]
