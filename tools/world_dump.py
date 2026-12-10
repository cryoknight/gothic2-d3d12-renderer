"""Reads system/gothic_d3d12_world.bin (written by g2hook with [Debug] DrawOrigins=1) and summarises it.

Format (little endian): "G2WD", u32 version (1), u32 polyCount, u32 matCount;
polyCount records: u32 matIndex, u32 n, u32 lightmapPtr, 9 f32 (lightmap origin, up, right), u32 lightmapTexture,
then n vertices of 8 f32 (pos 3, normal 3, uv 2) + u32 lightStat (B,G,R,A bytes);
matCount records: u32 material, u32 texture, u32 colour, u32 alphaFunc, u32 flags, char[64] name, char[64] texture name.

CLI: python -I tools/world_dump.py <world.bin> [--obj out.obj] [--summary]
"""
import struct
import sys
from collections import Counter

_POLY = struct.Struct("<3I9fI")
_VERT = struct.Struct("<8fI")
_MAT = struct.Struct("<5I64s64s")


def read(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:4] != b"G2WD":
        raise ValueError("not a world dump")
    version, npoly, nmat = struct.unpack_from("<3I", data, 4)
    if version != 1:
        raise ValueError("unsupported version %d" % version)
    off = 16
    polys = []
    for _ in range(npoly):
        mi, n, lm, *rest = _POLY.unpack_from(data, off)
        off += _POLY.size
        verts = []
        for _ in range(n):
            v = _VERT.unpack_from(data, off)
            off += _VERT.size
            verts.append({"pos": tuple(v[0:3]), "nrm": tuple(v[3:6]), "uv": tuple(v[6:8]), "light": v[8]})
        polys.append({"mat": mi, "n": n, "lightmap": lm, "lm": tuple(rest[:9]), "lmtex": rest[9], "verts": verts})
    mats = []
    for _ in range(nmat):
        ptr, tex, col, af, flags, name, tname = _MAT.unpack_from(data, off)
        off += _MAT.size
        mats.append({"ptr": ptr, "tex": tex, "color": col, "alphaFunc": af, "flags": flags,
                     "name": name.split(b"\0")[0].decode("latin-1"), "texture": tname.split(b"\0")[0].decode("latin-1")})
    return {"polys": polys, "materials": mats}


def summary(w):
    polys, mats = w["polys"], w["materials"]
    sizes = Counter(p["n"] for p in polys)
    lm = sum(1 for p in polys if p["lightmap"])
    xs = [v["pos"] for p in polys for v in p["verts"]]
    lines = ["polygons %d, vertices %d, materials %d" % (len(polys), len(xs), len(mats)),
             "vertex counts: " + ", ".join("%d:%d" % kv for kv in sorted(sizes.items())),
             "with lightmap %d" % lm]
    if xs:
        lo = [min(p[i] for p in xs) for i in range(3)]
        hi = [max(p[i] for p in xs) for i in range(3)]
        lines.append("bounds (%.0f %.0f %.0f) .. (%.0f %.0f %.0f)" % (*lo, *hi))
        light = Counter(v["light"] for p in polys for v in p["verts"])
        lines.append("distinct lightStat %d, most common %s" % (len(light), ", ".join("%08X" % c for c, _ in light.most_common(5))))
    af = Counter(m["alphaFunc"] for m in mats)
    lines.append("material alphaFunc: " + ", ".join("%d:%d" % kv for kv in sorted(af.items())))
    for m in mats[:400]:
        if m["alphaFunc"] not in (0, 1):
            lines.append("  blended material %s tex %s alphaFunc %d flags %08X" % (m["name"], m["texture"], m["alphaFunc"], m["flags"]))
    return "\n".join(lines)


def write_obj(w, path):
    with open(path, "w") as f:
        f.write("# g2 world dump\n")
        base = 1
        for p in w["polys"]:
            for v in p["verts"]:
                f.write("v %g %g %g\n" % v["pos"])
            f.write("f " + " ".join(str(base + i) for i in range(p["n"])) + "\n")
            base += p["n"]


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    w = read(argv[0])
    if "--obj" in argv:
        write_obj(w, argv[argv.index("--obj") + 1])
    if "--summary" in argv or "--obj" not in argv:
        print(summary(w))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
