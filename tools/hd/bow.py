"""Bows and crossbows, which the game bends: their limbs become round, the string a twisted cord, the stock gets worn edges. Each corner
follows up to eight points of the game's model (HdBind in g2render/hd_pack.h), which carry the movement."""
import re, struct
import numpy as np
import mrm, rock
from leafy import unit

UNTIL = (1400, 4000, 1e9)                                    # cm; what is carried changes once, 15 m away
FINE = (1.0, 2.6)                                            # cm: the triangles' sides
KNOWN = re.compile('ITRW_(BOW_[LMH]_0[1-4]|CROSSBOW_[LMH]_0[12]|MIL_CROSSBOW|SLD_BOW)$')
CORD = (80 / 256, 98 / 256)                                  # the picture's strip of the string; more lies there, but nothing so thin

class Morph:
    """As mrm.Mesh, of a .MMB: the shape at rest. ids: as parts, the number of each corner as ddraw.dll sends them; moves: {name: frames x corners x 3}, offsets"""
    def __init__(self, name):
        b = mrm.read(name + '.MMB'); q = 0
        self.name, self.parts, self.normals, self.ids, self.moves, self.vertices, self.indices = name, [], [], [], {}, 0, 0
        at = []
        while q + 6 <= len(b):
            kind, size = struct.unpack_from('<HI', b, q); base = q + 12; q += 6; end = q + size
            if kind == 0xB100:
                r = base + struct.unpack_from('<HI', b, q)[1]; count = b[r]; r += 1
                pv, pc = struct.unpack_from('<2I', b, r); r += 16
                pos = np.frombuffer(b, '<f4', pc * 3, base + pv).reshape(-1, 3); tex = [t.decode()[:-4] for t in re.findall(rb'[A-Z0-9_]{3,}\.TGA', b[r:end])]
                for k in range(count):
                    s = struct.unpack_from('<20I', b, r); r += 80
                    t = np.frombuffer(b, '<u2', s[1] * 3, base + s[0]).reshape(-1, 3); w = np.frombuffer(b, np.uint8, s[3] * 24, base + s[2]).reshape(-1, 24)
                    i = w[:, 20:22].copy().view('<u2')[:, 0]; x = tex[k] if k < len(tex) else ''
                    if x + '-C.TEX' not in mrm.catalog() and x[1:] + '-C.TEX' in mrm.catalog(): x = x[1:]
                    self.parts.append((x, np.concatenate([pos[i[t]], w[:, 12:20].copy().view('<f4')[t]], 2))); self.normals.append(w[:, :12].copy().view('<f4')[t])
                    self.ids.append(t.astype(int) + self.vertices); at.append(i); self.vertices += len(w); self.indices += t.size
            elif kind == 0xE030:
                p = q + 2; at_ = np.concatenate(at)
                for _ in range(struct.unpack_from('<H', b, q)[0]):
                    e = b.index(b'\n', p); a = b[p:e].decode('latin1'); nv, nf = struct.unpack_from('<2I', b, e + 1 + 21); p = e + 1 + 29
                    ix = np.frombuffer(b, '<u4', nv, p); p += 4 * nv; f = np.frombuffer(b, '<f4', nv * nf * 3, p).reshape(nf, nv, 3); p += 12 * nv * nf
                    whole = np.zeros((nf, len(pos), 3)); whole[:, ix] = f; self.moves[a] = whole[:, at_]
            q = end

def follow(p, spots, number):
    """HdBinds for the points p: shares of the nearest of `spots` that give the point itself and, where these span space, turn and stretch with them"""
    n = min(8, len(spots)); d = np.linalg.norm(p[:, None] - spots[None], axis=2); near = np.argsort(d, 1, kind='stable')[:, :n + 1]; dn = np.take_along_axis(d, near, 1)
    far = (dn[:, n] if dn.shape[1] > n else dn[:, -1] * 1.5 + 1e-3)[:, None]; near, dn = near[:, :n], dn[:, :n]
    phi = np.clip(1 - dn / far, 1e-3, 1) ** 2 / (dn ** 2 + .05)
    P = spots[near]; c = P.mean(1, keepdims=True); size = np.linalg.norm(P - c, axis=2).max(1)[:, None, None] + 1e-9
    A = np.concatenate([np.ones((len(p), n, 1)), (P - c) / size], 2); b = np.concatenate([np.ones((len(p), 1)), (p - c[:, 0]) / size[:, 0]], 1)
    M = np.einsum('nki,nk,nkj->nij', A, phi, A); M += np.eye(4) * np.array([0, 1, 1, 1]) * 2e-4 * M[:, :1, :1]      # a flat ring says nothing about what stands off it
    w = phi * np.einsum('nki,ni->nk', A, np.linalg.solve(M, b[..., None])[..., 0]); w /= w.sum(1)[:, None]
    calm = np.clip(3.5 / abs(w).max(1), 0, 1)[:, None]; w = w * calm + (1 - calm) / n
    q = np.round(w * 8192).astype(int); q[np.arange(len(q)), abs(q).argmax(1)] += 8192 - q.sum(1)
    out = np.zeros(len(p), BIND); out['at'][:, :n] = number[near]; out['w'][:, :n] = q; out['rest'] = p - np.einsum('nk,nkc->nc', q / 8192, P)
    return out
BIND = np.dtype([('at', '<u2', 8), ('w', '<i2', 8), ('rest', '<f4', 3), ('unused', '<u4')])
def followed(bind, places):
    """where the points are when the game's corners are at `places`"""
    return bind['rest'] + np.einsum('nk,nkc->nc', bind['w'] / 8192., places[bind['at'].astype(int)])

def even(P, t, wide, step_):
    """rounds what is narrower than `wide` without making it thinner (Taubin); open rims stay"""
    e, n = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
    hold = np.zeros(len(P), bool); hold[e[n != 2].reshape(-1)] = True; many = np.bincount(e.reshape(-1), minlength=len(P))[:, None] + 1e-9
    for k in range(2 * int(np.clip(1.2 * (wide / step_) ** 2, 2, 120))):
        s = np.zeros_like(P); np.add.at(s, e[:, 0], P[e[:, 1]]); np.add.at(s, e[:, 1], P[e[:, 0]])
        P = np.where(hold[:, None], P, P + (.5 if k % 2 == 0 else -.52) * (s / many - P))
    return P
def smooth_normals(P, t, share=.35):
    g = np.cross(P[t[:, 1]] - P[t[:, 0]], P[t[:, 2]] - P[t[:, 0]]); f = unit(g + 1e-12); N = np.zeros((len(t), 3, 3))
    own = [[] for _ in P]
    for j, x in enumerate(t):
        for k in x: own[k].append(j)
    for j, x in enumerate(t):
        for k in range(3): l = own[x[k]]; N[j, k] = (g[l] * (f[l] @ f[j] > share)[:, None]).sum(0)
    return unit(np.where(np.linalg.norm(N, axis=2, keepdims=True) > 1e-9, N, f[:, None]))
def rings(p, t):
    """the ring each point belongs to, counted along the limb, when it is one: the way from its end over the edges, cut where it jumps"""
    n = len(p); W = np.full((n, n), 1e9); np.fill_diagonal(W, 0)
    for k in range(3): i, j = t[:, k], t[:, (k + 1) % 3]; W[i, j] = W[j, i] = np.linalg.norm(p[i] - p[j], axis=1)
    for k in range(n): W = np.minimum(W, W[:, k:k + 1] + W[k:k + 1])
    a = np.unravel_index(np.where(W < 1e8, W, 0).argmax(), W.shape); s = (W[a[0]] - W[a[1]]) / 2; o = np.argsort(s); gap = np.diff(s[o]); of = np.zeros(n, int); of[o[1:]] = np.cumsum(gap > np.maximum(4.5, .12 * np.median(np.sort(gap)[-4:])))
    return of
def bend(p, t, uv, tag, fine, square):
    """a limb: a smooth curve through the middles of its rings, its section made round. All of it are shares of the game's points: -> points, corners' uv and part, triangles, shares, and how far each may still be evened out"""
    of = rings(p, t); m = of.max() + 1; c = np.array([p[of == k].mean(0) for k in range(m)])
    if m < 4: return None
    arc = np.r_[0, np.cumsum(np.linalg.norm(np.diff(c, axis=0), axis=1))]; side = np.array([0, 1., 0])
    # divided finely around and three times as coarsely along
    flat = np.concatenate([(p - c[of]), (arc[of] / 3)[:, None]], 1); e4 = np.concatenate([tag, np.repeat(np.arange(len(t))[:, None, None], 3, 1), np.repeat(np.eye(3)[None], len(t), 0)], 2)
    tangent = unit(np.gradient(c, axis=0)); up = unit(np.cross(tangent, side)); x = np.stack([((p - c[of]) @ side), ((p - c[of]) * up[of]).sum(1), flat[:, 3]], 1)
    same = np.array([len(set(of[k])) == 1 for k in t]); x[:, 2] += np.where(np.isin(of, (0, m - 1)), ((p - c[of]) * tangent[of]).sum(1) / 3, 0)        # the ends' own shape along the limb counts
    q, attr, u = rock.split(x, e4, t, fine); one = np.zeros(len(q), int); bc = np.zeros((len(q), 3)); one[u.reshape(-1)] = np.repeat(attr[:, 0, 3].astype(int), 3); bc[u.reshape(-1)] = attr[..., 4:].reshape(-1, 3)
    T = t[one]; at = (bc * of[T]).sum(1); k = np.clip(np.floor(at + 1e-9).astype(int), 0, m - 2); f = np.clip(at - k, 0, 1); N = len(q); row = np.arange(N)
    base = np.zeros((N, len(p))); C = np.zeros((m, len(p)))                                       # shares: of the flat surface; of the rings' middles
    for j in range(3): np.add.at(base, (row, T[:, j]), bc[:, j])
    for j in range(m): C[j, of == j] = 1 / (of == j).sum()
    line = C[k] * (1 - f)[:, None] + C[k + 1] * f[:, None]
    h = np.diff(arc); g = np.zeros((m, m))                                                       # tangents (Catmull-Rom by length; at the ends as the neighbour goes on)
    for j in range(1, m - 1): a_, b_ = h[j - 1], h[j]; g[j, j - 1] = -b_ / a_ / (a_ + b_); g[j, j + 1] = a_ / b_ / (a_ + b_); g[j, j] = -(g[j, j - 1] + g[j, j + 1])
    for j, i, w in ((0, 1, h[0]), (m - 1, m - 2, h[-1])): z = np.zeros(m); z[max(i, j)] += 1.5 / w; z[min(i, j)] -= 1.5 / w; g[j] = z - .5 * g[i]
    F = f[:, None]; H = h[k][:, None]; spline = (2*F**3 - 3*F**2 + 1) * C[k] + (3*F**2 - 2*F**3) * C[k + 1] + H * ((F**3 - 2*F**2 + F) * (g @ C)[k] + (F**3 - F**2) * (g @ C)[k + 1])
    # the section: how far the outline is, in each direction, and how far the rounded one of the same bulk
    A = np.linspace(-np.pi, np.pi, 97)[:-1]; way = np.stack([np.cos(A), np.sin(A)], 1); ratio = np.ones((m, 96))
    for j in range(m):
        if j in (0, m - 1): continue
        o = x[of == j][:, :2]; o = o[np.argsort(np.arctan2(o[:, 1], o[:, 0]))]; r = np.full(96, 1e9)
        for a_, b_ in zip(o, np.roll(o, -1, 0)):
            nn = np.array([b_[1] - a_[1], a_[0] - b_[0]]); d = nn @ a_
            if d > 1e-6: w = way @ nn; r = np.where(w > 1e-6, np.minimum(r, d / np.maximum(w, 1e-6)), r)
        if r.max() > 1e8: return None
        fy = np.fft.rfft(r); R = np.fft.irfft(fy * np.exp(-.5 * (np.arange(len(fy)) * square) ** 2), 96); ratio[j] = R / r * np.sqrt((r * r).sum() / (R * R).sum()) * 1.1
    y = (1 - F) * (x[T] * bc[..., None]).sum(1)[:, :2] + F * (x[T] * bc[..., None]).sum(1)[:, :2]; z = (np.arctan2(y[:, 1], y[:, 0]) + np.pi) / (2 * np.pi) * 96; i = np.floor(z).astype(int); w = z - i
    at_ = lambda j: ratio[j, i % 96] * (1 - w) + ratio[j, (i + 1) % 96] * w
    fat = at_(k) * (1 - f) + at_(k + 1) * f
    return spline + (base - line) * fat[:, None], attr[..., :3], u, of, k
def eight(W, of, k, p):
    """the shares brought down to eight without a jump anywhere along the limb: three corners of the two rings a point lies between, which say where the ring's
    others are, and one of the ring before and after"""
    B = np.zeros((len(p), len(p))); one = np.zeros(of.max() + 1, int)
    for j in range(of.max() + 1):
        i = np.flatnonzero(of == j); one[j] = i[0]
        if len(i) <= 3: B[i, i] = 1; continue
        best = max(((a, b, c) for x, a in enumerate(i) for y, b in enumerate(i[x + 1:], x + 1) for c in i[y + 1:]), key=lambda t: np.linalg.norm(np.cross(p[t[1]] - p[t[0]], p[t[2]] - p[t[0]])))
        c = p[list(best)].mean(0); size = np.ptp(p[i], axis=0).max() + 1e-9; A = np.vstack([np.ones(3), (p[list(best)] - c).T / size]); y = np.vstack([np.ones(len(i)), (p[i] - c).T / size])
        w = np.linalg.pinv(A, rcond=1e-3) @ y; w /= w.sum(0); B[np.ix_(i, list(best))] = w.T
    V = W @ B; own = (of[None] == k[:, None]) | (of[None] == k[:, None] + 1); out = np.where(own, V, 0)
    for j in range(of.max() + 1): away = (j != k) & (j != k + 1); out[away, one[j]] += V[away][:, of == j].sum(1)
    order = np.argsort(-abs(out), 1, kind='stable')[:, :8]; w = np.take_along_axis(out, order, 1)
    if abs(1 - w.sum(1)).max() > 1e-3: raise ValueError('more than eight points')
    return order, w

def tube(line, r, lobes, turn, around, step_, v0, v1, u):
    """a cord along a line: triangles n x 3 x 8"""
    L = np.linalg.norm(line[1] - line[0]); m = max(1, int(np.ceil(L / step_))); s = np.linspace(0, 1, m + 1); ax = unit(line[1] - line[0]); a = unit(np.cross(ax, [0, 1, .1])); b = np.cross(ax, a)
    g = np.linspace(0, 2 * np.pi, around + 1); S, G = np.meshgrid(s, g, indexing='ij'); R = r * (1 + (.16 * np.cos(lobes * (G - turn * S * L)) if lobes else 0 * G))
    way = np.cos(G)[..., None] * a + np.sin(G)[..., None] * b; P = line[0] + S[..., None] * (line[1] - line[0]) + R[..., None] * way
    if lobes:
        dG = (-r * .16 * lobes * np.sin(lobes * (G - turn * S * L)))[..., None]; side = -np.sin(G)[..., None] * a + np.cos(G)[..., None] * b; N = unit(R[..., None] * way - dG * side)
    else: N = way
    x = np.concatenate([P, N, (u[0] + (u[1] - u[0]) * (.5 - .5 * np.cos(G)))[..., None], (v0 + (v1 - v0) * S)[..., None]], 2)
    q = np.stack([x[:-1, :-1], x[1:, :-1], x[1:, 1:], x[:-1, 1:]], 2).reshape(-1, 4, 8); return np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])
def string(p, t, uv, level, number):
    """the game's: a prism of three rings; its middle is drawn back. -> triangles, HdBinds"""
    c = p[np.unique(t)]; ax = int(np.argmax(np.ptp(c, axis=0))); o = np.argsort(p[:, ax]); sets = [o[:3], o[3:6], o[6:]]; ends = [p[k].mean(0) for k in sets]
    r = np.clip(.42 * np.sort(np.ptp(c, axis=0))[0], .38, .5); u = (uv[..., 0].min(), uv[..., 0].max()); v = np.sort([uv[..., 1].min(), uv[..., 1].max()]); out = []; binds = []
    if level == 0: made = [(k, 1, (3, 1.6, 9, .8), r) for k in (0, 1)] + [(k, 4.5 / np.linalg.norm(ends[2 * k] - ends[1]), (0, 0, 8, .75), r * 1.5) for k in (0, 1)]
    else: made = [(k, 1, (0, 0, 5, 1e9), r) for k in (0, 1)]
    for k, share, form, wide in made:
        far = sets[2 * k]; line = (ends[1], ends[1] + (ends[2 * k] - ends[1]) * share); x = tube(line, wide, *form, v[0], v[0] + share * (v[1] - v[0]), u); q = x[..., :3].reshape(-1, 3); d = line[1] - line[0]
        s = np.clip((q - line[0]) @ d / (d @ d), 0, 1) * share; b = np.zeros(len(q), BIND); w = np.round(np.stack([(1 - s) / 3] * 3 + [s / 3] * 3, 1) * 8192).astype(int); w[:, 0] += 8192 - w.sum(1)
        i = np.r_[sets[1], far]; b['at'][:, :6] = number[i]; b['w'][:, :6] = w; b['rest'] = q - np.einsum('nk,kc->nc', w / 8192, p[i]); out.append(x); binds.append(b.reshape(-1, 3))
    return np.concatenate(out), np.concatenate(binds)

def split_up(m):
    """[(kind, part, points, triangles, uv, their numbers)], joined where the game's corners lie in one place"""
    a = np.concatenate([x for _, x in m.parts]); ids = np.concatenate(m.ids); of = np.concatenate([np.full(len(x), k) for k, (_, x) in enumerate(m.parts)]); nr = np.concatenate(m.normals)
    p, first, w = np.unique(a[..., :3].reshape(-1, 3).round(1), axis=0, return_index=True, return_inverse=True); t = w.reshape(-1, 3); p = a[..., :3].reshape(-1, 3)[first]; number = ids.reshape(-1)[first]
    ok = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2]); t, uv, of = t[ok], a[ok][..., 3:], of[ok]; pc = rock.pieces(t, len(p))[t[:, 0]]; out = []
    for c in np.unique(pc):
        k = pc == c; used, tt = np.unique(t[k], return_inverse=True); tt = tt.reshape(-1, 3); q = p[used]; e = np.sort(np.ptp(q, axis=0)); u = uv[k][..., 0]
        thin = e[0] < 2.2 and e[2] > 30 and len(q) == 9 and u.min() > CORD[0] - .01 and u.max() < CORD[1]
        long_ = int(np.argmax(np.ptp(q, axis=0)))
        out.append(('string' if thin else 'stock' if 'CROSSBOW' in m.name and long_ == 0 else 'limb' if e[2] > 25 else 'small', of[k], q, tt, uv[k], number[used]))
    return out, 1 if (np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * nr.sum(1)).sum() >= 0 else -1
def shaped(m, level):
    """per part: corners n x 3 x 8 and their HdBinds n x 3"""
    pieces, sign = split_up(m); out = [([], []) for _ in m.parts]
    for kind, of, p, t, uv, number in pieces:
        p = p.astype(float)
        if kind == 'string':
            x, b = string(p, t, uv, level, number); f = np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]); turn = (f * x[..., 3:6].sum(1)).sum(1) * sign < 0
            x[turn] = x[turn][:, ::-1]; b[turn] = b[turn][:, ::-1]; part = np.full(len(x), of[0])
        else:
            t_ = t if sign > 0 else t[:, ::-1]; uv_ = uv if sign > 0 else uv[:, ::-1]; tag = np.concatenate([uv_, np.repeat(of[:, None, None], 3, 1)], 2)
            made = bend(p, t_, uv_, tag, FINE[level], .32 if 'CROSSBOW' in m.name else .62) if kind == 'limb' else None
            if made is not None:
                W, attr, u, ring, seg = made; q0 = W @ p; L = np.linalg.norm(q0[u] - np.roll(q0[u], -1, 1), axis=2).mean(); q = even(q0, u, .9, L)
                order, w = eight(W, ring, seg, p); i = np.round(w * 8192).astype(int); i[np.arange(len(i)), abs(i).argmax(1)] += 8192 - i.sum(1)
                bind = np.zeros(len(q), BIND); bind['at'][:, :order.shape[1]] = number[order]; bind['w'][:, :order.shape[1]] = i; bind['rest'] = q - np.einsum('nk,nkc->nc', i / 8192, p[order])
            else:
                attr0 = np.concatenate([tag, np.zeros((len(t), 3, 1))], 2); q0, attr, u = rock.split(p, attr0, t_, FINE[level] * 1.6); L = np.linalg.norm(q0[u] - np.roll(q0[u], -1, 1), axis=2).mean()
                q = even(q0, u, .8 if kind == 'stock' else .35, L); bind = follow(q, p, number)
            x = np.concatenate([q[u], smooth_normals(q, u), attr[..., :2]], 2); b = bind[u]; part = attr[:, 0, 2].round().astype(int)
            if sign < 0: x, b = x[:, ::-1], b[:, ::-1]
        for k in np.unique(part): out[k][0].append(x[part == k]); out[k][1].append(b[part == k])
    return [(np.concatenate(x), np.concatenate(b)) if x else (np.zeros((0, 3, 8)), np.zeros((0, 3), BIND)) for x, b in out]
def version(until, parts):
    vs, bs, ix, subs, base, first = [], [], [], [], 0, 0
    for j, (x, b) in enumerate(parts):
        if not len(x): continue
        u, at, back = np.unique(x.reshape(-1, 8).astype('<f4').round(4), axis=0, return_index=True, return_inverse=True)
        vs.append(u); bs.append(b.reshape(-1)[at]); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + j, first, back.size)); base += len(u); first += back.size
    return until, np.concatenate(vs).astype('<f4'), np.concatenate(ix).astype('<u4'), subs, np.concatenate(bs)
def own(m):
    out = []
    for (_, a), n, i in zip(m.parts, m.normals, m.ids):
        b = np.zeros(i.shape, BIND); b['at'][..., 0] = i; b['w'][..., 0] = 8192; out.append((np.concatenate([a[..., :3], n, a[..., 3:]], 2), b))
    return out
def build(m):
    """as rock.build; what each corner follows is in m.binds, one array a version"""
    V = [version(UNTIL[k], shaped(m, k)) for k in range(2)] + [version(UNTIL[2], own(m))]; m.binds = [v[4] for v in V]
    return [v[:4] for v in V], 0
def kind(m): return bool(m.parts) and all(t and len(a) for t, a in m.parts) and m.vertices <= 65535 and any(k[0] == 'limb' for k in split_up(m)[0])
MODELS = [n[:-4] for n in sorted(mrm.catalog()) if n.endswith('.MMB') and KNOWN.match(n[:-4])]
mrm.MADE.update({n: Morph for n in MODELS})
def poses(m):
    rest = np.zeros((m.vertices, 3))
    for (_, a), i in zip(m.parts, m.ids): rest[i] = a[..., :3]
    return [rest] + [rest + f for fr in m.moves.values() for f in fr[::max(1, len(fr) // 3)]]
def faults(m, versions):
    """what is wrong with it, at rest and in the game's movements"""
    bad = []; P = poses(m); all_ = np.concatenate(m.ids)
    def rim(p, t):
        w = np.unique(p.round(2), axis=0, return_inverse=True)[1].reshape(-1)[t]; w = w[(w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 0] != w[:, 2])]; return w
    for k, ((_, v, i, subs), b) in enumerate(zip(versions, m.binds)):
        def say(x): bad.append('%s version %d: %s' % (m.name, k, x))
        t = i.reshape(-1, 3).astype(int)
        if len(b) != len(v) or (b['w'].astype(int).sum(1) != 8192).any() or b['at'].max() >= m.vertices or not np.isfinite(v).all() or not np.isfinite(b['rest']).all(): say('what it follows'); continue
        if len(t) > (24000, 3500, 200)[k]: say('%d triangles' % len(t))
        if np.linalg.norm(followed(b, P[0]) - v[:, :3], axis=1).max() > .01: say('at rest it lies elsewhere')
        f = np.cross(v[t[:, 1], :3] - v[t[:, 0], :3], v[t[:, 2], :3] - v[t[:, 0], :3]); g = np.cross(P[0][all_[:, 1]] - P[0][all_[:, 0]], P[0][all_[:, 2]] - P[0][all_[:, 0]])
        out = (f * v[t, 3:6].sum(1)).sum(1); own_ = (g * np.concatenate(m.normals).sum(1)).sum(); a = np.linalg.norm(f, axis=1)
        if a[out * own_ < 0].sum() > .03 * a.sum(): say('sides turned round')
        w = rim(v[:, :3], t); e, n = np.unique(np.sort(np.stack([w, np.roll(w, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True); open_ = (n == 1).mean()
        if k < 2 and open_ > (.012, .06)[k]: say('open gaps: %.3f' % open_)
        e0 = np.linalg.norm(v[t, :3] - v[np.roll(t, -1, 1), :3], axis=2)
        g0 = np.linalg.norm(P[0][all_] - P[0][np.roll(all_, -1, 1)], axis=2) + 1e-6
        for q in P:
            most = max(1.05, 1.05 * (np.linalg.norm(q[all_] - q[np.roll(all_, -1, 1)], axis=2)[g0 > 5] / g0[g0 > 5]).max())       # the game stretches its string
            x = followed(b, q); lo, hi = x[t].min((0, 1)), x[t].max((0, 1)); far = max(abs(lo - q[all_].min((0, 1))).max(), abs(hi - q[all_].max((0, 1))).max())
            if far > 2: say('it does not bend with the game\'s: %.1f cm' % far); break
            if k < 2 and (np.linalg.norm(x[t] - x[np.roll(t, -1, 1)], axis=2) - e0 * most).max() > (.6, 1.5)[k]: say('torn apart when it bends'); break
    return bad
def damaged(m, versions):
    """[what was done to it, versions, binds] for the self-test"""
    b = [x.copy() for x in m.binds]; stiff = [x.copy() for x in b]; heavy = [x.copy() for x in b]
    for x, v in zip(stiff, versions): x['w'] = 0; x['w'][:, 0] = 8192; x['at'] = 0; x['rest'] = v[1][:, :3] - poses(m)[0][0]
    heavy[0]['w'][5, 0] += 50
    def but(change): return [(u, *change(v.copy(), i.copy().reshape(-1, 3)), s) for u, v, i, s in versions]
    return [('stiff', versions, stiff), ('too heavy', versions, heavy), ('turned inside out', but(lambda v, i: (v, i[:, ::-1].reshape(-1))), b), ('moved', but(lambda v, i: (v + [3, 0, 0, 0, 0, 0, 0, 0], i.reshape(-1))), b),
            ('thinned out', but(lambda v, i: (v, i[np.arange(len(i)) % 20 > 0].reshape(-1))), b), ('without its last quarter', but(lambda v, i: (v, i[:len(i) * 3 // 4].reshape(-1))), b)]
