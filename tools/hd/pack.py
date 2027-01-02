"""Makes the high-detail pack in the game's system folder from the player's own game files. See build.bat.
python pack.py --selftest | --check | --textures <folder> [--out <pack folder>]"""
import argparse, concurrent.futures, glob, hashlib, os, struct, sys, tempfile, zlib
os.environ.setdefault('OPENBLAS_NUM_THREADS', '1')         # each worker is one of many: threads of its own only cost memory
import numpy as np
import bare, board, bow, weed, broken, cloth, fern, fir, fit, fur, hair, grass, grille, item, kettle, web, leafy, logs, mrm, plants, rock, roots, rope, stall, weapon, wood, worn, odds, cover, shade, paint, parts, furniture

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(mrm.GAME, 'system', 'gothic_d3d12_hd')
def free_memory():
    """GB that programs can still have; without an answer: plenty"""
    try:
        import ctypes
        x = (ctypes.c_uint64 * 8)(); ctypes.cast(x, ctypes.POINTER(ctypes.c_uint32))[0] = 64
        return min(x[2], x[4]) / 2 ** 30 if ctypes.windll.kernel32.GlobalMemoryStatusEx(x) else 99       # RAM, and what may be promised
    except (AttributeError, OSError): return 99
WORKERS = max(1, min(20, (os.cpu_count() or 1) * 5 // 8, int(free_memory() / 1.2)))
FIRS = ['NW_NATURE_' + n for n in ('TANNE_75P', 'TANNE_100P', 'HOHETANNE_59P', 'HOHETANNE_91P', 'HOHETANNE_MIDDLE_59P',
                                   'HOHETANNE_VERYHIGH_59P', 'HOHETANNEN_01_531P', 'HOHETANNEN_02_531P')]
TEX = ['HD_FIR_BARK', 'HD_FIR_TWIGS']
NEEDLES, LEAVES, CROWN, CROWN_SUNNY = 1, 3, 4, 5                    # src/ipc/g2ipc.h WorldTreePart
# broad-leaved ones: what they carry in the level, textures, the original's leaf picture (its mean colour is ours), branch ends, size of a twig, of a branch
LEAFY = {'NW_NATURE_BIGTREE_356P': (CROWN, ['HD_MAPLE_BARK', 'HD_MAPLE_TWIGS'], 'NW_NATURE_TREE_04', 260, 195, 1.6),
         'NW_NATURE_BIGTREE_SUNNY_356P': (CROWN_SUNNY, ['HD_MAPLE_BARK', 'HD_MAPLE_SUNNY_TWIGS'], 'NW_NATURE_TREE_01', 260, 195, 1.6)}
# bushes and small trees: branch ends, size of a twig, of a branch, share of a big tree's triangles, of its distances
B, S, D = ['HD_THIN_BARK', 'HD_BUSH_TWIGS'], ['HD_THIN_BARK', 'HD_SMALLTREE_TWIGS'], ['HD_THIN_BARK', 'HD_DARK_TWIGS']
BUSHES = {'NW_NATURE_' + n: v for n, v in dict(
    BUSH_120P=(B, 80, 105, .8, .28, .6), BUSH_60P=(B, 34, 60, .55, .12, .6), BUSH_300P=(B, 50, 62, .5, .18, .6), BUSH_56P=(B, 38, 70, .6, .22, .6),
    LONG_BUSH_360P=(B, 180, 112, .8, .62, .6), SMALLTREE_103P=(S, 70, 120, 1.0, .34, .75), SMALLTREE_79P=(S, 60, 120, 1.0, .30, .75), BUSH_25P=(S, 34, 95, .9, .2, .6), BUSH_01=(D, 50, 64, .5, .3, .6)).items()}
BUSHES['OW_LOB_BUSH_V4'] = (D, 40, 50, .5, .16, .6)
BUSHES['OW_NATURE_BIG_TREE_02_380P'] = (['HD_MAPLE_BARK', 'HD_BROWN_TWIGS'], 260, 150, 1.6, 1., 1.)
# trees whose crowns were a few flat sheets: bark, twigs, height in cm; the rest follows from the height
CROWNS = {**{'ADDON_VALLEYPLANT_TREE_' + n: ('HD_MAPLE_BARK', 'HD_PINE_TWIGS', h) for n, h in (('01_L_357P', 1806), ('01_XL_357P', 2715), ('02_L_191P', 1169), ('02_XL_191P', 2423), ('03_L_344P', 1517), ('03_XL_344P', 2573), ('04_XL_304P', 1854))},
          'ADDON_PLANTS_TREE_01_353P': ('HD_JUNGLE_BARK', 'HD_MAPLE_TWIGS', 3449), 'ADDON_PLANTS_TREE_03_279P': ('HD_JUNGLE_BARK', 'HD_MAPLE_TWIGS', 6228), 'ADDON_CANYONPLANT_TREE_01_1010P': ('HD_CANYON_BARK', 'HD_CANYON_TWIGS', 1613),
          'ADDON_CANYONPLANT_BUSHES_05_168P': ('HD_CANYON_BARK', 'HD_CANYON_TWIGS', 700), 'ADDON_CANYONPLANT_BUSHES_04_240P': ('HD_CANYON_BARK', 'HD_CANYON_TWIGS', 700),
          **{'OW_LOB_TREE' + n: ('HD_LOB_BARK_%d' % b, 'HD_LOB_TWIGS_%d' % t, h) for n, b, t, h in (('_V2', 3, 2, 2233), ('_V3', 3, 1, 3152), ('_V4', 5, 2, 2992), ('_V5', 5, 1, 3305), ('_V6', 5, 3, 3875), ('_V8', 4, 2, 2214),
             ('_V9', 3, 1, 1444), ('_V10', 3, 3, 1812), ('GROUP_V1', 3, 1, 1474), ('GROUP_V2', 3, 1, 1266), ('GROUP_V3', 3, 2, 1697))}}
BUSHES.update({n: ([b, t], 160 if h > 1000 else 90, min(max((.062 if 'VALLEY' in n or n.endswith('TREE_V8') else .072 if h > 2000 else .084) * h, 68), 420) * (1.2 if 'GROUP' in n else 1), 1.6 * h / 2500, (.55 if 'VALLEY' in n else .72) if h < 2000 else .8 if 'VALLEY' in n else 1., min(max(h / 2500, .6), 1)) for n, (b, t, h) in CROWNS.items() if n + '.MRM' in mrm.catalog()})
F = ['HD_ROOT_BARK', 'HD_FERN_FRONDS']
FERNS = ['NW_NATURE_' + n for n in ('FARN_102P', 'FARN_SMALL_102P', 'FARN_BIG_01', 'FARNTEPPICH_306P', 'FARNTEPPICH_612P')]
ROCKS = (['NW_NATURE_STONE_' + n for n in ('BIGFLAT_01', 'BIGFLAT_02', 'BIGHIGH_01', 'BIGHIGH_02', 'MANYSTONES_01', 'CULT_ALTAR_01', 'CULT_PART_01', 'CULT_PART_02', 'CULT_PART_03',
                                           'CULT_SCENE_01', 'CULT_STAND_01', 'CULT_STAND_02', 'CULT_TOP_01', 'CULT_TOP_02')]
         + ['NW_NATURE_BAUM' + n for n in ('STAMM_01_30P', 'STAMM_166P', 'STUMPF_02_115P', 'STUMPF_02_154P', 'STUMPF_03_174P', 'STUMPF_115P', 'STUMPF_154P')]
         + ['ADDON_STONES_' + n for n in ('COUPLESTONES_01_230P', 'STONE_01_84P', 'STONE_02_BIG_124P', 'STONE_02_MED_124P', 'STONE_03_SMALL_92P', 'STONE_04_MED_114P')]
         + ['MIN_COB_STONE_V%d_10' % k for k in (1, 2, 3)] + ['MIN_MOB_STONE_V%d_20' % k for k in (1, 2, 3)] + ['MIN_LOB_' + n for n in ('COUPLESTONES', 'STONE_V1_30', 'STONE_V2_30', 'STONE_V3_30', 'STONE_V3_40', 'STONE_V3_50')]
         + ['OW_LOB_TREE_ROOT_V2'])                          # V1: sheets folded both ways, there is no outside
def able(kind, n):
    """what a generator makes of a model; a file that cannot be read: nothing, it stays as it is"""
    if n + '.MRM' not in mrm.catalog() and n not in bow.MODELS + weed.MODELS: return None
    try: return kind(mrm.Mesh(n))
    except Exception as e: print('%s stays as it is: %s' % (n, e), file=sys.stderr)
ITEMS = [n[:-4] for n in sorted(mrm.catalog()) if n.endswith('.MRM') and n.startswith(('ITRU_', 'ITSC_', 'ITWR_', 'FAKESCROLL')) and able(item.kind, n[:-4])]   # runes, scrolls, books
WOOD = [n for n in ('NW_HARBOUR_BARREL_01', 'NW_HARBOUR_BARRELGROUP_01', 'NW_HARBOUR_BARRELGROUP_02', 'OC_BARREL_V1', 'OC_BARRELS_REIHE', 'OC_BARRELS_STRUBBELIG', 'NW_HARBOUR_CRATE_01',
                    'NW_HARBOUR_CRATEPILE_01', 'AW_CRATE_01', 'AW_CRATEPILE_01') if able(wood.kind, n)]
LOGS = [logs.MODEL] if able(logs.kind, logs.MODEL) else []
STALLS = [n for n in stall.STALLS if able(stall.kind, n) is not None]
WEAPONS = [n[:-4] for n in sorted(mrm.catalog()) if n.endswith('.MRM') and n.startswith(('ITMW_', 'ITRW_')) and able(weapon.kind, n[:-4])]
BOWS = [n for n in bow.MODELS if able(bow.kind, n)]                                      # they bend: .MMB
WEEDS = [n for n in weed.MODELS if able(weed.kind, n)]                                    # as the bows
FENCES = [n for n in board.FENCES if able(board.kind, n)]
BOARDS = FENCES + [n for n in board.BOARDS + board.MIXED if able(board.kind, n)]
GRILLES = [n[:-4] for n in sorted(mrm.catalog()) if n.endswith('.MRM') and any(t.encode() in mrm.read(n) for t in grille.BARS) and able(grille.kind, n[:-4])]     # with a flat painted grille
FITTED = [n for n in fit.MODELS if n not in furniture.MODELS and able(fit.kind, n)]
BROKEN = [n for n in broken.MODELS if able(broken.kind, n)]
WINDOWS = [n for n in shade.INSIDE + shade.OUTSIDE if able(shade.kind, n)]           # that open and close
PAINTED = [n for n in paint.MODELS if paint.PICTURE[paint.base(n)] + '-C.TEX' in mrm.catalog()]      # only on the level's walls
POSED = [n + '#%d' % k for n in WINDOWS + [p for p in PAINTED if p not in paint.BARE] for k in range(1, shade.LAST + 1)]
CLOTHS = [n for n in cloth.MODELS if n not in WINDOWS and able(cloth.kind, n)]
WORN = [n for n in worn.MODELS if n not in WINDOWS + GRILLES and able(lambda m: m.parts, n)]                      # what they gain was looked at when the list was made: seconds each
GRASSES = [n for n in grass.MODELS if able(grass.kind, n)]
ROOTS = {n: [k] for n, k in roots.MODELS.items() if able(roots.kind, n)}
def legible(names):
    """without those whose file is there but cannot be read"""
    return [n for n in names if n + '.MRM' not in mrm.catalog() or able(lambda m: m.parts, n)]
BUSHES = {n: BUSHES[n] for n in legible(BUSHES)}
BARE = [n for n in bare.MODELS if able(bare.kind, n)]                                    # trees without leaves, old and dead ones
PLANTS = [n for n in plants.MODELS if n not in BUSHES and able(plants.kind, n)]
PLAIN = set(GRILLES + WINDOWS + PAINTED + POSED + ROCKS + ITEMS + WOOD + STALLS + LOGS + WEAPONS + BOWS + WEEDS + BOARDS + FITTED + CLOTHS + BROKEN + WORN + [n for n in ROOTS if 'TREE' not in n])                                  # in the game's own pictures, nothing on them that moves
FURNITURE = [n for n in furniture.MODELS if furniture.there(n) and (furniture.kind(mrm.Mesh(n)) if n in parts.MODELS else able(furniture.kind, n))]
WEBS = [n for n in web.MODELS if able(web.kind, n)]
KETTLES = [n for n in kettle.MODELS if (kettle.kind(mrm.Mesh(n)) if n in parts.MODELS else able(kettle.kind, n))]
_known = set(BARE) | set(WEBS) | set(FURNITURE) | set(KETTLES) | set(FIRS) | set(LEAFY) | set(BUSHES) | set(FERNS) | set(GRASSES) | set(ROOTS) | set(PLANTS) | PLAIN
ODDS = [n[:-4] for n in sorted(mrm.catalog()) if n.endswith('.MRM') and n[:-4] not in _known and not n.startswith(('INVISIBLE', 'ITMW_', 'ITRW_')) and able(odds.kind, n[:-4])]       # everything else
PARTS = [n for n in parts.MODELS if n not in KETTLES + FURNITURE]
PLAIN |= {n for n in ODDS if not odds.textures(n)} | set(PARTS + KETTLES + FURNITURE)
MODELS = GRILLES + FIRS + list(LEAFY) + list(BUSHES) + FERNS + ROCKS + ITEMS + WOOD + STALLS + LOGS + WEAPONS + BOWS + WEEDS + BOARDS + FITTED + CLOTHS + BROKEN + WORN + GRASSES + list(ROOTS) + PLANTS + ODDS + WINDOWS + PAINTED + POSED + PARTS + KETTLES + WEBS + FURNITURE + BARE
def textures_of(name): return bare.MODELS[name][5] if name in BARE else [web.TEX] if name in WEBS else furniture.textures(name) if name in FURNITURE else odds.textures(name) if name in ODDS else plants.MODELS[name][1] if name in PLANTS else ROOTS[name] if name in ROOTS else LEAFY[name][1] if name in LEAFY else BUSHES[name][0] if name in BUSHES else F if name in FERNS else ['HD_ROOT_BARK', grass.TEX] if name in GRASSES else [] if name in PLAIN else TEX
EFFECTS = [web.TEX, web.WHEEL]     # g2render draws them in place of flat effects, whatever models there are
TEXTURES = list(dict.fromkeys([t for n in MODELS for t in textures_of(n)] + EFFECTS))
# ours -> the game's picture whose mean colour it gets, how much brighter, how much more contrast
TINT = {'HD_MAPLE_TWIGS': ('TREE_04', 1.2, 1), 'HD_MAPLE_SUNNY_TWIGS': ('TREE_01', 1.2, 1), 'HD_BUSH_TWIGS': ('LEAVE_03', .87, 1.35),
        'HD_SMALLTREE_TWIGS': ('BRANCH_02', .95, 1.2), 'HD_FERN_FRONDS': ('FARN_01', 1.05, 1.1),
        'HD_DARK_TWIGS': ('BRANCH_07', 1.2, 1.2), 'HD_PINE_TWIGS': ('NW_SEQ_NATURE_PINE_03', 1.35, 1.2), 'HD_CANYON_TWIGS': ('NW_SEQ_NATURE_CANYONBUSH_02', 1.1, 1.1),
        'HD_LOB_TWIGS_1': ('MOWOTREETOP01', 1.15, 1.2), 'HD_LOB_TWIGS_2': ('MOWOTREETOP02', 1.15, 1.2), 'HD_LOB_TWIGS_3': ('MOWOTREETOP03', 1.15, 1.2), 'HD_BROWN_TWIGS': ('OW_NATURE_BIGTREE_01', 1.15, 1.25), 'HD_DRY_TWIGS': (bare.DRY, 1.5, 1.2)}
def game_name(n): return n if n.startswith(('OW_', 'NW_', 'MOWO')) else 'NW_NATURE_' + n
BARKS = {'HD_MAPLE_BARK': 'BARK_04', 'HD_THIN_BARK': 'BARK_01', 'HD_ROOT_BARK': 'BARK_02', 'HD_OLD_ROOT_BARK': 'BARK_02', 'HD_JUNGLE_BARK': 'NW_SEQ_NATURE_TREEBARK_01', 'HD_CANYON_BARK': 'NW_SEQ_NATURE_CANYONTREEBARK_01',
         'HD_LOB_BARK_3': 'MOWOBARK03', 'HD_LOB_BARK_4': 'MOWOBARK04', 'HD_LOB_BARK_5': 'MOWOBARK05'}                 # these keep the game's look
RENDERED = {'HD_DRY_TWIGS': 'HD_FIR_TWIGS', 'HD_MAPLE_SUNNY_TWIGS': 'HD_MAPLE_TWIGS', 'HD_SMALLTREE_TWIGS': 'HD_MAPLE_TWIGS', 'HD_DARK_TWIGS': 'HD_BUSH_TWIGS', 'HD_BROWN_TWIGS': 'HD_MAPLE_TWIGS', 'HD_PINE_TWIGS': 'HD_FIR_TWIGS', 'HD_CANYON_TWIGS': 'HD_BUSH_TWIGS', 'HD_LOB_TWIGS_1': 'HD_BUSH_TWIGS', 'HD_LOB_TWIGS_2': 'HD_BUSH_TWIGS', 'HD_LOB_TWIGS_3': 'HD_BUSH_TWIGS'}
CUTOUT = [t for t in TEXTURES if 'BARK' not in t and t not in (grass.TEX, web.TEX, web.WHEEL, *furniture.PICTURES, 'HD_SPIKES', 'HD_WHEAT', 'HD_RICE')]      # blades are cut out by their shape
PICTURES_OF = {'BIGTREE': ('BARK_04', 'TREE_01', 'TREE_04', 'BRANCH_01', 'BRANCH_04'), 'BUSH': ('BARK_01', 'LEAVE_01', 'LEAVE_03'),
               'SMALLTREE': ('BARK_01', 'BRANCH_02', 'BRANCH_03'), 'FARN': ('BARK_02', 'FARN_01')}
def pictures_of(name): return [t for t, _ in mrm.Mesh(name).parts if t + '-C.TEX' in mrm.catalog()] + [plants.LIKE[t] for t in textures_of(name) if t in plants.LIKE] + [game_name(TINT[t][0]) for t in textures_of(name) if t in TINT] + [game_name(BARKS[t]) for t in textures_of(name) if t in BARKS] if name in PLANTS + BARE or name in ('OW_LOB_BUSH_V4', 'NW_NATURE_BUSH_01', 'NW_NATURE_BUSH_25P', 'OW_NATURE_BIG_TREE_02_380P', *CROWNS) else [roots.TEX, *(game_name(BARKS[t]) for t in ROOTS[name])] if name in ROOTS else [t for t, _ in mrm.Mesh(name).parts if t + '-C.TEX' in mrm.catalog()] if name in BOARDS + FITTED + CLOTHS + BROKEN + WORN else ['NW_NATURE_GRASS_DECAL_01', grass.LIKE, 'NW_NATURE_BARK_02'] if name in GRASSES else weapon.pictures(mrm.Mesh(name)) if name in WEAPONS else [stall.STALLS[name][0]] if name in STALLS else ([logs.PICTURE] if name in LOGS else [mrm.Mesh(name).parts[0][0]] if name in ITEMS and item.kind(mrm.Mesh(name)) == item.RUNE else []) if name in PLAIN else ['NW_NATURE_' + p for k, v in PICTURES_OF.items() if k in name for p in v]
PICTURES = [game_name(n) for n in sorted({v[0] for v in TINT.values()} | set(BARKS.values()) | {'BRANCH_01', 'BRANCH_03', 'BRANCH_04', 'LEAVE_01'})]     # the game's, looked at by these scripts
def without(lacking):
    """models and textures, less those that need a file of the game this version of it does not have"""
    gone = [n for n in MODELS if (shade.split(n)[0] not in mrm.MADE and lacking(shade.split(n)[0] + '.MRM')) or any(lacking(p + '-C.TEX') for p in pictures_of(n))]
    models = [n for n in MODELS if n not in gone]
    need = {t for n in models for t in textures_of(n)} | set(EFFECTS)
    return models, [t for t in TEXTURES if t in need], gone
MODELS, TEXTURES, GONE = without(lambda f: f not in mrm.catalog())
MESH, TEXTURE, BIND, HINGE = 0x44483247, 0x54483247, 0x444E4942, 0x474E4948
VERSION = {MESH: 2, TEXTURE: 1}       # g2render/hd_pack.h

def name64(n): return n.encode('ascii').ljust(64, b'\0')
def packed(magic, pay): return struct.pack('<3I', magic, VERSION[magic], len(pay)) + pay + struct.pack('<I', zlib.crc32(pay))
def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + '.new', 'wb') as f: f.write(data)       # never half a file under the real name
    os.replace(path + '.new', path)

def mesh_file(mesh, versions, trees, tex=TEX):
    parts = sorted(mesh.parts, key=lambda p: 'BARK' in p[0])        # what it carries first
    orig = np.concatenate([a for _, a in parts]).astype('<f4')
    kind = LEAFY[mesh.name][0] if mesh.name in LEAFY else NEEDLES if mesh.name in FIRS else LEAVES
    p = name64(mesh.name) + struct.pack('<8I', mesh.vertices, mesh.indices, trees, kind, 0 if mesh.name in PLAIN else sum(len(a) for t, a in parts if 'BARK' not in t), len(orig), len(versions), len(tex)) + b''.join(map(name64, tex)) + orig.tobytes()
    for until, v, i, subs in versions:
        p += struct.pack('<f3I', until, len(v), len(i), len(subs)) + v.tobytes() + i.tobytes()
        looks = getattr(mesh, 'looks', None)
        p += b''.join(struct.pack('<4I2f', part if part >= rock.GAME else looks[part][0], 0 if part >= rock.GAME else looks[part][1], first, n, *((1, 0) if part >= rock.GAME else looks[part][2:])) for part, first, n in subs) if looks else b''.join(struct.pack('<4I2f', part if part >= rock.GAME else part % 2 + 1, 0 < part < rock.GAME, first, n, 1, 0) for part, first, n in subs) if mesh.name not in WEBS else b''.join(struct.pack('<4I2f', 1, web.BLEND, first, n, 1, 0) for _, first, n in subs)   # 1: with holes, fades near the camera
    if hasattr(mesh, 'binds'): p += struct.pack('<I', BIND) + b''.join(b.tobytes() for b in mesh.binds)      # it moves: what each corner follows
    if hasattr(mesh, 'hinges'): p += struct.pack('<I', HINGE) + b''.join(struct.pack('<I', len(h)) + b''.join(struct.pack('<3f2I', x, z, np.radians(a), first, n) for x, z, a, first, n in h) for h in mesh.hinges)      # its doors
    return packed(MESH, p)

def read_mesh_file(b):
    magic, version, size = struct.unpack_from('<3I', b)
    p = b[12:12 + size]
    assert (magic, version, len(b)) == (MESH, VERSION[MESH], size + 16) and struct.unpack_from('<I', b, 12 + size)[0] == zlib.crc32(p)
    name, (ov, oi, trees, kind, carried, tris, lods, nt) = p[:64].rstrip(b'\0').decode(), struct.unpack_from('<8I', p, 64)
    assert 0 <= carried <= tris
    q = 96
    tex = [p[q + 64 * k:q + 64 * k + 64].rstrip(b'\0').decode() for k in range(nt)]
    q += 64 * nt
    orig = np.frombuffer(p, '<f4', tris * 15, q)
    q += tris * 60
    out = []
    for _ in range(lods):
        until, v, i, s = struct.unpack_from('<f3I', p, q)
        q += 16
        out.append((until, np.frombuffer(p, '<f4', v * 8, q).reshape(-1, 8), np.frombuffer(p, '<u4', i, q + v * 32), [struct.unpack_from('<4I2f', p, q + v * 32 + i * 4 + 24 * k) for k in range(s)]))
        q += v * 32 + i * 4 + s * 24
    if q < size and struct.unpack_from('<I', p, q)[0] == HINGE:
        q += 4
        for _ in range(lods): q += 4 + 20 * struct.unpack_from('<I', p, q)[0]
        assert q == size
    if q < size: assert struct.unpack_from('<I', p, q)[0] == BIND and q + 4 + 48 * sum(len(v) for _, v, _, _ in out) == size
    return name, ov, oi, trees, tex, orig, out, kind, carried

def png(path):
    with open(path, 'rb') as f: b = f.read()
    i, z = 8, b''
    while i < len(b):
        n, t = struct.unpack('>I4s', b[i:i + 8])
        if t == b'IHDR': w, h, depth, kind = struct.unpack('>IIBB', b[i + 8:i + 18])
        if t == b'IDAT': z += b[i + 8:i + 8 + n]
        i += 12 + n
    ch = {2: 3, 6: 4}[kind]
    bpp = ch * depth // 8
    r = np.frombuffer(zlib.decompress(z), np.uint8).reshape(h, 1 + w * bpp)
    o = np.zeros((h, w * bpp), np.uint8)
    for y in range(h):
        f, l = r[y, 0], r[y, 1:].astype(int)
        u = o[y - 1].astype(int) if y else np.zeros(w * bpp, int)
        if f == 0: o[y] = l
        elif f == 2: o[y] = (l + u) & 255
        elif f == 1: o[y] = (np.cumsum(l.reshape(w, bpp), 0) & 255).ravel()
        else:
            c, l, u = [0] * (w * bpp), l.tolist(), u.tolist()
            for x in range(w * bpp):
                a, q = (c[x - bpp], u[x - bpp]) if x >= bpp else (0, 0)
                if f == 3: e = (a + u[x]) // 2
                else:
                    g = a + u[x] - q
                    pa, pb, pc = abs(g - a), abs(g - u[x]), abs(g - q)
                    e = a if pa <= pb and pa <= pc else u[x] if pb <= pc else q
                c[x] = (l[x] + e) & 255
            o[y] = c
    o = o.reshape(h, w, bpp)
    o = (o if depth == 8 else o[..., ::2]).astype(float)
    return o if ch == 4 else np.dstack([o, np.full((h, w), 255.0)])

CUT = 176                                                # the game draws no leaf texel below this alpha

def levels(a, cut):
    """mip levels; with holes: colour spread under them, and as much of the picture covered in every level"""
    out = []
    if cut:
        al = a[..., 3:] / 255
        c, w = a[..., :3] * al, al
        for _ in range(7):
            c2, w2 = c, w
            for ax in (0, 1):
                for s in (-1, 1): c2, w2 = c2 + np.roll(c, s, ax), w2 + np.roll(w, s, ax)
            c, w = np.where(w > .02, c, c2 / 5), np.where(w > .02, w, w2 / 5)
        mean = (a[..., :3] * al).sum((0, 1)) / al.sum()
        a[..., :3] = np.where(w > 1e-4, c / np.maximum(w, 1e-4), mean)
        want = (a[..., 3] >= 128).mean()
    while True:
        q = a.copy()
        if cut:
            t = np.sort(q[..., 3].ravel())[max(0, int((1 - want) * q[..., 3].size) - 1)]
            q[..., 3] = np.clip(q[..., 3] * ((CUT + .5) / max(t, 8)), 0, 255)
        out.append(np.clip(q + .5, 0, 255).astype(np.uint8)[..., [2, 1, 0, 3]].tobytes())
        if a.shape[0] == 1 or a.shape[1] == 1: return out
        a = (a[::2, ::2] + a[1::2, ::2] + a[::2, 1::2] + a[1::2, 1::2]) / 4

def texture_file(name, a, cut):
    h, w = a.shape[:2]
    l = levels(a, cut)
    if [len(x) for x in l] != [max(1, w >> k) * max(1, h >> k) * 4 for k in range(len(l))]: raise ValueError('%s: %d x %d does not halve evenly' % (name, w, h))
    b = b''.join(l)
    return packed(TEXTURE, struct.pack('<8I', 0, w, h, len(l), 0, len(b), 0, 0) + name64(name) + b)

TWIG_TINT = np.array([.82, .84, .50])                      # Gothic's warm green; compared in the game with its own firs

def picture(name, folder):
    if name == grass.TEX: return grass.picture()
    if name == web.TEX: return web.picture()
    if name == web.WHEEL: return web.wheels()
    if name in furniture.PICTURES: return furniture.PICTURES[name]()
    if name == 'HD_SPIKES': return grass.picture(plants.LIKE[name])
    if name == 'HD_WHEAT': return plants.wheat_picture()
    if name == 'HD_RICE': return plants.rice_picture()
    if name == 'HD_OLD_ROOT_BARK':                       # as bright as the painted roots
        a, b = mrm.texture(roots.TEX).astype(float), mrm.texture(game_name(BARKS[name])).astype(float); light = (b[..., :3] / 255).mean(2) ** 2.2
        b[..., :3] = np.clip(((a[a[..., 3] > 200][:, :3] / 255) ** 2.2).mean(0) * (light / light.mean())[..., None], 0, 1) ** (1 / 2.2) * 255; return b      # the bark's own colour turns orange by a fire
    if name in BARKS: return mrm.texture(game_name(BARKS[name])).astype(float)
    t = png(os.path.join(folder, RENDERED.get(name, name) + '.png')).astype(float)
    if name in TINT:
        for k in range(4): t[:, k * 512:k * 512 + 3, 3] = t[:, k * 512 + 509:k * 512 + 512, 3] = 0   # nothing of the next one
        game, bright, contrast = TINT[name]
        mean = lambda a: ((a[..., :3][a[..., 3] >= 128] / 255) ** 2.2).mean(0)
        flat = t[..., :3][t[..., 3] >= 128].mean(0)
        t[..., :3] = np.clip(flat + (t[..., :3] - flat) * contrast, 0, 255)
        t[..., :3] = np.clip(t[..., :3] * bright * (mean(mrm.texture(game_name(game))) / mean(t)) ** (1 / 2.2), 0, 255)   # single leaves let less light through than its flat pictures
    elif name in CUTOUT: t[..., :3] *= TWIG_TINT * (.88 if name == 'HD_FIR_TWIGS' else 1)     # a full crown as dark as the game's
    if name in ('HD_BUSH_TWIGS', 'HD_DARK_TWIGS'): t[:, 1024:, :3] *= .5            # leafy.build: for the inside
    return t

def finite(versions): return all(np.isfinite(v).all() for _, v, *_ in versions)

def one_or_none(name):
    """a model or picture of a mod that a generator cannot use: that one stays as it is, the rest is made"""
    try:
        r = one(name)
        if not finite(r[2]): return name, None, 'its game file holds invalid numbers', 0
        bad = bare.faults(*r[1:3], solid) if name in BARE else shades(*r[:3]) if name in WINDOWS + PAINTED + POSED else arms(*r[:3]) if name in WEAPONS else fences(*r[:3]) if name in BOARDS + CLOTHS + BROKEN + WORN else fittings(*r[:3]) if name in FITTED else turfs(*r[:3]) if name in GRASSES else rooted(*r[:3]) if name in ROOTS else grown(*r[:3]) if name in PLANTS else refined(*r[:3]) if name in ODDS else kettle.faults(*r[1:3]) if name in KETTLES else bow.faults(*r[1:3]) if name in BOWS else grille.faults(*r[1:3]) if name in GRILLES else []       # made from any shape, so looked at every time
        return r if not bad else (name, None, bad[0], 0)
    except Exception as e: return name, None, repr(e), 0

def spoiled():
    """files as a mod may bring them: the build has to end, and leave such a model alone"""
    bad = []; mesh, picture_ = mrm.Mesh, mrm.texture
    def after(change):
        def f(n):
            m = mesh(n); m.parts = [(t, a.copy()) for t, a in m.parts]; change(m); return m
        return f
    def flat(m): next(a for t, a in m.parts if t in grille.BARS)[0, 1, :3] = next(a for t, a in m.parts if t in grille.BARS)[0, 0, :3]
    def nan(m): m.parts[0][1][0, 0, 0] = np.nan; [a.__setitem__((0, 0, 0), np.nan) for _, a in m.parts]
    try:
        for n, change in (('OC_GATE_WELL', flat), ('OC_GATE_WELL', nan), ('OW_LOB_RICEPLANT_ONE', nan)):
            if n not in MODELS: continue
            mrm.Mesh = after(change); r = one_or_none(n)
            if change is nan and r[1] is not None: bad.append(n + ' with invalid numbers: made')
        mrm.Mesh = mesh; mrm.texture = lambda t: np.roll(picture_(t), picture_(t).shape[0] // 8, (0, 1)) if t in grille.BARS else picture_(t)
        if 'OC_LOB_GATE_SMALL' in GRILLES and one_or_none('OC_LOB_GATE_SMALL')[1] is not None: bad.append('a grille painted elsewhere: made all the same')
    finally: mrm.Mesh, mrm.texture = mesh, picture_
    return bad

def one(name):
    m = mrm.Mesh(name)
    if name in LEAFY: versions, trees = leafy.build(m, *LEAFY[name][3:])
    elif name in BUSHES: versions, trees = leafy.build(m, *BUSHES[name][1:])[0], 0      # 0: not looked for in the level
    elif name in FERNS: versions, trees = fern.build(m)
    elif name in ROCKS: versions, trees = rock.build(m)
    elif name in ITEMS: versions, trees = item.build(m)
    elif name in WOOD: versions, trees = wood.build(m)
    elif name in STALLS: versions, trees = stall.build(m)
    elif name in LOGS: versions, trees = logs.build(m)
    elif name in WEAPONS: versions, trees = weapon.build(m)
    elif name in BOWS: versions, trees = bow.build(m)
    elif name in WEEDS: versions, trees = weed.build(m)
    elif name in GRILLES: versions, trees = grille.build(m)
    elif name in BOARDS: versions, trees = board.build(m)
    elif name in FITTED: versions, trees = fit.build(m)
    elif shade.split(name)[0] in PAINTED: versions, trees = paint.build(m)
    elif name in WINDOWS + POSED: versions, trees = shade.build(m)
    elif name in CLOTHS: versions, trees = cloth.build(m)
    elif name in BROKEN: versions, trees = broken.build(m)
    elif name in WORN: versions, trees = worn.build(m)
    elif name in GRASSES: versions, trees = grass.build(m)
    elif name in ROOTS: versions, trees = roots.build(m)
    elif name in BARE: versions, trees = bare.build(m)
    elif name in ODDS: versions, trees = odds.build(m)
    elif name in PLANTS: versions, trees = plants.build(m)
    elif name in KETTLES: versions, trees = kettle.build(m)
    elif name in WEBS: versions, trees = web.build(m)
    elif name in FURNITURE: versions, trees = furniture.build(m)
    elif name in PARTS: versions, trees = part_best(m), 0
    else: versions, trees = fir.build(m)
    return name, m, versions, trees

def part_best(m):
    """the first way that comes out right"""
    for gain, build in ((worn.kind, worn.build), (lambda m: True, odds.build), (lambda m: True, worn.build)):
        try:
            if not gain(m): continue
            versions = build(m)[0]
        except Exception: continue                          # the next one may manage it
        if len(versions) > 1 and len(versions[0][2]) > m.indices and not part_faults(m.name, m, versions): return versions
    raise parts.Plain('nothing gained')
def part_faults(name, m, versions): return [x for x in fences(name, m, versions, .04) if not x.endswith(' triangles')] + refined(name, m, versions)      # which counts them itself

def loose(tri):
    """metres of edges with a triangle on one side only; tri: n x 3 x xyz"""
    p, w = np.unique(np.round(tri.reshape(-1, 3), 1), axis=0, return_inverse=True)
    w = w.reshape(-1, 3)
    w = w[(w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 0] != w[:, 2])]
    e, n = np.unique(np.sort(np.stack([w, np.roll(w, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
    e = e[n == 1]
    return np.linalg.norm(p[e[:, 0]] - p[e[:, 1]], axis=1).sum() / 100

def above(points, tris):
    """how far each point is above the highest of the triangles over or under it, within 30 cm; nan: none there"""
    a, b, c = tris[:, 0], tris[:, 1], tris[:, 2]
    det = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
    ok = abs(det) > 1e-3
    a, b, c, det = a[ok], b[ok], c[ok], det[ok]
    out = np.full(len(points), np.nan)
    for k, p in enumerate(points):
        u = ((b[:, 2] - c[:, 2]) * (p[0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (p[2] - c[:, 2])) / det
        w = ((c[:, 2] - a[:, 2]) * (p[0] - c[:, 0]) + (a[:, 0] - c[:, 0]) * (p[2] - c[:, 2])) / det
        y = (u * a[:, 1] + w * b[:, 1] + (1 - u - w) * c[:, 1])[(u >= 0) & (w >= 0) & (u + w <= 1)]
        y = p[1] - y[abs(p[1] - y) < 30]
        if len(y): out[k] = y[abs(y).argmin()]
    return out

def rocks(name, m, versions):
    """the game's shape, each part of it, rough outwards on its sides and hardly higher where someone can stand"""
    bad = []
    solid = np.concatenate([a[..., :3] for t, a in m.parts])
    out_ = np.concatenate(m.normals).sum(1)
    way = np.sign((np.cross(solid[:, 1] - solid[:, 0], solid[:, 2] - solid[:, 0]) * out_).sum())
    for k, (_, v, i, s) in enumerate(versions):
        p, tri = v[:, :3], i.reshape(-1, 3)
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        if sorted(x[0] - rock.GAME for x in s) != [j for j, (t, a) in enumerate(m.parts) if len(a)]: say('parts %s' % s); continue
        for part, first, n in s:
            was, now = m.parts[part - rock.GAME][1].reshape(-1, 5), v[i[first:first + n]]
            lo, hi = was[:, :3].min(0) - now[:, :3].min(0), now[:, :3].max(0) - was[:, :3].max(0)
            if min(lo.min(), hi.min()) < -2.5 or max(lo.max(), hi.max()) > 23 or hi[1] > 9: say('part %d: %s and %s cm outside' % (part - rock.GAME, lo.round(), hi.round()))
            if abs(was[:, 3:].min(0) - now[:, 6:].min(0)).max() > .01 or abs(was[:, 3:].max(0) - now[:, 6:].max(0)).max() > .01: say('part %d: the texture lies elsewhere' % (part - rock.GAME))
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals')
        if len(tri) > max(rock.VERSIONS[k][1], len(solid)) * 1.2: say('%d triangles' % len(tri))
        was, now = loose(solid), loose(p[tri])
        if now > was * 1.35 + 1: say('%.1f m of open edges, the original has %.1f' % (now, was))
        a = p[tri]
        f = np.cross(a[:, 1] - a[:, 0], a[:, 2] - a[:, 0]) * way
        big = np.linalg.norm(f, axis=1)
        turned = big[(f * v[tri, 3:6].mean(1)).sum(1) < 0].sum() / big.sum()
        if turned > .02: say('%.1f %% faces the other way' % (100 * turned))
        hard = np.concatenate([a[..., :3] for t, a in m.parts if not rock.grows(t)])
        mine = np.concatenate([np.full(n // 3, not rock.grows(m.parts[x - rock.GAME][0])) for x, _, n in s])
        g = np.cross(hard[:, 1] - hard[:, 0], hard[:, 2] - hard[:, 0]) * way
        up = hard[g[:, 1] > .7 * np.linalg.norm(g, axis=1) + 1e-6]        # the game's own faces people stand on
        at = np.random.default_rng(1).dirichlet((1, 1, 1), (max(1, 240 // max(1, len(up))), len(up)))
        high = -above((at[..., None] * up[None]).sum(2).reshape(-1, 3), a[mine & (f[:, 1] > .3 * big)])
        high = high[~np.isnan(high)]
        if len(high) > 20 and (np.percentile(high, 95) > 2.5 or np.percentile(high, 5) < -1.5): say('%.1f to %.1f cm higher where someone can stand' % tuple(np.percentile(high, [5, 95])))
        if k == 0:                                           # rough: no longer in the planes of the game's triangles
            side = np.flatnonzero(abs(f[:, 1]) < .3 * big)
            c = a[side[:: max(1, len(side) // 200)]].mean(1)
            fn = np.cross(solid[:, 1] - solid[:, 0], solid[:, 2] - solid[:, 0])
            fn /= np.linalg.norm(fn, axis=1)[:, None] + 1e-9
            off = abs(((c[:, None] - solid[None, :, 0]) * fn).sum(-1)).min(1)
            if len(c) > 20 and off.mean() < .15: say('smooth: %.2f cm' % off.mean())
    return bad

def rims(tri):
    """how many separate open rims; tri: n x 3 x xyz"""
    p, w = np.unique(tri.reshape(-1, 3).round(3), axis=0, return_inverse=True)
    w = w.reshape(-1, 3)
    w = w[(w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 0] != w[:, 2])]
    e, n = np.unique(np.sort(np.stack([w, np.roll(w, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)
    e = e[n == 1]
    if not len(e): return 0
    at = np.unique(e)
    return len(np.unique(rock.pieces(np.c_[e, e[:, 1]], len(p))[at]))

def items(name, m, versions):
    """the game's size, its picture the right way round on the right side, open only where it is made so"""
    bad, what = [], item.kind(m)
    was, way = m.parts[0][1], item.outward(m)[0]
    out = np.cross(was[:, 1, :3] - was[:, 0, :3], was[:, 2, :3] - was[:, 0, :3]) * way
    out /= np.linalg.norm(out, axis=1)[:, None]
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        a = v[i].reshape(-1, 3, 8)
        lo, hi = was[..., :3].reshape(-1, 3).min(0) - v[:, :3].min(0), v[:, :3].max(0) - was[..., :3].reshape(-1, 3).max(0)
        if min(lo.min(), hi.min()) < -{item.RUNE: 1.1, item.SCROLL: 1.4, item.BOOK: .2}[what] or max(lo.max(), hi.max()) > (3.5 if what == item.SCROLL else 1): say('%s and %s cm outside' % (lo.round(1), hi.round(1)))
        if len(i) // 3 > (17000, 2700, 700, 200)[k]: say('%d triangles' % (len(i) // 3))
        if s != [(rock.GAME, 0, len(i))]: say('parts %s' % s)
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals')
        f = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * way
        big = np.linalg.norm(f, axis=1)
        if big[(f * a[..., 3:6].sum(1)).sum(1) < 0].sum() > .01 * big.sum(): say('normals against the triangles')
        p, w = np.unique(v[:, :3].round(3), axis=0, return_inverse=True)
        t = w.reshape(-1)[i].reshape(-1, 3)
        body = rock.pieces(t, len(p))[t[:, 0]]
        if what != item.SCROLL:
            sizes = [(np.cross(p[t[body == b, 0]], p[t[body == b, 1]]) * p[t[body == b, 2]]).sum() * way / 6 for b in np.unique(body)]
            if len(sizes) != (1 if what == item.RUNE else 4) or min(sizes) < 100: say('bodies of %s cm3' % np.round(sizes))
        open_ = rims(p[t])
        if open_ != {item.RUNE: 0, item.SCROLL: 2, item.BOOK: 3}[what]: say('%d open rims' % open_)
        # the picture: at each of the game's triangles, what is nearest and faces the same way shows the same place of it
        n = f / (big[:, None] + 1e-9)
        c = a[..., :3].mean(1)
        for q, o in zip(was, out):
            if abs(o[1]) < .9: continue                      # the covers and written sides; a book's back is round now
            near = np.linalg.norm(c - q[:, :3].mean(0), axis=1) + 100 * ((n @ o) < .6)
            j = near.argmin()
            if near[j] > 8: say('nothing faces like the original at %s' % q[:, :3].mean(0).round()); continue
            x = np.linalg.lstsq((q[1:, :3] - q[0, :3]).T, c[j] - q[0, :3], rcond=None)[0]
            if abs(q[0, 3:] + x @ (q[1:, 3:] - q[0, 3:]) - a[j, :, 6:].mean(0)).max() > (.012, .012, .012, .04)[k]: say('another part of the picture at %s' % q[:, :3].mean(0).round())
        if what == item.SCROLL:                              # the upper side lies on top
            mid = v[abs(v[:, 2]) < 10]
            if mid[mid[:, 4] > .5, 1].mean() < mid[mid[:, 4] < -.5, 1].mean() + .1: say('inside out')
    return bad

def woods(name, m, versions):
    """barrels and boxes where the game has them, hardly larger, each with its picture in place and all its boards"""
    bad, what, n = [], wood.kind(m), len(wood.bits(m))
    was, nrm = np.concatenate([a for _, a in m.parts]), np.concatenate(m.normals).sum(1)
    of = np.concatenate([np.full(len(a), j) for j, (_, a) in enumerate(m.parts)])
    out = np.cross(was[:, 1, :3] - was[:, 0, :3], was[:, 2, :3] - was[:, 0, :3])
    way = np.sign((out * nrm).sum())
    out = leafy.unit(out * way)
    p0 = was[..., :3].reshape(-1, 3)
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        if [x[0] for x in s] != [rock.GAME + j for j in range(len(m.parts))]: say('parts %s' % s); continue
        a, part = v[i].reshape(-1, 3, 8), np.concatenate([np.full(c // 3, x - rock.GAME) for x, _, c in s])
        lo, hi = p0.min(0) - v[:, :3].min(0), v[:, :3].max(0) - p0.max(0)
        if min(lo.min(), hi.min()) < -.4 or max(lo.max(), hi.max()) > (4.5 if what == wood.BARREL else 1.8): say('%s and %s cm outside' % (lo.round(1), hi.round(1)))
        most = ((3400, 1150, 420, 64) if what == wood.BARREL else (420, 420, 260, 12))[k] * n
        if len(a) > most: say('%d triangles' % len(a))
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals')
        f = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * way
        big = np.linalg.norm(f, axis=1)
        if big[(f * a[..., 3:6].sum(1)).sum(1) < 0].sum() > .001 * big.sum(): say('normals against the triangles')
        open_ = rims(a[..., :3])
        want = (4 * n if k < 3 else 0) if what == wood.BARREL else sum(wood.box(was[g], out[g])[3].any(2).sum() < 6 for g in wood.bits(m))
        if open_ != want: say('%d open rims, not %d' % (open_, want))      # the undersides of a lid's battens; boxes that have none in the game
        # in front of each of the game's triangles: the same place of the picture, and nothing missing
        u, c = f / (big[:, None] + 1e-9), a[..., :3].mean(1)
        rng = np.random.default_rng(1)
        for q, o, j in zip(was, out, of):
            if np.linalg.norm(np.cross(q[1, :3] - q[0, :3], q[2, :3] - q[0, :3])) < 250: continue      # a corner broken off a crate: whole now
            w = rng.dirichlet((2, 2, 2), 3) * .9 + .1 / 3    # not at the very edge
            for x in w @ q[:, :3]:
                g = np.flatnonzero((part == j) & (u @ o > .15))
                e0, e1, d = a[g, 1, :3] - a[g, 0, :3], a[g, 2, :3] - a[g, 0, :3], x - a[g, 0, :3]     # a line along o through x
                h = np.cross(np.broadcast_to(o, e1.shape), e1); det = (e0 * h).sum(1)
                U = (d * h).sum(1) / det; Q = np.cross(d, e0); V = (Q @ o) / det; T = (e1 * Q).sum(1) / det
                hit = np.flatnonzero((U > -.01) & (V > -.01) & (U + V < 1.01) & (T > -1) & (T < 7))
                if not len(hit): say('nothing in front of the original at %s' % x.round()); break
                U, V, t = U[hit, None], V[hit, None], g[hit]   # all that lie there: in a pile also a neighbour
                here = a[t, 0, 6:] * (1 - U - V) + a[t, 1, 6:] * U + a[t, 2, 6:] * V
                y = np.linalg.lstsq((q[1:, :3] - q[0, :3]).T, x - q[0, :3], rcond=None)[0]
                if abs(here - q[0, 3:] - y @ (q[1:, 3:] - q[0, 3:])).max(1).min() > .05: say('another part of the picture at %s' % x.round()); break
    return bad

def on_top(name, m, versions, most, where):
    """the game's model unchanged, and what comes on top of it. most: per part and version the triangles more, their area in m2 and centre; where: say, version, part, corners -> looks at them"""
    bad = []
    was = [np.concatenate([a, n], 2) for (_, a), n in zip(m.parts, m.normals)]
    way = np.sign(sum((np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * a[..., 5:].sum(1)).sum() for a in was))
    for j, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, j, x))
        if [x[0] for x in s] != [rock.GAME + q for q in range(len(m.parts))]: say('parts %s' % s); continue
        for q, (_, first, count) in enumerate(s):
            a = v[i[first:first + count]].reshape(-1, 3, 8)
            if len(a) < len(was[q]) or abs(a[:len(was[q])][..., [0, 1, 2, 6, 7, 3, 4, 5]] - was[q]).max() > 1e-3: say("part %d is not the game's" % q); continue
            a, want = a[len(was[q]):], most[q][j]
            if len(a) != want[0]: say('%d triangles more in part %d, not %d' % (len(a), q, want[0])); continue
            if not len(a): continue
            f, n = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * way, a[..., 3:6]
            if abs(np.linalg.norm(n, axis=2) - 1).max() > 1e-3: say('normals')
            big = np.linalg.norm(f, axis=1)
            if big[(f * n.sum(1)).sum(1) < 0].sum() > .001 * big.sum(): say('normals against the triangles')
            c = (a[..., :3].mean(1) * big[:, None]).sum(0) / big.sum()
            if abs(big.sum() / 2e4 - want[1]) > .005 * want[1] or abs(c - want[2:]).max() > .04: say('part %d: %.3f m2 around %s, not %s' % (q, big.sum() / 2e4, c.round(2), want[1:]))
            where(say, j, q, a)
    return bad

HIGHEST = {'FOOD': 16.1, 'JUNK': 9.8, 'ALCH': 13, 'WEAP': 7.7}       # cm above the board
# what comes on top of the game's model, per part and version: triangles, m2, centre; to be measured again when a generator changes
MEASURES = {
    'NW_CITY_MARKETSTALL_FOOD_01': (((0,), (0,), (0,), (0,)),
        ((16080, 7.955, -1.46, -24.52, -3.03), (6074, 7.776, -1.52, -24.51, -2.84), (2322, 7.315, -1.59, -24.49, -2.43), (0,))),
    'NW_CITY_MARKETSTALL_JUNKSHOP_01': (((0,), (0,), (0,), (0,)),
        ((25501, 4.885, 10.17, -27.93, -6.87), (9006, 4.997, 7.91, -28.15, -7.04), (2980, 5.251, 3.03, -28.59, -7.24), (0,))),
    'NW_CITY_MARKETSTALL_ALCHEMY_01': (((0,), (0,), (0,), (0,)),
        ((25184, 5.676, -21.29, -29.21, -12.21), (8658, 5.700, -19.65, -29.36, -12.10), (2804, 5.789, -17.26, -29.34, -10.85), (0,))),
    'NW_CITY_MARKETSTALL_WEAPONS_01': (((0,), (0,), (0,), (0,)),
        ((5181, 2.248, 7.40, -34.04, -22.47), (2290, 2.276, 7.70, -34.18, -22.44), (1049, 2.322, 8.06, -34.62, -22.60), (0,))),
    'OC_FIREWOOD_V3': (((8280, 6.194, 7.77, 64.60, 1.87), (1656, 5.788, 7.69, 64.60, 1.88), (966, 5.280, 7.70, 64.67, 1.88), (0,)),
        ((5520, 3.196, 5.56, 68.27, 1.45), (3312, 3.749, 6.08, 67.78, 1.53), (1932, 3.660, 6.10, 67.80, 1.53), (0,))),
}
def stalls(name, m, versions):
    """the goods: where the picture shows them, on the board and as high as they are"""
    k, top = stall.kind(m), HIGHEST[name.split('_')[3][:4]]
    F, _ = stall.frame(m.parts[k][1])
    up = leafy.unit(m.normals[k].reshape(-1, 3).sum(0))
    u = m.parts[k][1][..., 3:].reshape(-1, 2)
    def where(say, j, q, a):
        if (a[..., 3:6] @ up < 0).any(): say('something looks down')
        h = (a[..., :3] - F[2]) @ up
        if not -.6 < h.min() < -.2 or abs(h.max() - top) > .5: say('%.1f to %.1f cm above the board' % (h.min(), h.max()))
        off = np.linalg.norm(a[..., :3] - h[..., None] * up - (a[..., 6:] * 512) @ F[:2] - F[2], axis=2)
        if off.max() > 6: say('up to %.1f cm beside its picture' % off.max())
        if (a[..., 6:] < u.min(0) - .006).any() or (a[..., 6:] > u.max(0) + .006).any(): say('outside the picture')
    return on_top(name, m, versions, MEASURES[name], where)

def stacks(name, m, versions):
    """the logs: 1 to 6 cm in front of the stack's two sides, the picture where it was"""
    k, b = logs.kind(m)
    g, out = logs.sides(m, k)
    a0 = m.parts[k][1]
    def where(say, j, q, a):
        c = a[..., :3].mean(1)
        for x in g:
            way = leafy.unit(out[x].sum(0))
            mine = a[(c - a0[..., :3].reshape(-1, 3).mean(0)) @ way > 0].reshape(-1, 8)
            on = logs.on(a0[x], mine[:, 6:].astype(float)) if q == k else None
            d = (mine[:, :3] - a0[x][..., :3].reshape(-1, 3).mean(0)) @ way
            if d.min() < -12 or d.max() > 15: say('%.1f to %.1f cm before the stack' % (d.min(), d.max()))
            if on is None: continue
            d = mine[:, :3] - on; h = d @ way
            if np.isnan(h).any() or h.min() < .5 or h.max() > 6.5 or h.max() < 4: say('%.1f to %.1f cm out' % (h.min(), h.max()))
            elif np.linalg.norm(d - h[:, None] * way, axis=1).max() > 1.5: say('beside its picture')
    return on_top(name, m, versions, MEASURES[name], where)

def nearest(points, tris, pic):
    """the nearest place on these triangles to each point: how far, and the picture there; of places equally near, those within 5 mm, all: n x k with nan. pic: per corner"""
    far, uv = [], []
    a, e0, e1 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
    d00, d01, d11 = (e0 * e0).sum(1), (e0 * e1).sum(1), (e1 * e1).sum(1)
    det = np.maximum(d00 * d11 - d01 * d01, 1e-9)
    for q in points:
        d = q - a; x, y = (d * e0).sum(1), (d * e1).sum(1)
        u, v = (d11 * x - d01 * y) / det, (d00 * y - d01 * x) / det
        t0, t1 = np.clip(x / np.maximum(d00, 1e-9), 0, 1), np.clip(y / np.maximum(d11, 1e-9), 0, 1)
        t2 = np.clip((y - x + d00 - d01) / np.maximum(d00 - 2 * d01 + d11, 1e-9), 0, 1)
        U = np.stack([u, t0, 0 * t1, 1 - t2]); V = np.stack([v, 0 * t0, t1, t2])
        r = np.linalg.norm(d - U[..., None] * e0 - V[..., None] * e1, axis=2)
        r[0][(u < 0) | (v < 0) | (u + v > 1)] = 1e9
        k = r.argmin(0); j = np.arange(len(a)); r, U, V = r[k, j], U[k, j], V[k, j]
        on = np.flatnonzero(r < r.min() + .5)
        far.append(r.min()); uv.append(pic[on, 0] * (1 - U[on] - V[on])[:, None] + pic[on, 1] * U[on, None] + pic[on, 2] * V[on, None])
    return np.array(far), uv

def holes(tri, way, n=1500):
    """looked at from everywhere: how often, in %, the first thing seen is a surface's inside"""
    rng = np.random.default_rng(3)
    a, e0, e1 = tri[:, 0], tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]
    f = np.cross(e0, e1) * way
    size = np.linalg.norm(f, axis=1) + 1e-9
    k = rng.choice(len(tri), n, p=size / size.sum())
    x, d, seen = (tri[k] * rng.dirichlet((1, 1, 1), n)[..., None]).sum(1), leafy.unit(rng.normal(size=(n, 3))), 0
    for p, r in zip(x + 1000 * d, -d):
        h = np.cross(r, e1); det = (e0 * h).sum(1); ok = abs(det) > 1e-7; det = np.where(ok, det, 1)
        q = p - a; g = np.cross(q, e0); u, v, t = (q * h).sum(1) / det, (g @ r) / det, (e1 * g).sum(1) / det
        t = np.where(ok & (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6), t, 1e9)
        first = t < t.min() + .02                             # an edge: one of its sides will do
        seen += t.min() < 1e8 and (f[first] @ r > 0).all()
    return 100 * seen / n

def pieces(part):
    """a part of the game's model: its connected pieces (corners in one place that show one place of the picture)"""
    _, i = np.unique(part[..., :5].reshape(-1, 5).round(3), axis=0, return_inverse=True); t = i.reshape(-1, 3)
    k = rock.pieces(t, i.max() + 1)[t[:, 0]]
    return [part[k == j] for j in np.unique(k)]

def lost(b, c):
    """a piece of the game's part b and all of ours, c: what is wrong with it, or None"""
    f = np.linalg.norm(np.cross(b[:, 1, :3] - b[:, 0, :3], b[:, 2, :3] - b[:, 0, :3]), axis=1)
    if f.sum() < 2: return None                              # less than a square centimetre
    g = np.cross(b[:, 1, :3] - b[:, 0, :3], b[:, 2, :3] - b[:, 0, :3]) / (f[:, None] + 1e-9)
    e = np.ptp(b[..., :3].reshape(-1, 3), axis=0); k = e.argmin()
    if len(b) <= 8 and (f.sum() / 2 / np.linalg.norm(e) < 2.6 and (g @ g[f.argmax()]).min() > .2 or e[k] < 2.6 and abs(g[:, k]).max() < .3): return None     # a narrow side: ground to an edge
    rng = np.random.default_rng(5); n = 40
    q = (b[rng.choice(len(b), n, p=f / f.sum())] * rng.dirichlet((1, 1, 1), n)[..., None]).sum(1)
    lo, hi = b[..., :3].reshape(-1, 3).min(0) - 1.2, b[..., :3].reshape(-1, 3).max(0) + 1.2
    c = c[((c[..., :3].min(1) < hi) & (c[..., :3].max(1) > lo)).all(1)]
    if not len(c): return 'is missing'
    far, uv = nearest(q[:, :3], c[..., :3], c[..., 6:])
    there = np.array([d < 1.2 and abs(x - y[3:5]).max(1).min() < .07 for d, x, y in zip(far, uv, q)])
    if there.mean() < .6: return 'is there to %.0f %% only' % (100 * there.mean())
    # as wide as it was: something near each of its ends; but for flat sides and strips along an outline, which are ground to an edge
    e, face = hi - lo - 2.4, (abs(g) * f[:, None]).sum(0) / f.sum()
    for k in range(3):
        for end in (-1, 1):
            at = q[:, k] * end > (hi[k] - 1.2 if end > 0 else -lo[k] - 1.2) - .15 * e[k]
            if e[k] > 1 and at.sum() > 3 and .15 < face[k] < .7 and np.median(far[at]) > max(.35, .22 * min(e[k], 7)): return 'ends %.1f cm short of its %.1f' % (np.median(far[at]), e[k])

def ends(tri, places):
    """the edges, as two points each, that only one triangle has; places: how many of the first numbers of a corner must be alike"""
    _, i = np.unique(tri[..., :places].reshape(-1, places).round(2), axis=0, return_inverse=True); t = i.reshape(-1, 3)
    ok = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2]); t, x = t[ok], tri[ok][..., :3]
    e = np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1); _, k, n = np.unique(e, axis=0, return_inverse=True, return_counts=True)
    return np.stack([x, np.roll(x, -1, 1)], 2).reshape(-1, 2, 3)[n[k.reshape(-1)] == 1]

def torn(own, was):
    """centimetres of open edge in the middle of a surface: away from where the game's pieces meet"""
    a, b = ends(own, 3), ends(was, 5)
    if not len(a): return 0.
    m, d = a.mean(1), np.full(len(a), 1e9)
    for p, q in b:
        x = q - p; d = np.minimum(d, np.linalg.norm(m - p - np.clip((m - p) @ x / max(x @ x, 1e-9), 0, 1)[:, None] * x, axis=1))
    return np.linalg.norm(a[:, 1] - a[:, 0], axis=1)[d > .6].sum()

def layered(part):
    """whether sheets lie on each other in the game's own: more than two triangles on several edges"""
    _, i = np.unique(part[..., :3].reshape(-1, 3).round(2), axis=0, return_inverse=True); t = i.reshape(-1, 3)
    n = np.unique(np.sort(np.stack([t, np.roll(t, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True)[1]
    return (n > 2).sum() >= 2

def doubled(tri, way, n=700):
    """how much of the surface, in %, has another one within .02 cm parallel to it: they would flicker"""
    rng = np.random.default_rng(4)
    a, e0, e1 = tri[:, 0], tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0]
    f = np.cross(e0, e1) * way; size = np.linalg.norm(f, axis=1) + 1e-9; f = f / size[:, None]
    k = rng.choice(len(tri), n, p=size / size.sum()); x = (tri[k] * (.6 * rng.dirichlet((1, 1, 1), n) + .4 / 3)[..., None]).sum(1); seen = 0
    for j, p in zip(k, x):
        h = np.cross(f[j], e1); det = (e0 * h).sum(1); ok = (abs(det) > 1e-7) & (f @ f[j] > .999); ok[j] = False; det = np.where(ok, det, 1)
        q = p - a; g = np.cross(q, e0); u, v, t = (q * h).sum(1) / det, (g @ f[j]) / det, (e1 * g).sum(1) / det
        seen += (ok & (u > 1e-3) & (v > 1e-3) & (u + v < .999) & (abs(t) < .02)).any()
    return 100 * seen / n

def arms(name, m, versions):
    """a weapon: as large as the game's, everywhere near its surface, each place with its part of the picture"""
    bad = []
    was = [np.concatenate([a, n], 2) for (_, a), n in zip(m.parts, m.normals)]
    all_ = np.concatenate(was)
    way = np.sign((np.cross(all_[:, 1, :3] - all_[:, 0, :3], all_[:, 2, :3] - all_[:, 0, :3]) * all_[..., 5:].sum(1)).sum())
    lo0, hi0 = all_[..., :3].reshape(-1, 3).min(0), all_[..., :3].reshape(-1, 3).max(0)
    rng = np.random.default_rng(1)
    had, twice = holes(all_[..., :3], way), doubled(all_[..., :3], way)
    own = [pieces(b) for b in was]
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        if [x[0] for x in s] != [rock.GAME + j for j in range(len(m.parts))]: say('parts %s' % s); continue
        a = v[i].reshape(-1, 3, 8)
        if len(a) > max(weapon.MOST[k], len(all_)): say('%d triangles' % len(a))
        if k == 0 and len(a) < 3 * len(all_) and len(a) < 3000: say('no finer than the game has it: %d triangles' % len(a))
        if k and len(a) > len(versions[k - 1][2]) // 3: say('finer than the one before')
        if not np.isfinite(v).all() or abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals'); continue
        f = np.cross(a[:, 1, :3] - a[:, 0, :3], a[:, 2, :3] - a[:, 0, :3]) * way
        big = np.linalg.norm(f, axis=1)
        if k < 3 and big[(f * a[..., 3:6].sum(1)).sum(1) < 0].sum() > .001 * big.sum(): say('normals against the triangles')
        out, in_ = max((lo0 - v[:, :3].min(0)).max(), (v[:, :3].max(0) - hi0).max()), max((v[:, :3].min(0) - lo0).max(), (hi0 - v[:, :3].max(0)).max())
        if out > 1.6 or in_ > 1: say('%.1f cm larger, %.1f cm smaller' % (out, in_))
        for (part, first, n), b in zip(s, was):
            c = v[i[first:first + n]].reshape(-1, 3, 8)
            if not len(b) or not n: say('part %d is empty' % (part - rock.GAME)); continue
            for b1 in own[part - rock.GAME] if k < 3 else []:
                x = lost(b1, c)
                if x: say('part %d: the piece at %s %s' % (part - rock.GAME, b1[..., :3].mean((0, 1)).round(), x))
            open_ = torn(c, b) if k < 3 and not layered(b) else 0
            if open_ > (14, 12, 22, 0)[k]: say('part %d: %.0f cm of open edges' % (part - rock.GAME, open_))
            def some(t, n):                                  # places on triangles, more on large ones
                size = np.linalg.norm(np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]), axis=1) + 1e-9
                j = rng.choice(len(t), n, p=size / size.sum()); w = rng.dirichlet((1, 1, 1), n)[..., None]
                return (t[j] * w).sum(1)
            mine, theirs = some(c, 250), some(b, 120)
            far, uv = nearest(mine[:, :3], b[..., :3], b[..., 3:5])
            if far.max() > 2.2 or np.mean(far > 1.4) > .03: say('part %d: up to %.1f cm off, %.0f %% more than 1.4' % (part - rock.GAME, far.max(), 100 * np.mean(far > 1.4)))
            off = np.array([abs(x - y[6:]).max(1).min() for x, y in zip(uv, mine)])
            if np.mean(off > .05) > (.05, .08, .08, .05)[k]: say('part %d: %.0f %% shows another part of the picture' % (part - rock.GAME, 100 * np.mean(off > .05)))
            far, _ = nearest(theirs[:, :3], c[..., :3], c[..., 6:])
            if far.max() > 2.4 or np.mean(far > 1.4) > .03: say('part %d: lacks what the game has, %.1f cm away' % (part - rock.GAME, far.max()))
        now = doubled(a[..., :3], way) if k < 3 else twice
        if now > twice + 1.5: say('%.1f %% of it lies on another surface, the original %.1f %%' % (now, twice))
        now = holes(a[..., :3], way) if k < 3 else had
        if now > had + (.7, 1, 1.5, 0)[k]: say('shows its inside in %.1f %% of looks, the original in %.1f %%' % (now, had))
    return bad

def buried(p, n, tris, reach=5.):
    """the share of these places from which, looking outwards, one meets these triangles within reach: they lie inside the model"""
    a, e0, e1 = tris[:, 0], tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]; hit = 0
    for q, d in zip(p, n):
        h = np.cross(d, e1); det = (e0 * h).sum(1); ok = np.abs(det) > 1e-9; r = 1 / np.where(ok, det, 1)
        s = q - a; u = (s * h).sum(1) * r; g = np.cross(s, e0); w = (g * d).sum(1) * r; t = (e1 * g).sum(1) * r
        hit += (ok & (u >= 0) & (w >= 0) & (u + w <= 1) & (t > .02) & (t < reach)).any()
    return hit / max(len(p), 1)

def fittings(name, m, versions):
    """furniture: all of the game's surface as it was, and on it low parts that face outwards and carry the picture from where they are"""
    bad = []
    was = [np.concatenate([a[..., :3], n, a[..., 3:]], 2).astype('<f4') for (_, a), n in zip(m.parts, m.normals)]
    all_ = np.concatenate(was).astype(float)
    way = np.sign((np.cross(all_[:, 1, :3] - all_[:, 0, :3], all_[:, 2, :3] - all_[:, 0, :3]) * all_[..., 3:6].sum(1)).sum())
    if any([q[0] for q in x[3]] != [rock.GAME + k for k in range(len(was))] for x in versions): bad.append(name + ': parts')
    if len(versions[0][2]) // 3 < len(all_) + 40: bad.append(name + ': nothing added')
    rng = np.random.default_rng(1)
    for k, (_, v, i, subs) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        owns, _ = fit.ground(m, k); base = np.concatenate(owns)[..., :3]
        more = len(i) // 3 - len(base)
        if more > (0 if k == 3 else max(fit.MOST[k], fit.LIBRARY if np.ptp(all_[..., :3], axis=(0, 1)).max() > 600 else 0)): say('%d triangles added' % more)
        if k and len(i) > len(versions[k - 1][2]): say('not simpler than the one before')
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals')
        for (part, first, n), old, own in zip(subs, was, owns):
            t = v[i[first:first + n]].reshape(-1, 3, 8)
            if len(t) < len(own) or abs(t[:len(own)] - own).max() > 1e-3: say("the game's own surface has changed"); continue
            if len(own) != len(old) and nearest(own.mean(1)[:, :3], old[..., :3].astype(float), old[..., 6:].astype(float))[0].max() > 5: say('rounded too much')
            t = t[len(own):].astype(float)
            if not len(t): continue
            if k < 2:
                n_ = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]) * way; big = np.linalg.norm(n_, axis=1); r_ = np.random.default_rng(2)
                q = r_.choice(len(t), 400, p=big / big.sum()); n_ = n_[q] / big[q, None]
                under = buried((t[q][..., :3] * r_.dirichlet((1, 1, 1), 400)[..., None]).sum(1), n_, base)
                if under > .1: say('%d %% of the parts are under the surface' % (under * 100))
            f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]) * way
            if ((f * t[..., 3:6].sum(1)).sum(1) < 0).any(): say('triangles the wrong way round')
            x = t[rng.choice(len(t), min(len(t), 500), replace=False)].mean(1); o = old.astype(float)
            far, uv = nearest(x[:, :3], o[..., :3], o[..., 6:])
            if far.max() > 7.5: say("%.1f cm from the game's" % far.max())
            off = np.array([np.linalg.norm(u - q, axis=1).min() if len(u) else 0 for u, q in zip(uv, x[:, 6:])])[far < 2]
            if len(off) and np.percentile(off, 95) > .03: say('picture moved by %.3f' % np.percentile(off, 95))
            up = way * np.cross(o[:, 1, :3] - o[:, 0, :3], o[:, 2, :3] - o[:, 0, :3])[:, 1] / np.maximum(np.linalg.norm(np.cross(o[:, 1, :3] - o[:, 0, :3], o[:, 2, :3] - o[:, 0, :3]), axis=1), 1e-9) > .9
            if up.any():
                side, _ = nearest(x[:, :3], o[~up][..., :3], o[~up][..., 6:]) if (~up).any() else (np.full(len(x), 99.), 0)     # what a door carries is no matter
                h = above(x[:, :3], o[up][..., :3]); h = h[np.isfinite(h) & (h < 3) & (side > far + .05)]
                if len(h) and h.max() > .75: say('things on it would sink %.1f cm in' % h.max())
    return bad

def fences(name, m, versions, near=None):
    """boards and beams: near the game's surface and all of it there, splinters up to 9 cm long, the picture in its place; between two boards one looks deeper in"""
    worn = name in FENCES
    if near is None and name in WORN: near = .04        # only their edges change: small things by little
    bad = []
    was = [np.concatenate([a, n], 2).astype(float) for (_, a), n in zip(m.parts, m.normals)]
    all_ = np.concatenate(was); way = np.sign((np.cross(all_[:, 1, :3] - all_[:, 0, :3], all_[:, 2, :3] - all_[:, 0, :3]) * all_[..., 5:].sum(1)).sum())
    near = near * np.linalg.norm(np.ptp(all_[..., :3].reshape(-1, 3), axis=0)) if near else 99
    rng = np.random.default_rng(1)
    def spread(t, n, rng=rng):
        """n places on these triangles, evenly"""
        f = np.linalg.norm(np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]), axis=1)
        w = rng.dirichlet((1, 1, 1), n)[..., None]
        return (t[rng.choice(len(t), n, p=f / f.sum())] * w).sum(1)
    to = np.cross(all_[:, 1, :3] - all_[:, 0, :3], all_[:, 2, :3] - all_[:, 0, :3]) * way; to /= np.maximum(np.linalg.norm(to, axis=1, keepdims=True), 1e-9)
    if not versions: bad.append(name + ': nothing was made')
    if any([q[0] for q in x[3]] != [rock.GAME + k for k in range(len(was))] for x in versions): bad.append(name + ': parts')
    for k, (_, v, i, subs) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        if len(i) // 3 > max((cloth.MOST + (0,))[k] if name in CLOTHS else board.most(k, all_[..., :3].reshape(-1, 3)) * board.LARGE.get(name, 1), len(all_)): say('%d triangles' % (len(i) // 3))
        if 0 < k < 3 and len(i) > len(versions[k - 1][2]): say('not simpler than the one before')
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals')
        now, had = loose(v[i, :3].reshape(-1, 3, 3).astype(float)), loose(all_[..., :3])
        if now > (had if worn else 2 * had) + .1: say('%.1f m of open edges, the original has %.1f' % (now, had))
        ours = v[i, :3].reshape(-1, 3, 3).astype(float); look = np.cross(ours[:, 1] - ours[:, 0], ours[:, 2] - ours[:, 0]) * way; look /= np.maximum(np.linalg.norm(look, axis=1, keepdims=True), 1e-9)
        for d in np.concatenate([np.eye(3), -np.eye(3)]):              # every side is there and faces the way it did
            side = all_[to @ d > .8]; mine = ours[look @ d > .3]
            if not len(side) or np.linalg.norm(np.cross(side[:, 1, :3] - side[:, 0, :3], side[:, 2, :3] - side[:, 0, :3]), axis=1).sum() < 200: continue
            far = nearest(spread(side, 150, np.random.default_rng(3))[:, :3], mine, np.zeros((len(mine), 3, 2)))[0] if len(mine) else np.array([99.])
            if (far > 14).mean() > .03: say('%d %% of the side facing %s is missing' % ((far > 14).mean() * 100, d.astype(int)))
        for (part, first, n), old in zip(subs, was):
            t = v[i[first:first + n]].reshape(-1, 3, 8).astype(float)
            f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]) * way; turned = (f * t[..., 3:6].sum(1)).sum(1) < 0
            if np.linalg.norm(f[turned], axis=1).sum() > .02 * np.linalg.norm(f, axis=1).sum(): say('triangles the wrong way round')
            x = spread(t, 500); far, uv = nearest(x[:, :3], old[..., :3], old[..., 3:5])
            if far.max() > min(near, 9 if worn else 14) or np.percentile(far, 90 if worn else 50) > 3: say('%.1f cm from the game\'s, a tenth above %.1f' % (far.max(), np.percentile(far, 90)))
            on = far < 1.5
            d = np.array([np.linalg.norm(u - q, axis=1).min() for u, q in zip(uv, x[:, 6:])])[on]
            d = np.percentile(d, 90 if worn else 60) if len(d) else 0
            if d > .12: say('picture moved by %.2f' % d)
            if name in BROKEN: t = v[i].reshape(-1, 3, 8).astype(float)      # the broken ends go on in the wall's own picture
            far, _ = nearest(spread(old, 500)[:, :3], t[..., :3], t[..., 6:])
            if far.max() > min(near, 7 if worn else 9): say('a place of the game\'s is %.1f cm away' % far.max())
    return bad

def turfs(name, m, versions):
    """grass: as high and as wide as what is painted on the cards, rooted at their foot, every version alike, each blade in one of the pictures beside each other"""
    bad = []; p, low = grass.solid(m); size = np.ptp(p, axis=0)
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        t = v[i, :3].reshape(-1, 3, 3).astype(float); r = np.random.default_rng(4); w = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1)
        c = (t[r.choice(len(t), 4000, p=w / w.sum())] * r.dirichlet((1, 1, 1), 4000)[..., None]).sum(1)      # evenly over the blades, as on the cards
        for a, what in enumerate(('width', 'height', 'depth')):
            for f in (3, 97):
                d = np.percentile(c[:, a], f) - np.percentile(p[:, a], f)
                if abs(d) > max((.2 if a == 1 else .11) * size[a], 16) and not (a == 1 and f == 3): say('%s off by %d of %d cm' % (what, d, size[a]))
        if not -12 < v[:, 1].min() - low < 12: say('its foot is %d cm above the cards\'' % (v[:, 1].min() - low))
        if v[:, 1].max() > p[:, 1].max() + 25: say('a blade stands out by %d cm' % (v[:, 1].max() - p[:, 1].max()))
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals')
        u = v[i, 6].reshape(-1, 3) * grass.KINDS
        if (np.floor(u.min(1)) != np.floor(u.max(1))).any(): say('a blade in two pictures')
        if len(i) // 3 > (6000, 3200, 1300, 320)[k]: say('%d triangles' % (len(i) // 3))
    return bad

def rooted(name, m, versions):
    """roots: something where they are painted, and nothing where they are not"""
    bad = []; cards = [c for t, c in grass.cards(m) if t == roots.TEX]; painted, size = roots.painted(m)
    for k, (_, v, i, s) in enumerate(versions[:-1]):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        mine = v[i[sum(n for p, _, n in s if p == 0):], :3].reshape(-1, 3, 3).astype(float) if s[0][0] == 0 else v[i, :3].reshape(-1, 3, 3).astype(float); w = np.linalg.norm(np.cross(mine[:, 1] - mine[:, 0], mine[:, 2] - mine[:, 0]), axis=1); r = np.random.default_rng(3)
        ours = (mine[r.choice(len(mine), 5000, p=w / w.sum())] * r.dirichlet((1, 1, 1), 5000)[..., None]).sum(1)
        near = lambda a, b: np.array([np.sqrt(((b - q) ** 2).sum(1).min()) for q in a[:1200]]) / size
        there, extra = near(painted, ours), near(ours, painted)
        if (there > .09).mean() > (.03, .05, .12)[k]: say('%d %% of the painted roots are missing' % (100 * (there > .09).mean()))
        if (extra > .09).mean() > .03: say('%d %% stand where none is painted' % (100 * (extra > .09).mean()))
        t = v[i].reshape(-1, 3, 8).astype(float); f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3])
        if np.linalg.norm(f[(f * t[..., 3:6].sum(1)).sum(1) < 0], axis=1).sum() > .02 * np.linalg.norm(f, axis=1).sum(): say('triangles the wrong way round')      # as fir.tube makes them
        if len(i) // 3 > (60000, 26000, 15000)[k]: say('%d triangles' % (len(i) // 3))
        if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3 or not np.isfinite(v).all(): say('normals')
    _, v, i, s = versions[-1]
    if [n for *_, n in s] != [3 * len(a) for _, a in m.parts] or abs(np.sort(v[i, :3], 0) - np.sort(np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]), 0)).max() > 1e-2: bad.append(name + ": the last version is not the game's")
    return bad

def grown(name, m, versions):
    """plants: where the original has something there is something, nothing far from it, and the same size at every distance"""
    bad = []; own = plants.MODELS[name][0] is not plants.curved; rng = np.random.default_rng(3); size = np.ptp(np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]), axis=0).max()
    was = np.concatenate([leafy.leaf_points([(t, a)], 3000, rng) for t, a in m.parts if len(a) and (t + '-C.TEX' in mrm.catalog())])
    keep = plants.shown(m); g = worn.whole(m)[np.concatenate([k + s for k, s in zip(keep, np.cumsum([0] + [len(a) for _, a in m.parts]))])]; solid = np.array([not plants.holed(t) for t, _ in m.parts]); of = g[:, 0, 8].astype(int); first = None
    def cross(t): return np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3])
    def side(t): f = cross(t); a = np.linalg.norm(f, axis=1); return a[(f * t[..., 3:6].sum(1)).sum(1) > 0].sum() / max(a.sum(), 1e-9)
    was = was[rng.permutation(len(was))[:4000]]; near = lambda a, b: np.array([np.sqrt(((b - q) ** 2).sum(1).min()) for q in a[:700]])
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        if not np.isfinite(v).all() or abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: say('normals'); continue
        t = v[i, :3].reshape(-1, 3, 3).astype(float); w = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1); now = (t[rng.choice(len(t), 5000, p=w / w.sum())] * rng.dirichlet((1, 1, 1), 5000)[..., None]).sum(1)
        most = max(.05 * size, 3) if not own else max(.07 * size, 16); there, extra = near(was, now), near(now, was if own else np.concatenate([was, np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts])]))
        if (there > most).mean() > (.04 if k < 2 else .1): say('%d %% of it is missing' % (100 * (there > most).mean()))
        if own and (extra > most * 1.3).mean() > .06: say('%d %% stands where nothing was' % (100 * (extra > most * 1.3).mean()))
        if len(i) // 3 > (17000, 9500, 3000, 1200)[k]: say('%d triangles' % (len(i) // 3))
        x = v[i].reshape(-1, 3, 8).astype(float); part = np.concatenate([np.full(n // 3, p) for p, _, n in s])
        box = np.r_[v[i, :3].min(0), v[i, :3].max(0)] if not own else np.r_[np.percentile(now, 2, 0), np.percentile(now, 98, 0)]; first = box if first is None else first
        if abs(box - first).max() > (.03, .05)[own] * size: say('another size than near by')
        if own and (part == 1).any() and (x[part == 1][..., 6:].min() < -.001 or x[part == 1][..., 6:].max() > 1.001 or np.ptp(x[part == 1][..., 6:].reshape(-1, 2), axis=0).min() < .4): say('not in the picture')
        if not own:
            o = g[..., :3].reshape(-1, 3); area = np.linalg.norm(cross(x), axis=1).sum() / np.linalg.norm(cross(g), axis=1).sum(); on, there = solid[(part - rock.GAME).astype(int)], solid[of]
            if max((box[:3] - o.min(0)).max(), (o.max(0) - box[3:]).max()) > .02 * size: say('smaller')
            if not .85 < area < 1.4: say('%d %% of the surface' % (100 * area))
            if there.any() and abs(side(x[on]) - side(g[there])) > .1: say('sides turned round')
            if there.any() and worn.loose(x[on]) > 1.12 * worn.loose(g[there]) + .3 + size / 1e3: say('open gaps')
            if (~there).any() and (x[~on][..., 4] < -.05).mean() > .05: say('leaves lit from below')
            if (~there).any() and worn.loose(x[~on]) > 1.35 * worn.loose(g[~there]) + .3: say('leaves come apart')
            if any(abs(f(x[part == rock.GAME + k][..., 6:], axis=(0, 1)) - f(g[of == k][..., 6:8], axis=(0, 1))).max() > .01 for k in range(len(m.parts)) for f in (np.min, np.max)): say('another place in the picture')
            lo, hi = [f(np.concatenate([a[..., :3].reshape(-1, 3) for _, a in m.parts]), axis=0) for f in (np.min, np.max)]
            if max((lo - v[:, :3].min(0)).max(), (v[:, :3].max(0) - hi).max()) > .06 * size + 1: say('it bulges out')
            if [p - rock.GAME for p, *_ in s] != list(range(len(m.parts))): say('parts')
    return bad

def shades(name, m, versions):
    """a window in one of its positions: the triangles of the open one, the frame where it is, shutters and curtains over the panes when closed"""
    base, k = shade.split(name); bad = []; own = base in PAINTED; first = (paint if own else shade).build(mrm.Mesh(base))[0]; pane = m.parts[1][1][..., :3].reshape(-1, 3) if own else np.concatenate([a[..., :3].reshape(-1, 3) for t, a in m.parts if 'WINDOWSTONE' in t]); lo, hi = pane.min(0), pane.max(0)
    for l, ((_, v, i, s), (_, v0, i0, s0)) in enumerate(zip(versions, first)):
        def say(x): bad.append('%s version %d: %s' % (name, l, x))
        if len(v) != len(v0) or (i != i0).any() or s != s0: say('other triangles than when open'); continue
        n = np.linalg.norm(v[:, 3:6], axis=1); t = v[i].reshape(-1, 3, 8).astype(float); f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); a = np.linalg.norm(f, axis=1); g = worn.whole(m) if not own else None; w = np.cross(g[:, 1, :3] - g[:, 0, :3], g[:, 2, :3] - g[:, 0, :3]) if not own else None; way = own or (w * g[..., 3:6].sum(1)).sum() > 0
        if not np.isfinite(v).all() or abs(n - 1).max() > .02: say('normals')
        on = slice(0, s[0][2] // 3) if own else slice(None)       # not the glass, which has both
        if a[on][((f * t[..., 3:6].sum(1)).sum(1) > 0)[on] != way].sum() > .03 * a[on].sum(): say('sides turned round')
        if own and abs(((f * t[..., 3:6].sum(1)).sum(1))[s[0][2] // 3:].sum()) > 1: say('glass on one side only')
        if len(i) // 3 > (13000, 5000, 2000, 1200)[l]: say('%d triangles' % (len(i) // 3))
        x = np.linspace(lo[0] + 3, hi[0] - 3, 14); y = np.linspace(lo[1] + 3, hi[1] - 3, 14); q = np.array([(a_, b_) for a_ in x for b_ in y]); front = t[t[..., 2].max(1) < lo[2] - 4]      # what hangs before the panes
        A, B, C = front[:, 0, :2], front[:, 1, :2], front[:, 2, :2]; det = (B[:, 0] - A[:, 0]) * (C[:, 1] - A[:, 1]) - (C[:, 0] - A[:, 0]) * (B[:, 1] - A[:, 1]); ok = abs(det) > 1e-6; A, B, C, det = A[ok], B[ok], C[ok], det[ok]
        u = ((q[:, None, 0] - A[:, 0]) * (C[:, 1] - A[:, 1]) - (C[:, 0] - A[:, 0]) * (q[:, None, 1] - A[:, 1])) / det; z = ((B[:, 0] - A[:, 0]) * (q[:, None, 1] - A[:, 1]) - (q[:, None, 0] - A[:, 0]) * (B[:, 1] - A[:, 1])) / det; share = ((u >= 0) & (z >= 0) & (u + z <= 1)).any(1).mean()
        if k == shade.LAST and share < .95: say('closed, it covers %d %% of the panes' % (100 * share))
        if k == 0 and share > .6: say('open, it covers %d %% of the panes' % (100 * share))
    return bad

def refined(name, m, versions):
    """the rest: the same thing at every distance, without gaps, in the same places of the pictures"""
    bad = []; g = worn.whole(m); o = g[..., :3].reshape(-1, 3); size = np.ptp(o, axis=0).max(); own = rope.known(m) or name in odds.OWN and odds.OWN[name][0] in (odds.twigs, odds.carpet, odds.round_carpet, odds.straw)
    def cross(t): return np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3])
    def side(t): f = cross(t); a = np.linalg.norm(f, axis=1); return a[(f * t[..., 3:6].sum(1)).sum(1) > 0].sum() / max(a.sum(), 1e-9)
    rim, way, whole = worn.loose(g), side(g), np.linalg.norm(cross(g), axis=1).sum()
    for k, (_, v, i, s) in enumerate(versions):
        def say(x): bad.append('%s version %d: %s' % (name, k, x))
        x = v[i].reshape(-1, 3, 8).astype(float); w = np.linalg.norm(cross(x), axis=1)
        if not np.isfinite(v).all() or k < len(versions) - 1 and abs(np.linalg.norm(x[w > 1e-6][..., 3:6], axis=2) - 1).max() > 1e-3: say('normals'); continue
        far = max((o.min(0) - x[..., :3].min((0, 1))).max(), (x[..., :3].max((0, 1)) - o.max(0)).max()); near = max((x[..., :3].min((0, 1)) - o.min(0)).max(), (o.max(0) - x[..., :3].max((0, 1))).max())
        if far > .05 * size + (4 if not own else 18): say('it bulges out')
        if near > (.3 if name in odds.OWN and odds.OWN[name][0] is odds.twigs else .15 if own else .02) * size + .1: say('smaller')
        if len(i) // 3 > ((30000, 12000, 5000, 1200) if own else (14000, 5000, 5000, 5000))[min(k, 3)]: say('%d triangles' % (len(i) // 3))
        if (name not in odds.OWN or odds.OWN[name][0] is not odds.twigs) and abs(side(x) - way) > (.04 if not own else .2): say('sides turned round')
        if own and name in odds.OWN and odds.OWN[name][0] is not odds.twigs and any(abs(f(x[..., 6:], axis=(0, 1)) - f(g[..., 6:8], axis=(0, 1))).max() > .06 for f in (np.min, np.max)): say('another place in the picture')
        if own: continue
        if not .8 < w.sum() / whole < 1.7: say('%d %% of the surface' % (100 * w.sum() / whole))
        if worn.loose(x) > 1.15 * rim + .3 + size / 1e3: say('open gaps')
        part = np.concatenate([np.full(n // 3, p) for p, _, n in s])
        if any(abs(f(x[part == rock.GAME + q][..., 6:], axis=(0, 1)) - f(g[g[:, 0, 8] == q][..., 6:8], axis=(0, 1))).max() > .01 for q in range(len(m.parts)) if m.parts[q][0] for f in (np.min, np.max)): say('another place in the picture')
    return bad

THIN = 'build/hd_textures' if os.path.isdir('build/hd_textures') else os.path.join(HERE, '..', '..', 'build', 'hd_textures')
_solid = {}
def solid(t):
    if t not in _solid: _solid[t] = (picture(t, THIN) if t.startswith('HD_') else mrm.texture(t))[..., 3].astype(np.float32)
    return _solid[t]
def fullness(name, m, versions):
    """a tree with detail is at least about as full as the game's, near and far"""
    bad = []
    for k, (all_, crown) in enumerate(cover.full(m, versions, solid, lambda p: m.parts[p - rock.GAME][0] if p >= rock.GAME else textures_of(name)[p % 2])):
        if name in FIRS and all_ > 1.3: bad.append('%s version %d: covers %d %% of its own does' % (name, k, all_ * 100))
        if all_ < .9 or crown < .75: bad.append('%s version %d: thinner than the game\'s: covers %d %% as much, %d %% of its crown' % (name, k, all_ * 100, crown * 100))
    return bad

def outline(name, m, versions):
    """how far each version's height and width are from the original's, and triangle counts within their limits"""
    p = np.concatenate([a[..., :3].reshape(-1, 3) for t, a in m.parts if 'NEEDLE_02' not in t])
    bad = []
    if name in ROCKS: return rocks(name, m, versions)
    if name in ODDS: return refined(name, m, versions)
    if name in KETTLES: return kettle.faults(m, versions)
    if name in WEBS: return web.faults(m, versions)
    if name in FURNITURE: return furniture.faults(m, versions)
    if name in GRILLES: return grille.faults(m, versions)
    if name in PARTS: return part_faults(name, m, versions)
    if name in WINDOWS + PAINTED + POSED: return shades(name, m, versions)
    if name in ITEMS: return items(name, m, versions)
    if name in WOOD: return woods(name, m, versions)
    if name in STALLS: return stalls(name, m, versions)
    if name in LOGS: return stacks(name, m, versions)
    if name in WEAPONS: return arms(name, m, versions)
    if name in BOWS: return bow.faults(m, versions)
    if name in WEEDS: return weed.faults(m, versions)
    if name in BOARDS + CLOTHS + BROKEN + WORN: return fences(name, m, versions)
    if name in FITTED: return fittings(name, m, versions)
    if name in GRASSES: return turfs(name, m, versions)
    if name in BARE: return bare.faults(m, versions, solid)
    if name in ROOTS: return rooted(name, m, versions)
    if name in PLANTS: return grown(name, m, versions)
    if name in LEAFY:
        lowest = leafy.shown(m)[:, 1].min()
        for k, (_, v, i, s) in enumerate(versions):
            for c, what in enumerate(('width', 'height', 'depth')):
                lo, hi = leafy.shown(m)[:, c].min(), leafy.shown(m)[:, c].max()
                d = max(hi - np.percentile(v[:, c], 99.9), np.percentile(v[:, c], 99.9) - hi) if c == 1 else max(lo - v[:, c].min(), v[:, c].max() - hi)
                if abs(d) > .08 * (hi - lo): bad.append('%s version %d: %s off by %d cm' % (name, k, what, d))
            low = v[i[s[-1][1]:], 1].min()
            if low < lowest - 40: bad.append('%s version %d: twigs hang %d cm below the crown' % (name, k, lowest - low))
            if len(i) // 3 > leafy.VERSIONS[k][1]: bad.append('%s version %d: %d triangles' % (name, k, len(i) // 3))
        return bad
    if name not in FIRS:                                    # low ones: as wide and high to a sixth, and nothing far outside; much of the original is below the ground
        for k, (_, v, i, s) in enumerate(versions):
            for c, what in enumerate(('width', 'height', 'depth')):
                for a, b in ((p[:, c].max(), v[:, c].max()), (-p[:, c].min(), -v[:, c].min())):
                    d, size = b - a, np.ptp(p[:, c])
                    if c == 1 and b == -v[:, 1].min(): continue
                    if abs(d) > max(.17 * size, 20): bad.append('%s version %d: %s off by %d of %d cm' % (name, k, what, d, size))
            floor = min([leafy.shown(m)[:, 1].min()] + [a[..., 1].min() for t, a in m.parts if 'BARK' in t])
            if not -40 < v[:, 1].min() - floor < 25: bad.append('%s version %d: its lowest point is %d cm above the original\'s' % (name, k, v[:, 1].min() - floor))
            for c in range(3):                               # nothing to see when one version takes over from another
                for f in (np.min, np.max):
                    d = f(v[:, c]) - f(versions[0][1][:, c])
                    if abs(d) > max(.12 * np.ptp(p[:, c]), 20): bad.append('%s version %d: %d cm from the nearest version' % (name, k, d))
            if abs(np.linalg.norm(v[:, 3:6], axis=1) - 1).max() > 1e-3: bad.append('%s version %d: normals' % (name, k))
            _, first, n = s[-1]
            u = v[i[first:first + n], 6].reshape(-1, 3) * 4
            if (np.floor(u.min(1) + 1e-3) != np.floor(u.max(1) - 1e-3)).any(): bad.append('%s version %d: a leaf in two pictures' % (name, k))
            most = leafy.VERSIONS[k][1] * BUSHES[name][4] if name in BUSHES else (6000, 3500, 1800, 1200)[k]
            if len(i) // 3 > most: bad.append('%s version %d: %d triangles' % (name, k, len(i) // 3))
        return bad
    grove = 'TANNEN' in name
    for k, (_, v, i, _) in enumerate(versions):
        h = v[:, 1].max() / p[:, 1].max() - 1
        w = (np.ptp(v[:, 0]) + np.ptp(v[:, 2])) / (np.ptp(p[:, 0]) + np.ptp(p[:, 2])) - 1
        if abs(h) > .06 or not -.2 < w < .28: bad.append('%s version %d: height %+.0f %%, width %+.0f %%' % (name, k, h * 100, w * 100))
        low = np.concatenate([a[..., 1].ravel() for t, a in m.parts if 'NEEDLE_03' in t]).min()
        if v[i[len(i) - versions[k][3][-1][2]:], 1].min() < low - 35: bad.append('%s version %d: twigs hang %d cm below the crown' % (name, k, low - v[i[len(i) - versions[k][3][-1][2]:], 1].min()))
        y = v[np.unique(i[len(i) - versions[k][3][-1][2]:]), 1] - low
        flat = np.histogram(y[y < 80], np.arange(-40, 81, 8))[0]     # a crown cut off at one height
        if k < 3 and not grove and flat.max() > .3 * flat.sum(): bad.append('%s version %d: flat underside, %d %% of the lowest corners at one height' % (name, k, 100 * flat.max() / flat.sum()))
        if len(i) // 3 > fir.VERSIONS[k][2 if grove else 1]: bad.append('%s version %d: %d triangles' % (name, k, len(i) // 3))
    return bad

def checked(name):
    try: r = one(name)
    except parts.Plain: return name, None, None, None, []
    try: return (*r, outline(*r[:3]) + (fullness(*r[:3]) if name in FIRS or name in LEAFY or name in BUSHES else []))
    except Exception as e: return (*r, ['%s: cannot be checked: %r' % (name, e)])

def covered(t, q, on, far=4):
    """how much of the triangles t[on] lies under others within far cm, along their normals q"""
    rest = t[~on]; a, b, c = rest[:, 0], rest[:, 1] - rest[:, 0], rest[:, 2] - rest[:, 0]; hit = []
    for p, d in zip(t[on].mean(1), q[on] / np.maximum(np.linalg.norm(q[on], axis=1), 1e-9)[:, None]):
        h = np.cross(d, c); det = (b * h).sum(1); det = np.where(abs(det) < 1e-9, 1e12, det); r = p - a; u = (r * h).sum(1) / det; g = np.cross(r, b); w = g @ d / det; z = (c * g).sum(1) / det; hit.append(bool(((u >= 0) & (w >= 0) & (u + w <= 1) & (z > 1e-4) & (z < far)).any()))
    return float(np.mean(hit))

def plant_faults():
    """what must not pass, and what must not stop the build"""
    bad = []
    try: texture_file('X', np.full((64, 24, 4), 200.), False); bad.append('a picture whose smaller levels do not fit is written')
    except ValueError: pass
    was = mrm.texture; blank = lambda n, *a: was(n, *a) * [1, 1, 1, 0]; m = mrm.Mesh('NW_NATURE_BUSH_120P'); mrm.texture = blank
    try: leafy.leaf_points(m.parts, 100, np.random.default_rng(1)); bad.append('leaves that show nothing are not noticed')
    except ValueError: pass
    finally: mrm.texture = was
    real = mrm.Mesh
    def cut(n):
        if n == 'OW_LOB_TREE_V5': raise IndexError('made up')
        return real(n)
    mrm.Mesh = cut
    try:
        if 'OW_LOB_TREE_V5' in legible(['OW_LOB_TREE_V5', 'OW_LOB_TREE_V4']): bad.append('a damaged tree is not left out')
    finally: mrm.Mesh = real
    m = mrm.Mesh('NW_NATURE_HOHETANNE_59P'); V = fir.build(m)[0]; bad += fullness('NW_NATURE_HOHETANNE_59P', m, V); thin = []
    for u, v, i, t in V: (a, f, n), j = t[-1], i.copy(); w = j[f:f + n].reshape(-1, 3); w[np.arange(len(w)) % 12 > 0] = w[0, 0]; thin.append((u, v, j, t))
    if len(fullness('NW_NATURE_HOHETANNE_59P', m, thin)) != 4: bad.append('a thin fir is not noticed')
    rng = np.random.default_rng(1)
    def smaller(v, i, k): v[:, :3] *= .9; return v, i
    def much_smaller(v, i, k): v[:, :3] = v[:, :3].mean(0) + (v[:, :3] - v[:, :3].mean(0)) * .7; return v, i
    def far_smaller(v, i, k): v[:, :3] *= .9 if k else 1; return v, i
    def moved(v, i, k): v[:, 6:] += .3; return v, i
    def one_colour(v, i, k): v[:, 6:] = 0; return v, i
    def dark(v, i, k): v[:, 3:6] *= -1; return v, i
    def inside_out(v, i, k): return v, i.reshape(-1, 3)[:, ::-1].reshape(-1)
    def thinned(v, i, k): j = i.reshape(-1, 3).copy(); j[rng.random(len(j)) < .3] = 0; return v, j.reshape(-1)
    def apart(v, i, k): t = v[i].reshape(-1, 3, 8); t[..., :3] += (t[..., :3].mean(1, keepdims=True) - t[..., :3]) * .1; return t.reshape(-1, 8), np.arange(len(i), dtype='<u4')
    every = (smaller, far_smaller, moved, one_colour)
    for n, F in (('ADDON_CANYONPLANT_CACTUSBIG_02_165P', every + (dark, inside_out, thinned, apart)), ('ADDON_PLANTS_PALM_STRAIGHT_01_151P', every + (dark, thinned, apart)), ('OW_NATURE_BUSH_02', every[1:]), ('NW_NATURE_PLANT_03', every[1:])):
        if n not in PLANTS: continue
        m = mrm.Mesh(n); V = plants.build(m)[0]; bad += grown(n, m, V)
        for f in F:
            if not grown(n, m, [(u, *f(v.copy(), i.copy(), k), s) for k, (u, v, i, s) in enumerate(V)]): bad.append('%s: %s is not noticed' % (n, f.__name__))
    def flipped(v, i, k): j = i.reshape(-1, 3).copy(); f = rng.random(len(j)) < .1; j[f] = j[f][:, ::-1]; return v, j.reshape(-1)
    bad += ['%s is in the pack' % n for n in MODELS if n in ODDS and odds.left(n)]
    def sunk(v, i, k): j = i.reshape(-1, 3); q = np.unique(j[(v[j, 4] > .5).all(1) & (np.ptp(v[j, 1], axis=1) < .6)]); v[q, 1] -= 30; return v, i
    def one_sided(v, i, k): return v, i.reshape(-1, 3)[(np.arange(len(i) // 3) // (2 * web.FINE[k][0] * web.FINE[k][1])) % 2 == 0].reshape(-1)
    def shifted(v, i, k): v[:, 6] += .05; return v, i
    for n in WEBS:
        m = mrm.Mesh(n); V = web.build(m)[0]; bad += web.faults(m, V)
        for f in (smaller, flipped, one_sided, shifted):
            if not web.faults(m, [(u, *f(v.copy(), i.copy(), k), s) for k, (u, v, i, s) in enumerate(V)]): bad.append('%s: %s is not noticed' % (n, f.__name__))
    bad += web.print_faults()
    if WEBS:
        a = web.picture(); bad += web.picture_faults(a); film = a.copy(); film[..., 3] = 12; cut_off = a.copy(); cut_off[..., 3] = np.roll(a[..., 3], 40, 1)
        bad += ['the web\'s picture: %s is not noticed' % w for w, b in (('a film', film), ('a cut thread', cut_off)) if not web.picture_faults(b)]
    for n in FURNITURE:
        m = mrm.Mesh(n); V = furniture.build(m)[0]; bad += furniture.faults(m, V)
        for f in (much_smaller, dark, inside_out):
            if not furniture.faults(m, [(u, *f(v.copy(), i.copy(), k), s) for k, (u, v, i, s) in enumerate(V)]): bad.append('%s: %s is not noticed' % (n, f.__name__))
        if hasattr(m, 'hinges'):
            whole = m.hinges
            for what, h in (('a door hung elsewhere', [[(x + 30, z, a, f, c) for x, z, a, f, c in l] for l in whole]), ('a door that is not there', [[(x, z, a, f + 9, c) for x, z, a, f, c in l] for l in whole]), ('a door too few', [whole[0][1:]] + whole[1:])):
                m.hinges = h
                if not furniture.faults(m, V): bad.append('%s: %s is not noticed' % (n, what))
    for n in KETTLES:
        m = mrm.Mesh(n); V = kettle.build(m)[0]; bad += kettle.faults(m, V)
        for f in (smaller, dark, inside_out, flipped, sunk):
            if not kettle.faults(m, [(u, *f(v.copy(), i.copy(), k), s) for k, (u, v, i, s) in enumerate(V)]): bad.append('%s: %s is not noticed' % (n, f.__name__))
    for n, F in (('NW_CITY_CANDLE_01', every + (dark, inside_out, flipped, thinned, apart)), ('ORC_SKULLSONFLOOR', every + (dark, inside_out, flipped, thinned, apart)), ('NW_CITY_CARPET_01', (moved, one_colour, dark, inside_out)), ('NW_MISC_STRAW_01', (moved, one_colour, dark, inside_out)), (rope.COIL, (dark, inside_out)), (rope.HOLDER, (dark, inside_out))):
        if n not in ODDS: continue
        m = mrm.Mesh(n); V = odds.build(m)[0]; bad += refined(n, m, V)
        for f in F:
            if not refined(n, m, [(u, *f(v.copy(), i.copy(), k), s) for k, (u, v, i, s) in enumerate(V)]): bad.append('%s: %s is not noticed' % (n, f.__name__))
    some = [n for n in PARTS if parts.WHERE[n][0].startswith(('CHESTBIG_NW_NORMAL_LOCKED', 'CHAIR_NW_NORMAL', 'GOL_BODY'))]
    for n in [some[k] for k in sorted({0, len(some) // 2, len(some) - 1})] if some else []:
        m = mrm.Mesh(n)
        try: V = part_best(m)
        except parts.Plain: continue
        for f in every + (dark, inside_out, thinned):
            if not part_faults(n, m, [(u, *f(v.copy(), i.copy(), k), s) for k, (u, v, i, s) in enumerate(V)]): bad.append('%s: %s is not noticed' % (n, f.__name__))
    if rope.COIL in ODDS:
        m = mrm.Mesh(rope.COIL); m.parts = [(t, a * [.9, 1, .9, 1, 1]) for t, a in m.parts]
        if rope.known(m): bad.append('a coil of another size is taken for the game\'s')
        m = mrm.Mesh(rope.COIL); V = rope.build(m)[0]; n = [rope.uneven(*x) for _, *x in V]
        if max(n[:3]) > .018 or n[-1] < .024: bad.append('a coil of rope that is not round: %s' % n)
    if 'NW_MONASTERY_ALTAR_01' in ODDS:                      # a ribbon that lies on a lid must not sink in
        m = mrm.Mesh('NW_MONASTERY_ALTAR_01'); k = [t for t, _ in m.parts].index('NW_SHIP_FLAG_01') if 'NW_SHIP_FLAG_01' in [t for t, _ in m.parts] else None
        if k is not None:
            _, v, i, s = odds.build(m)[0][0]; part = np.concatenate([np.full(c // 3, r) for r, (*_, c) in enumerate(s)]); sunk = covered(v[i].reshape(-1, 3, 8)[..., :3].astype(float), v[i].reshape(-1, 3, 8)[..., 3:6].mean(1), part == k)
            if sunk > .02: bad.append('the ribbon sinks into the lid: %d %%' % (100 * sunk))
    if 'NW_CITY_WINDOW_WOOD_IN_01.MRM' in mrm.catalog() and (len(WINDOWS), len(PAINTED), len(POSED)) != (4, 8, 64): bad.append('windows are missing')
    for n in paint.BARE[:1]:                  # in a room: nothing hangs before the wall
        if n in PAINTED and one(n)[2][0][1][:, 2].min() < -4: bad.append('a painted window for a room has shutters')
    src = os.path.join(HERE, '..', '..', 'src', 'painted_windows.cpp')
    if os.path.exists(src) and any(('%d, %d, %d, %d}' % paint.PANE[n]) not in open(src).read() for n in paint.PANE): bad.append('the panes in painted_windows.cpp are others than in paint.py')
    for n in [x for x in WINDOWS + PAINTED if x + '#8' in POSED][::3]:      # left half open; and one that is not of the open one's triangles
        q = mrm.Mesh(n + '#8'); half = one(n + '#4')[2]
        if not shades(n + '#8', q, half): bad.append('a window that does not close is not noticed')
        u, a, b, s_ = one(n + '#8')[2][0]
        if not shades(n + '#8', q, [(u, a, b[::-1], s_)] + half[1:]): bad.append('other triangles are not noticed')
    return bad

def selftest():
    bad, plain = plant_faults(), []
    with concurrent.futures.ProcessPoolExecutor(WORKERS) as ex:
        for name, m, versions, trees, complaints in ex.map(checked, MODELS):
            bad += complaints
            if m is None: plain.append(name); continue
            n, ov, oi, t, tex, orig, back, kind, carried = read_mesh_file(mesh_file(m, versions, trees, textures_of(name)))
            same = (n, ov, oi, t, tex) == (name, m.vertices, m.indices, trees, textures_of(name)) and len(orig) * 3 == oi * 15 and len(back) == len(versions) and (len(back) == 4 or name == furniture.CHAIR or name in WORN + PLANTS + ODDS + BOWS + WEEDS + PARTS + WEBS and len(back) > 1)
            same = same and all((a[1] == b[1]).all() and (a[2] == b[2]).all() and b[2].max() < len(b[1]) and np.isfinite(b[1]).all() for a, b in zip(versions, back))
            if not same: bad.append(name + ': does not come back as written')
            pics = {t for t, a in m.parts if 'BARK' not in t}
            want = LEAVES if name in BUSHES or name in FERNS or name in GRASSES or name in ROOTS or name in PLANTS + BARE or name in ODDS or name in WEBS or name in PLAIN else CROWN_SUNNY if 'NW_NATURE_TREE_01' in pics else CROWN if 'NW_NATURE_TREE_04' in pics else NEEDLES
            if kind != want or carried != (0 if name in PLAIN else sum(len(a) for t, a in m.parts if 'BARK' not in t)): bad.append('%s: kind %d, carries %d' % (name, kind, carried))
            if trees != (0 if want == LEAVES else 9 if 'TANNEN' in name else 1): bad.append('%s: %d trees' % (name, trees))
            print('%-40s %d trees, triangles %s' % (name, trees, [len(v[2]) // 3 for v in versions]))
    print('%d of %d parts of jointed models stay as they are' % (len(plain), len(PARTS)))
    if len(plain) > len(PARTS) / 20: bad.append('too few parts of jointed models gain anything: %d of %d' % (len(PARTS) - len(plain), len(PARTS)))
    with tempfile.TemporaryDirectory() as d:
        for n in MODELS: write(os.path.join(d, 'meshes', n + '.g2hd'), packed(MESH, b'x' * 99))
        for n in TEXTURES: write(os.path.join(d, 'textures', n + '.g2t'), packed(TEXTURE, b'x' * 99))
        with open(os.path.join(d, 'made-from.txt'), 'w') as f: f.write(stamp(d))
        now = [up_to_date(d)]
        with open(os.path.join(d, 'textures', TEX[0] + '.g2t'), 'r+b') as f: f.seek(40); f.write(b'y')
        now.append(up_to_date(d))
        write(os.path.join(d, 'textures', TEX[0] + '.g2t'), packed(TEXTURE, b'x' * 99))
        os.remove(os.path.join(d, 'meshes', FIRS[3] + '.g2hd'))
        now.append(up_to_date(d))
        write(os.path.join(d, 'meshes', FIRS[3] + '.g2hd'), packed(MESH, b'x' * 99))
        with open(os.path.join(d, 'made-from.txt'), 'a') as f: f.write('\nFUR_00000001')
        now.append(up_to_date(d))                            # no such file
        write(os.path.join(d, 'meshes', 'FUR_00000001.g2hd'), packed(MESH, b'x' * 99))
        now.append(up_to_date(d))
        if now != [True, False, False, False, True]: bad.append('a damaged or missing file is not noticed: %s' % now)
    if 'ITAT_TROLLTOOTH.MRM' in mrm.catalog():               # rounded it is a lump
        m = mrm.Mesh('ITAT_TROLLTOOTH')
        if not fences(m.name, m, worn.build(m)[0], .04): bad.append('a melted tooth is not noticed')
    with tempfile.TemporaryDirectory() as d:                 # a picture that cannot be read; ours come from build.bat's Blender run, any will do here
        was = mrm.texture
        def texture(n, *a):
            if n == roots.TEX: raise ValueError('made up')
            return was(n, *a)
        real = globals()['picture']; mrm.texture = texture
        globals()['picture'] = lambda n, folder: real(n, folder) if n in BARKS else np.full((8, 8, 4), 255.)
        try: broken = pictures_made(d, d)
        finally: mrm.texture = was; globals()['picture'] = real
        if broken != ['HD_OLD_ROOT_BARK'] or not set(unmade(broken)) or not set(unmade(broken)) <= set(ROOTS): bad.append('a picture that cannot be read: %s, %s' % (broken, unmade(broken)))
        else:
            for n in MODELS: write(os.path.join(d, 'meshes', n + '.g2hd'), packed(MESH, b'x' * 99))
            with open(os.path.join(d, 'made-from.txt'), 'w') as f: f.write('\n'.join([stamp(d)] + unmade(broken)))
            if not up_to_date(d): bad.append('without that picture the pack counts as out of date')
    for n in BARE[:4]:
        _, m, V, _ = one(n)
        for what, W in bare.damaged(V):
            if not bare.faults(m, W, solid): bad.append('%s, %s: not noticed' % (n, what))
    for n in ROOTS:
        r = one(n)
        if not rooted(n, r[1], [(u, v, i.reshape(-1, 3)[:, ::-1].reshape(-1), s) for u, v, i, s in r[2]]): bad.append(n + ': turned inside out is not noticed')
    for n in BOWS[:1] + BOWS[-3:-2]:
        _, m, V, _ = one(n)
        for what, W, b in bow.damaged(m, V):
            m.binds = b
            if not bow.faults(m, W): bad.append('%s, %s: not noticed' % (n, what))
    for n in GRILLES[:1] + [n for n in ('OC_LOB_GATE_SMALL', 'OC_LOB_CAGE', 'OW_ARENA_FENCE') if n in GRILLES]:
        _, m, V, _ = one(n)
        for what, said, W in grille.damaged(m, V):
            if not any(said in x for x in grille.faults(m, W)): bad.append('%s, %s: not noticed' % (n, what))
    bad += spoiled()
    for n in WEEDS:
        _, m, V, _ = one(n)
        for what, W, b in weed.damaged(m, V):
            m.binds = b
            if not weed.faults(m, W): bad.append('%s, %s: not noticed' % (n, what))
    for f in [f for f in ('WOL_BODY.MDM', 'ARMOR_SLD_H.MDM', 'ORC_BODYWARRIOR.MDM') if f in mrm.catalog()]:
        try: r = fur.damaged(f)
        except Exception as e: print('%s cannot be tried: %r' % (f, e)); continue       # a mod's
        for what, found in r:
            if bool(found) == (what == 'as it is'): bad.append('fur of %s, %s: %s' % (f, what, found[0] if found else 'not noticed'))
    maps = dict(hair.a_map(f) for f in hair.faces())
    bad += ['hair of %s: %s' % x for x in maps.items() if isinstance(x[1], str)]; maps = {k: v for k, v in maps.items() if not isinstance(v, str)}
    for n in [n for n in ('HUM_HEAD_PONY', 'HUM_HEAD_BABE1', 'ORC_HEADSHAMAN') if n in hair.heads()] if maps else []:
        for what, found in hair.damaged(n, maps):
            if bool(found) == (what == 'as it is'): bad.append('hair of %s, %s: %s' % (n, what, found[0] if found else 'not noticed'))
    if finite([(1e9, np.array([[0, np.nan]]), None, None)]): bad.append('invalid numbers are not noticed')
    if WORN:
        n = 'NW_CITY_SIGN_SMITH_01' if 'NW_CITY_SIGN_SMITH_01' in WORN else WORN[0]; m = mrm.Mesh(n); V = worn.build(m)[0]
        def but(change): return [(u, *change(v.copy(), i, s)) for u, v, i, s in V]
        def smaller(v, i, s): v[:, :3] *= .85; return v, i, s
        def moved(v, i, s): v[:, 6:] += .3; return v, i, s
        def inside_out(v, i, s): return v, i.reshape(-1, 3)[:, ::-1].reshape(-1), s
        for f in (smaller, moved, inside_out):
            if not fences(n, m, but(f)): bad.append('%s: %s is not noticed' % (n, f.__name__))
    models, textures, gone = without(lambda f: f == 'NW_NATURE_TREE_01-C.TEX' or f == FIRS[0] + '.MRM')
    if FIRS[0] not in gone or any(n in models for n in LEAFY) or any(n not in models for n in [FIRS[1], *BUSHES, *FERNS]) or 'HD_MAPLE_SUNNY_TWIGS' in textures or 'HD_BUSH_TWIGS' not in textures: bad.append('missing game files: %s' % gone)
    a = np.zeros((8, 16, 4))
    a[2:5, 3:9] = [10, 200, 30, 255]
    l = levels(a.copy(), True)
    if len(l) != 4 or l[0][(2 * 16 + 3) * 4:][:4] != bytes([30, 200, 10, 255]) or any(np.frombuffer(x, np.uint8)[3::4].max() < CUT for x in l[:3]): bad.append('texture levels')
    print('\n'.join(['FAIL ' + b for b in bad] or ['SELFTEST PASSED']))
    return bool(bad)

def stamp(out):
    """what the pack was made from: these scripts and the game's archives"""
    h = hashlib.sha1()
    for f in sorted(glob.glob(os.path.join(HERE, '*.py'))):
        if os.path.basename(f) == 'enlarge.py': continue     # has marks of its own
        with open(f, 'rb') as x: h.update(x.read().replace(b'\r\n', b'\n'))     # git may change the line ends
    for n in MODELS:
        if n in parts.MODELS: h.update(n.encode() + mrm.Mesh(n).pay)
        elif n not in POSED + PAINTED: h.update(mrm.read(n + ('.MMB' if n in BOWS + WEEDS else '.MRM')))
    for f in fur.files() + [n + '.MMB' for n in hair.heads()] + [n + '-C.TEX' for n in hair.faces()]: h.update(mrm.read(f))
    for n in sorted({p for n in MODELS for p in pictures_of(n)} | {t for t in fur.FUR if t + '-C.TEX' in mrm.catalog()}): h.update(mrm.read(n + '-C.TEX'))
    return h.hexdigest()

GROWN = ('FUR_', 'HAIR_')                                   # on top of what the game draws
def up_to_date(out):
    try:
        with open(os.path.join(out, 'made-from.txt')) as f:
            was, *rest = f.read().split('\n')
        failed, furry = [n for n in rest if not n.startswith(GROWN)], [n for n in rest if n.startswith(GROWN)]
        if was != stamp(out): return False
        for p in [('meshes', n + '.g2hd') for n in [n for n in MODELS if n not in failed] + furry] + [('textures', n + '.g2t') for n in TEXTURES if n in EFFECTS or any(n in textures_of(m) for m in MODELS if m not in failed)]:
            with open(os.path.join(out, *p), 'rb') as f: b = f.read()
            if len(b) < 16 or struct.unpack_from('<I', b, len(b) - 4)[0] != zlib.crc32(b[12:-4]): return False
        return True
    except OSError: return False

def pictures_made(made, out):
    """our textures; the names of those that could not be made, as when a mod's picture is stored in another way"""
    broken = []
    for n in TEXTURES:
        try: write(os.path.join(out, 'textures', n + '.g2t'), texture_file(n, picture(n, made), n in CUTOUT)); print(n)
        except Exception as e: broken.append(n); print('%s cannot be made: %r' % (n, e))
    return broken

def unmade(broken):
    """the models that stay as they are without these textures"""
    return [n for n in MODELS if any(t in broken for t in textures_of(n))]

def main():
    a = argparse.ArgumentParser()
    a.add_argument('--selftest', action='store_true')
    a.add_argument('--check', action='store_true')
    a.add_argument('--textures')
    a.add_argument('--out', default=OUT)
    a = a.parse_args()
    if a.selftest: return selftest()
    mark = os.path.join(a.out, 'made-from.txt')
    if a.check:                                             # 0: nothing to do
        return not up_to_date(a.out)
    old = os.path.join(a.out, 'meshes')
    for f in os.listdir(old) if os.path.isdir(old) else []:   # of something this game has no longer, or in another shape
        if f.endswith('.g2hd') and f[:-5] not in MODELS and not f.startswith(GROWN): os.remove(os.path.join(old, f))
    for n in GONE:
        print('Your game does not have all the files for %s: it stays as it is.' % n)
    if os.path.exists(mark): os.remove(mark)
    failed = unmade(pictures_made(a.textures, a.out))
    with concurrent.futures.ProcessPoolExecutor(WORKERS) as ex:
        for name, m, versions, trees in ex.map(one_or_none, [n for n in MODELS if n not in failed]):
            if m is None:
                print('%s stays as it is: %s' % (name, versions))
                failed.append(name)
                if os.path.exists(os.path.join(old, name + '.g2hd')): os.remove(os.path.join(old, name + '.g2hd'))
                continue
            write(os.path.join(a.out, 'meshes', name + '.g2hd'), mesh_file(m, versions, trees, textures_of(name)))
            print(name)
        grown = {}
        for f, r in ex.map(fur.make, fur.files()):          # on top of the game's bodies: called after a checksum, their records have no name
            if isinstance(r, str): print('%s stays without fur: %s' % (f, r)); continue
            for label, pay, n in r:
                grown[label] = pay
                print('%s: %d blades on %s' % (label, n, f))
        maps = {}
        for f, t in ex.map(hair.a_map, hair.faces()):
            if isinstance(t, str): print('%s keeps its painted hair: %s' % (f, t))
            else: maps[f] = t
        for n, r in ex.map(hair.make, [(n, hair.union(maps, n)) for n in hair.heads()]) if maps else []:
            if isinstance(r, str): print('%s stays without hair: %s' % (n, r)); continue
            grown[r[0]] = r[1]; print('%s: %d strands' % (r[0], r[2]))
        if maps: grown['HAIR_MAPS'] = hair.map_payload(maps); print('HAIR_MAPS: %d faces' % len(maps))
        for label, pay in grown.items(): write(os.path.join(old, label + '.g2hd'), packed(MESH, pay))
        for f in os.listdir(old):
            if f.startswith(GROWN) and f[:-5] not in grown: os.remove(os.path.join(old, f))
    for n in failed:
        if os.path.exists(os.path.join(old, n + '.g2hd')): os.remove(os.path.join(old, n + '.g2hd'))
    if len(failed) == len(MODELS): return 1
    with open(mark, 'w') as f: f.write('\n'.join([stamp(a.out)] + failed + sorted(grown)))
    return 0

if __name__ == '__main__': sys.exit(int(main()))
