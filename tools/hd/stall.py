"""What lies on the four market stalls: painted flat on a board by the game, here bodies in the same places with the same picture.
Places in texels of the 512 x 512 pictures: across, down. Food and rope are bodies of their own, the rest is one uneven surface."""
import numpy as np
import mrm, rock
from leafy import unit

STALLS = {'NW_CITY_MARKETSTALL_FOOD_01': ('OBJ_CITY_MARKETSTALLS_01', 0), 'NW_CITY_MARKETSTALL_JUNKSHOP_01': ('OBJ_CITY_MARKETSTALLS_01', .385),
          'NW_CITY_MARKETSTALL_ALCHEMY_01': ('OBJ_CITY_MARKETSTALLS_02', 0), 'NW_CITY_MARKETSTALL_WEAPONS_01': ('OBJ_CITY_MARKETSTALLS_02', .38)}      # picture, where in it the board begins
# ---- food: half length, half width, degrees turned (clockwise)
# across, down, half sizes, and what lies in it
BASKETS = [
 (56.5, 53, 55, 48, 5.5, [(57,57,39,9,30),(45,25,14,5,95),(55.5,32,14,4.5,85),(73,37,17,5.5,92),(31,27,9,3,120),(92,46,10,5,105)]),
 (175.5, 60.5, 48.5, 43.5, 5, [(141,58,10,6,90),(160,61,12,9,35),(151,79,11,8.5,25),(169,38,9.5,9,90),(190,39,10,8,0),(187,59.5,11,10.5,90),
   (209,41,11,6,50),(207,63,10,6.5,55),(175.5,75,10,9.5,0),(197.5,77,11,7,100),(165.5,90,6.5,6.5,0),(184,92,8,8,0),(153,47,5.5,4,0)]),
 (270.5, 42, 44.5, 40, 4.5, [(264,17,7.5,6,0),(253,25,6,5,0),(255,33,6,5,0),(278,31,10.5,9.5,0),(287,20,7,6,0),(299,29.5,6.5,6,90),(242,31,5,4,0),
   (235,38,5,5,0),(248,45,8.5,7,0),(265,41,8,7.5,90),(285,45.5,9,8,0),(301,42,7,6,0),(259,60.5,9,8,0),(277.5,60,8,7.5,0),(270,71,9,7.5,0),
   (299,57,7,7,0),(244,54,5,4,0),(286,73,5,3.5,0)]),
 (391.5, 57, 55.5, 49.5, 5, [(373,32,13,11,-30),(400,28,16,9,-20),(358,46,11,8,40),(386,48,10.5,9,0),(402,43,8,6,35),(412,57,20,10,-22),
   (372,70,22,12.5,-28),(393,85,17,9,-27),(424,75,11,11,0),(424,37,11,6,-15),(386,17,9,3,0)]),
 (477, 30.5, 33, 29.5, 4, [])]
LOOSE = [(107,19,26,6.5,33),(117,67,11,5,110),(93,104,18,5,-38),(17,104,14,6,45),(118,91,10.5,10,90),(124,77,4.5,3,0),(133,96,4,3,0),
 (109.5,110,10.5,10,90),(127.5,109,8.5,7.5,90),(147,112,10,6.5,-5),(164.5,113.5,4.5,3,0),(178,114.5,5,4,0),(195,113,7,6,0),(211.5,108,8,8,0),
 (233,102,17,12,45),(256,106.5,10.5,10.5,0),(231,78,8,8,0),(249,89,7,6.5,0),(270,94,6.5,6.5,0),(273.5,106,6,5.5,0),(288,99,10,7,15),
 (287,112,8,6,15),(301,90,7,6,0),(304,105.5,8.5,7,0),(319,91,11,9.5,0),(339,95,9.5,9,90),(322,110,10.5,10,0),(336,114,5,5,0),(322.5,70,11,7.5,15),
 (350.5,108,9.5,8.5,0),(367,113,6.5,5.5,0),(386,113,7.5,6.5,0),(409,114,10.5,7,0),(441.5,103,21,9,-34),(470,108.5,10.5,9.5,90),(453,113,6,6,0),
 (488,113,5.5,5,90)]
LOW = -.3                                                     # everything reaches a little under what it lies on
FLOOR = 4.5                                                  # cm the goods in a basket lie above the board
UNTIL = (700, 1800, 9000, 1e9)                               # cm, times the size

def grid(P, U, closed=True):
    """rings x around -> triangles, points and picture; a ring's points run clockwise in the picture"""
    n = P.shape[1]; T = []
    for r in range(len(P) - 1):
        for k in range(n if closed else n - 1):
            a, b, c, d = (r, k), (r, (k + 1) % n), (r + 1, (k + 1) % n), (r + 1, k)
            T += [(a, b, c), (a, c, d)]
    T = np.array(T); i = T[..., 0] * n + T[..., 1]
    return P.reshape(-1, 3)[i], U.reshape(-1, 2)[i], i

def smooth(p, i, n):
    f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]); a = np.zeros((n, 3))
    for c in range(3): np.add.at(a, i[:, c], f)
    return (a / np.maximum(np.linalg.norm(a, axis=1), 1e-9)[:, None])[i]

def food(v):
    """-> n x 3 x (across, down, height, normal, picture across, down), all but the height in texels"""
    seg, rings = ((16, 5), (10, 3), (6, 2))[v]; out = []
    def add(P, U):
        p, u, i = grid(P, U); keep = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) > 1e-6
        nn = smooth(p, i, P.shape[0] * P.shape[1])
        nn = unit(np.maximum(nn, [-1, -1, .02]))             # a basket leans outwards: light is looked up along the normal, not under the board
        out.append(np.concatenate([p, nn, u], 2)[keep])
    def body(x, y, l, w, turn, z, high):
        a = np.arange(seg) / seg * 2 * np.pi; t = np.linspace(0, np.pi / 2, rings + 1)[:, None]
        c, s = np.cos(np.radians(turn)), np.sin(np.radians(turn))
        def at(r): X, Y = r * l * np.cos(a), r * w * np.sin(a); return np.stack([x + X * c - Y * s, y + X * s + Y * c], -1)
        P = np.concatenate([at(np.cos(t)), np.broadcast_to(z + high * np.sin(t), (rings + 1, seg))[..., None]], -1)
        add(P, at(.93 * np.cos(t)))
    for x, y, l, w, turn in LOOSE: body(x, y, l, w, turn, -.3, .95 * w)
    for x, y, rx, ry, wide, l in BASKETS:
        n = (40, 24, 12)[v]; a = np.arange(n) / n * 2 * np.pi; e = np.stack([np.cos(a), np.sin(a)], -1)
        ring = lambda d: np.array([x, y]) + e * (np.array([rx, ry]) - d)
        top = FLOOR + 3.5; s = np.linspace(0, 1, (6, 4, 3)[v])
        # wall outside, from the board up: the picture of the rim, once more
        P = [np.c_[ring(3.5 * (1 - q)), np.full(n, -.3 + q * (top + .3 - 1.2))] for q in (0, .5, 1)]; U = [ring(wide * (1 - .8 * abs(2 * q - 1))) for q in (0, .5, 1)]
        for q in s: P.append(np.c_[ring(wide * q), np.full(n, top - 1.2 + 1.6 * np.sin(np.pi * q))]); U.append(ring(wide * (.12 + .8 * q)))
        P.append(np.c_[ring(wide + .4), np.full(n, FLOOR)]); U.append(ring(wide + .3))
        if not l:                                            # the bowl of grain: heaped up
            for q in (.75, .5, .25, .02): P.append(np.c_[np.array([x, y]) + (ring(wide + .4) - [x, y]) * q, np.full(n, FLOOR + 3.5 * (1 - q * q))]); U.append(P[-1][:, :2])
        else: P.append(np.c_[np.array([x, y]) + (ring(wide + .4) - [x, y]) * .02, np.full(n, FLOOR)]); U.append(P[-1][:, :2])
        add(np.array(P), np.array(U))
        for q in l: body(*q, FLOOR - .3, .95 * q[3])
    return np.concatenate(out)

# outline, how high it lies (texels), over what width its edge is round, how uneven
# ---- rugs, furs, a carved board, a saddle, a shield
CLOTH = [
 ([(2,233),(45,227),(135,215),(140,290),(100,300),(25,315)], .9, 1.5, .2),
 ([(4,278),(43,219),(62,232),(65,290),(57,316),(50,312)], 1.8, 1.5, .3),
 ([(22,245),(50,231),(90,218),(98,199),(106,206),(110,227),(140,212),(130,290),(82,318),(70,306),(55,270),(25,262)], 3.2, 5, 1.2),
 ([(85,235),(105,236),(140,218),(160,222),(170,205),(165,201),(190,198),(200,212),(213,217),(200,237),(190,262),(170,275),(160,292),(158,308),(140,320),
   (122,314),(95,291),(95,282),(102,278),(83,262),(85,250),(92,245)], 5, 6, 1.6),
 ([(219,211),(316,213),(318,238),(300,262),(284,268),(262,268),(212,250)], 2.5, 1, .1),
 ([(190,279),(215,248),(224,236),(242,233),(256,243),(266,267),(274,285),(289,310),(294,319),(275,319),(256,312),(240,303),(233,303),(217,313),(200,308),(190,296)], 6, 9, .2),
 ([(283,260),(313,240),(347,227),(360,246),(371,258),(373,282),(360,302),(321,306),(294,295)], 3.6, 2.5, .1),
 ([(290,262),(347,232),(359,248),(323,294),(304,297)], 5, 1.2, .1),
 ([(414,278),(420,270),(470,285),(478,296),(465,308),(455,316),(430,312),(412,300)], 1.4, 2, .4)]
# points along it, thick (half), height of its middle
STICK = [([(318,312),(363,249)],1.1,6.4),([(363,249),(379,224)],2.6,5),([(329,310),(380,265)],1.1,5.2),([(380,265),(400,243)],2.6,3),([(305,316),(373,312)],1.2,1.2),
 ([(373,312),(404,312)],2.2,1.8),([(364,299),(433,310)],1.1,1.6),([(433,310),(463,315)],2.2,2),([(168.5,302),(168.5,315)],.9,.9),([(173.5,299),(176.5,312.5)],.9,.9),([(180,302),(188,314)],.9,.9),
 ([(395,274),(403,285),(413,292.5),(429,296),(456,290),(489,281)],1.5,2.6)]
# middle, half width and height of the outermost strand, how many strands inwards and up, height of the lowest
COIL = [((463,252),(44.5,29.5),(3,2),1.6),((461,237),(29,24.5),(3,2),5.2)]

# ---- weapons and alchemy were traced on strips three times as large, W and A texels below the picture's top
def T(q, top): return [(x / 3, top + y / 3) for x, y in q]
def bar(q, w, low=0): return ('bar', T(q, 198), w, low)
WEAPONS = ([bar(q, w, low) for q, w, low in (
  ([(55,98),(118,132)],2,1), ([(160,103),(105,180)],2,1.4), ([(125,138),(320,222),(450,285)],3.4,1), ([(188,93),(255,128)],2,.6), ([(282,98),(232,162)],2,1),
  ([(262,130),(470,235),(580,300)],2.6,.4), ([(78,250),(175,262)],2.2,1.8), ([(198,212),(162,320)],2,2.2), ([(175,262),(590,325)],4,1.8), ([(305,318),(420,290)],3,0),
  ([(495,335),(590,300)],3,0), ([(290,230),(660,272)],2.6,3), ([(490,215),(565,260)],2.6,1.4), ([(720,345),(1015,150)],2.4,2.6), ([(890,255),(1020,262)],3,1),
  ([(890,290),(1015,275)],3,.6), ([(915,335),(1035,280)],3.6,.4), ([(995,342),(1050,315)],3,0), ([(740,310),(850,270)],3,.4), ([(1200,215),(1330,165)],4.5,1.2),
  ([(1318,135),(1358,225)],2.4,2), ([(1190,140),(1240,195)],1.9,1), ([(1225,160),(1285,130)],1.9,.6), ([(1350,165),(1418,128)],1.9,1), ([(1360,185),(1440,162)],1.9,1),
  ([(1350,215),(1430,203)],2.1,1), ([(1230,240),(1310,215)],2,.6), ([(1310,212),(1312,300)],2,2), ([(1358,250),(1360,325)],2,2), ([(1250,285),(1480,282)],2.6,1), ([(1310,255),(1465,256)],1.9,1),
  ([(285,50),(330,82),(400,85),(510,72),(570,92),(620,130),(700,145),(750,170),(800,215),(850,285),(905,328)],2,3.6), ([(1130,190),(1160,145),(1200,110),(1290,90),(1335,60)],1.6,1.4))]
 + [bar(q, 1.1, 1) for q in ([(740,235),(860,95)],[(760,235),(905,70)],[(770,235),(930,100)],[(780,235),(955,100)],[(790,225),(915,145)],[(800,235),(1005,125)])]
 + [('slab', T(q, 198), h, soft, 0) for q, h, soft in (
  ([(590,225),(640,212),(720,228),(745,262),(735,310),(690,345),(620,340),(585,318),(625,290),(640,262)],4,3), ([(450,125),(500,125),(545,150),(568,185),(565,215),(540,200),(500,220),(455,205),(450,190),(480,170)],3.4,3),
  ([(980,228),(1015,145),(1050,165),(1108,145),(1100,185),(1060,225),(1010,235)],4.6,3), ([(1018,248),(1090,215),(1150,190),(1200,205),(1262,300),(1240,312),(1060,322)],8,9))])
def drop(x, y, rx, ry, high, low=0, leaf=0): return ('dome', x / 3, 2 + y / 3, rx / 3, ry / 3, high, low, leaf)
ALCHEMY = ([('slab', T([(48,25),(482,25),(490,298),(48,298)], 2), 2.5, 1, 0)] + [('bar', T(q, 2), w, low) for q, w, low in (
  ([(60,30),(478,30)],1.8,5.5), ([(55,30),(52,290)],1.8,5.5), ([(478,30),(485,290)],1.8,5.5), ([(60,90),(478,90)],1.5,3.6), ([(58,140),(480,140)],1.5,3.6), ([(56,200),(482,200)],1.5,3.6), ([(52,277),(486,277)],6,3),
  ([(893,240),(896,215),(905,193),(921,178),(942,169),(963,167),(980,172),(987,184),(983,197),(968,206),(945,211)],1.5,.4), ([(1310,300),(1400,262)],3,0), ([(1345,302),(1440,302)],3.4,1), ([(1380,285),(1440,285)],2.6,2), ([(1410,265),(1525,220)],5.4,0),
  ([(1445,295),(1530,245)],4.6,1), ([(1405,335),(1525,295)],5,0), ([(1290,333),(1395,332)],4,0), ([(1150,338),(1240,338)],3,0), ([(1075,340),(1140,340)],3,0))]
 + [drop(x, y, a, b, .28 * min(a, b), 2.2) for x, y, a, b in ((112,73,17,17),(214,70,20,20),(281,73,18,18),(351,75,11,12),(388,76,11,12),(432,70,13,20),(170,108,25,28),(240,122,11,14),(324,112,22,27),
  (394,117,24,21),(104,177,25,21),(178,172,22,28),(265,176,19,22),(365,170,30,30),(430,178,19,20),(94,228,20,28),(158,236,18,20),(230,230,32,28),(328,230,28,28),(388,228,19,28),(436,238,18,16))]
 + [drop(103,310,32,36,9), drop(180,322,18,25,6), drop(300,312,26,34,8), drop(405,302,22,38,8), drop(605,92,42,43,11), drop(880,255,22,20,5), drop(1235,165,82,65,13)]
 + [drop(*q, 1) for q in ((235,320,35,28,3,0),(352,320,28,28,3,0),(458,320,34,30,3,0),(755,105,103,90,8,0),(580,235,100,95,9,0),(755,275,62,55,6,0),(852,285,50,60,4,0),(1225,65,42,30,4,0),(1272,312,32,32,3,2))]
 + [('slab', T(q, 2), h, soft, leaf) for q, h, soft, leaf in (([(910,235),(940,200),(985,215),(1030,260),(1030,320),(985,350),(910,280)],3.4,4,0), ([(1100,208),(1255,208),(1255,345),(1055,345),(1062,300)],5.5,1,0),
  ([(1250,180),(1315,143),(1385,255),(1310,300)],8,1,0), ([(1395,60),(1495,48),(1518,205),(1420,230)],2.4,1,0), ([(1358,145),(1400,130),(1445,255),(1395,262)],1.8,1,0),
  ([(1000,90),(1060,45),(1120,30),(1165,60),(1185,170),(1150,250),(1120,260),(1100,220),(1030,320),(1005,310),(1030,200),(995,165)],8,8,1))])

def inside(q, x):
    a, b = q, np.roll(q, -1, 0); hit = np.zeros(len(x), bool); far = np.full(len(x), 1e9)
    for p, r in zip(a, b):
        d = r - p
        c = (p[1] > x[:, 1]) != (r[1] > x[:, 1])
        with np.errstate(divide='ignore', invalid='ignore'): hit ^= c & (x[:, 0] < d[0] * (x[:, 1] - p[1]) / d[1] + p[0])
        t = np.clip(((x - p) @ d) / (d @ d), 0, 1)
        far = np.minimum(far, np.linalg.norm(x - p - t[:, None] * d, axis=1))
    return np.where(hit, far, -far)

def along(q, x):
    """how far x is from a line"""
    far = np.full(len(x), 1e9)
    for a, b in zip(q, q[1:]):
        d = b - a
        far = np.minimum(far, np.linalg.norm(x - a - np.clip(((x - a) @ d) / (d @ d), 0, 1)[:, None] * d, axis=1))
    return far

def bright(picture, x):
    """how light the picture is around x, 0 to 1"""
    a = mrm.texture(picture)[..., :3].max(2) / 255
    if a.shape != (512, 512): raise ValueError(picture + ': another size')
    p = np.pad(a, 1, 'edge')
    a = sum(p[1 + j:513 + j, 1 + i:513 + i] for i in (-1, 0, 1) for j in (-1, 0, 1)) / 9
    return a[np.clip(x[:, 1].astype(int), 0, 511), np.clip(x[:, 0].astype(int), 0, 511)]

def snapped(things, x, step, top):
    """grid points close to the edge of something lie on it: else the edge is a saw"""
    near, to = np.full(len(x), .55 * step), x.copy()
    for kind_, *q in things:
        if kind_ == 'bar': continue
        if kind_ == 'dome':
            x0, y0, rx, ry = q[:4]
            def far(p): return (1 - np.hypot((p[:, 0] - x0) / rx, (p[:, 1] - y0) / ry)) * min(rx, ry)
        else:
            line = np.array(q[0], float)
            def far(p): return inside(line, p)
        d = far(x)
        k = np.flatnonzero(abs(d) < near)
        if not len(k): continue
        g = np.stack([far(x[k] + e) - far(x[k] - e) for e in ([.05, 0], [0, .05])], 1) / .1
        g /= np.maximum(np.linalg.norm(g, axis=1), .3)[:, None]
        to[k], near[k] = x[k] - d[k, None] * g, abs(d[k])
    return np.clip(to, [.6, top + .7], [511.4, top + 123])

def surface(things, picture, top, step):
    """one uneven surface over the board, left out where nothing lies; as food()"""
    X, Y = np.meshgrid(np.linspace(.6, 511.4, int(511 / step) + 1), np.linspace(top + .7, top + 123, int(122 / step) + 1))
    x = np.stack([X.ravel(), Y.ravel()], 1)
    x = snapped(things, x, step, top)
    z, light = np.full(len(x), LOW - .1), bright(picture, x)
    for kind_, *q in things:
        if kind_ == 'dome':
            x0, y0, rx, ry, high, low, leaf = q
            r = np.hypot((x[:, 0] - x0) / rx, (x[:, 1] - y0) / ry)
            on, h = r < 1, low + high * np.sqrt(np.maximum(0, 1 - r * r))
            if leaf: h += 4.5 * (np.minimum(light * 1.4, 1) - .4) * np.minimum(1, (1 - r) * 4)
        elif kind_ == 'bar':
            line, w, low = q
            d = along(np.array(line, float), x) / w
            on, h = d < 1, low + .9 * w * np.sqrt(np.maximum(0, 1 - d * d))
        else:
            line, high, soft, rough = q
            d = inside(np.array(line, float), x)
            t = np.clip((d + .3) / soft, 0, 1)
            on, h = d > LOW, LOW + high * np.sqrt(1 - (1 - t) ** 2)
            if rough == 1: h += 4.5 * (np.minimum(light * 1.4, 1) - .4) * t
            elif rough: h += rough * (rock.noise(np.c_[x, np.zeros(len(x))], 11, int(high * 10)) - .5) * t
        z = np.where(on, np.maximum(z, h), z)
    P = np.c_[x, z].reshape(X.shape + (3,))
    p, u, i = grid(P, P[..., :2], closed=False)
    return np.concatenate([p, smooth(p, i, X.size), u], 2)[(p[..., 2] > LOW).any(1)]

def tube(line, thick, closed, v, flat=1, top=197):
    """a round body along a line, n x 3; flat: how high it is against its width"""
    n = (8, 6, 4)[v]; a = np.arange(n) / n * 2 * np.pi
    d = (np.roll(line, -1, 0) - np.roll(line, 1, 0)) if closed else np.gradient(line, axis=0)
    d /= np.linalg.norm(d, axis=1)[:, None]; side = np.stack([-d[:, 1], d[:, 0], 0 * d[:, 0]], 1); side /= np.linalg.norm(side, axis=1)[:, None]
    R = line[:, None] + thick * (np.cos(a)[None, :, None] * side[:, None] + np.sin(a)[None, :, None] * np.array([0, 0, flat]))
    if closed: R = np.r_[R, R[:1]]
    else: R = np.r_[np.repeat(line[:1, None], n, 1), R, np.repeat(line[-1:, None], n, 1)]
    U = np.clip(line[np.arange(len(R)) % len(line) if closed else np.clip(np.arange(len(R)) - 1, 0, len(line) - 1)][:, None, :2] + .8 * (R[..., :2] - line[np.arange(len(R)) % len(line) if closed else np.clip(np.arange(len(R)) - 1, 0, len(line) - 1)][:, None, :2]), [.6, top + .7], [511.4, top + 123])
    p, u, i = grid(R, U)
    if closed: i = i % (len(line) * n)
    p[..., 2] = np.maximum(p[..., 2], LOW)                  # no deeper into the board
    keep = np.linalg.norm(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]), axis=1) > 1e-6
    nn = smooth(p, i, R.shape[0] * n)
    mid = line[np.clip(i // n - (0 if closed else 1), 0, len(line) - 1)]
    if ((p - mid) * nn).sum() < 0: p, nn, u = p[:, ::-1], -nn[:, ::-1], u[:, ::-1]
    f = unit(np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0]) + 1e-12)
    keep &= f[:, 2] > -.2                                # nobody sees it from below, and no light is there
    return np.concatenate([p, unit(np.maximum(nn, [-1, -1, .02])), u], 2)[keep]

def junk(v):
    out = [surface([('slab',) + q for q in CLOTH], 'OBJ_CITY_MARKETSTALLS_01', 197, (1.8, 3.2, 6)[v])]
    for q, thick, high in STICK:
        q = np.array(q, float); d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(q, axis=0), axis=1))]
        t = np.linspace(0, d[-1], max(2, (len(q) * 3 if len(q) > 2 else 2) // (1 + v)) if len(q) > 2 else 2)
        out.append(tube(np.stack([np.interp(t, d, q[:, 0]), np.interp(t, d, q[:, 1]), np.full(len(t), high)], 1), thick, False, v))
    n = (40, 22, 12)[v]; a = np.arange(n) / n * 2 * np.pi
    for (x0, y0), (rx, ry), (inward, up), low in COIL:
        for j in range(inward):
            for k in range(up):
                w = (j + .5 * k) * 2.9; wob = .5 * np.sin(a * 2 + j * 2 + k)
                out.append(tube(np.stack([x0 + (rx - w + wob) * np.cos(a), y0 + (ry - w * .9 + wob) * np.sin(a), low + 2.6 * k + .5 * np.sin(a + j)], 1), 1.6, True, v))
    return np.concatenate(out)

def goods(name, v):
    """-> n x 3 x (across, down, height, normal, picture across, down), all but the height in texels"""
    if 'FOOD' in name: return food(v)
    if 'JUNK' in name: return junk(v)
    things, top = (WEAPONS, 197) if 'WEAPONS' in name else (ALCHEMY, .5)
    out = [surface([q for q in things if q[0] != 'bar'], STALLS[name][0], top, (1.8, 3.2, 6)[v])]
    for _, line, w, low in (q for q in things if q[0] == 'bar'):
        c = np.array(line, float)
        out.append(tube(np.c_[c, np.full(len(c), low + .05)], w, False, v, .8, top))
    return np.concatenate(out)

def frame(board):
    """how the picture lies on the board: texels across and down and one more -> cm; which way is up is not known yet"""
    q = board.reshape(-1, 5)
    M = np.c_[q[:, 3:] * 512, np.ones(len(q))]
    return np.linalg.lstsq(M, q[:, :3], rcond=None)[0], np.abs(M @ np.linalg.lstsq(M, q[:, :3], rcond=None)[0] - q[:, :3]).max()

def kind(mesh):
    """the number of the part that is the painted board; None: no such stall"""
    if mesh.name not in STALLS: return None
    picture, top = STALLS[mesh.name]
    for k, (t, a) in enumerate(mesh.parts):
        if t != picture or len(a) != 2: continue
        u = a[..., 3:].reshape(-1, 2)
        F, off = frame(a)
        size = np.linalg.norm(F[:2], axis=1) * 512           # cm the whole picture would be
        if off < .1 and np.ptp(u[:, 0]) > .98 and abs(u[:, 0] - u[:, 0].round()).max() < .02 and abs(u[:, 1].min() - top) < .02 and abs(u[:, 1].max() - top - .245) < .02 and abs(size - (480, 512)).max() < 30: return k

def laid(name, board, normals, v):
    """the goods on the game's board: n x 3 x (place, normal, picture), its outside where the corners go round to the left"""
    F, _ = frame(board)
    up = unit(np.cross(F[0], F[1]))
    if up @ normals.reshape(-1, 3).sum(0) < 0: up = -up
    g = goods(name, v)
    left = np.array([np.round(board[..., 3].min()) * 512, 0])      # the picture repeats: where this board has it
    xy = g[..., :2] + left
    p = xy[..., :1] * F[0] + xy[..., 1:] * F[1] + F[2] + g[..., 2:3] * up
    n = unit(g[..., 3:4] * F[0] / (F[0] @ F[0]) + g[..., 4:5] * F[1] / (F[1] @ F[1]) + g[..., 5:6] * up)
    if (n @ up).sum() < 0: n = -n
    c = np.concatenate([p, n, (g[..., 6:8] + left) / 512], 2)
    f = np.cross(p[:, 1] - p[:, 0], p[:, 2] - p[:, 0])
    return c if (f * n.sum(1)).sum() > 0 else c[:, ::-1]

def build(mesh):
    """as rock.build; the game's stall stays, the goods come on top"""
    k = kind(mesh)
    f = sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * n.sum(1)).sum() for (_, a), n in zip(mesh.parts, mesh.normals))
    versions = []
    for v, until in enumerate(UNTIL):
        vs, ix, subs, base, first = [], [], [], 0, 0
        for j, ((_, a), n) in enumerate(zip(mesh.parts, mesh.normals)):
            c = np.concatenate([a[..., :3], n, a[..., 3:]], 2)
            if j == k and v < 3:
                g = laid(mesh.name, a, n, v)
                c = np.concatenate([c, g if f >= 0 else g[:, ::-1]])
            u, back = np.unique(c.reshape(-1, 8).astype('<f4'), axis=0, return_inverse=True)
            vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + j, first, back.size))
            base += len(u); first += back.size
        versions.append((until, np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs))
    return versions, 0
