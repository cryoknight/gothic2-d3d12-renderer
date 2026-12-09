"""Apply gameplay patches to GOTHIC.DAT, always starting from the untouched original (GOTHIC.DAT.orig-backup).

CLI: python -I tools/script_patch.py apply [--xp N] [--classic-weapons] [GOTHIC.DAT]
     python -I tools/script_patch.py status [GOTHIC.DAT]
apply with no options restores the original. Every apply states the full set of patches wanted.
Close the game first; GOG "verify files" restores the original, after which apply must be run again.
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import weapon_patch  # noqa: E402
import xp_patch  # noqa: E402

DEFAULT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "_work", "Data", "Scripts",
                       "_compiled", "GOTHIC.DAT")


def build(orig, xp, classic_weapons):
    data = orig
    if xp > 1:
        data = xp_patch.patch(data, xp)
    if classic_weapons:
        data, _ = weapon_patch.revert(data, weapon_patch.load_table())
    return data


def status(data):
    weapons = "classic" if not weapon_patch.revert(data, weapon_patch.load_table())[1] else "night of the raven"
    return "xp multiplier = %d, weapons = %s" % (xp_patch.multiplier(data), weapons)


def main(argv):
    args = argv[1:]
    if not args or args[0] not in ("apply", "status"):
        print(__doc__)
        return 2
    cmd, args = args[0], args[1:]
    xp, classic = 1, False
    if "--xp" in args:
        i = args.index("--xp")
        xp = int(args[i + 1])
        del args[i:i + 2]
    if "--classic-weapons" in args:
        classic = True
        args.remove("--classic-weapons")
    path = args[0] if args else DEFAULT
    if cmd == "status":
        print(status(open(path, "rb").read()))
        return 0
    backup = path + ".orig-backup"
    if not os.path.exists(backup):
        cur = open(path, "rb").read()
        if xp_patch.multiplier(cur) != 1:
            print("%s is already patched and has no backup - restore it with GOG verify first" % path)
            return 1
        shutil.copy2(path, backup)
    data = build(open(backup, "rb").read(), xp, classic)
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    os.replace(tmp, path)
    print(status(data))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
