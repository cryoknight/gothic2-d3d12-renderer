"""Multiply every experience reward in Gothic II by patching the compiled scripts (GOTHIC.DAT).

All rewards (kills, quests, events) go through the script function B_GivePlayerXP(var int add_xp). Its
first two instructions (PUSHV add_xp; MOVI - storing the argument) are replaced by a jump to code appended
at the end of the bytecode, which stores the argument, multiplies it (add_xp *= N) and jumps back. Nothing
in the original bytecode moves, so every other address in the file stays valid.

CLI: python -I tools/xp_patch.py set <N> [GOTHIC.DAT]   (N=1 restores the original)
     python -I tools/xp_patch.py status [GOTHIC.DAT]
The original is kept once as GOTHIC.DAT.orig-backup; every patch is made from it.
"""
import os
import shutil
import struct
import sys

OP_MOVI, OP_MULMOVI, OP_NOP, OP_RET = 9, 21, 45, 60
OP_CALL, OP_CALLEXT, OP_PUSHI, OP_PUSHV, OP_PUSHVI, OP_JMP, OP_JZ, OP_SETINST = 61, 62, 64, 65, 67, 75, 76, 80
OP_PUSHVV = 245
ARG4 = {OP_CALL, OP_CALLEXT, OP_PUSHI, OP_PUSHV, OP_PUSHVI, OP_JMP, OP_JZ, OP_SETINST}
T_FLOAT, T_INT, T_STRING, T_CLASS, T_FUNC, T_PROTO, T_INST = 1, 2, 3, 4, 5, 6, 7
F_CLASSVAR, F_EXTERNAL = 4, 8
FUNC = "B_GIVEPLAYERXP"


class Dat:
    """Parsed GOTHIC.DAT: symbol names/types/addresses and where the bytecode lives."""

    def __init__(self, data):
        self.data = bytes(data)
        d = self.data
        p = 1
        n = struct.unpack_from("<I", d, p)[0]
        p += 4 + 4 * n
        self.names, self.types, self.counts, self.addr = [], [], [], []
        for _ in range(n):
            named = struct.unpack_from("<I", d, p)[0]
            p += 4
            name = ""
            if named:
                e = d.index(b"\n", p)
                name = d[p:e].decode("latin1")
                p = e + 1
            _, bits = struct.unpack_from("<II", d, p)
            p += 8 + 20
            count, typ, flags = bits & 0xFFF, (bits >> 12) & 0xF, (bits >> 16) & 0x3F
            a = None
            if not flags & F_CLASSVAR:
                if typ in (T_FLOAT, T_INT):
                    p += 4 * count
                elif typ == T_STRING:
                    for _ in range(count):
                        p = d.index(b"\n", p) + 1
                elif typ == T_CLASS:
                    p += 4
                elif typ in (T_FUNC, T_PROTO, T_INST):
                    a = struct.unpack_from("<I", d, p)[0]
                    p += 4
            p += 4  # parent
            self.names.append(name)
            self.types.append(typ)
            self.counts.append(count)
            self.addr.append(a if not flags & F_EXTERNAL else None)
        self.size_off = p
        self.stack_size = struct.unpack_from("<I", d, p)[0]
        self.code_off = p + 4
        if self.code_off + self.stack_size != len(d):
            raise ValueError("bytecode does not end at the end of the file")
        self.index = {nm: i for i, nm in enumerate(self.names)}

    @property
    def code(self):
        return self.data[self.code_off:]

    def func(self, name):
        i = self.index[name]
        return i, self.addr[i]


def _ins(op, arg=None):
    return bytes([op]) + (struct.pack("<I", arg) if arg is not None else b"")


def multiplier(data):
    """1 if B_GivePlayerXP is unpatched, else the multiplier its jump target applies."""
    dat = Dat(data)
    i, a = dat.func(FUNC)
    code = dat.code
    if code[a] != OP_JMP:
        return 1
    cave = struct.unpack_from("<I", code, a + 1)[0]
    if code[cave + 6] != OP_PUSHI:
        raise ValueError("B_GivePlayerXP jumps somewhere this tool did not write")
    return struct.unpack_from("<i", code, cave + 7)[0]


def patch(data, n):
    """Return a copy of an unpatched GOTHIC.DAT whose B_GivePlayerXP multiplies its argument by n."""
    if n < 1:
        raise ValueError("multiplier must be >= 1")
    dat = Dat(data)
    i, a = dat.func(FUNC)
    if dat.counts[i] != 1:
        raise ValueError("%s has %d parameters, expected 1" % (FUNC, dat.counts[i]))
    param = i + 1
    code = dat.code
    expect = _ins(OP_PUSHV, param) + _ins(OP_MOVI)
    if code[a:a + 6] != expect:
        raise ValueError("%s does not start with PUSHV %s; MOVI (already patched or different scripts)"
                         % (FUNC, dat.names[param]))
    if n == 1:
        return dat.data
    cave = dat.stack_size
    extra = (expect + _ins(OP_PUSHI, n) + _ins(OP_PUSHV, param) + _ins(OP_MULMOVI) + _ins(OP_JMP, a + 6))
    out = bytearray(dat.data)
    entry = dat.code_off + a
    out[entry:entry + 6] = _ins(OP_JMP, cave) + _ins(OP_NOP)
    out += extra
    struct.pack_into("<I", out, dat.size_off, dat.stack_size + len(extra))
    return bytes(out)


def main(argv):
    if len(argv) < 2 or argv[1] not in ("set", "status"):
        print(__doc__)
        return 2
    here = os.path.dirname(os.path.abspath(__file__))
    default = os.path.join(here, "..", "..", "_work", "Data", "Scripts", "_compiled", "GOTHIC.DAT")
    if argv[1] == "status":
        path = argv[2] if len(argv) > 2 else default
        print("xp multiplier = %d" % multiplier(open(path, "rb").read()))
        return 0
    n = int(argv[2])
    path = argv[3] if len(argv) > 3 else default
    backup = path + ".orig-backup"
    if not os.path.exists(backup):
        if multiplier(open(path, "rb").read()) != 1:
            print("%s is already patched and no backup exists - restore it (GOG verify) first" % path)
            return 1
        shutil.copy2(path, backup)
    patched = patch(open(backup, "rb").read(), n)
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(patched)
    os.replace(tmp, path)
    print("xp multiplier = %d (%s)" % (multiplier(patched), path))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
