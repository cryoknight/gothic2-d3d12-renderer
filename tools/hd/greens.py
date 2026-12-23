"""Four oval-leaved twigs and four fern fronds; run by textures.py at its end, with its names, camera and light."""
def begin(seed):
    global V, F, C, count, rng
    V, F, C, count, rng = [], [], [], 0, np.random.default_rng(seed)
def add(v, f, c):
    global count
    V.append(v); F.append(np.asarray(f) + count); C.append(np.broadcast_to(c, (len(v), 3))); count += len(v)
def stem(a, b, r0, r1, col):
    d = unit(b - a); s = unit(np.cross(d, [0, 0, 1.0])); t = np.cross(d, s)
    ang = np.linspace(0, 2 * math.pi, 5)[:-1]; c = np.outer(np.cos(ang), s) + np.outer(np.sin(ang), t)
    add(np.concatenate([a + c * r0, b + c * r1]), [q for i in range(4) for q in ((i, (i + 1) % 4, 4 + i), ((i + 1) % 4, 4 + (i + 1) % 4, 4 + i))], np.array(lin(col)))
def blade(p, d, n, L, W, col, shape, curl=.25, cup=.25, k=7):
    """a leaf from p along d: width along it by `shape`, lighter midrib"""
    s = np.cross(d, n); t = np.linspace(0, 1, k); w = shape(t) * W / 2
    mid = p + np.outer(t * L, d) - np.outer(curl * L * t * t, n)
    v = np.concatenate([mid - np.outer(w, s) + np.outer(w * cup, n), mid, mid + np.outer(w, s) + np.outer(w * cup, n)])
    f = [q for i in range(k - 1) for a in (0, k) for q in ((a + i, a + k + i, a + i + 1), (a + i + 1, a + k + i, a + k + i + 1))]
    c = np.concatenate([np.tile(col, (k, 1)), np.tile(col * 1.4, (k, 1)), np.tile(col * .92, (k, 1))]) * rng.uniform(.93, 1.07, (3 * k, 1))
    add(v, f, c)
oval = lambda t: np.sin(math.pi * np.clip(t, 0, 1) ** .8) ** .75
def picture(name, sx, sy, sunny=1.6):
    for o in sc.collection.objects:
        if o.type == 'MESH': o.hide_render = True
    mesh(name, np.concatenate(V), np.concatenate(F), np.concatenate(C))
    sc.render.resolution_x, sc.render.resolution_y = sx, sy
    sc.render.filepath = out + '/' + name + '.png'; bpy.ops.render.render(write_still=True)

begin(3)
old, new = np.array(lin((78, 92, 30))), np.array(lin((140, 148, 58)))
def shoot(a, d, L, n, big):
    side = np.array([-d[1], d[0], 0]); prev = a; bend = rng.uniform(-.15, .15)
    for i in range(n):
        t = (i + 1) / n; q = a + d * L * t + side * bend * L * t * t
        stem(prev, q, .005 * (1.2 - t), .005 * (1.1 - t), (110, 84, 52)); prev = q
        for sg in ((-1, 1) if i % 2 == 0 else (1, -1))[:2]:
            if rng.random() < .1: continue
            an = math.radians(rng.uniform(40, 70)); o = unit(d * math.cos(an) + side * sg * math.sin(an) + np.array([0, 0, rng.uniform(0, .5)]))
            nn = unit(np.array([0, 0, 1.0]) + rng.normal(0, .4, 3)); nn = unit(nn - o * (nn @ o))
            m = np.clip(.2 + .6 * t + rng.normal(0, .25), 0, 1); s = big * rng.uniform(.75, 1.15) * (1.1 - .4 * t)
            blade(q, o, nn, s, s * rng.uniform(.62, .78), (old * (1 - m) + new * m) * rng.uniform(.75, 1.2), oval)
    blade(prev, d, np.array([0, 0, 1.0]), big * .7, big * .45, new, oval)
for k in range(4):
    a = np.array([.25 + .5 * k, .01, 0]); up = np.array([0, 1.0, 0]); shoot(a, up, .84, 11, .115)
    for i, t in enumerate((.06, .16, .27, .38, .5, .62)):
        sg = 1 if (i + k) % 2 else -1; an = math.radians(rng.uniform(28, 45)); shoot(a + up * .84 * t, np.array([sg * math.sin(an), math.cos(an), .03]), .25 * (1 - .5 * t), 4, .095)
picture('HD_BUSH_TWIGS', 2048, 1024)

begin(4)                                                  # fronds: pinnae in pairs with room between them, each with its own leaflets
old, new = np.array(lin((52, 70, 24))), np.array(lin((150, 160, 74)))
for k in range(4):
    x = .25 + .5 * k; L = .97; bend = rng.uniform(-.02, .02); n = 21
    pt = lambda t: np.array([x + bend * math.sin(t * 3), .01 + L * t, 0])
    for i in range(12): stem(pt(i / 12), pt((i + 1) / 12), .006 * (1.1 - i / 12), .006 * (1.05 - (i + 1) / 12), (126, 108, 54))
    tone = rng.uniform(-.05, .2)
    for i in range(n):
        for sg in (-1, 1):
            t = .11 + .87 * (i + (.25 if sg > 0 else 0)) / n
            size = .232 * (math.sin(math.pi * min(1, (t + .12) / 1.14) ** .8) ** .75) * min(1, (1.03 - t) * 3.2) + .010
            an = math.radians(72 - 26 * t + rng.normal(0, 4)); d = unit(np.array([sg * math.sin(an), math.cos(an), rng.uniform(-.06, .10)]))
            l = size * rng.uniform(.86, 1.08); b = pt(t); stem(b, b + d * l, .0022, .0007, (112, 112, 48)); q = max(3, int(l / .0165))
            shade = rng.uniform(.72, 1.2)                          # each pinna catches the light its own way
            for j in range(q):
                u = (j + .55) / q; w_ = (.0215 * (1 - u) ** .55 + .003) * min(1, .45 + size * 3)
                for e in (-1, 1):
                    side = np.array([-d[1], d[0], 0]) * e; o = unit(side + d * .5); m = np.clip(tone + .15 * t + .75 * u + rng.normal(0, .1), 0, 1)
                    blade(b + d * l * u, o, np.array([0, 0, 1.0]), w_, l / q * .98, (old * (1 - m) + new * m) * shade * (.8 if e < 0 else 1.1), lambda t: 1 - .9 * t ** 1.6, .1, .15, 4)
picture('HD_FERN_FRONDS', 2048, 1024)
