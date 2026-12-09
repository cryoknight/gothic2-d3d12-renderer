"""One-time backups of game files and save games.

CLI: python -I tools/backup.py once <src> <dst>
     python -I tools/backup.py saves <saves_dir> <out_dir>
"""
import os
import shutil
import sys
import time
import zipfile


def backup_once(src, dst):
    """Copy src to dst unless dst already exists. Returns True if a copy was made."""
    if os.path.exists(dst):
        return False
    shutil.copy2(src, dst)
    return True


def zip_saves(saves_dir, out_dir):
    """Zip the whole saves folder into out_dir/saves-YYYYMMDD-HHMMSS.zip and return its path."""
    os.makedirs(out_dir, exist_ok=True)
    path = os.path.join(out_dir, time.strftime("saves-%Y%m%d-%H%M%S.zip"))
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for root, _, files in os.walk(saves_dir):
            for name in files:
                full = os.path.join(root, name)
                z.write(full, os.path.relpath(full, saves_dir).replace(os.sep, "/"))
    return path


def main(argv):
    if len(argv) == 4 and argv[1] == "once":
        print(("copied " if backup_once(argv[2], argv[3]) else "exists, kept ") + argv[3])
        return 0
    if len(argv) == 4 and argv[1] == "saves":
        print(zip_saves(argv[2], argv[3]))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
