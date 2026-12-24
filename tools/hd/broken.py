"""The smashed crate: its walls are single sheets with a stepped edge. Here every step is a board of its own, with gaps between them and splintered ends."""
import numpy as np
import mrm, rock
from leafy import unit

MODELS = ['NW_HARBOUR_CRATEBROKEN_01']
UNTIL = [(600, 12, 7.), (1500, 6, 16.), (3500, 2, 60.)]       # to (cm), strips across a board, cm along it
SINK, GAP = .55, .3                                          # cm: worn edge, half the gap

def walls(m):
    """[(axis, where outside, where inside)] of the sheets: two sides that face away from each other, 3 to 9 cm apart"""
    t = np.concatenate([a[..., :3] for _, a in m.parts]).astype(float); mid = (t.min((0, 1)) + t.max((0, 1))) / 2; f = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]); A = np.linalg.norm(f, axis=1) / 2; n = -f / np.maximum(2 * A, 1e-9)[:, None]; out = []       # the game winds them the other way round
    for ax in range(3):
        flat = {s: {} for s in (-1, 1)}
        for i in np.flatnonzero(abs(n[:, ax]) > .99):
            s = int(np.sign(n[i, ax])); d = next((d for d in flat[s] if abs(d - t[i, :, ax].mean()) < 1), None); d = t[i, :, ax].mean() if d is None else d; flat[s][d] = flat[s].get(d, 0) + A[i]
        for s in (-1, 1):
            for d, a in flat[s].items():
                back = [e for e, b in flat[-s].items() if 3 < (d - e) * s < 9 and b > .5 * a]
                if a > 1500 and back and abs(d - mid[ax]) > abs(back[0] - mid[ax]): out.append((ax, d, back[0]))
    return out

class Sheet:
    """one side of a sheet: where it is, seen flat, and its picture"""
    def __init__(self, m, ax, d, along):
        self.k, T = [], []
        for k, (_, a) in enumerate(m.parts):
            q = a[abs(a[..., ax] - d).max(1) < 1].astype(float); T.append(q); self.k += [k] * len(q)
        T = np.concatenate(T); across = 3 - ax - along; self.uv = T[..., 3:]; self.p = T[..., [across, along]]; e = np.stack([self.p[:, 1] - self.p[:, 0], self.p[:, 2] - self.p[:, 0]], 2); ok = abs(np.linalg.det(e)) > 1e-3
        self.p, self.uv, self.k, self.inv = self.p[ok], self.uv[ok], np.array(self.k)[ok], np.linalg.inv(e[ok])
    def find(self, q):
        """the triangle at each place, and how far out of it that is"""
        b = np.einsum('tij,tnj->tni', self.inv, q[None] - self.p[:, None, 0]); o = np.maximum(np.maximum(-b[..., 0], -b[..., 1]), b.sum(2) - 1); t = o.argmin(0); return t, o[t, np.arange(len(q))]
    def picture(self, q, t):
        b = np.einsum('nij,nj->ni', self.inv[t], q - self.p[t, 0]); u = self.uv[t]; return u[:, 0] + (u[:, 1] - u[:, 0]) * b[:, :1] + (u[:, 2] - u[:, 0]) * b[:, 1:]

def lengths(sheet, a, b):
    """what there is of the sheet between a and b: [(places across, lower end, upper end)]"""
    x = np.arange(a + .5, b, 1.); lo, hi = sheet.p[..., 1].min(), sheet.p[..., 1].max(); y = np.arange(lo + .25, hi, .5); on = (sheet.find(np.stack(np.meshgrid(x, y, indexing='ij'), -1).reshape(-1, 2))[1] < 1e-3).reshape(len(x), len(y)); out = []
    for i in range(len(x)):
        e = np.flatnonzero(np.diff(np.r_[0, on[i].astype(int), 0])).reshape(-1, 2)
        for s, t in e:
            l, h = y[s] - .25, y[t - 1] + .25
            r = next((r for r in out if r[0][-1] == x[i] - 1 and l < r[2][-1] and h > r[1][-1]), None)
            if r is None: out.append(([x[i]], [l], [h]))
            else: r[0].append(x[i]); r[1].append(l); r[2].append(h)
    return [tuple(map(np.array, r)) for r in out if len(r[0]) > 6 and (np.array(r[2]) - r[1]).max() > 6]

def board(o, sheet, back, ax, along, d, e, run, whole, fine, longest, seed, keep):
    """a board between its two sides, from the lower to the upper end; whole: the ends that are sawn off, not broken"""
    X, L, H = run; a, b = X[0] - .5, X[-1] + .5; across = 3 - ax - along; s = np.sign(d - e); rng = np.random.default_rng(seed); w = b - a
    g = [max(GAP, rng.uniform(.6, 1.3) * GAP) if not k else 0 for k in keep]; u = np.r_[0, .045, np.linspace(.045, .955, fine)[1:-1], .955, 1] if fine > 2 else np.linspace(0, 1, 3); x = a + g[0] + (w - g[0] - g[1]) * u; lo, hi = np.interp(x, X, L), np.interp(x, X, H); q = np.stack([x, x * 0, x * 0], 1)
    def splinters(y, end, up):
        if abs(y - end).max() < 1.2: return y + (rng.uniform(-.5, 0) if up else rng.uniform(0, .5))
        r = rock.noise(q, 1.7, seed % 997) ** 2 * 11 + rock.noise(q, 6, seed % 991) * 6 - 5; return y - r * (1 if up else -1)      # along the grain, as wood breaks
    lo, hi = splinters(lo, whole[0], False), splinters(hi, whole[1], True); hi = np.maximum(hi, lo + 3); rows = max(2, int(np.ceil((hi - lo).max() / longest)) + 1); t = np.linspace(0, 1, rows)
    if fine > 2: t = np.r_[0, .8 / max(hi.max() - lo.min(), 9), t[1:-1], 1 - .8 / max(hi.max() - lo.min(), 9), 1]
    Y = lo[None] + (hi - lo)[None] * t[:, None]; XX = np.broadcast_to(x, Y.shape); tilt = rng.uniform(-.25, .25); lift = rng.uniform(0, .5); sunk = np.zeros_like(Y) + lift + abs(tilt) + tilt * (u * 2 - 1)
    if fine > 2:
        sunk[:, [0, -1]] += SINK; sunk[[0, -1]] += SINK * .7
        p = np.stack([XX, Y * .07, XX * 0 + seed % 89], -1).reshape(-1, 3); sunk += (rock.noise(p, 1.6, 5) ** 3 * .5 + rock.noise(p, 6, 8) * .3).reshape(Y.shape)
    thick = abs(d - e); front, rear = d - s * sunk, e + s * np.minimum(sunk * .7, thick * .3)
    def place(D): r = np.zeros(Y.shape + (3,)); r[..., ax], r[..., across], r[..., along] = D, XX, Y; return r
    F, R = place(front), place(rear); out = np.zeros(3); out[ax] = s
    def cells(P, sh, n):
        """a side in little squares, each with the picture of the triangle that was in its middle"""
        c = np.stack([P[:-1, :-1], P[:-1, 1:], P[1:, 1:], P[1:, :-1]], 2).reshape(-1, 4, 3); flat = c[..., [across, along]]; tr, _ = sh.find(flat.mean(1)); uv = sh.picture(flat.reshape(-1, 2), np.repeat(tr, 4)).reshape(-1, 4, 2); quads(c, uv, n, sh.k[tr])
    def quads(c, uv, n, k):
        f = np.cross(c[:, 2] - c[:, 0], c[:, 3] - c[:, 1]); turn = (f * n).sum(-1) > 0; c, uv = c.copy(), uv.copy(); c[turn], uv[turn] = c[turn][:, ::-1], uv[turn][:, ::-1]          # wound as the game does
        for i in ((0, 1, 2), (0, 2, 3)): o.append((c[:, i], uv[:, i], k))
    cells(F, sheet, out); cells(R, back, -out); A = np.zeros(3); A[across] = 1; B = np.zeros(3); B[along] = 1
    for line, rl, n, inward in ((F[:, 0], R[:, 0], -A, A), (F[:, -1], R[:, -1], A, -A), (F[0], R[0], -B, B), (F[-1], R[-1], B, -B)):
        c = np.stack([line[:-1], line[1:], rl[1:], rl[:-1]], 1); f = np.stack([line[:-1], line[1:], line[1:] + inward * thick, line[:-1] + inward * thick], 1)[..., [across, along]]; tr, _ = sheet.find(f.mean(1)); quads(c, sheet.picture(f.reshape(-1, 2), np.repeat(tr, 4)).reshape(-1, 4, 2), n, sheet.k[tr])     # its edge: the picture next to it

def shaded(p):
    """normals n x 3 x 3: smooth over bends of less than 50 degrees"""
    f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]); n = -unit(f + 1e-12); _, i = np.unique((p.reshape(-1, 3) * 50).round().astype(int), axis=0, return_inverse=True); i = i.reshape(-1); order = np.argsort(i, kind='stable'); ends = np.flatnonzero(np.diff(i[order], prepend=-1)); out = np.repeat(n, 3, 0)
    for a, b in zip(ends, np.r_[ends[1:], len(i)]):
        k = order[a:b]; N = n[k // 3]; W = f[k // 3]; out[k] = unit(-((N @ N.T > .64)[..., None] * W[None]).sum(1) + 1e-12)
    return out.reshape(-1, 3, 3)

def cut(m):
    """[(sheet, its back, axis, along, outside, inside, from, to, first and last)] of all boards"""
    W = walls(m); P = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]); up = [w for w in W if w[0] != 1]; out = []; lo, hi = P.min(0), P.max(0)
    inner = {ax: sorted(w[2] for w in up if w[0] == ax) for ax in (0, 2)}
    for ax, d, e in W:
        along = 1 if ax != 1 else 0; across = 3 - ax - along; F, B = Sheet(m, ax, d, along), Sheet(m, ax, e, along); q = F.p[..., 0]; s = np.unique(q.round()); s = [x for x in s if (abs(q - x) < 1).sum() > 2]; keep = [s[0]]
        for x in s[1:]:
            if x - keep[-1] > 12: keep.append(x)
        if ax == 0 or ax == 1:                                                                  # these end at the inside of the long walls
            keep = [np.clip(x, *inner[2]) if len(inner[2]) == 2 else x for x in keep]
        for j in range(len(keep) - 1): out.append((F, B, ax, along, d, e, keep[j], keep[j + 1], (j == 0, j == len(keep) - 2), (lo[along], hi[along]), inner[0] if ax == 1 else None))
    return out

def kind(m): return m.name in MODELS and len(walls(m)) >= 3

def build(m):
    """as fir.build; from afar the game's own"""
    C = cut(m); versions = []
    for until, fine, longest in UNTIL:
        o = []
        for j, (F, B, ax, along, d, e, a, b, keep, whole, short) in enumerate(C):
            for i, run in enumerate(lengths(F, a, b)):
                if short: run = (run[0], np.maximum(run[1], short[0]), np.minimum(run[2], short[1])); whole = tuple(short)
                board(o, F, B, ax, along, d, e, run, whole, fine, longest, 1000 * j + i + 7, keep)
        p, uv, k = np.concatenate([x[0] for x in o]), np.concatenate([x[1] for x in o]), np.concatenate([x[2] for x in o]); good = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) > 1e-3; p, uv, k = p[good], uv[good], k[good]; c = np.concatenate([p, shaded(p), uv], 2).astype('<f4'); vs, ix, subs, base, first = [], [], [], 0, 0
        for part in range(len(m.parts)):
            q = c[k == part].reshape(-1, 8)
            if not len(q): continue
            u, back = np.unique(q, axis=0, return_inverse=True); vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + part, first, back.size)); base += len(u); first += back.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    vs, ix, subs, base, first = [], [], [], 0, 0
    for k, ((_, a), n) in enumerate(zip(m.parts, m.normals)):
        u, back = np.unique(np.concatenate([a[..., :3], n, a[..., 3:]], 2).reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True); vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + k, first, back.size)); base += len(u); first += back.size
    versions.append((1e9, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs)); return versions, 0
