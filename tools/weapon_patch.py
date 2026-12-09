"""Revert weapon damage and requirements in GOTHIC.DAT to original (pre-Night of the Raven) Gothic II values.

Table: tools/data/g2_classic_weapons.json (built by gen_classic_weapons.py). For every weapon in the table
that exists in the game, each of damageTotal, cond_value[2] and cond_atr[2] is set where the weapon's own
instance code reads it:
- a named constant (DAMAGE_x / CONDITION_x) gets the original value. Weapons that share the constant,
  including expansion weapons, keep sharing it (user's ruling, 2026-12-09: consistent stats).
- a literal (PUSHI n) is rewritten in place.
- the requirement attribute (PUSHV ATR_x) is pointed at the original attribute (crossbows: dexterity).
Weapons not in the table (expansion-only) are not touched otherwise. Every change keeps the file size.
"""
import json
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from daedalus import Dat, OP_MOVI, OP_PUSHI, OP_PUSHV, OP_PUSHVV  # noqa: E402

TABLE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data", "g2_classic_weapons.json")
FIELD = {("C_ITEM.DAMAGETOTAL", None): "damageTotal", ("C_ITEM.COND_VALUE", 2): "cond_value2",
         ("C_ITEM.COND_ATR", 2): "cond_atr2"}


def load_table(path=TABLE):
    return json.load(open(path))["weapons"]


def revert(data, table):
    """Return (patched bytes, report lines). report is empty when nothing needed changing."""
    dat = Dat(data)
    out = bytearray(dat.data)
    report, const_target = [], {}
    for weapon in sorted(table):
        if weapon not in dat.index or dat.addr[dat.index[weapon]] is None:
            continue
        want = table[weapon]
        prev = []   # (pc, op, arg, idx) of the instructions before the current one
        for pc, op, arg, idx in dat.instructions(dat.addr[dat.index[weapon]]):
            if op == OP_MOVI and len(prev) >= 2:
                (vpc, vop, varg, _), (_, rop, rarg, ridx) = prev[-2], prev[-1]
                key = None
                if rop in (OP_PUSHV, OP_PUSHVV):
                    key = FIELD.get((dat.names[rarg], ridx if rop == OP_PUSHVV else None))
                if key and key in want:
                    _apply(dat, out, weapon, key, want[key], vpc, vop, varg, const_target, report)
            prev.append((pc, op, arg, idx))
    return bytes(out), report


def _apply(dat, out, weapon, key, value, vpc, vop, varg, const_target, report):
    at = dat.code_off + vpc + 1
    if key == "cond_atr2":
        if vop != OP_PUSHV:
            report.append("%s %s: not a PUSHV, left as is" % (weapon, key))
            return
        if dat.names[varg] != value:
            out[at:at + 4] = struct.pack("<i", dat.index[value])
            report.append("%s %s: %s -> %s" % (weapon, key, dat.names[varg], value))
        return
    if vop == OP_PUSHI:
        if varg != value:
            out[at:at + 4] = struct.pack("<i", value)
            report.append("%s %s: %d -> %d" % (weapon, key, varg, value))
        return
    if vop != OP_PUSHV or varg not in dat.int_off:
        report.append("%s %s: operand is not a constant or literal, left as is" % (weapon, key))
        return
    name = dat.names[varg]
    if name in const_target and const_target[name][1] != value:
        report.append("CONFLICT %s: %s wants %d, %s already set %d - kept %d"
                      % (name, weapon, value, const_target[name][0], const_target[name][1], const_target[name][1]))
        return
    const_target[name] = (weapon, value)
    off = dat.int_off[varg]
    old = struct.unpack_from("<i", out, off)[0]
    if old != value:
        struct.pack_into("<i", out, off, value)
        report.append("%s %s (%s): %d -> %d" % (weapon, key, name, old, value))
