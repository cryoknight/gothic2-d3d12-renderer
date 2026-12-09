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
import verify_addresses  # noqa: E402
import xp_patch  # noqa: E402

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


def make_image(code_at):
    """PE32 with one .text section at RVA 0x1000 (file offset 0x400). code_at: {va: bytes}."""
    d = bytearray(make_pe(size=0x400 + 0x1000))
    struct.pack_into("<H", d, E_LFANEW + 6, 1)                    # NumberOfSections
    struct.pack_into("<I", d, E_LFANEW + 24 + 28, 0x400000)       # ImageBase
    sec = E_LFANEW + 24 + 0xE0
    d[sec:sec + 8] = b".text\0\0\0"
    struct.pack_into("<IIII", d, sec + 8, 0x1000, 0x1000, 0x1000, 0x400)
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
        self.assertEqual(len(verify_addresses.HOOKED_FUNCTIONS), 6)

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


class CliTests(unittest.TestCase):
    """install.bat runs every tool as `python -I tools/<x>.py`; -I drops the script dir from sys.path."""
    def test_tools_run_isolated(self):
        import subprocess
        for tool in ("exeinfo", "laa", "backup", "verify_addresses", "xp_patch"):
            r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "tools", tool + ".py")],
                               capture_output=True, text=True, cwd=os.environ.get("TEMP", HERE))
            self.assertNotIn("ModuleNotFoundError", r.stderr, tool)


if __name__ == "__main__":
    unittest.main()
