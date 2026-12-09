"""Multiply every experience reward in Gothic II by patching the compiled scripts (GOTHIC.DAT).

All rewards (kills, quests, events) go through the script function B_GivePlayerXP(var int add_xp). Its
first two instructions (PUSHV add_xp; MOVI - storing the argument) are replaced by a jump to code appended
at the end of the bytecode, which stores the argument, multiplies it (add_xp *= N) and jumps back. Nothing
in the original bytecode moves, so every other address in the file stays valid.

Library only: tools/script_patch.py applies it.
"""
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from daedalus import *  # noqa: F401,F403 (opcodes, Dat)
FUNC = "B_GIVEPLAYERXP"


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


if __name__ == "__main__":
    print("Use tools/script_patch.py (it applies XP and weapon patches together from the backup).")
    sys.exit(2)
