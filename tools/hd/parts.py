"""The stiff parts of the game's jointed models (chests, doors, chairs, skeletons, golems): the mesh hung on each joint. They have no name in the game; here and in
g2render (HdPartName) they are called after a checksum of its corners."""
import re, struct, zlib
import numpy as np
import mrm

class Part:
    """as mrm.Mesh"""
    def __init__(self, name, b):
        base = 12 - 6; _, content = struct.unpack_from('<HI', b, 0); q = base + content; count = b[q]; q += 1            # as in a .MRM without the file's own head
        pv, pc = struct.unpack_from('<2I', b, q); q += 16
        pos = np.frombuffer(b, '<f4', pc * 3, base + pv).reshape(-1, 3); tex = [t.decode()[:-4] for t in re.findall(rb'[A-Z0-9_]{3,}\.TGA', b[q:])]
        self.name, self.parts, self.normals, self.vertices, self.indices = name, [], [], 0, 0; uvs = b''
        for k in range(count):
            s = struct.unpack_from('<20I', b, q); q += 80
            t = np.frombuffer(b, '<u2', s[1] * 3, base + s[0]).reshape(-1, 3); w = np.frombuffer(b, np.uint8, s[3] * 24, base + s[2]).reshape(-1, 24)
            i = w[:, 20:22].copy().view('<u2')[:, 0]; x = tex[k] if k < len(tex) else ''
            if x + '-C.TEX' not in mrm.catalog() and x[1:] + '-C.TEX' in mrm.catalog(): x = x[1:]
            self.parts.append((x, np.concatenate([pos[i[t]], w[:, 12:20].copy().view('<f4')[t]], 2))); self.normals.append(w[:, :12].copy().view('<f4')[t])
            uvs += b''.join(p.tobytes() + u.tobytes() for p, u in zip(pos[i], w[:, 12:20])); self.vertices += s[3]; self.indices += s[1] * 3
        self.label, self.pay = 'PART_%08X' % zlib.crc32(uvs), b

def parts(file):
    b, i, last, out = mrm.read(file), 0, None, []
    while i + 6 <= len(b):
        t, s = struct.unpack_from('<HI', b, i)
        if t == 0xB100: last = b[i + 6:i + 6 + s]
        if t == 0xB1FF and not s and last is not None: out.append(Part('', last)); last = None      # with weights it is a skin
        i += 6 + s
    return out

class Plain(Exception):
    """no builder does it good: it stays as the game has it"""
WHERE = {}                                                      # label -> (file, which of its parts)
def _make(label):
    f, k = WHERE[label.partition('#')[0]]; p = parts(f)[k]; p.name = label; return p
for _f in sorted(mrm.catalog()):
    if _f.endswith(('.MDM', '.MDL')):
        try: _all = parts(_f)
        except Exception: continue                              # a mod's: the game shows it, we leave it
        for _k, _p in enumerate(_all):
            if _p.parts and all(t + '-C.TEX' in mrm.catalog() for t, _ in _p.parts) and _p.indices >= 24: WHERE.setdefault(_p.label, (_f, _k))
mrm.MADE.update({n: _make for n in WHERE})
MODELS = sorted(WHERE)
