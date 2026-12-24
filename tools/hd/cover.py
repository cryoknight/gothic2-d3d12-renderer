"""How much of the view a tree covers, from eight sides, beside the game's own: detail must not make a crown thin."""
import numpy as np

N = 110                                                      # the tree's height in cells

def points(tris, alpha, step):
    """what the triangles (n x 3 x (place, u, v)) show, a point every step cm at least"""
    e = np.stack([np.linalg.norm(tris[:, a, :3] - tris[:, b, :3], axis=1) for a, b in ((0, 1), (1, 2), (2, 0))]).max(0)
    many, out, (h, w) = np.clip(np.ceil(e / step), 1, 300).astype(int), [np.zeros((0, 3))], alpha.shape
    for k in np.unique(many):
        t = tris[many == k]
        b = np.array([(i, j, k - i - j) for i in range(k + 1) for j in range(k + 1 - i)]) / k
        size = max(1, 1000000 // len(b))
        for a in range(0, len(t), size):
            q = np.einsum('kc,tcd->tkd', b, t[a:a + size]).reshape(-1, 5)
            out.append(q[alpha[(q[:, 4] % 1 * h).astype(int) % h, (q[:, 3] % 1 * w).astype(int) % w] >= 128, :3])
    return np.concatenate(out)

def views(p, low, size):
    """the cells with something in them, for eight directions"""
    out = np.zeros((8, N, 2 * N), bool)
    for m, a in zip(out, np.arange(8) * np.pi / 8):
        i, j = ((p[:, 1] - low) / size * N).astype(int), ((p[:, 0] * np.cos(a) + p[:, 2] * np.sin(a)) / size * N + N).astype(int)
        k = (i >= 0) & (i < N) & (j >= 0) & (j < 2 * N)
        m[i[k], j[k]] = True
    return out

def full(mesh, versions, alpha, part):
    """for each version (what it covers against the original, how much of the original's crown it covers). alpha(texture): how solid; part(k): the texture of a version's part"""
    q = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in mesh.parts])
    mid, low = (q.min(0) + q.max(0)) / 2 * [1, 0, 1], max(q[:, 1].min(), -50)
    size = q[:, 1].max() * 1.03 - low
    step = size / N * .7
    old = views(np.concatenate([points(a.astype(float), alpha(t), step) for t, a in mesh.parts]) - mid, low, size)
    crown, out = slice(int(N * .35), int(N * .9)), []
    for _, v, i, subs in versions:
        new = views(np.concatenate([points(v[i[f:f + n]].reshape(-1, 3, 8)[..., [0, 1, 2, 6, 7]].astype(float), alpha(part(k)), step) for k, f, n in subs]) - mid, low, size)
        out.append((float(new.sum() / max(old.sum(), 1)), float((new & old)[:, crown].sum() / max(old[:, crown].sum(), 1))))
    return out
