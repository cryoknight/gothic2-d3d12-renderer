"""Things that are modelled well enough already, but with razor edges and corners where they should be round: signs, wheels, cannon, carts, burnt huts.
Each connected piece gets what suits it: a square one gets worn edges, a round one is bent as g2render would, cloth and open sheets stay the game's."""
import numpy as np
import bevel, board, rock, soft

UNTIL = [(600, 4, 2), (1500, 2, 1), (3500, 2, 0)]             # to (cm), parts to a round thing's side, parts to half an edge
# looked at one by one. Not here: hidden doors and secret walls (worn edges would give them away), crystals, what editors mark places with
MODELS = '''
ADDON_DUNGEON_SCHUTT_01 ADDON_DUNGEON_SHELF_01 ADDON_DUNGEON_SHELF_03 ADDON_MISC_FLAGMAST_01 DT_CHAINBOX DT_FIREPLACE_V2 DT_LIGHTER_PENTAGRAMM DT_SKELETON_V01 DT_SKELETON_V02 DT_TABLE_01
EVT_ADDON_LSTTEMP_DOORPLATE_01 EVT_ADDON_LSTTEMP_DOORPLATE_02 EVT_ADDON_LSTTEMP_DOOR_BIGHEAD_01 EVT_ADDON_LSTTEMP_PLATESDEAD_01 EVT_ADDON_LSTTEMP_PLATESSAVE_01 EVT_ADDON_NW_TEMPELDOOR_01
EVT_CASTEL_PLATE EVT_CORNERROOMS_LIFT_01 EVT_DEMONTOWER_LIFT EVT_GATE_LARGE_01 EVT_GATE_SMALL_01 EVT_MAINHALL_DOOR_CLAW_LEFT_01 EVT_MAINHALL_DOOR_CLAW_RIGHT_01 EVT_NC_MAINGATE01
EVT_OC_MAINGATE01_01 EVT_OC_MAINGATE01_03 EVT_OC_MAINGATE02_03 EVT_TPL_DECOSTONE_01_DAEMON EVT_TPL_DECOSTONE_01_DOORS_01 EVT_TPL_DECOSTONE_01_DOORS_02 EVT_TPL_DECOSTONE_01_MUMMY
EVT_TPL_DECOSTONE_01_TARGET EVT_TPL_METALTHORNS_4X4X4M ITAR_BAU_L ITAR_BAU_M ITAR_BLOODWYN_ADDON ITAR_CHAOS_ADDON ITAR_CORANGAR ITAR_DIEGO ITAR_DJG_CRAWLER ITAR_DJG_H ITAR_DJG_L ITAR_DJG_M
ITAR_GOVERNOR ITAR_LEATHER_L ITAR_MIL_L ITAR_MIL_M ITAR_NOV_L ITAR_PIR_H_ADDON ITAR_PIR_L_ADDON ITAR_PIR_M_ADDON ITAR_RANGER_ADDON ITAR_RAVEN_ADDON ITAR_SLD_H ITAR_SLD_M ITAR_SMITH
ITAR_THORUS_ADDON ITAR_VLK_H ITAR_VLK_L ITAR_VLK_M ITAR_WIRT ITKE_KEY_02 ITKE_KEY_03 ITKE_LOCKPICK ITLS_TORCHBURNED_01 ITLS_TORCH_01 ITMISWORDRAW ITMISWORDRAWHOT ITMI_BRUSH ITMI_IE_CELLOBOW
ITMI_IE_DRUMSCHEIT ITMI_IE_DRUMSTICK ITMI_SEXTANT MIN_LOB_BRIDGESTAND MIN_LOB_BRIDGE_30M MIN_LOB_BRIDGE_4X4M MIN_LOB_BRIDGE_ANGEL_4M MIN_LOB_WINKELSTEG NC_BIRDFRIGHTENER NC_LOB_BAR_TABLE1
NC_STAIRS_V01 NW_CITY_CART_01 NW_CITY_DECO_PICTURE_01 NW_CITY_DECO_PICTURE_02 NW_CITY_DECO_SHIELD_02 NW_CITY_DECO_SWORDFISH_01 NW_CITY_DECO_WHEEL_01 NW_CITY_GALLOWS_01
NW_CITY_MARKETSTALL_ROOF_01 NW_CITY_SHIP_01 NW_CITY_SIGN_BOWS_01 NW_CITY_SIGN_HOTEL_01 NW_CITY_SIGN_MIXSHOP_01 NW_CITY_SIGN_PUB_01 NW_CITY_SIGN_SMITH_01 NW_CITY_TABLE_PEASANT_02
NW_CITY_WINDOW_STONE_OUT_01 NW_CITY_WINDOW_WOOD_OUT_01 NW_DRAGONISLE_BIGBRIDGE_01 NW_DRAGONISLE_BIGDOOR_LEFT_01 NW_DRAGONISLE_BIGDOOR_RIGHT_01 NW_HARBOUR_CANON_01 NW_HARBOUR_RINGBIG_01
NW_HARBOUR_RINGSMALL_01 NW_MISC_CAVE_BOARDING_01 NW_MISC_DUMPTRUCK_01 NW_MISC_GRAVESTONE_01 NW_MISC_SIGN_01 NW_MISC_SKELETON_01 NW_MISC_SKELETON_02 NW_MISC_SKELETON_03 NW_MISC_SKELETON_04
NW_MISC_WINDMILL_ROTOR_01 NW_SHIP_STAIRS_AND_MASTS_01 NW_SHIP_STAIRS_NAVROOM_01 OC_BARRELHOLDER_V01 OC_BARREL_V2 OC_BARREL_V2_DESTROYED OC_CHICKENSTICK_V01 OC_CHIMNEY_V1 OC_DECORATE_V3
OC_DECOROOF_V2 OC_EBA_FUR_V1 OC_GARBAGE_V1 OC_LEATHERSTAND_V01 OC_LOB_BOWTRAIN OC_LOB_CAGE OC_LOB_FIREPLACE_HUGE OC_LOB_FLAG_SMALL OC_LOB_GALGEN OC_LOB_GALGEN_V2 OC_LOB_LIGHTER_HUGE3
OC_LOB_PLANKBROKEN_SMALL OC_LOB_PLANKBROKEN_SMALL2 OC_LOB_STAIRS_02 OC_LOB_STAIRS_03 OC_LOB_STAIRS_05 OC_LOB_STAIRS_10 OC_LOB_STONE OC_LOB_TORCHHOLDER_FILLED OC_PICTURE_V1
OC_PICTURE_V2 OC_STAIRS_V01 OC_THRONE_GROUND OC_WEAPON_ARMORHOLDER OC_WEAPON_ARMORSHOES ORC_BED_01 ORC_BROKENCART ORC_DECO_V1 ORC_E_BED ORC_E_BRIDGE_3X4M ORC_FIREPLACE_V3 ORC_SKELETON_V1
ORC_SKELETON_V2 ORC_SKELETON_V3 ORC_SKELETON_V4 ORC_SKULLSONSTAFF ORC_STATUE_01 ORC_STATUE_03 ORC_TOWER_V01 OW_BROKENHUT OW_FOCUS_V02 OW_MAGICSTAFF_01 OW_MISC_BURNEDHUT_01
OW_MISC_BURNED_PLANK_01 OW_MISC_BURNED_POLE_01 OW_MISC_BURNED_WALL_01 OW_MISC_BURNED_WALL_02 OW_MISC_BURNED_WALL_03 OW_MISC_WALL_TORCH_01 OW_ORETRAIL_PLANK_V01 OW_ORETRAIL_PLANK_V02
OW_O_LAKEHUT PC_BRIDGE_1 PC_BRIDGE_2 PC_BRIDGE_3 PC_BRIDGE_4 PC_BRIDGE_ROOF_1 PC_LOB_BRIDGE PC_LOB_BRIDGE_PLANK_BIG PC_LOB_BRIDGE_PLANK_HUGE PC_LOB_BRIDGE_PLANK_MINI
PC_LOB_BRIDGE_PLANK_SMALL PC_LOB_FIREBOWL PC_SHOP_V01 TPL_DECOHEAD_V1 TPL_DOORDECO_V1 TPL_EVT_BRIDGEFUNCTIONAL_01 TPL_EVT_BRIDGESTONE_01 TPL_EVT_ELEVATORSTONE_1X1M TPL_EVT_ELEVATOR_01
TPL_EVT_HINT_01 TPL_EVT_HINT_02 TPL_EVT_JUMPPLATE_01 TPL_EVT_NORMALSTONE_1X1M TPL_EVT_PLATEFIRE_01 TPL_EVT_PLATEMOON_01 TPL_EVT_PLATESUN_01 TPL_EVT_PLATEWATER_01
TPL_EVT_PURPURSKULLSTONE_1X1M TPL_EVT_TARGETSTONE_01 '''.split()

def whole(m):
    """the game's triangles x 3 x (place, normal, picture place, part)"""
    return np.concatenate([np.concatenate([a[..., :3], n, a[..., 3:], np.full(a.shape[:2] + (1,), k)], 2).astype(float) for k, ((_, a), n) in enumerate(zip(m.parts, m.normals))])

def bulge(t):
    """how far rounding moves the sides, cm"""
    return .375 * np.linalg.norm(soft.curves(t[..., :3], t[..., 3:6]).sum(2), axis=-1).max()

def loose(t):
    """metres of edges with a triangle on one side only"""
    p, w = np.unique(t[..., :3].round(1).reshape(-1, 3), axis=0, return_inverse=True); w = w.reshape(-1, 3); w = w[(w[:, 0] != w[:, 1]) & (w[:, 1] != w[:, 2]) & (w[:, 0] != w[:, 2])]
    e, n = np.unique(np.sort(np.stack([w, np.roll(w, -1, 1)], -1).reshape(-1, 2), 1), axis=0, return_counts=True); e = e[n == 1]
    return np.linalg.norm(p[e[:, 0]] - p[e[:, 1]], axis=1).sum() / 100

def folded(t):
    """share of the surface that looks away from its own shading"""
    f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); s = (f * t[..., 3:6].sum(1)).sum(1); f = np.linalg.norm(f, axis=1); return min(f[s > 0].sum(), f[s < 0].sum()) / max(f.sum(), 1e-9)

def worn(t, k, share):
    """with rounded edges; slivers that fold over at a sharp tip are turned to look outwards"""
    t = bevel.bevelled(t, k, share)[0]; f = np.cross(t[:, 1, :3] - t[:, 0, :3], t[:, 2, :3] - t[:, 0, :3]); s = (f * t[..., 3:6].sum(1)).sum(1); area = np.linalg.norm(f, axis=1)
    odd = s > 0 if area[s < 0].sum() > area[s > 0].sum() else s < 0; t[odd] = t[odd][:, ::-1]; return t

def sort(t):
    """what a piece is: round, open, or square: then the share of its sides that may be worn away"""
    n = len(soft.rounded(t, 3))
    if n > 1.5 * len(t) or n > len(t) and bulge(t) > 1.5: return 'round'         # as g2render bends it (shape.cpp), which does not touch what is in the pack
    rim = loose(t); u, w = np.unique(t[..., :3].round(1).reshape(-1, 3), axis=0, return_inverse=True); p = np.sort(w.reshape(-1, 3), 1)
    if rim and len(np.unique(p, axis=0)) < .8 * len(p): return 'open'                                              # a sheet with two faces
    for share in (.3, .15, .07):
        x = bevel.bevelled(t, 2, share)[0]
        if len(x) > len(t) and folded(x) < (.004 if share > .1 else .06) and loose(x) < rim + .05: return share
    return 'open'

def kinds(m):
    t = whole(m); return [(on, sort(t[on])) for on in bevel.pieces(t[..., :3])]

def kind(m):
    """whether it gains anything: g2render rounds the round ones by itself"""
    t = whole(m); area = lambda q: np.linalg.norm(np.cross(q[:, 1, :3] - q[:, 0, :3], q[:, 2, :3] - q[:, 0, :3]), axis=1).sum()
    return sum(area(t[on]) for on, k in kinds(m) if type(k) is float) > .15 * area(t)

def packed(t, parts):
    vs, ix, subs, base, first = [], [], [], 0, 0
    for k in range(parts):
        q = t[t[:, 0, 8].round() == k][..., :8].reshape(-1, 8).astype('<f4')
        u, back = np.unique(q, axis=0, return_inverse=True); vs.append(u); ix.append(back.reshape(-1) + base); subs.append((rock.GAME + k, first, back.size)); base += len(u); first += back.size
    return np.concatenate(vs), np.concatenate(ix).astype('<u4'), subs

def build(m):
    """as fir.build; from afar the game's own"""
    t = whole(m); K = kinds(m); size = np.linalg.norm(np.ptp(t[..., :3].reshape(-1, 3), axis=0)); far = max(1, size / 300); versions = []; last = 1e9
    for until, n, k in UNTIL[:1] + [(UNTIL[0][0], 3, 1)] + UNTIL[1:]:
        if versions and until == UNTIL[0][0]: continue        # only where the first is too fine
        o = np.concatenate([soft.rounded(t[on], n) if what == 'round' else worn(t[on], k, what) if type(what) is float and k else t[on] for on, what in K])
        if len(o) >= last or len(o) > board.most(len(versions), t[..., :3].reshape(-1, 3)): continue
        last = len(o); versions.append((until * far, *packed(o, len(m.parts))))
    if last > len(t): versions.append((1e9, *packed(t, len(m.parts))))
    elif versions: versions[-1] = (1e9, *versions[-1][1:])
    return versions, 0
