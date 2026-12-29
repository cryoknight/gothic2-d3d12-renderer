"""Single pieces of furniture that were a few painted boards: fireplaces, cupboards, the stove, the alchemy table, the rune table, an armchair, shackles.
kind, build and faults as the other builders have them. Of a model, textures() are its own pictures, m.looks how its own parts are drawn and
m.hinges its doors in each version: x and z of the upright axis, degrees from shut to open, first part, how many."""
import numpy as np
import cupboard, hearth, metalwork as metal, mrm, parts, rock, shackle, worn

def chair(m):
    q, n = metal.mended(m)
    if n != 2: raise ValueError('another armchair')
    q.name = m.name; m.parts = q.parts                       # what the pack compares it with
    return worn.build(q)
STOVE, LAB, STAND, CHAIR = 'PART_58D01868', 'PART_6F9196CF', 'PART_49E794B8', 'PART_BAD71A12'
RINGS = {'PART_32D7EEA4': 0, 'PART_6D4ADC82': 1, 'PART_02A3046A': 2}
PIECES = {STOVE: metal.stove, LAB: metal.lab, STAND: metal.stand, CHAIR: chair, **{n: (lambda m, k=k: metal.ring(m, k)) for n, k in RINGS.items()}}
TEXTURES = {LAB: [metal.BRASS, metal.GLASS, metal.BREW], STAND: [metal.BRASS], **{n: [metal.BRASS] for n in RINGS}, **{n: [shackle.IRON] for n in shackle.MODELS}}
MODELS = list(hearth.MODELS) + list(cupboard.MODELS) + list(PIECES) + shackle.MODELS
PICTURES = metal.PICTURES

def there(n): return n in parts.WHERE or n + '.MRM' in mrm.catalog()
def kind(m): return m.name in MODELS and (m.name not in shackle.MODELS or shackle.kind(m))
def textures(n): return TEXTURES.get(n, [])
def build(m):
    versions, trees = (hearth if m.name in hearth.MODELS else shackle if m.name in shackle.MODELS else cupboard).build(m) if m.name not in PIECES else PIECES[m.name](m)
    if hasattr(m, 'hinges'):
        m.leaves = m.hinges; m.hinges = []                    # of the corners; from here on of the parts
        versions = [by_door(m, x, h) for x, h in zip(versions, m.leaves)]
    return versions, trees
def by_door(m, version, leaves):
    """the same triangles, every door's in parts of its own behind the rest"""
    until, v, i, s = version; t = i.reshape(-1, 3); part = np.concatenate([np.full(n // 3, p) for p, _, n in s]); of = np.zeros(len(t), int); I, S, H, at = [], [], [], 0
    for d, (*_, a, n) in enumerate(leaves): of[(t >= a).all(1) & (t < a + n).all(1)] = d + 1
    for d in range(len(leaves) + 1):
        first = len(S)
        for p in np.unique(part[of == d]): q = t[(of == d) & (part == p)]; I.append(q.reshape(-1)); S.append((int(p), at, q.size)); at += q.size
        if d: x, z, turn, *_ = leaves[d - 1]; H.append((x, z, turn, first, len(S) - first))
    m.hinges.append(H); return until, v, np.concatenate(I).astype('<u4'), S

MOST = (115000, 27000, 6000, 6000)                            # there are few of them, and never many in one room
def faults(m, versions):
    bad = []; p = np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]); lo, hi = p.min(0), p.max(0); H = getattr(m, 'hinges', None); own = textures(m.name)
    way = np.sign(sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(m.parts, m.normals)))
    if len(versions) != (4 if m.name != CHAIR else 3): return ['%s: versions' % m.name]
    if H is not None and (len(H) != 4 or H[3] or len({len(h) for h in H[:3]}) != 1 or not H[0]): return ['%s: doors' % m.name]
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (m.name, k, x))
        x = v[i].reshape(-1, 3, 8).astype(float); f = np.cross(x[:, 1, :3] - x[:, 0, :3], x[:, 2, :3] - x[:, 0, :3]); w = np.linalg.norm(f, axis=1)
        if not np.isfinite(v).all() or k < 3 and abs(np.linalg.norm(x[w > 1e-6][..., 3:6], axis=2) - 1).max() > 1e-3: say('normals'); continue
        if len(i) // 3 > MOST[k]: say('%d triangles' % (len(i) // 3))
        d = max((lo - v[:, :3].min(0)).max(), (v[:, :3].max(0) - hi).max()), max((v[:, :3].min(0) - lo).max(), (hi - v[:, :3].max(0)).max())
        if d[0] > (14 if m.name != LAB else 26) or d[1] > 9: say('another size: %.0f cm outside, %.0f cm inside' % d)
        if w[(f * x[..., 3:6].sum(1)).sum(1) * way < 0].sum() > .02 * w.sum(): say('sides turned round')
        if any(q < rock.GAME and q not in getattr(m, 'looks', {}) or q >= rock.GAME + len(m.parts) for q, _, _ in s): say('parts')
        if any(l[0] > len(own) for l in getattr(m, 'looks', {}).values()): say('pictures')
        for hx, hz, most, a, n in (H[k] if H else []):
            if not n or a + n > len(s): say('a door that is not by itself'); continue
            q = v[np.concatenate([i[f:f + c] for _, f, c in s[a:a + n]])]; r = np.hypot(q[:, 0] - hx, q[:, 2] - hz)
            if not 30 < abs(most) < 150 or r.min() > 4 or r.max() > 80 or r.max() < .85 * np.ptp(q[:, 0]): say('a door beside its hinge')
    return bad
