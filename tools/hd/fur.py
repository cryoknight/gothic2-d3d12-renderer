"""Real fur for what the game only paints: narrow blades on an animal's, an orc's or an armour's own body. They lie as the painted hair
does and have the picture's colour at their root. See docs/2026-12-24-fur-design.md; g2render/hd_pack.h has the format (HdBlade)."""
import re, struct, sys, zlib
import numpy as np
import mrm, rock

MOST, BONES, BIG = 40000, 256, 512                          # blades a model; bones of any; the tables below are in 512ths of a picture
# picture: [(polygon, cm long, cm wide, blades on 100 cm2)], later ones win
A=[(0,0),(512,0),(512,512),(0,512)]
def box(x0,y0,x1,y1): return [(x0,y0),(x1,y0),(x1,y1),(x0,y1)]
OFF=lambda *b: [(p,0,0,0) for p in b]
WOLF=[(A,2.6,.4,42),([(150,0),(512,0),(512,75),(290,60),(150,120)],7,.55,48),([(130,65),(180,60),(190,180),(165,245),(120,150)],5.5,.5,48),(box(0,225,38,300),6,.5,45),(box(0,300,85,512),4,.5,45)]+OFF(box(0,0,160,62),[(15,95),(100,95),(130,160),(120,250),(40,250),(15,190)],box(265,345,350,512),box(125,478,265,512),box(355,478,512,512),box(0,68,40,115))
SHADOW=[([(0,150),(60,110),(200,50),(340,80),(420,190),(400,270),(230,300),(0,320)],4,.6,30),([(0,130),(130,95),(200,45),(340,75),(410,150),(300,140),(200,130),(60,195),(0,215)],14,.9,26),([(120,205),(400,205),(390,255),(230,305),(110,300)],8,.7,26),(box(0,325,215,512),4,.6,25),(box(0,430,190,492),12,.9,30),(box(250,290,512,512),4,.6,25),(box(255,400,512,485),12,.9,30)]
RAT=[([(20,170),(130,90),(230,40),(430,20),(445,200),(440,400),(250,415),(130,350),(110,240),(20,215)],3,.45,45),([(170,70),(300,20),(440,20),(445,90),(200,110)],6,.55,40)]
TROLL=[([(110,90),(230,0),(400,20),(512,250),(512,512),(300,512),(280,330),(250,150),(120,60)],10,1.1,14),([(10,265),(170,250),(180,340),(280,340),(280,512),(0,512)],10,1.1,14)]+OFF([(118,55),(215,50),(235,150),(200,235),(110,235)],[(262,75),(350,65),(350,150),(262,150)])
ORC=[([(10,10),(200,0),(350,60),(355,150),(300,140),(220,105),(110,95),(30,110)],6,.7,26),([(45,165),(100,130),(200,130),(320,220),(310,255),(180,330),(60,290)],6,.7,26)]
SHEEP=[(A,3.2,.7,60)]+OFF([(0,30),(60,25),(95,45),(95,110),(60,130),(0,130)],box(120,455,512,512))
FUR={'SHEEP1':SHEEP,'HAMMEL':SHEEP,'KEILER':[(A,3.2,.5,60)]+WOLF[1:]+OFF(box(40,300,130,512)),'WOL_BODY_V0':WOLF,'WARG_BODY_V0':WOLF,'WARG':WOLF,'SNOWOL_BODY_V0':WOLF,'BEAST_NEU':SHADOW,'SHA_BODY_V0':SHADOW,'RATTE1':RAT,'RATTE2':RAT,
 'SUMPFRATTE':[(A,3.5,.5,34),([(170,90),(300,5),(440,5),(512,110),(512,150),(400,60),(200,130)],7,.6,34)]+OFF(box(0,0,165,125),[(0,150),(85,140),(120,215),(140,330),(0,330)],box(220,295,310,380)),
 'TRO_BODY_V0':TROLL,'TRO_BODY_DEMON_V0':TROLL,'TRO_ARMS_V0':[(A,8,1,14)],'TRO_ARMS_DEMON_V0':[(A,8,1,14)],
 'ORC_BODYWARRIOR_V0':ORC,'ORC_ARMSWARRIOR_V0':[([(20,50),(60,10),(130,20),(180,110),(255,130),(250,310),(120,345),(0,300)],6,.7,22)],'ORC_LEGSWARRIOR_V0':[([(20,40),(100,10),(180,60),(235,150),(255,270),(0,270)],5,.7,24),(box(262,245,300,390),5,.7,24),(box(480,245,512,390),5,.7,24)],
 'ORC_BODYSHAMAN_V0':[([(20,60),(60,60),(255,120),(290,320),(200,370),(10,310)],5,.6,28)],'ORC_ARMSSHAMAN_V0':[([(10,30),(80,0),(170,50),(185,110),(110,130),(0,125)],6,.7,24),([(290,360),(390,350),(380,430),(330,460),(290,430)],6,.7,24)],
 'ORC_ARMSHEAVY':[([(0,250),(60,255),(250,265),(250,300),(110,345),(0,330)],7,.7,28)],
 'HAR_BODY_V0':[([(70,30),(165,30),(170,165),(75,165)],5,1.2,14),([(258,0),(390,0),(380,40),(330,100),(258,50)],7,1.3,14),([(390,0),(512,0),(512,50),(450,85),(395,60)],7,1.3,14),([(60,190),(190,190),(210,240),(180,320),(50,320),(30,240)],8,1.3,14)],
 'ARMOR_SLD_H':[([(0,20),(110,20),(150,95),(60,130),(0,155)],7,.55,70),([(0,262),(252,262),(252,470),(190,380),(60,380),(20,470),(0,470)],7,.55,70)],
 'ARMOR_SLD_M':[([(0,30),(60,20),(75,45),(0,150)],6,.5,70),([(60,290),(252,270),(252,470),(130,470),(125,400),(70,400),(20,380)],6,.5,70)],
 'HUM_ORGS_ARMOR_V0':[([(0,210),(190,210),(170,290),(200,330),(190,400),(100,430),(0,460)],6,.5,60),([(320,90),(450,90),(450,190),(320,190)],4,.45,60),(box(258,195,512,390),4,.45,55),(box(258,398,410,512),5,.45,60),([(258,0),(512,0),(512,55),(380,60),(270,30)],5,.45,60)]+OFF([(100,300),(165,300),(190,350),(165,400),(100,400)]),
 'HUM_ORGM_ARMOR_V0':[([(0,430),(130,450),(195,330),(130,205),(252,205),(252,490),(0,490)],6,.5,60),([(258,0),(350,0),(420,10),(512,0),(512,110),(400,70),(258,100)],6,.5,60)],
 'HUM_ORGL_ARMOR_V0':[(box(0,212,252,490),6,.5,60),([(258,0),(512,0),(512,140),(440,60),(300,50),(258,150)],6,.5,60)]+OFF([(60,270),(180,265),(195,350),(170,415),(70,415),(50,340)])}

BLADE = np.dtype([('pos', '<f4', 3), ('nrm', '<i2', 3), ('dir', '<i2', 3), ('w', '<u2', 3), ('rank', '<u2'), ('bone', 'u1', 4), ('uv', '<u2', 2), ('size', '<u2', 2), ('run', '<u2', 2)])

class Skin:
    """one soft skin of a model file: corners at rest, uvs and normals per part, each point's bones"""
    def __init__(self, name, pos, parts, weights): self.name, self.pos, self.parts, self.weights = name, pos, parts, weights
    def corners(self):
        bones = np.array([sum(n for w, _, n in e if w > 0) for e in self.weights], '<u4')
        return np.concatenate([np.c_[w[:, 12:20], bones[i].view(np.uint8).reshape(-1, 4)] for _, _, w, i in self.parts])
    vertices = property(lambda s: sum(len(w) for _, _, w, _ in s.parts))
    indices = property(lambda s: 3 * sum(len(t) for _, t, _, _ in s.parts))
    label = property(lambda s: 'FUR_%08X' % zlib.crc32(s.corners().tobytes()))       # g2r::HdFurName

def skins(file):
    """a file's soft skins: .MDM, .MDL. Per part: picture, triangles x 3 (wedge), wedges x 24 bytes, wedge -> point"""
    b, q, out, meshes = mrm.read(file), 0, [], []
    while q + 6 <= len(b):
        kind, size = struct.unpack_from('<HI', b, q)
        base, q = q + 12, q + 6
        end = q + size
        if kind == 0xB100:
            r = base + struct.unpack_from('<HI', b, q)[1]
            count = b[r]; r += 1
            pv, pc = struct.unpack_from('<2I', b, r); r += 16
            pos = np.frombuffer(b, '<f4', pc * 3, base + pv).reshape(-1, 3)
            tex = [t.decode()[:-4] for t in re.findall(rb'[A-Z0-9_]{3,}\.TGA', b[r:end])]
            parts = []
            for k in range(count):
                s = struct.unpack_from('<20I', b, r); r += 80
                t = np.frombuffer(b, '<u2', s[1] * 3, base + s[0]).reshape(-1, 3)
                w = np.frombuffer(b, np.uint8, s[3] * 24, base + s[2]).reshape(-1, 24)
                x = tex[k] if k < len(tex) else ''
                if x + '-C.TEX' not in mrm.catalog() and x[1:] + '-C.TEX' in mrm.catalog(): x = x[1:]      # a length byte that is a letter
                if len(t): parts.append((x, t, w, w[:, 20:22].copy().view('<u2')[:, 0]))
            meshes.append((pos, parts))
        elif kind == 0xB1FF and size:                       # without: a mesh that hangs on one node
            p, rows = q + 4, []
            for _ in range(len(meshes[-1][0]) if meshes else 0):         # the rest of it is padding
                m = struct.unpack_from('<i', b, p)[0]; p += 4
                e = sorted((struct.unpack_from('<4fB', b, p + 17 * k) for k in range(m)), key=lambda t: -t[0])[:4]
                p += 17 * m
                total = sum(x[0] for x in e) or 1
                rows.append([(x[0] / total, x[1:4], x[4]) for x in e])
            if meshes and len(meshes[-1][0]) == len(rows): out.append(Skin(file, *meshes[-1], rows))
        q = end
    return out

def bind(skin):
    """bone -> 3 x 4 from the body at rest into its space; not those that do not follow from their points"""
    by, out = {}, {}
    for p, e in zip(skin.pos, skin.weights):
        for _, l, bone in e: by.setdefault(bone, []).append((l, p))
    for bone, x in by.items():
        l, p = (np.array([a[k] for a in x], float) for k in (0, 1))
        lc, pc = l.mean(0), p.mean(0)
        u, s, v = np.linalg.svd((l - lc).T @ (p - pc))
        if len(x) < 3 or s[1] < 1e-3 * max(s[0], 1e-9): continue
        r = u @ np.diag([1, 1, np.sign(np.linalg.det(u @ v))]) @ v      # local = r (rest - pc) + lc
        t = lc - r @ pc
        if np.abs(p @ r.T + t - l).max() < .1: out[bone] = np.c_[r, t]
    return out

def inside(poly,p):
    P=np.array(poly,float); q=np.roll(P,-1,0); c=np.zeros(len(p),bool)
    for a,b in zip(P,q):
        k=(a[1]>p[:,1])!=(b[1]>p[:,1]); x=a[0]+(p[:,1]-a[1])*(b[0]-a[0])/(b[1]-a[1]+1e-12); c^=k&(p[:,0]<x)
    return c
def flow(t):
    """per texel the line along which the painted hair runs (unit, sign open) and how sure"""
    g=mrm.texture(t)[...,:3].mean(2).astype(float); gy,gx=np.gradient(g); n=g.shape[0]; s=n/64
    f=np.fft.fftfreq(n)[:,None]**2+np.fft.fftfreq(g.shape[1])[None]**2; blur=lambda a: np.fft.ifft2(np.fft.fft2(a)*np.exp(-2*(np.pi*s)**2*f)).real
    A,B,C=blur(gx*gx),blur(gx*gy),blur(gy*gy); an=.5*np.arctan2(2*B,A-C)+np.pi/2; return np.stack([np.cos(an),np.sin(an)],-1),np.hypot(A-C,2*B)/(A+C+1e-9)
def round_(P,N,b):
    """PN triangles, as g2render rounds bodies: corner positions n x 3 x 3, normals, barycentrics m x n(tri index given) """
    def e(i,j):                                             # moved by no more than a fifth of the edge, as there
        a=P[:,j]-P[:,i]; c=-(a*N[:,i]).sum(1)[:,None]*N[:,i]/3; most=.2*np.linalg.norm(a,axis=1); return P[:,i]+a/3+c*np.minimum(1,most/(np.linalg.norm(c,axis=1)+1e-9))[:,None]
    u,v,w=b[:,0:1],b[:,1:2],b[:,2:3]; b21,b12,b02,b01,b10,b20=e(0,1),e(1,0),e(1,2),e(2,1),e(2,0),e(0,2); E=(b21+b12+b02+b01+b10+b20)/6; V=P.mean(1); M=E+(E-V)/2
    x=P[:,0]*u**3+P[:,1]*v**3+P[:,2]*w**3+3*(b21*u*u*v+b12*u*v*v+b02*v*v*w+b01*v*w*w+b10*u*w*w+b20*u*u*w)+6*M*u*v*w
    n=N[:,0]*u+N[:,1]*v+N[:,2]*w; return x,n/np.linalg.norm(n,axis=1)[:,None]
def loose(a,least=60):
    """claws, quills and buckles: pieces of few triangles grow nothing"""
    p,w=np.unique(a[...,:3].reshape(-1,3).round(2),axis=0,return_inverse=True); t=w.reshape(-1,3); pc=rock.pieces(t,len(p))[t[:,0]]; return np.bincount(pc)[pc]<least

unit = lambda v: v / (np.linalg.norm(v, axis=1)[:, None] + 1e-9)
def grow(skin, share=1., wide=1.):
    """[(part, blades)]"""
    bones, seed, out = bind(skin), zlib.crc32(skin.label.encode()), []
    dense = np.zeros((len(skin.pos), BONES))                # each point's shares
    for i, e in enumerate(skin.weights):
        for w, _, bone in e: dense[i, bone] += w
    known = np.isin(np.arange(BONES), list(bones))
    size = np.ptp(skin.pos, axis=0)
    way0 = np.array([0, -1., 0]) if size[1] > size[2] * 1.2 else np.array([0, -.5, -1.])      # upright: down; on four legs: back and down
    tri = np.concatenate([i[t] for _, t, _, i in skin.parts])
    bare = np.split(loose(np.concatenate([skin.pos[tri]])), np.cumsum([len(t) for _, t, _, _ in skin.parts])[:-1])
    for part, ((name, t, w, at), skip) in enumerate(zip(skin.parts, bare)):
        if name not in FUR: continue
        rng = np.random.default_rng(seed + part)
        nr, uvs, P = w[:, :12].copy().view('<f4')[t].astype(float), w[:, 12:20].copy().view('<f4')[t].astype(float), skin.pos[at[t]].astype(float)
        nr = nr / (np.linalg.norm(nr, axis=2)[..., None] + 1e-9)
        lines, sure = flow(name)
        h, k = sure.shape
        e1, e2 = P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]
        area = np.linalg.norm(np.cross(e1, e2), axis=1) / 2 * ~skip
        most = max(f[3] for f in FUR[name]) / 100
        r = np.repeat(np.arange(len(t)), rng.poisson(area * most * share))
        b = rng.random((len(r), 2)); b = np.where(b.sum(1)[:, None] > 1, 1 - b, b); b = np.c_[1 - b.sum(1), b]
        x, n = round_(P[r], nr[r], b)
        uv = (uvs[r] * b[..., None]).sum(1) % 1
        long_, broad, dense_ = np.zeros((3, len(r)))
        for poly, l, w_, d in FUR[name]:
            i = inside(poly, uv * BIG)
            long_[i], broad[i], dense_[i] = l, w_, d / 100
        s = (dense[at[t[r]]] * b[..., None]).sum(1)         # the bones of the spot: the four largest, all known
        four = np.argsort(-s, axis=1)[:, :4]
        s = np.take_along_axis(s, four, 1)
        keep = (long_ > 0) & (rng.random(len(r)) < dense_ / most) & (known[four] | (s < 1e-3)).all(1) & (np.linalg.norm(nr[r], axis=2).min(1) > .5)
        r, x, n, uv, long_, broad, four, s = (z[keep] for z in (r, x, n, uv, long_, broad, four, s))
        if not len(r): continue
        # the painted line, from the picture onto the body
        px = np.minimum((uv * [k, h]).astype(int), [k - 1, h - 1])
        du, dv = uvs[r, 1] - uvs[r, 0], uvs[r, 2] - uvs[r, 0]
        det = du[:, 0] * dv[:, 1] - du[:, 1] * dv[:, 0]
        det = np.where(abs(det) < 1e-9, 1e-9, det)
        g = lines[px[:, 1], px[:, 0]]
        d = e1[r] * ((g[:, 0] * dv[:, 1] - g[:, 1] * dv[:, 0]) / det)[:, None] + e2[r] * ((du[:, 0] * g[:, 1] - du[:, 1] * g[:, 0]) / det)[:, None]
        flat = lambda v: unit(v - n * (v * n).sum(1)[:, None])
        way = flat(np.tile(way0, (len(r), 1)) + 1e-6)
        d = d - n * (d * n).sum(1)[:, None]
        far = np.linalg.norm(d, axis=1)                     # cm on the body for one width of the picture
        sign = np.where((d * way).sum(1) < 0, -1, 1)[:, None]
        d = unit(d) * sign
        q = np.clip(sure[px[:, 1], px[:, 0]] * 1.6, 0, 1)[:, None]
        d = flat(unit(d * q + way * (1 - q) + rng.normal(0, .22, x.shape)))
        o = np.zeros(len(r), BLADE)
        s = s / s.sum(1)[:, None]
        four = np.where(s < 1e-3, four[:, :1], four)        # a share of nothing still needs a bone there is
        o['pos'], o['nrm'], o['dir'] = x, np.round(n * 32767), np.round(d * 32767)
        o['w'] = np.floor(s[:, :3] * 65535)
        o['bone'], o['uv'] = four, uv.astype('<f2').view('<u2').reshape(-1, 2)
        o['size'] = np.c_[long_ * rng.uniform(.6, 1.15, len(r)), broad * rng.uniform(.7, 1.2, len(r)) * wide].astype('<f2').view('<u2').reshape(-1, 2)
        o['run'] = np.clip(g * sign * (long_ / np.maximum(far, 1))[:, None], -.1, .1).astype('<f2').view('<u2').reshape(-1, 2)      # its colours are those of the painted hair under it
        o['rank'] = np.round((np.arange(len(r)) + .5) / len(r) * 65535)
        rank, o = o['rank'].copy(), o[rng.permutation(len(o))]
        o['rank'] = rank
        out.append((part, o))
    n = sum(len(o) for _, o in out)
    if n > MOST and share == 1: return grow(skin, .97 * MOST / n, (n / MOST) ** .5)
    return out

def payload(skin, grown):
    bones, blades = bind(skin), np.concatenate([o for _, o in grown])
    m = np.zeros((max(bones) + 1, 3, 4), '<f4')
    for k, v in bones.items(): m[k] = v
    p = skin.label.encode().ljust(64, b'\0') + struct.pack('<8I', skin.vertices, skin.indices, 0, 0, 0, 0, 0, 0)
    p += struct.pack('<4I', 0x53525546, len(m), len(grown), len(blades)) + m.tobytes()
    first = 0
    for part, o in grown: p += struct.pack('<3I', part, first, len(o)); first += len(o)
    return p + blades.tobytes()

def faults(skin, grown):
    """what must not go into the pack"""
    if not grown: return ['no blade grows on it']
    out, M = [], bind(skin)
    for part, o in grown:
        name, t, w, at = skin.parts[part]
        if not np.isfinite(o['pos']).all(): return ['part %d: invalid numbers' % part]
        four, s = o['bone'], o['w'] / 65535.
        s = np.c_[s, 1 - s.sum(1)]
        if (s < -1e-4).any() or not np.isin(four, list(M)).all(): out.append('part %d: bones it does not have' % part); continue
        P, step = skin.pos[at[t]].astype(float), max(1, len(o) // 400)
        size, uv, run = (o[f].copy().view('<f2').reshape(-1, 2).astype(float) for f in ('size', 'uv', 'run'))
        if not np.isfinite(np.c_[size, uv, run]).all(): out.append('part %d: invalid numbers' % part); continue
        Q, normal = w[:, 12:20].copy().view('<f4')[t].astype(float), w[:, :12].copy().view('<f4')[t].astype(float).sum(1)
        own = np.zeros((len(skin.pos), BONES), bool)
        for i, e in enumerate(skin.weights): own[i, [b for _, _, b in e]] = True
        strange, seen = np.zeros(3), 0
        e1, e2 = P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]
        nn = unit(np.cross(e1, e2))
        far = 0.
        for j in range(0, len(o), step):                    # to the nearest triangle: by its plane inside it, else by its middle and corners
            x = o['pos'][j].astype(float); v = x - P[:, 0]
            a, b, c = (e1 * e1).sum(1), (e1 * e2).sum(1), (e2 * e2).sum(1)
            d, e = (v * e1).sum(1), (v * e2).sum(1)
            det = a * c - b * b + 1e-12
            u, z = np.clip((c * d - b * e) / det, 0, 1), np.clip((a * e - b * d) / det, 0, 1)
            k = np.maximum(u + z, 1)
            away = np.linalg.norm(v - e1 * (u / k)[:, None] - e2 * (z / k)[:, None], axis=1)
            f = away.argmin(); far = max(far, away[f]); seen += 1
            there = Q[f, 0] * (1 - (u + z)[f] / k[f]) + Q[f, 1] * u[f] / k[f] + Q[f, 2] * z[f] / k[f]; there = there % 1 - uv[j]      # the picture is laid side by side
            strange += [abs(there - np.round(there)).max() > .06, not own[at[t[f]]][:, four[j, s[j].argmax()]].any(), o['nrm'][j].astype(float) @ normal[f] <= 0]
        for k, what in enumerate(('the picture', 'the bones', 'the outside')):
            if strange[k] > .15 * seen: out.append('part %d: blades that do not fit %s where they stand (%d of %d)' % (part, what, strange[k], seen))
        if far > max(6, .04 * np.ptp(skin.pos, axis=0).max()): out.append('part %d: a blade %.1f cm off the body' % (part, far))      # rounded, a troll's belly is that much fuller
        n, d = o['nrm'] / 32767., o['dir'] / 32767.
        if (abs(np.linalg.norm(n, axis=1) - 1) > .01).any() or (abs(np.linalg.norm(d, axis=1) - 1) > .01).any() or (abs((n * d).sum(1)) > .02).any(): out.append('part %d: it does not lie on the body' % part)
        if size.min() <= 0 or size[:, 0].max() > 20 or size[:, 1].max() > 4: out.append('part %d: blades of the wrong size' % part)
        if (np.diff(o['rank'].astype(int)) < 0).any(): out.append('part %d: not in the order of their ranks' % part)
        half = o['pos'][:len(o) // 8 + 1]
        if len(o) > 800 and np.linalg.norm(half.mean(0) - o['pos'].mean(0)) > .12 * np.linalg.norm(np.ptp(o['pos'], axis=0)): out.append('part %d: thins out from one side' % part)
    return out

def damaged(file):
    """made-up damages of a file's fur, each with what is found: nothing may go unnoticed"""
    s = next((s for s in skins(file) if any(t in FUR for t, *_ in s.parts) and grow(s)), None)
    if s is None: return []
    def fresh(): return [(p, o.copy()) for p, o in grow(s)]
    def off(g): g[0][1]['pos'][::3] += 30
    def bone(g): g[0][1]['bone'][5, 0] = 255
    def stand(g): g[0][1]['dir'][9] = g[0][1]['nrm'][9]
    def huge(g): g[0][1]['size'][:, 0] = np.float16(60).view(np.uint16)
    def order(g): g[0][1]['rank'][:] = g[0][1]['rank'][::-1].copy()
    def side(g):
        o = g[0][1]; r = o['rank'].copy(); o[:] = o[np.argsort(o['pos'][:, np.ptp(o['pos'], axis=0).argmax()])]; o['rank'] = r
    def none(g): g.clear()
    def mixed(what):
        def f(g): o = g[0][1]; o[what] = o[what][np.random.default_rng(1).permutation(len(o))]
        f.__name__ = 'mixed ' + what; return f
    def inwards(g): g[0][1]['nrm'] *= -1
    def nothing(g): g[0][1]['size'][3] = np.float16(np.nan).view(np.uint16)
    out = [('as it is', faults(s, fresh()))]
    for how in (off, bone, stand, huge, order, side, none, mixed('uv'), mixed('bone'), inwards, nothing):
        g = fresh(); how(g); out.append((how.__name__, faults(s, g)))
    return out

def files():
    """the model files with a picture that has fur"""
    want = [t.encode() + b'.TGA' for t in FUR]
    return [f for f in sorted(mrm.catalog()) if f.endswith(('.MDM', '.MDL')) and any(t in mrm.read(f) for t in want)]
def make(file):
    """[(label, payload)], or what is wrong with it"""
    try:
        out = []
        for s in skins(file):
            if not any(t in FUR for t, *_ in s.parts): continue
            g = grow(s)
            if not g: continue                              # the furry part of the picture is on another skin of the file
            bad = faults(s, g)
            if bad: print('%s, %s stays without fur: %s' % (file, s.label, bad[0])); continue
            out.append((s.label, payload(s, g), sum(len(o) for _, o in g)))
        return file, out
    except Exception as e: return file, repr(e)
