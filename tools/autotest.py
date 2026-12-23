"""Runs the game unattended with a script (src/autotest.h) and collects its snapshots as PNGs.

CLI: python -I tools/autotest.py <script.txt> <out dir> [--timeout seconds]
The game's window opens off the screen, never takes the focus, and nothing is saved. Only the process started here is
stopped when it takes too long.
"""
import glob
import os
import struct
import subprocess
import sys
import time
import zlib


def bmp_to_png(src, dst, half=False):
    d = open(src, "rb").read()
    off, = struct.unpack_from("<I", d, 10)
    w, h = struct.unpack_from("<ii", d, 18)
    row = (w * 3 + 3) & ~3
    out = bytearray()
    step = 2 if half else 1
    for y in range(0, h, step):
        r = d[off + (h - 1 - y) * row:][:w * 3]
        line = bytearray(w // step * 3)
        for c in range(3):
            line[c::3] = r[2 - c::3 * step][:w // step]
        out += b"\0" + line

    def chunk(t, b):
        return struct.pack(">I", len(b)) + t + b + struct.pack(">I", zlib.crc32(t + b))
    head = struct.pack(">IIBBBBB", w // step, len(range(0, h, step)), 8, 2, 0, 0, 0)
    open(dst, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(bytes(out), 6)) + chunk(b"IEND", b""))


def main():
    script, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    timeout = float(sys.argv[sys.argv.index("--timeout") + 1]) if "--timeout" in sys.argv else 150
    system = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "system"))
    if b"gothic2.exe" in subprocess.run(["tasklist", "/FI", "IMAGENAME eq Gothic2.exe"], capture_output=True).stdout.lower():
        sys.exit("Gothic2.exe is already running - not started")
    os.makedirs(out, exist_ok=True)
    snaps = os.path.join(system, "gothic_d3d12_snapshots")
    before = set(glob.glob(os.path.join(snaps, "*.bmp")))
    si = subprocess.STARTUPINFO(dwFlags=subprocess.STARTF_USESHOWWINDOW, wShowWindow=4)   # SW_SHOWNOACTIVATE
    p = subprocess.Popen([os.path.join(system, "Gothic2.exe"), "-znosound"], cwd=system, env=dict(os.environ, G2_AUTOTEST=script), startupinfo=si)
    t0 = time.time()
    try:
        p.wait(timeout)
        print("exit code %s after %.0f s" % (p.returncode, time.time() - t0))
    except subprocess.TimeoutExpired:
        p.kill()
        p.wait()
        print("stopped after %.0f s: the script did not finish" % timeout)
    for i, f in enumerate(sorted(set(glob.glob(os.path.join(snaps, "*.bmp"))) - before)):
        dst = os.path.join(out, "%02d-%s.png" % (i, os.path.basename(f)[16:-4]))
        bmp_to_png(f, dst)
        print(dst)


if __name__ == "__main__":
    main()
