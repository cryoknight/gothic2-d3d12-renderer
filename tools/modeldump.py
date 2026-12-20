"""Decode gothic_d3d12_modeldump.bin (Phase 1D probe) and check the skinning model.

usage: python tools/modeldump.py <modeldump.bin> [camera.csv]

Checks, per skinned model (BEFR/AFTR record pair):
  1. trafoObjToCam (node+0x4C, after Render) == C * compose(node trafo +0x0C by parent +0x00) for one C per model
  2. each weight entry's node-local position maps rigidly onto the mesh's bind position (solved bind matrix, residual)
  3. weights sum to 1; entries per vertex; node indices are model node-list indices
  4. with a camera.csv, the camera position implied by C = Cam * VobTrafo
Needs numpy.
"""
import struct, sys
import numpy as np


def parse(path):
    d = open(path, 'rb').read()
    assert d[:4] == b'G2MD', 'not a model dump'
    o = 12
    def u32():
        nonlocal o
        v = struct.unpack_from('<I', d, o)[0]; o += 4; return v
    def blk():
        nonlocal o
        n = u32(); b = d[o:o + n]; o += n; return b
    recs = []
    while o < len(d):
        tag = d[o:o + 4].decode(); o += 4
        r = {'tag': tag, 'model': u32(), 'name': d[o:o + 64].split(b'\0')[0].decode()}; o += 64
        r['m'] = blk(); r['vob'] = blk()
        r['nodes'] = []
        for _ in range(u32()):
            p = u32(); nb = blk(); ptrs = [blk() for _ in range(8)]
            r['nodes'].append((p, nb, ptrs))
        r['skins'] = []
        for _ in range(u32()):
            p = u32(); sb = blk(); npos = u32(); pos = nrm = b''
            if npos: pos = blk(); nrm = blk()
            r['skins'].append((p, sb, npos, pos, nrm, blk()))
        recs.append(r)
    return recs


def mat(b, o):
    return np.array(struct.unpack_from('<16f', b, o)).reshape(4, 4)


def weights(ws, npos):
    """per vertex: int32 count, then count x {float weight, float3 node-local pos, uint8 node index} (17 bytes)"""
    o = 0; out = []
    for _ in range(npos):
        n = struct.unpack_from('<i', ws, o)[0]; o += 4; e = []
        for _ in range(n):
            w, x, y, z = struct.unpack_from('<4f', ws, o); e.append((w, np.array([x, y, z, 1.0]), ws[o + 16])); o += 17
        out.append(e)
    return out


def check(before, after, camcsv=None):
    nodes = after['nodes']
    ptr2i = {p: i for i, (p, _, _) in enumerate(nodes)}
    loc = [mat(nb, 0x0C) for _, nb, _ in nodes]
    cam = [mat(nb, 0x4C) for _, nb, _ in nodes]
    par = [ptr2i.get(struct.unpack_from('<I', nb, 0)[0], -1) for _, nb, _ in nodes]
    model = [None] * len(nodes)
    def g(i):
        if model[i] is None: model[i] = loc[i] if par[i] < 0 else g(par[i]) @ loc[i]
        return model[i]
    C = [cam[i] @ np.linalg.inv(g(i)) for i in range(len(nodes))]
    print(f"{after['name']}: {len(nodes)} nodes; objToCam = C * model-space node matrix, max spread {max(np.abs(c - C[0]).max() for c in C):.2e}")
    tb = [mat(nb, 0x0C) for _, nb, _ in before['nodes']]
    print(f"  node trafo (+0x0C) unchanged by Render: {all(np.array_equal(a, b) for a, b in zip(tb, loc))}")
    for s, (p, sb, npos, pos, nrm, ws) in enumerate(before['skins']):
        bind = np.array([struct.unpack_from('<3f', pos, 12 * i) for i in range(npos)])
        pa = after['skins'][s][3]
        W = weights(ws, npos)
        wsum = [sum(w for w, _, _ in e) for e in W]
        print(f"  softskin {s}: {npos} verts, posList changed by Render: {pos != pa}, weights/vertex <= {max(len(e) for e in W)}, "
              f"weight sum {min(wsum):.6f}..{max(wsum):.6f}, nodes {sorted({i for e in W for _, _, i in e})}")
        per = {}
        for v, e in enumerate(W):
            for _, lp, i in e: per.setdefault(i, []).append((lp, bind[v]))
        worst = 0.0
        for i, L in per.items():
            if len(L) < 4: continue
            X = np.array([a for a, _ in L]); Y = np.array([b for _, b in L])
            sol, *_ = np.linalg.lstsq(X, Y, rcond=None)
            worst = max(worst, float(np.abs(X @ sol - Y).max()))
        print(f"  bind = B_node * local for every weight entry: worst residual {worst:.5f} cm")
        spread = 0.0
        for e in W:
            pts = [(cam[i] @ lp)[:3] for _, lp, i in e]
            acc = sum(w * q for (w, _, _), q in zip(e, pts))
            spread = max(spread, max(float(np.linalg.norm(q - acc)) for q in pts))
        print(f"  skinned (sum w * objToCam[node] * local): max per-entry spread {spread:.2f} cm")
    V = mat(after['vob'], 0x3C)
    Wc = np.linalg.inv(C[0] @ np.linalg.inv(V))
    print(f"  camera world position implied by C = Cam * VobTrafo: {Wc[:3, 3].round(2)}")
    if camcsv:
        import csv
        rows = list(csv.DictReader(open(camcsv)))
        best = min(rows, key=lambda r: np.linalg.norm(np.array([float(r['camX']), float(r['camY']), float(r['camZ'])]) - Wc[:3, 3]))
        dist = np.linalg.norm(np.array([float(best['camX']), float(best['camY']), float(best['camZ'])]) - Wc[:3, 3])
        print(f"  nearest recorded camera position: {dist:.2f} cm away (t={best['t']})")


if __name__ == '__main__':
    recs = parse(sys.argv[1])
    cam = sys.argv[2] if len(sys.argv) > 2 else None
    for b, a in zip(recs[0::2], recs[1::2]):
        if b['skins']: check(b, a, cam)
        else: print(f"{a['name']}: {len(a['nodes'])} nodes, rigid only")
