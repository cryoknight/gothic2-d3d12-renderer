"""Reads system/gothic_d3d12_vobmesh.bin (Phase 1C Task 1): zCProgMeshProto meshes as the DLL read them.

Format "G2VM" v1: u32 version, u32 count; per mesh: u32 visual, u32 numPos, numPos*3 f32 positions, numPos*3 f32
normals, u32 numSub; per submesh: u32 material, char[64] texture name, u32 numTri, numTri*3 u16 wedge ids,
u32 numWedge, numWedge * (3 f32 normal, 2 f32 uv, u16 position index, u16 pad).

usage: python -I tools/vobmesh_dump.py <file> [--summary] [--obj out.obj] [--mesh N]
"""
import math
import struct
import sys


def read(path):
    with open(path, "rb") as f:
        d = f.read()
    if d[:4] != b"G2VM":
        raise ValueError("not a G2VM file")
    version, count = struct.unpack_from("<2I", d, 4)
    if version != 1:
        raise ValueError("unsupported version %d" % version)
    at = 12
    meshes = []
    for _ in range(count):
        visual, npos = struct.unpack_from("<2I", d, at)
        at += 8
        pos = [struct.unpack_from("<3f", d, at + 12 * i) for i in range(npos)]
        at += 12 * npos
        nrm = [struct.unpack_from("<3f", d, at + 12 * i) for i in range(npos)]
        at += 12 * npos
        (nsub,) = struct.unpack_from("<I", d, at)
        at += 4
        subs = []
        for _ in range(nsub):
            (mat,) = struct.unpack_from("<I", d, at)
            tex = d[at + 4:at + 68].split(b"\0")[0].decode("latin-1")
            at += 68
            (ntri,) = struct.unpack_from("<I", d, at)
            at += 4
            tris = [struct.unpack_from("<3H", d, at + 6 * i) for i in range(ntri)]
            at += 6 * ntri
            (nw,) = struct.unpack_from("<I", d, at)
            at += 4
            wedges = []
            for i in range(nw):
                nx, ny, nz, u, v, p, _pad = struct.unpack_from("<5fHH", d, at + 24 * i)
                wedges.append({"normal": (nx, ny, nz), "uv": (u, v), "pos": p})
            at += 24 * nw
            subs.append({"material": mat, "texture": tex, "tris": tris, "wedges": wedges})
        meshes.append({"visual": visual, "pos": pos, "nrm": nrm, "subs": subs})
    return meshes


def summary(meshes):
    bad = 0
    tris = 0
    lens = []
    uvs = []
    extent = 0.0
    for m in meshes:
        for p in m["pos"]:
            extent = max(extent, max(abs(c) for c in p))
        for s in m["subs"]:
            tris += len(s["tris"])
            for t in s["tris"]:
                bad += sum(1 for w in t if w >= len(s["wedges"]))
            for w in s["wedges"]:
                if w["pos"] >= len(m["pos"]):
                    bad += 1
                n = w["normal"]
                lens.append(math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2))
                uvs.extend(w["uv"])
    lines = ["meshes %d" % len(meshes), "triangles %d" % tris, "bad indices %d" % bad,
             "max |position| %.1f" % extent]
    if lens:
        lines.append("wedge normal length min %.3f max %.3f" % (min(lens), max(lens)))
    if uvs:
        lines.append("uv range %.3f .. %.3f" % (min(uvs), max(uvs)))
    tex = sorted({s["texture"] for m in meshes for s in m["subs"]})
    lines.append("textures %d: %s" % (len(tex), ", ".join(tex[:12])))
    return "\n".join(lines)


def write_obj(mesh, path):
    with open(path, "w") as f:
        f.write("# visual %08X\n" % mesh["visual"])
        verts = []
        for s in mesh["subs"]:
            base = len(verts)
            for w in s["wedges"]:
                verts.append((mesh["pos"][w["pos"]], w["uv"]))
            for t in s["tris"]:
                f.write("f %d %d %d\n" % tuple(base + i + 1 for i in t))
        for p, uv in verts:
            f.write("v %f %f %f\nvt %f %f\n" % (p[0], p[1], p[2], uv[0], 1 - uv[1]))


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    meshes = read(argv[1])
    if "--summary" in argv:
        print(summary(meshes))
    if "--obj" in argv:
        n = int(argv[argv.index("--mesh") + 1]) if "--mesh" in argv else 0
        write_obj(meshes[n], argv[argv.index("--obj") + 1])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
