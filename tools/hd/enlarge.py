"""Enlarges the game's textures and makes a relief for each. Needs Real-ESRGAN (ncnn, Vulkan) and texconv, see build.bat.
python enlarge.py --selftest | [--only <regex>] [--out <pack folder>] [--work <folder>]      (stop it any time; it goes on from there)"""
import argparse, concurrent.futures, glob, hashlib, os, re, shutil, struct, subprocess, sys, tempfile, time, zlib
import numpy as np
import mrm
from pack import CUT, OUT, TEXTURE, name64, packed, write

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.normpath(os.path.join(HERE, '..', '..', 'build', 'tools'))
MAKE = '3'                                                  # raise it when the results change: everything is made again
PAD = 16                                                    # texels of the other side around the picture, so that it still tiles
BC5, BC7 = 4, 5                                             # g2ipc.h
# menus, fonts, maps, sky, water, light effects: not surfaces, or drawn from pictures of their own
NOT = re.compile(r'^(MENU|FONT|LETTERS|MAP|INV_|LOG|BAR|DLG|LOADING|CHAPTER|BOOK|SCREENFX|SKY|SUN|MOON|STARS|CLOUD|MFX|BPFX|PFX|DECAL|SMK|FIRE|FLASH|FLAME|LIGHT|LENS|'
                 r'ELECTRIC|BLACKFLASH|MAGIC|MAGBA|SPACER|PSIDUMMY|WHITEFOG|FOG|THUNDER|ZF1|UNDERWATER|WAT|WASSER|UW|OWODWFALL|OWODSEA|OWODWAT(?!R)|SWAMP|WATERFALL|GEYSER|RAIN|SNOW|'
                 r'GLOWWORM|BFLY|BIRDFLY|MOSTOREHEAP|OTDEBLOOD|BLOOD|DEFAULT|TITLE|STARTSCREEN|SAVING|PROGRESS|CONSOLE|DUMMY)|(?<!UNDER)WATER(?!FALL_MOSS|FALL_SURR)|LIGHTMAP|HALO|GLOW|SHADOW_|_FX|FX_|16BIT|SKYDOME')
# how steep the relief is on average, by the first name that fits
STEEP = [(r'HEAD|FACE|_BODY|_NAKED|HUM_MOUTH|TEETH|EYE', .05), (r'GLASS|WINDOW|SIGN|BANNER|PAINT|PICTURE|BUCH|SCROLL', .06), (r'HAIR|FUR|FELL', .14), (r'^ITAR|ARMOR|CLOTH|STOFF|LEATHER|LEDER', .16),
         (r'METAL|IRON|EISEN|STEEL|SWORD|BLADE|^ITMW|^ITRW|GOLD', .10), (r'WOOD|HOLZ|PLANK|BALKEN|BARK|BAUM|TREE|FASS|KISTE', .24), (r'GRASS|LEAF|LEAV|MOOS|FOREST|WALD', .22),
         (r'STONE|STEIN|ROCK|WALL|MAUER|BRICK|CAVE|MOUNTAIN|ROOF|DACH|FLOOR|BODEN|PATH|WAY|ROAD|GROUND|EARTH|SAND', .30), (r'', .16)]

def files():
    """NAME -> (width, height, how much larger)"""
    out = {}
    for n in mrm.catalog():
        if not n.endswith('-C.TEX') or NOT.search(n[:-6]): continue
        f, o, _ = mrm.catalog()[n]
        with open(f, 'rb') as h:
            h.seek(o + 4)
            _, fmt, w, hh = struct.unpack('<4I', h.read(16))
        if fmt not in (10, 12, 14) or min(w, hh) < 16 or max(w, hh) > 1024 or w & 3 or hh & 3: continue
        out[n[:-6]] = (w, hh, 4 if max(w, hh) <= 256 else 2)
    return out

def png(path, a):
    a = np.clip(a + .5, 0, 255).astype(np.uint8)
    h, w, _ = a.shape
    ch = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(np.c_[np.zeros((h, 1), np.uint8), a.reshape(h, -1)].tobytes(), 1)) + ch(b'IEND', b''))

def dds(path, levels):
    """RGBA with its own smaller levels"""
    h, w, _ = levels[0].shape
    head = struct.pack('<4s7I44x', b'DDS ', 124, 0x2100F, h, w, w * 4, 1, len(levels)) + struct.pack('<8I', 32, 0x41, 0, 32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000) + struct.pack('<5I', 0x401008, 0, 0, 0, 0)
    with open(path, 'wb') as f: f.write(head + b''.join(l.tobytes() for l in levels))

def undds(path):
    with open(path, 'rb') as f: b = f.read()
    h, w, _, _, n = struct.unpack_from('<5I', b, 12)
    return w, h, n, b[148 if b[84:88] == b'DX10' else 128:]

def down(a, k):
    h, w = a.shape[0] // k, a.shape[1] // k
    return a[:h * k, :w * k].reshape(h, k, w, k, -1).mean((1, 3))
def half(a):
    ky, kx = 2 if a.shape[0] > 1 else 1, 2 if a.shape[1] > 1 else 1
    return a.reshape(a.shape[0] // ky, ky, a.shape[1] // kx, kx, -1).mean((1, 3))
def blur(a, s):
    """Gaussian, going on at the other side"""
    fy, fx = np.fft.fftfreq(a.shape[0]), np.fft.rfftfreq(a.shape[1])
    g = np.exp(-2 * np.pi ** 2 * s * s * (fy[:, None] ** 2 + fx[None] ** 2))[..., None]
    return np.fft.irfft2(np.fft.rfft2(a, axes=(0, 1)) * g, a.shape[:2], axes=(0, 1))
def up(a, k):
    """bilinear, going on at the other side"""
    for ax in (0, 1):
        g = (np.arange(a.shape[ax] * k) + .5) / k - .5
        i = np.floor(g).astype(int)
        f = (g - i).reshape((-1, 1, 1) if ax == 0 else (1, -1, 1))
        a = np.take(a, i % a.shape[ax], ax) * (1 - f) + np.take(a, (i + 1) % a.shape[ax], ax) * f
    return a

def filled(t):
    """colour carried on under the holes"""
    al = t[..., 3:] / 255
    c, w = t[..., :3] * al, al.copy()
    if al.min() > .99 or al.max() < .01: return t[..., :3]
    out = np.where(al > .5, t[..., :3], (t[..., :3] * al).sum((0, 1)) / al.sum())
    for s in (8, 3, 1): out = np.where(al > .5, t[..., :3], np.where(blur(w, s) > .02, blur(c, s) / np.maximum(blur(w, s), .02), out))
    return out

def true_colour(big, small, k):
    """the enlarged picture with the original's colours, and with its grain, which the upscaler takes for noise"""
    for part in (.85, .6): big = np.clip(big + part * up(small - down(big, k), k), 0, 255)
    return big

def relief(rgb, steep):
    """slopes along u and v from light and dark: dark is deep. Large painted shades do not count"""
    l = (rgb @ np.array([.3, .59, .11]))[..., None] / 255
    size = max(l.shape[:2])
    h = blur(l, 1) - blur(l, size / 24)
    h = np.tanh(h / (3 * h.std() + 1e-3)) + .35 * np.tanh((blur(l, 3) - blur(l, size / 12)) * 6)
    s = np.concatenate([np.roll(h, -1, 1) - np.roll(h, 1, 1), np.roll(h, -1, 0) - np.roll(h, 1, 0)], -1)
    r = np.sqrt((s ** 2).sum(-1).mean())
    return np.clip(s * (steep / max(r, 1e-3)), -1.6, 1.6) if r > 1e-4 else s * 0

def moved(al, x, steep):
    """x comes to lie at the cut; what is clear stays clear, what is solid stays solid"""
    c = CUT + .5
    return np.clip(np.where(al < x, np.minimum(c + (al - x) * steep, al * c / max(x, 1)), c + (al - x) * max(steep, (255 - c) / max(255 - x, 1))), 0, 255)

def chain(a, cut):
    out, a = [], a.astype(float)
    if cut: want = (a[..., 3] >= CUT).mean()
    while True:
        q = a
        if cut and out:
            q = a.copy()
            t = np.sort(q[..., 3].ravel())[min(q[..., 3].size - 1, max(0, int(round((1 - want) * q[..., 3].size))))]
            q[..., 3] = moved(q[..., 3], max(t, 8), 1)
        out.append(np.clip(q + .5, 0, 255).astype(np.uint8))
        if a.shape[0] == 1 and a.shape[1] == 1: return out
        a = half(a)
def slopes_chain(s):
    out = []
    while True:
        n = np.concatenate([-s, np.ones(s.shape[:2] + (1,))], -1)
        n /= np.linalg.norm(n, axis=-1, keepdims=True)
        out.append(np.concatenate([np.clip(n * 127.5 + 128, 0, 255), np.full(s.shape[:2] + (1,), 255.0)], -1).astype(np.uint8))
        if s.shape[0] == 1 and s.shape[1] == 1: return out
        s = half(s)

def holes(t): return (t[..., 3] < 128).mean() > .002
def cut_out(t): return holes(t) and ((t[..., 3] < 40) | (t[..., 3] > 215)).mean() > .75 and (t[..., 3] >= CUT).mean() > .005   # hardly anything solid in it: a hidden surface, a cobweb, dust
def alpha(t, al):
    """the enlarged alpha, with the same share left as in the game's: it cuts at CUT"""
    if not cut_out(t): return np.minimum(al, t[..., 3].max())
    x = np.sort(al.ravel())[min(al.size - 1, int((t[..., 3] < CUT).mean() * al.size))]
    return moved(al, x, 1.6)

def prepare(name, folder):
    t = mrm.texture(name).astype(float)
    wrap = lambda a: np.pad(a, ((PAD, PAD), (PAD, PAD), (0, 0)), 'wrap')
    png(os.path.join(folder, name + '.png'), wrap(filled(t)))
    if t[..., 3].min() < 250: png(os.path.join(folder, name + '#A.png'), wrap(np.repeat(t[..., 3:], 3, 2)))

def finish(name, folder, k):
    t = mrm.texture(name).astype(float)
    def big(n):
        w, h, _, b = undds(os.path.join(folder, n + '.dds'))
        a = np.frombuffer(b, np.uint8, w * h * 4).reshape(h, w, 4)[PAD * 4:-PAD * 4, PAD * 4:-PAD * 4, :3].astype(float)
        return a if k == 4 else down(a, 2)
    b = big(name)
    c = true_colour(b, filled(t), k)
    al = np.full(c.shape[:2] + (1,), 255.0)
    if t[..., 3].min() < 250:
        al = alpha(t, true_colour(big(name + '#A')[..., :1], t[..., 3:], k))
    dds(os.path.join(folder, 'c', name + '.dds'), chain(np.concatenate([c, al], -1), cut_out(t)))
    if not holes(t):
        steep = next(s for p, s in STEEP if re.search(p, name))
        dds(os.path.join(folder, 'r', name + '#R.dds'), slopes_chain(relief(down(c, 2), steep)))
    return (b.mean() + 1) / (filled(t).mean() + 1)

def done_mark(name):
    b = mrm.read(name + '-C.TEX')
    return hashlib.sha1(MAKE.encode() + b'e' * (b[8:12] != b'\x0a\0\0\0') + b).digest()[:8]     # those with an alpha of their own were made again once
def is_done(name, out):
    """its own mark stands in the unused words of the record"""
    try:
        for n in (name, name + '#R'):
            p = os.path.join(out, 'textures', n + '.g2t')
            if n != name and not os.path.exists(p): return True
            with open(p, 'rb') as f: b = f.read()
            if b[36:44] != done_mark(name) or struct.unpack_from('<I', b, len(b) - 4)[0] != zlib.crc32(b[12:-4]): return False
        return True
    except OSError: return False

def store(folder, name, out):
    mark = done_mark(name)
    for n, sub, fmt in ((name + '#R', 'r', BC5), (name, 'c', BC7)):   # the picture last: it says that both are there
        p = os.path.join(folder, sub, 'out', n + '.dds')
        if not os.path.exists(p):
            if sub == 'r' and os.path.exists(os.path.join(out, 'textures', n + '.g2t')): os.remove(os.path.join(out, 'textures', n + '.g2t'))   # it had none of its own any more
            continue
        w, h, l, b = undds(p)
        write(os.path.join(out, 'textures', n + '.g2t'), packed(TEXTURE, struct.pack('<6I', 0, w, h, l, fmt, len(b)) + mark + name64(n) + b))

def tool(name):
    for p in glob.glob(os.path.join(TOOLS, '**', name), recursive=True): return p
    sys.exit('%s was not found below %s' % (name, TOOLS))
def run(*a):
    r = subprocess.run(a, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if r.returncode: sys.exit('%s failed:\n%s' % (os.path.basename(a[0]), r.stdout.decode(errors='replace')[-800:]))
def convert(texconv, fmt, src, dst, pattern):
    names = glob.glob(os.path.join(glob.escape(src), pattern))
    if not names: return
    os.makedirs(dst, exist_ok=True)
    lst = os.path.join(dst, 'list.txt')
    with open(lst, 'w') as f: f.write('\n'.join(names))
    run(texconv, '-nologo', '-y', '-dx10', '-f', fmt, *(['-m', '1'] if pattern == '*.png' else []), '-o', dst, '-flist', lst)

def batch(ex, names, sizes, out, work):
    esrgan, texconv = tool('realesrgan-ncnn-vulkan.exe'), tool('texconv.exe')
    d = tempfile.mkdtemp(dir=work)
    for s in ('in', 'big', 'dds/c', 'dds/r'): os.makedirs(os.path.join(d, s))
    list(ex.map(prepare, names, [os.path.join(d, 'in')] * len(names)))
    run(esrgan, '-i', os.path.join(d, 'in'), '-o', os.path.join(d, 'big'), '-n', 'realesrgan-x4plus', '-s', '4', '-m', os.path.join(os.path.dirname(esrgan), 'models'))
    convert(texconv, 'R8G8B8A8_UNORM_SRGB', os.path.join(d, 'big'), os.path.join(d, 'dds'), '*.png')
    # _SRGB: the values as they stand in the picture; without it they are made linear, and darker
    there = [n for n in names if all(os.path.exists(os.path.join(d, 'dds', p[:-4] + '.dds')) for p in os.listdir(os.path.join(d, 'in')) if p[:-4] in (n, n + '#A'))]
    lost = [n for n in names if n not in there]             # one bad picture must not keep the rest from being made
    if not there: sys.exit('no picture came out of the enlarger')
    names = there
    bright = list(ex.map(finish, names, [os.path.join(d, 'dds')] * len(names), [sizes[n][2] for n in names]))
    if np.median(bright) < .6: sys.exit('the enlarged pictures are too dark (%.2f of the originals): another version of texconv?' % np.median(bright))
    convert(texconv, 'BC7_UNORM', os.path.join(d, 'dds', 'c'), os.path.join(d, 'dds', 'c', 'out'), '*.dds')
    convert(texconv, 'BC5_UNORM', os.path.join(d, 'dds', 'r'), os.path.join(d, 'dds', 'r', 'out'), '*.dds')
    for n in names: store(os.path.join(d, 'dds'), n, out)
    shutil.rmtree(d)                                        # made above
    return lost

def make(names, sizes, out, work, say=print):
    os.makedirs(work, exist_ok=True)
    for d in glob.glob(os.path.join(glob.escape(work), 'tmp*')): shutil.rmtree(d, ignore_errors=True)   # of a run that was stopped
    left, lost, t0 = [n for n in names if not is_done(n, out)], [], time.time()
    say('%d textures, %d to do' % (len(names), len(left)))
    with concurrent.futures.ProcessPoolExecutor(max(1, min(8, (os.cpu_count() or 2) - 2))) as ex:
        for i in range(0, len(left), 48):
            lost += batch(ex, left[i:i + 48], sizes, out, work)
            say('%d of %d, %.0f s' % (min(i + 48, len(left)), len(left), time.time() - t0))
    if lost: say('not enlarged, they stay as the game has them: ' + ', '.join(lost))
    return len(left)

def selftest():
    bad = []
    def check(ok, what):
        if not ok: bad.append(what)
    sizes = files()
    names = ['NW_CITY_STONEWALL_01', 'NW_NATURE_GRASS_01', 'HUM_HEAD_V1_C0', 'NW_NATURE_TREE_NEEDLE_03']
    for most in (0, 60, 200):                               # nothing in it is solid, or a few texels: a hidden surface, thin dust, a cobweb
        t = np.full((32, 32, 4), 255.0)
        t[..., 3] = np.minimum(np.arange(32), most)
        t[5, 5, 3] = most
        q = chain(np.concatenate([t[..., :3], alpha(t, t[..., 3:])], -1), cut_out(t))
        check(max(v[..., 3].max() for v in q) <= most + 1 and abs(q[0][..., 3].mean() - t[..., 3].mean()) < 1, 'something solid where the game has nothing (%d, %s)' % (most, [int(v[..., 3].max()) for v in q]))
    check(all(n in sizes for n in names) and not any(n.startswith(('MENU', 'FONT', 'SKY')) for n in sizes), 'which textures')
    y, x = np.mgrid[:128, :128] - 63.5
    t = np.full((64, 64, 4), 255.0)
    r = np.hypot(*(np.mgrid[:64, :64] - 31.5))[..., None]
    t[..., 3] = np.where(r[..., 0] < 20, 255, 0)
    for steep in (.5, 1.5, 6):                                 # the enlarger made its edge too light by this much
        q = alpha(t, np.clip(255 - r * steep, 0, 255))
        v = chain(np.concatenate([t[..., :3], q], -1), True)
        check(q[32, 32, 0] > 250 and min(x[..., 3].max() for x in v[:4]) > 225 and abs((q >= CUT).mean() - (t[..., 3] >= CUT).mean()) < .02, 'what is solid gets thin (%.1f)' % steep)
    t = np.full((128, 128, 4), 255.0)
    t[..., 3] = np.clip(260 - np.hypot(x, y) * 12, 0, 255)     # a blot
    q = alpha(t, blur(t[..., 3:], 4) * .5)                     # the enlarger dims such things
    check(cut_out(t) and q[0, 0, 0] < 1 and abs((q >= CUT).mean() - (t[..., 3] >= CUT).mean()) < .01, 'a veil around a blot: %.0f' % q[0, 0, 0])
    s = relief(np.repeat(np.clip(200 - np.hypot(x, y)[..., None] * 3, 40, 200), 3, 2), .3)
    n = slopes_chain(s)[0].astype(int)
    check(n[64, 84, 0] > 140 and n[64, 44, 0] < 116 and n[84, 64, 1] > 140 and n[44, 64, 1] < 116, 'a dome does not point outwards')
    check((slopes_chain(relief(np.full((64, 64, 3), 90.0), .3))[0][..., :2] == 128).all(), 'a plain colour has bumps')
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, 'textures'))
        with open(os.path.join(d, 'textures', names[3] + '#R.g2t'), 'wb') as f: f.write(b'old')
        check(make(names, sizes, d, os.path.join(d, 'work'), lambda *_: 0) == 4, 'not all made')
        with open(os.path.join(d, 'textures', names[2] + '.g2t'), 'r+b') as f: f.seek(5000); f.write(b'broken')
        check(not is_done(names[2], d) and is_done(names[0], d), 'a damaged file is not noticed')
        global run
        real = run
        def without(*a):                                    # the enlarger leaves one out
            real(*a)
            if 'realesrgan' in a[0]: os.remove(os.path.join(a[4], names[2] + '.png'))
        run = without
        said = []
        try: make(names[1:3], {**sizes}, os.path.join(d, 'other'), os.path.join(d, 'work'), said.append)
        finally: run = real
        check(names[2] in said[-1] and is_done(names[1], os.path.join(d, 'other')) and not is_done(names[2], os.path.join(d, 'other')), 'one picture missing: %s' % said[-1])
        check(make(names, sizes, d, os.path.join(d, 'work'), lambda *_: 0) == 1, 'the damaged one is not made again')
        t0 = os.stat(os.path.join(d, 'textures', names[0] + '.g2t')).st_mtime_ns
        check(make(names, sizes, d, os.path.join(d, 'work'), lambda *_: 0) == 0 and os.stat(os.path.join(d, 'textures', names[0] + '.g2t')).st_mtime_ns == t0, 'made twice')
        for n in names:
            with open(os.path.join(d, 'textures', n + '.g2t'), 'rb') as f: b = f.read()
            w, h, l, fmt, size = struct.unpack_from('<5I', b, 16)
            ow, oh, k = sizes[n]
            check((w, h, fmt, l) == (ow * k, oh * k, BC7, int(np.log2(max(w, h))) + 1) and size == sum(max(1, (w >> i) + 3 >> 2) * max(1, (h >> i) + 3 >> 2) * 16 for i in range(l)), n + ': size')
            head = struct.pack('<4s7I44x', b'DDS ', 124, 0xA1007, h, w, size, 1, l) + struct.pack('<2I4s20x', 32, 4, b'DX10') + struct.pack('<5I', 0x401008, 0, 0, 0, 0) + struct.pack('<5I', 98, 3, 0, 1, 0)
            os.makedirs(os.path.join(d, 'see'), exist_ok=True)
            with open(os.path.join(d, 'see', n + '.dds'), 'wb') as f: f.write(head + b[108:-4])
            convert(tool('texconv.exe'), 'R8G8B8A8_UNORM', os.path.join(d, 'see'), os.path.join(d, 'see', 'out'), n + '.dds')
            _, _, _, q = undds(os.path.join(d, 'see', 'out', n + '.dds'))
            t, lv = mrm.texture(n).astype(float), []
            for i in range(l):
                a, c = max(1, w >> i), max(1, h >> i)
                lv.append(np.frombuffer(q, np.uint8, a * c * 4).reshape(c, a, 4).astype(float))
                q = q[a * c * 4:]
            keep = t[..., 3] > 128
            off = np.abs(blur(down(lv[0], k)[..., :3], 1) - blur(filled(t), 1))[keep].mean()
            check(off < 3, '%s: colours off by %.1f' % (n, off))
            seam, inside = np.abs(lv[0][:, 0, :3] - lv[0][:, -1, :3]).mean(), np.abs(np.diff(lv[0][..., :3], axis=1)).mean()
            if n.startswith('NW_') and 'NEEDLE' not in n: check(seam < 1.8 * inside, '%s: seam %.1f, inside %.1f' % (n, seam, inside))
            share = [(v[..., 3] >= CUT).mean() for v in lv]
            want = (t[..., 3] >= CUT).mean()
            check(max(abs(v - want) for v in share[:5]) < .04, '%s: holes %s, wanted %.2f' % (n, np.round(share[:5], 2), want))
            check(os.path.exists(os.path.join(d, 'textures', n + '#R.g2t')) == (want > .99), n + ': relief')
            print('%-28s %4d x %-4d colours off by %.2f, seam %.1f / %.1f, solid %s' % (n, w, h, off, seam, inside, np.round(share[:5], 2)))
    print('\n'.join(['FAIL ' + b for b in bad] or ['SELFTEST PASSED']))
    return bool(bad)

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--selftest', action='store_true')
    a.add_argument('--only', default='')
    a.add_argument('--out', default=OUT)
    a.add_argument('--work', default=os.path.join(HERE, '..', '..', 'build', 'hd_work'))
    a = a.parse_args()
    if a.selftest: return selftest()
    sizes = files()
    make([n for n in sorted(sizes) if re.search(a.only, n)], sizes, a.out, os.path.normpath(a.work))
    return 0

if __name__ == '__main__': sys.exit(int(main()))
