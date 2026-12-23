"""Renders four spruce twigs (needles as geometry) and a tiling bark: blender -b --factory-startup -P textures.py -- <folder>"""
import bpy, sys, math
import numpy as np
out = sys.argv[sys.argv.index('--') + 1]
rng = np.random.default_rng(7)
bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene
sc.render.engine = 'CYCLES'
p = bpy.context.preferences.addons['cycles'].preferences
for kind in ('OPTIX', 'CUDA', 'HIP', 'ONEAPI'):               # the graphics card, whichever it is; else the processor
    try:
        p.compute_device_type = kind
        p.get_devices()
        if any(d.type == kind for d in p.devices):
            for d in p.devices: d.use = d.type == kind
            sc.cycles.device = 'GPU'
            break
    except TypeError: pass
sc.cycles.samples = 64; sc.cycles.use_denoising = False
sc.render.film_transparent = True
sc.view_settings.view_transform = 'Standard'
w = bpy.data.worlds.new('w'); sc.world = w; w.use_nodes = True
w.node_tree.nodes['Background'].inputs[0].default_value = (1, 1, 1, 1)

def lin(c): return tuple((x / 255) ** 2.2 for x in c)
def mesh(name, v, f, col):
    m = bpy.data.meshes.new(name); m.from_pydata(v.tolist(), [], f.tolist())
    a = m.color_attributes.new('c', 'FLOAT_COLOR', 'POINT')
    a.data.foreach_set('color', np.c_[col, np.ones(len(col))].astype(np.float32).ravel())
    mt = bpy.data.materials.new(name); mt.use_nodes = True; n = mt.node_tree
    at = n.nodes.new('ShaderNodeVertexColor'); at.layer_name = 'c'
    b = n.nodes['Principled BSDF']; b.inputs['Roughness'].default_value = 0.9; b.inputs['Specular IOR Level'].default_value = 0.1
    n.links.new(at.outputs[0], b.inputs['Base Color']); m.materials.append(mt)
    o = bpy.data.objects.new(name, m); sc.collection.objects.link(o); return o

V, F, C = [], [], []; count = 0
def add(v, f, c):
    global count
    V.append(v); F.append(np.asarray(f) + count); C.append(c); count += len(v)
def unit(a): return a / np.linalg.norm(a, axis=-1, keepdims=True)
def twig(a, d, length, thick, young, bend):
    """a stem from a along d, needles all round it, a little shorter towards the tip"""
    n = int(length / 0.0007); t = np.sort(rng.random(n))
    side = np.array([-d[1], d[0], 0.0]); up = np.array([0, 0, 1.0])
    pos = a + np.outer(t * length, d) + np.outer(bend * length * t * t, side)
    dirs = unit(d + 2 * bend * np.outer(t, side))
    ang = rng.random(n) * 2 * math.pi
    out_ = np.outer(np.cos(ang), side) + np.outer(np.sin(ang) * 0.75 + 0.15, up)
    nd = unit(dirs * rng.uniform(0.55, 1.0, (n, 1)) + out_ * rng.uniform(0.6, 1.0, (n, 1)))
    ln = rng.uniform(0.018, 0.029, n)[:, None] * (1 - 0.35 * t[:, None] ** 4)
    wd = unit(np.cross(nd, rng.normal(size=(n, 3)))) * 0.0016
    v = np.stack([pos, pos + nd * ln * 0.45 + wd, pos + nd * ln, pos + nd * ln * 0.45 - wd], 1).reshape(-1, 3)
    k = np.arange(n)[:, None] * 4
    old, new = np.array(lin((58, 78, 34))), np.array(lin((104, 124, 52)))
    mix = np.clip(young * t ** 2 + rng.normal(0, 0.12, n), 0, 1)[:, None]
    c = (old * (1 - mix) + new * mix) * rng.uniform(0.7, 1.25, (n, 1))
    brown = rng.random(n) < 0.02; c[brown] = lin((120, 88, 50))
    add(v, np.concatenate([k + [0, 1, 2], k + [0, 2, 3]]), np.repeat(c, 4, 0))
    s = np.linspace(0, 1, 7); q = a + np.outer(s * length, d) + np.outer(bend * length * s * s, side)
    r = thick * (1 - 0.7 * s)
    sv = np.concatenate([q + np.outer(r, side), q - np.outer(r, side), q + np.outer(r, up)]); m = 7
    sf = [t3 for i in range(6) for x, y in ((0, 2 * m), (2 * m, m)) for t3 in ((x + i, x + i + 1, y + i), (x + i + 1, y + i + 1, y + i))]
    add(sv, sf, np.tile(lin((92, 68, 46)), (len(sv), 1)))
    return q
for k in range(4):
    x0 = 0.25 + 0.5 * k; L = 0.93
    main = twig(np.array([x0, 0.01, 0.0]), np.array([0, 1.0, 0]), L, 0.005, 1.0, rng.uniform(-0.03, 0.03))
    n = 17
    for i in range(n):
        t = 0.05 + 0.87 * (i + rng.uniform(-0.25, 0.25)) / n; t = max(t, 0.03)
        for s in (-1, 1):
            if rng.random() < 0.06: continue
            ln = 0.27 * (1 - t) ** 0.7 * min(1, 0.55 + t * 2.2) * rng.uniform(0.75, 1.1) + 0.03
            a = math.radians(rng.uniform(46, 60) - 12 * t); d = np.array([s * math.sin(a), math.cos(a), rng.uniform(-0.18, 0.12)]); d /= np.linalg.norm(d)
            b = np.array([np.interp(t, np.linspace(0, 1, 7), main[:, j]) for j in range(3)])
            q = twig(b, d, ln, 0.0028, 1.0, -s * rng.uniform(-0.05, 0.15))
            for j in range(int(ln / 0.055)):
                tt = (j + 0.8) / (ln / 0.055 + 0.6); e = rng.choice((-1, 1)) * math.radians(48)
                d2 = np.array([d[0] * math.cos(e) - d[1] * math.sin(e), d[0] * math.sin(e) + d[1] * math.cos(e), 0.05]); d2 /= np.linalg.norm(d2)
                twig(b + d * ln * tt, d2, ln * 0.42 * (1 - tt) + 0.03, 0.0018, 1.0, 0)
fir = mesh('twigs', np.concatenate(V), np.concatenate(F), np.concatenate(C))
cam = bpy.data.cameras.new('c'); cam.type = 'ORTHO'; cam.ortho_scale = 2.0
co = bpy.data.objects.new('c', cam); co.location = (1.0, 0.5, 2); sc.collection.objects.link(co); sc.camera = co
sc.render.resolution_x, sc.render.resolution_y = 2048, 1024
sc.render.image_settings.color_mode = 'RGBA'
sc.render.filepath = out + '/HD_FIR_TWIGS.png'; bpy.ops.render.render(write_still=True)

# bark: scales from tiling noise, a relief lit evenly from everywhere
fir.hide_render = True
N = 512; y, x = np.mgrid[0:N, 0:N] / N
def cells(nx, ny, seed):
    r = np.random.default_rng(seed); P = r.random((ny, nx, 2)); d1 = np.full((N, N), 9.0); d2 = d1.copy(); idn = np.zeros((N, N)); val = r.random((ny, nx))
    cx, cy = (x * nx).astype(int), (y * ny).astype(int)
    for oy in (-1, 0, 1):
        for ox in (-1, 0, 1):
            gx, gy = cx + ox, cy + oy; q = P[gy % ny, gx % nx]
            d = np.hypot(gx + q[..., 0] - x * nx, gy + q[..., 1] - y * ny); near = d < d1
            d2 = np.where(near, d1, np.minimum(d2, d)); idn = np.where(near, val[gy % ny, gx % nx], idn); d1 = np.where(near, d, d1)
    return np.clip((d2 - d1) * 2.2, 0, 1), idn
def ripple(seed, n=24):
    r = np.random.default_rng(seed); s = 0
    for _ in range(n):
        a, b = r.integers(-14, 15), r.integers(-14, 15); s = s + np.sin(2 * math.pi * (a * x + b * y) + r.random() * 7) / (3 + math.hypot(a, b))
    return s
def grain(seed, sx, sy):                                  # tiling noise with its grain along the trunk
    r = np.random.default_rng(seed); f = np.fft.fft2(r.normal(size=(N, N))); k = np.fft.fftfreq(N) * N
    q = np.sqrt((k[None] / sx) ** 2 + (k[:, None] / sy) ** 2); n = np.fft.ifft2(f / (1 + q ** 2.2)).real
    return n / n.std()
wx, wy = grain(11, 8, 5), grain(12, 8, 5)
x, y = (x + 0.011 * wx + 0.003 * grain(13, 40, 30)) % 1, (y + 0.02 * wy + 0.004 * grain(14, 40, 30)) % 1
e1, id1 = cells(13, 6, 3); e2, id2 = cells(22, 11, 4)
rough = grain(5, 60, 18)
h = 0.75 * np.clip(e1 * 1.6, 0, 1) ** 0.6 * (0.55 + 0.6 * id1) + 0.16 * np.clip(e2 * 2, 0, 1) * id2 + 0.055 * rough + 0.04 * grain(6, 120, 60)
gy, gx = np.mgrid[0:N, 0:N] / (N - 1)
tiles = [(i, j) for i in (-1, 0, 1) for j in (-1, 0, 1)]
base = np.array(lin((104, 86, 74))); light = np.array(lin((146, 128, 112))); moss = np.array(lin((84, 92, 58)))
m = np.clip(h, 0, 1)[..., None]; g = np.clip(grain(9, 6, 6) * 0.3 - 0.2, 0, 0.45)[..., None]
col = ((base * 0.55) * (1 - m) + (light * (0.72 + 0.35 * id1[..., None] + 0.09 * rough[..., None])) * m) * (1 - g) + moss * g
idx = np.arange(N * N).reshape(N, N); fc = np.stack([idx[:-1, :-1], idx[:-1, 1:], idx[1:, 1:], idx[1:, :-1]], -1).reshape(-1, 4)
bm = mesh('bark', np.stack([gx, gy, h * 0.03], -1).reshape(-1, 3), fc, col.reshape(-1, 3))
for i, j in tiles:
    if (i, j) != (0, 0):
        o = bpy.data.objects.new('b', bm.data); o.location = (i, j, 0); sc.collection.objects.link(o)
cam.ortho_scale = 1.0; co.location = (0.5, 0.5, 2)
sc.render.resolution_x = sc.render.resolution_y = 1024
sc.render.filepath = out + '/HD_FIR_BARK.png'; bpy.ops.render.render(write_still=True)
print('textures done')
