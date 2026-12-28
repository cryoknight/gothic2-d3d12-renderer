import os
import struct
import sys
import tempfile
import unittest
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "tools"))
SYSTEM = os.path.join(ROOT, "..", "system")
V27_BACKUP = os.path.join(SYSTEM, "Gothic2.exe.v27-backup")
GAME_EXE = os.path.join(SYSTEM, "Gothic2.exe")

import exeinfo  # noqa: E402
import backup  # noqa: E402
import laa  # noqa: E402
import vobmesh_dump  # noqa: E402
import verify_addresses  # noqa: E402
import xp_patch  # noqa: E402
import daedalus  # noqa: E402
import weapon_patch  # noqa: E402
import imgdiff  # noqa: E402
import world_dump  # noqa: E402

E_LFANEW = 0x80
CHARACTERISTICS_OFF = E_LFANEW + 4 + 18   # IMAGE_FILE_HEADER.Characteristics
CHECKSUM_OFF = E_LFANEW + 24 + 64          # IMAGE_OPTIONAL_HEADER32.CheckSum


def make_pe(checksum=0, characteristics=0x010E, size=0x400):
    """Minimal PE32 image header, enough for identification and checksumming."""
    d = bytearray(size)
    d[0:2] = b"MZ"
    struct.pack_into("<I", d, 0x3C, E_LFANEW)
    d[E_LFANEW:E_LFANEW + 4] = b"PE\0\0"
    struct.pack_into("<HHIIIHH", d, E_LFANEW + 4, 0x14C, 0, 0x3FB4F445, 0, 0, 0xE0, characteristics)
    struct.pack_into("<H", d, E_LFANEW + 24, 0x10B)  # PE32 magic
    struct.pack_into("<I", d, CHECKSUM_OFF, checksum)
    for i in range(0x200, size, 7):  # some non-zero payload
        d[i] = (i * 31) & 0xFF
    return bytes(d)


def write_temp(data):
    fd, path = tempfile.mkstemp(suffix=".exe")
    with os.fdopen(fd, "wb") as f:
        f.write(data)
    return path


class ExeInfoTests(unittest.TestCase):
    def test_identify_known_checksums(self):
        cases = {0x008A3E89: "g2_26fix", 0x008A3EA9: "g2_26fix_4gb",
                 0x008AE133: "g2_27_gog", 0x12345678: "unknown"}
        for checksum, build in cases.items():
            path = write_temp(make_pe(checksum))
            try:
                self.assertEqual(exeinfo.identify(path)["build"], build)
                self.assertEqual(exeinfo.identify(path)["checksum"], checksum)
            finally:
                os.remove(path)

    def test_identify_laa_flag(self):
        for chars, laa in ((0x010E, False), (0x012E, True)):
            path = write_temp(make_pe(0, chars))
            try:
                self.assertIs(exeinfo.identify(path)["laa"], laa)
            finally:
                os.remove(path)

    def test_pe_header_offsets(self):
        self.assertEqual(exeinfo.pe_header_offsets(make_pe()), (CHARACTERISTICS_OFF, CHECKSUM_OFF))

    @unittest.skipUnless(os.path.exists(V27_BACKUP), "2.7 backup not made yet")
    def test_identify_real_exe(self):
        info = exeinfo.identify(V27_BACKUP)
        self.assertEqual(info["build"], "g2_27_gog")
        self.assertEqual(info["timestamp"], 0x3FB4F445)


class BackupTests(unittest.TestCase):
    def test_backup_once_does_not_overwrite(self):
        with tempfile.TemporaryDirectory() as t:
            src, dst = os.path.join(t, "a"), os.path.join(t, "b")
            with open(src, "wb") as f:
                f.write(b"first")
            self.assertTrue(backup.backup_once(src, dst))
            with open(src, "wb") as f:
                f.write(b"second")
            self.assertFalse(backup.backup_once(src, dst))
            with open(dst, "rb") as f:
                self.assertEqual(f.read(), b"first")

    # Review Important 1: on a fresh install the 2.6 fix is already in place when install.bat runs, so a
    # blind "backup once" saved the 2.6 exe as Gothic2.exe.v27-backup.
    def test_v27_backup_only_from_the_27_exe(self):
        with tempfile.TemporaryDirectory() as t:
            exe, dst = os.path.join(t, "Gothic2.exe"), os.path.join(t, "Gothic2.exe.v27-backup")
            with open(exe, "wb") as f:
                f.write(make_pe(checksum=0x008A3E89))
            self.assertEqual(backup.backup_v27(exe, dst), "not-2.7")
            self.assertFalse(os.path.exists(dst))
            with open(exe, "wb") as f:
                f.write(make_pe(checksum=0x008AE133))
            self.assertEqual(backup.backup_v27(exe, dst), "copied")
            self.assertEqual(backup.backup_v27(exe, dst), "exists")

    def test_zip_saves_contains_all_files(self):
        with tempfile.TemporaryDirectory() as t:
            saves = os.path.join(t, "saves")
            os.makedirs(os.path.join(saves, "savegame1"))
            with open(os.path.join(saves, "savegame1", "SAVEDAT.SAV"), "wb") as f:
                f.write(b"x" * 10)
            out = os.path.join(t, "out")
            path = backup.zip_saves(saves, out)
            self.assertRegex(os.path.basename(path), r"^saves-\d{8}-\d{6}\.zip$")
            with zipfile.ZipFile(path) as z:
                self.assertIn("savegame1/SAVEDAT.SAV", z.namelist())


class LaaTests(unittest.TestCase):
    @unittest.skipUnless(os.path.exists(V27_BACKUP), "2.7 backup not made yet")
    def test_pe_checksum_matches_header(self):
        with open(V27_BACKUP, "rb") as f:
            data = f.read()
        _, off = exeinfo.pe_header_offsets(data)
        # GOG's header value (0x008AE133) is stale; compare with what Windows computes.
        import ctypes
        header, computed = ctypes.c_uint32(), ctypes.c_uint32()
        ctypes.windll.imagehlp.MapFileAndCheckSumW(V27_BACKUP, ctypes.byref(header), ctypes.byref(computed))
        self.assertEqual(header.value, 0x008AE133)
        self.assertEqual(laa.pe_checksum(data, off), computed.value)

    def test_laa_roundtrip_synthetic(self):
        original = make_pe(0x11111111, 0x010E, size=0x1001)  # odd length on purpose
        path = write_temp(original)
        try:
            new_sum = laa.set_laa(path, True)
            info = exeinfo.identify(path)
            self.assertTrue(info["laa"])
            with open(path, "rb") as f:
                data = f.read()
            self.assertEqual(info["checksum"], new_sum)
            self.assertEqual(laa.pe_checksum(data, CHECKSUM_OFF), new_sum)
            laa.set_laa(path, False)
            with open(path, "rb") as f:
                restored = f.read()
            self.assertFalse(exeinfo.identify(path)["laa"])
            self.assertEqual(restored[:CHECKSUM_OFF], original[:CHECKSUM_OFF])
            self.assertEqual(restored[CHECKSUM_OFF + 4:], original[CHECKSUM_OFF + 4:])
        finally:
            os.remove(path)

    def test_laa_failed_write_leaves_exe_intact(self):
        original = make_pe(0x11111111, 0x010E, size=0x1001)
        path = write_temp(original)
        real_replace = os.replace

        def boom(src, dst):
            raise OSError("disk full")
        try:
            os.replace = boom
            with self.assertRaises(OSError):
                laa.set_laa(path, True)
        finally:
            os.replace = real_replace
        try:
            with open(path, "rb") as f:
                self.assertEqual(f.read(), original)
            self.assertFalse(os.path.exists(path + ".tmp"))
        finally:
            os.remove(path)

    def test_laa_on_26fix_gives_known_checksum(self):
        if not os.path.exists(GAME_EXE) or exeinfo.identify(GAME_EXE)["build"] != "g2_26fix":
            self.skipTest("installed exe is not plain 2.6 fix")
        with open(GAME_EXE, "rb") as f:
            path = write_temp(f.read())
        try:
            self.assertEqual(laa.set_laa(path, True), 0x008A3EA9)
            self.assertEqual(exeinfo.identify(path)["build"], "g2_26fix_4gb")
        finally:
            os.remove(path)


def make_image(code_at, characteristics=0x60000020, vsize=0x1000):
    """PE32 with one .text section at RVA 0x1000 (file offset 0x400, 0x1000 bytes in the file). code_at: {va: bytes}."""
    d = bytearray(make_pe(size=0x400 + 0x1000))
    struct.pack_into("<H", d, E_LFANEW + 6, 1)                    # NumberOfSections
    struct.pack_into("<I", d, E_LFANEW + 24 + 28, 0x400000)       # ImageBase
    sec = E_LFANEW + 24 + 0xE0
    d[sec:sec + 8] = b".text\0\0\0"
    struct.pack_into("<IIII", d, sec + 8, vsize, 0x1000, 0x1000, 0x400)
    struct.pack_into("<I", d, sec + 36, characteristics)           # code | execute | read
    for i in range(0x400, 0x1400):
        d[i] = 0xCC
    for va, code in code_at.items():
        off = va - 0x401000 + 0x400
        d[off:off + len(code)] = code
    return bytes(d)


class VerifyAddressesTests(unittest.TestCase):
    def test_prologue_lengths(self):
        cases = [
            (bytes.fromhex("6AFF681122334464A100000000"), 7),   # push -1; push imm32
            (bytes.fromhex("83EC08535556"), 5),                 # sub esp,8; push; push
            (bytes.fromhex("81EC0001000053"), 6),               # sub esp,imm32
            (bytes.fromhex("8B4424045657"), 5),                 # mov eax,[esp+4]; push
            (bytes.fromhex("A1112233448BC8"), 5),               # mov eax,[moffs]
            (bytes.fromhex("5156578BF1"), 5),                   # push x3; mov esi,ecx
        ]
        for code, n in cases:
            self.assertEqual(verify_addresses.prologue_length(code), n, code.hex())

    def test_prologue_rejects_branches_and_unknown(self):
        for code in (bytes.fromhex("E8000000009090"), bytes.fromhex("55EB0590909090"),
                     bytes.fromhex("0F0B90909090")):
            with self.assertRaises(ValueError):
                verify_addresses.prologue_length(code)

    def test_verify_synthetic_image(self):
        image = make_image({0x401010: bytes.fromhex("83EC0853555657"),
                            0x401020: bytes.fromhex("8B44240456")})
        hdr = ("constexpr uintptr_t zA = 0x00401010;\n"
               "constexpr uintptr_t zB = 0x00401020;\n"
               "constexpr uintptr_t Var_X = 0x00401100;\n"
               "constexpr uintptr_t Off_Y = 0x24;\n")
        out = verify_addresses.verify(image, hdr, functions=["zA", "zB"])
        self.assertIn("constexpr uint8_t zA_prologue[5] = {0x83, 0xEC, 0x08, 0x53, 0x55};", out)
        self.assertIn("constexpr uint8_t zB_prologue[5] = {0x8B, 0x44, 0x24, 0x04, 0x56};", out)

    def test_va_past_file_data_rejected(self):
        # section is 0x2000 bytes in memory but only 0x1000 in the file: the tail is zero-fill, not code
        image = make_image({}, vsize=0x2000)
        self.assertEqual(verify_addresses.va_to_offset(image, 0x401800), 0x400 + 0x800)
        with self.assertRaises(ValueError):
            verify_addresses.va_to_offset(image, 0x402100)

    def test_verify_requires_executable_section(self):
        image = make_image({0x401010: bytes.fromhex("83EC0853555657")}, characteristics=0x40000040)  # data
        with self.assertRaises(ValueError) as e:
            verify_addresses.verify(image, "constexpr uintptr_t zA = 0x00401010;\n", functions=["zA"])
        self.assertIn("not executable", str(e.exception))

    def test_verify_rejects_mid_function_address(self):
        image = make_image({0x401010: bytes.fromhex("83EC0853555657")})
        hdr = "constexpr uintptr_t zA = 0x00401012;\n"  # inside the function, not after padding
        with self.assertRaises(ValueError):
            verify_addresses.verify(image, hdr, functions=["zA"])

    def test_verify_addresses_on_26fix(self):
        if not os.path.exists(GAME_EXE) or not exeinfo.identify(GAME_EXE)["build"].startswith("g2_26fix"):
            self.skipTest("installed exe is not 2.6 fix")
        with open(GAME_EXE, "rb") as f:
            image = f.read()
        with open(os.path.join(ROOT, "src", "g2_addresses.h")) as f:
            hdr = f.read()
        out = verify_addresses.verify(image, hdr, functions=verify_addresses.HOOKED_FUNCTIONS)
        for name in verify_addresses.HOOKED_FUNCTIONS:
            self.assertIn(name + "_prologue[", out)
        self.assertEqual(len(verify_addresses.HOOKED_FUNCTIONS), 10)   # + zCBspTree_Render, zCRnd_D3D_FlushPolys (phase 1B), zCCamera_Activate (DM-7), zCCamera_SetFOV

GOTHIC_DAT = os.path.join(ROOT, "..", "_work", "Data", "Scripts", "_compiled", "GOTHIC.DAT")


def make_dat(code):
    """Minimal GOTHIC.DAT: B_GIVEPLAYERXP (func, 1 param, address 0) + its int parameter, then bytecode."""
    syms = [("B_GIVEPLAYERXP", 1 | (5 << 12) | (1 << 16), struct.pack("<I", 0)),
            ("B_GIVEPLAYERXP.ADD_XP", 1 | (2 << 12), struct.pack("<i", 0))]
    out = bytearray(b"2") + struct.pack("<I", len(syms)) + b"".join(struct.pack("<I", i) for i in range(len(syms)))
    for name, bits, content in syms:
        out += struct.pack("<I", 1) + name.encode() + b"\n" + struct.pack("<II", 0, bits) + bytes(20)
        out += content + struct.pack("<i", -1)
    return bytes(out + struct.pack("<I", len(code)) + code)


def run_until(data, start, stop, args):
    """Tiny Daedalus VM for the opcodes the patch uses; returns int variables when pc reaches stop."""
    dat = xp_patch.Dat(data)
    code, pc, stack, var = dat.code, start, list(args), {}
    for _ in range(1000):
        if pc == stop:
            return var
        op = code[pc]
        arg = struct.unpack_from("<i", code, pc + 1)[0] if op in xp_patch.ARG4 else None
        pc += 5 if arg is not None else 1
        if op == xp_patch.OP_PUSHI: stack.append(arg)
        elif op == xp_patch.OP_PUSHV: stack.append(("ref", arg))
        elif op == xp_patch.OP_MOVI: ref = stack.pop(); var[ref[1]] = stack.pop()
        elif op == xp_patch.OP_MULMOVI: ref = stack.pop(); var[ref[1]] = var[ref[1]] * stack.pop()
        elif op == xp_patch.OP_JMP: pc = arg
        elif op == xp_patch.OP_NOP: pass
        else: raise AssertionError("unexpected opcode %d at %d" % (op, pc))
    raise AssertionError("did not reach %d" % stop)


class XpPatchTests(unittest.TestCase):
    CODE = bytes([65]) + struct.pack("<I", 1) + bytes([9, 60])   # PUSHV ADD_XP; MOVI; RET

    def test_patch_multiplies_argument(self):
        orig = make_dat(self.CODE)
        out = xp_patch.patch(orig, 5)
        self.assertEqual(run_until(out, 0, 6, [10])[1], 50)
        self.assertEqual(xp_patch.multiplier(out), 5)
        self.assertEqual(xp_patch.multiplier(orig), 1)

    def test_patch_keeps_original_bytes_in_place(self):
        orig = make_dat(self.CODE)
        out = xp_patch.patch(orig, 5)
        d = xp_patch.Dat(orig)
        self.assertEqual(out[:d.size_off], orig[:d.size_off])          # symbols untouched
        self.assertEqual(out[d.code_off + 6:len(orig)], orig[d.code_off + 6:])  # code after entry unchanged
        self.assertEqual(xp_patch.Dat(out).stack_size, len(out) - d.code_off)

    def test_patch_refuses_patched_or_unknown(self):
        out = xp_patch.patch(make_dat(self.CODE), 5)
        with self.assertRaises(ValueError):
            xp_patch.patch(out, 3)
        with self.assertRaises(ValueError):
            xp_patch.patch(make_dat(bytes([60])), 5)

    @unittest.skipUnless(os.path.exists(GOTHIC_DAT), "game scripts not present")
    def test_real_gothic_dat(self):
        src = GOTHIC_DAT + ".orig-backup" if os.path.exists(GOTHIC_DAT + ".orig-backup") else GOTHIC_DAT
        orig = open(src, "rb").read()
        self.assertEqual(xp_patch.multiplier(orig), 1)
        out = xp_patch.patch(orig, 5)
        i, a = xp_patch.Dat(orig).func("B_GIVEPLAYERXP")
        self.assertEqual(run_until(out, a, a + 6, [10])[i + 1], 50)


def make_dat_syms(syms, code):
    """GOTHIC.DAT from (name, type, flags, content bytes or None) symbols; count is 1 for every symbol."""
    out = bytearray(b"2") + struct.pack("<I", len(syms)) + b"".join(struct.pack("<I", i) for i in range(len(syms)))
    for name, typ, flags, content in syms:
        out += struct.pack("<I", 1) + name.encode() + b"\n" + struct.pack("<II", 0, 1 | (typ << 12) | (flags << 16))
        out += bytes(20) + (content or b"") + struct.pack("<i", -1)
    return bytes(out + struct.pack("<I", len(code)) + code)


def ins(op, arg=None, idx=None):
    b = bytes([op]) + (struct.pack("<i", arg) if arg is not None else b"")
    return b + (bytes([idx]) if idx is not None else b"")


class WeaponPatchTests(unittest.TestCase):
    # symbol indices
    DMG_A, COND_A, DMG_ADDON, ATR_STR, ATR_DEX, F_DMG, F_ATR, F_COND, W_OLD, W_ADDON, W_LIT = range(11)

    def weapon(self, dmg_op, dmg, atr, cond_op, cond):
        return (ins(dmg_op, dmg) + ins(65, self.F_DMG) + ins(9) + ins(65, atr) + ins(245, self.F_ATR, 2) + ins(9) +
                ins(cond_op, cond) + ins(245, self.F_COND, 2) + ins(9) + ins(60))

    def build(self):
        w_old = self.weapon(65, self.DMG_A, self.ATR_STR, 65, self.COND_A)       # original weapon, constants
        w_addon = self.weapon(65, self.DMG_A, self.ATR_STR, 65, self.COND_A)     # expansion weapon sharing them
        w_lit = self.weapon(64, 99, self.ATR_STR, 64, 77)                        # original weapon, literals
        a_old, a_addon, a_lit = 0, len(w_old), len(w_old) + len(w_addon)
        i32 = lambda v: struct.pack("<i", v)
        u32 = lambda v: struct.pack("<I", v)
        syms = [("DAMAGE_A", 2, 1, i32(100)), ("CONDITION_A", 2, 1, i32(90)), ("DAMAGE_ADDON", 2, 1, i32(55)),
                ("ATR_STRENGTH", 2, 1, i32(4)), ("ATR_DEXTERITY", 2, 1, i32(5)),
                ("C_ITEM.DAMAGETOTAL", 2, 4, None), ("C_ITEM.COND_ATR", 2, 4, None), ("C_ITEM.COND_VALUE", 2, 4, None),
                ("ITMW_OLD", 7, 0, u32(a_old)), ("ITMW_ADDON_NEW", 7, 0, u32(a_addon)), ("ITRW_LIT", 7, 0, u32(a_lit))]
        return make_dat_syms(syms, w_old + w_addon + w_lit)

    TABLE = {"ITMW_OLD": {"damageTotal": 50, "cond_value2": 40, "cond_atr2": "ATR_DEXTERITY"},
             "ITRW_LIT": {"damageTotal": 30, "cond_value2": 20, "cond_atr2": "ATR_DEXTERITY"}}

    def effective(self, data, name):
        dat = daedalus.Dat(data)
        vals, prev = {}, []
        for pc, op, arg, idx in dat.instructions(dat.func(name)[1]):
            if op == daedalus.OP_MOVI and len(prev) >= 2:
                (vop, varg, _), (rop, rarg, ridx) = prev[-2], prev[-1]
                if vop == 65 and varg in dat.int_off and not dat.names[varg].startswith("ATR_"):
                    v = dat.int_value(dat.names[varg])
                else:
                    v = dat.names[varg] if vop == 65 else varg
                vals[dat.names[rarg]] = v
            prev.append((op, arg, idx))
        return vals

    def test_reverts_constants_and_literals(self):
        out, report = weapon_patch.revert(self.build(), self.TABLE)
        self.assertEqual(self.effective(out, "ITMW_OLD"),
                         {"C_ITEM.DAMAGETOTAL": 50, "C_ITEM.COND_VALUE": 40, "C_ITEM.COND_ATR": "ATR_DEXTERITY"})
        self.assertEqual(self.effective(out, "ITRW_LIT"),
                         {"C_ITEM.DAMAGETOTAL": 30, "C_ITEM.COND_VALUE": 20, "C_ITEM.COND_ATR": "ATR_DEXTERITY"})
        self.assertTrue(report)

    def test_shared_constant_follows_but_own_attribute_stays(self):
        # user ruling: an expansion weapon sharing a constant keeps sharing the (now original) value
        out, _ = weapon_patch.revert(self.build(), self.TABLE)
        self.assertEqual(self.effective(out, "ITMW_ADDON_NEW"),
                         {"C_ITEM.DAMAGETOTAL": 50, "C_ITEM.COND_VALUE": 40, "C_ITEM.COND_ATR": "ATR_STRENGTH"})
        self.assertEqual(daedalus.Dat(out).int_value("DAMAGE_ADDON"), 55)

    def test_revert_is_idempotent_and_size_preserving(self):
        once, _ = weapon_patch.revert(self.build(), self.TABLE)
        twice, report = weapon_patch.revert(once, self.TABLE)
        self.assertEqual(once, twice)
        self.assertEqual(report, [])
        self.assertEqual(len(once), len(self.build()))

    @unittest.skipUnless(os.path.exists(GOTHIC_DAT), "game scripts not present")
    def test_real_gothic_dat_matches_classic_table(self):
        src = GOTHIC_DAT + ".orig-backup" if os.path.exists(GOTHIC_DAT + ".orig-backup") else GOTHIC_DAT
        table = weapon_patch.load_table()
        out, report = weapon_patch.revert(open(src, "rb").read(), table)
        names = {"damageTotal": "C_ITEM.DAMAGETOTAL", "cond_value2": "C_ITEM.COND_VALUE", "cond_atr2": "C_ITEM.COND_ATR"}
        dat = daedalus.Dat(out)
        checked = 0
        for w, row in table.items():
            if w not in dat.index:
                continue
            eff = self.effective(out, w)
            for k, v in row.items():
                self.assertEqual(eff.get(names[k]), v, "%s %s" % (w, k))
            checked += 1
        self.assertGreaterEqual(checked, 120)
        both = xp_patch.patch(open(src, "rb").read(), 5)
        both, _ = weapon_patch.revert(both, table)
        self.assertEqual(xp_patch.multiplier(both), 5)


class ImgDiffTests(unittest.TestCase):
    """tools/imgdiff.py compares a GOG-wrapper snapshot with a d3d12 one (24/32-bit BMP, either row order)."""

    def write(self, d, name, w, h, px, bpp=24, top_down=False):
        path = os.path.join(d, name)
        row = (w * (bpp // 8) + 3) & ~3
        data = bytearray()
        rows = range(h) if top_down else range(h - 1, -1, -1)
        for y in rows:
            line = bytearray()
            for x in range(w):
                r, g, b = px[y * w + x]
                line += bytes([b, g, r]) + (b"\xff" if bpp == 32 else b"")
            data += line + bytes(row - len(line))
        hdr = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54)
        info = struct.pack("<IiiHHIIiiII", 40, w, -h if top_down else h, 1, bpp, 0, len(data), 0, 0, 0, 0)
        with open(path, "wb") as f:
            f.write(hdr + info + data)
        return path

    def test_identical_images_have_zero_error(self):
        with tempfile.TemporaryDirectory() as d:
            px = [(x * 10, y * 20, 7) for y in range(4) for x in range(6)]
            a = self.write(d, "a.bmp", 6, 4, px)
            b = self.write(d, "b.bmp", 6, 4, px, bpp=32, top_down=True)
            r = imgdiff.compare(a, b, grid=2)
            self.assertEqual(r["mean"], 0.0)
            self.assertEqual(r["regions"], [[0.0, 0.0], [0.0, 0.0]])

    def test_difference_is_located_by_region(self):
        with tempfile.TemporaryDirectory() as d:
            pa = [(100, 100, 100)] * 16
            pb = list(pa)
            pb[3] = (130, 100, 100)   # top-right pixel, red +30
            a = self.write(d, "a.bmp", 4, 4, pa)
            b = self.write(d, "b.bmp", 4, 4, pb)
            out = os.path.join(d, "diff.bmp")
            r = imgdiff.compare(a, b, grid=2, out=out)
            self.assertAlmostEqual(r["regions"][0][1], 30 / 3 / 4)   # per-channel mean over the top-right quarter
            self.assertEqual(r["regions"][0][0], 0.0)
            self.assertEqual(r["regions"][1][1], 0.0)
            self.assertAlmostEqual(r["mean"], 30 / 3 / 16)
            w, h, px = imgdiff.read_bmp(out)
            self.assertEqual((w, h), (4, 4))
            self.assertGreater(px[3][0], 0)
            self.assertEqual(px[0], (0, 0, 0))

    def test_size_mismatch_is_scaled_to_the_first(self):
        with tempfile.TemporaryDirectory() as d:
            a = self.write(d, "a.bmp", 4, 4, [(50, 60, 70)] * 16)
            b = self.write(d, "b.bmp", 8, 8, [(50, 60, 70)] * 64)
            r = imgdiff.compare(a, b, grid=1)
            self.assertEqual(r["mean"], 0.0)
            self.assertTrue(r["scaled"])

    def test_imgdiff_model_mask(self):
        # two images that differ only in the bottom-right quarter; the snapshot's -light.csv lists two models,
        # one of them drawn twice (its boxes are merged)
        with tempfile.TemporaryDirectory() as d:
            pa = [(100, 100, 100)] * 64
            pb = [(100, 100, 100) if x < 4 or y < 4 else (160, 100, 100) for y in range(8) for x in range(8)]
            a = self.write(d, "a.bmp", 8, 8, pa)
            b = self.write(d, "b.bmp", 8, 8, pb)
            csv = os.path.join(d, "x-light.csv")
            with open(csv, "w") as f:
                f.write("#vob,1,2,fvf 112\n")
                f.write("#model,0A00,HUMANS.MDS,g2render,0,0,4,4\n")
                f.write("#model,0B00,SHEEP.MDS,game,4,4,6,8\n")
                f.write("#model,0B00,SHEEP.MDS,game,6,4,8,8\n")
                f.write("other line\n")
            boxes = imgdiff.model_boxes(csv)
            self.assertEqual(boxes["0B00"]["box"], (4, 4, 8, 8))
            self.assertEqual(boxes["0A00"]["name"], "HUMANS.MDS")
            r = imgdiff.compare_models(a, b, boxes)
            self.assertEqual(r["0A00"]["mean"], 0.0)
            self.assertAlmostEqual(r["0B00"]["mean"], 60 / 3)
            self.assertEqual(r["0B00"]["drawnBy"], "game")
            self.assertEqual(r["0B00"]["pixels"], 16)


class CliTests(unittest.TestCase):
    """install.bat runs every tool as `python -I tools/<x>.py`; -I drops the script dir from sys.path."""
    def test_tools_run_isolated(self):
        import subprocess
        for tool in ("exeinfo", "laa", "backup", "verify_addresses", "xp_patch", "weapon_patch", "script_patch", "gen_classic_weapons", "imgdiff"):
            r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", tool + ".py")],
                               capture_output=True, text=True, cwd=os.environ.get("TEMP", HERE))
            self.assertNotIn("ModuleNotFoundError", r.stderr, tool)

class VobMeshDumpTests(unittest.TestCase):
    @staticmethod
    def _write(path):
        body = struct.pack("<2I", 0xABC0, 4)
        body += struct.pack("<12f", 0, 0, 0, 100, 0, 0, 100, 100, 0, 0, 100, 0)
        body += struct.pack("<12f", *([0, 0, 1] * 4))
        body += struct.pack("<I", 1)
        body += struct.pack("<I", 0x5150) + b"ROCK.TGA".ljust(64, b"\0")
        body += struct.pack("<I", 2) + struct.pack("<6H", 0, 1, 2, 0, 2, 3)
        body += struct.pack("<I", 4)
        for i in range(4):
            body += struct.pack("<5fHH", 0, 0, 1, float(i in (1, 2)), float(i >= 2), 3 - i, 0)
        with open(path, "wb") as f:
            f.write(b"G2VM" + struct.pack("<2I", 1, 1) + body)

    def test_reads_header_and_mesh(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "m.bin")
            self._write(path)
            meshes = vobmesh_dump.read(path)
            self.assertEqual(len(meshes), 1)
            m = meshes[0]
            self.assertEqual(m["visual"], 0xABC0)
            self.assertEqual(len(m["pos"]), 4)
            self.assertEqual(m["subs"][0]["texture"], "ROCK.TGA")
            self.assertEqual(m["subs"][0]["tris"][1], (0, 2, 3))
            self.assertEqual(m["subs"][0]["wedges"][1]["pos"], 2)
            s = vobmesh_dump.summary(meshes)
            self.assertIn("meshes 1", s)
            self.assertIn("bad indices 0", s)
            obj = os.path.join(d, "m.obj")
            vobmesh_dump.write_obj(m, obj)
            self.assertIn("f ", open(obj).read())


class WorldDumpTests(unittest.TestCase):
    @staticmethod
    def _write(path):
        polys = b""
        for mi, n, lm in ((0, 3, 0), (1, 4, 0x1234)):
            polys += struct.pack("<3I", mi, n, lm) + struct.pack("<9f", *range(9)) + struct.pack("<I", 0x99)
            for v in range(n):
                polys += struct.pack("<8fI", v, 0, v * 2, 0, 1, 0, v * 0.5, 1, 0xFF808080)
        mats = b""
        for i, (name, tex) in enumerate(((b"STONE", b"STONE.TGA"), (b"WATER", b"WATER.TGA"))):
            mats += struct.pack("<5I", 0x100 + i, 0x200 + i, 0xFFFFFFFF, 1 if i else 0, 0) + name.ljust(64, b"\0") + tex.ljust(64, b"\0")
        with open(path, "wb") as f:
            f.write(b"G2WD" + struct.pack("<3I", 1, 2, 2) + polys + mats)

    def test_reads_header_and_polys(self):
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "w.bin")
            self._write(path)
            w = world_dump.read(path)
            self.assertEqual(len(w["polys"]), 2)
            self.assertEqual(len(w["materials"]), 2)
            self.assertEqual(w["polys"][1]["n"], 4)
            self.assertEqual(w["polys"][1]["lightmap"], 0x1234)
            self.assertEqual(w["polys"][0]["verts"][2]["pos"], (2.0, 0.0, 4.0))
            self.assertEqual(w["materials"][1]["texture"], "WATER.TGA")
            s = world_dump.summary(w)
            self.assertIn("polygons 2", s)
            self.assertIn("with lightmap 1", s)
            obj = os.path.join(d, "w.obj")
            world_dump.write_obj(w, obj)
            text = open(obj).read()
            lines = text.splitlines()
            self.assertEqual(sum(1 for l in lines if l.startswith("v ")), 7)
            self.assertEqual(sum(1 for l in lines if l.startswith("f ")), 2)


if __name__ == "__main__":
    unittest.main()
