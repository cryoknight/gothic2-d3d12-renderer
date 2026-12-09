"""Build tools/data/g2_classic_weapons.json from the original (pre-Night of the Raven) Gothic II item scripts.

Source used: github.com/auronen/Gothic-2-vanilla-localization, Scripts/Content/Items/*.d (its NotR sibling
auronen/Gothic-2-localization matches all 558 weapon constants in the GOG GOTHIC.DAT exactly).

CLI: python -I tools/gen_classic_weapons.py <dir with the vanilla Items/*.d files> <source commit>
Per C_Item instance that sets damageTotal: {"damageTotal": int, "cond_value2": int, "cond_atr2": "ATR_..."}.
"""
import glob
import json
import os
import re
import sys

FIELDS = {"damagetotal": "damageTotal", "cond_value[2]": "cond_value2", "cond_atr[2]": "cond_atr2"}


def parse(texts):
    consts = {}
    for t in texts:
        for m in re.finditer(r"(?im)^\s*const\s+int\s+(\w+)\s*=\s*(-?\d+)\s*;", t):
            consts[m.group(1).upper()] = int(m.group(2))
    out, problems = {}, []
    for t in texts:
        t = re.sub(r"//[^\n]*", "", t)
        for m in re.finditer(r"(?is)\binstance\s+(\w+)\s*\(\s*C_Item\s*\)\s*\{(.*?)\n\s*\}", t):
            name, body, row = m.group(1).upper(), m.group(2), {}
            for fm in re.finditer(r"(?i)\b(damageTotal|cond_value\s*\[\s*2\s*\]|cond_atr\s*\[\s*2\s*\])\s*=\s*([^;]+);", body):
                key = FIELDS[re.sub(r"\s", "", fm.group(1)).lower()]
                expr = fm.group(2).strip()
                if key == "cond_atr2":
                    row[key] = expr.upper()
                elif re.fullmatch(r"-?\d+", expr):
                    row[key] = int(expr)
                elif expr.upper() in consts:
                    row[key] = consts[expr.upper()]
                else:
                    problems.append("%s.%s = %s" % (name, key, expr))
            flag = re.search(r"(?i)\bmainflag\s*=\s*(\w+)\s*;", body)
            if flag and flag.group(1).upper() in ("ITEM_KAT_NF", "ITEM_KAT_FF") and "damageTotal" in row:
                out[name] = row
            else:
                problems[:] = [q for q in problems if not q.startswith(name + ".")]
    return out, problems


def main(argv):
    src, commit = argv[1], argv[2]
    texts = [open(p, encoding="latin1").read() for p in sorted(glob.glob(os.path.join(src, "*.d")))]
    table, problems = parse(texts)
    for p in problems:
        print("unresolved:", p)
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, "data", "g2_classic_weapons.json")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w") as f:
        json.dump({"source": "https://github.com/auronen/Gothic-2-vanilla-localization", "commit": commit,
                   "weapons": table}, f, indent=1, sort_keys=True)
    print("%d weapons -> %s" % (len(table), out))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
