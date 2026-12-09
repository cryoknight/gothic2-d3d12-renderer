"""Compare two snapshots (BMP, 24/32-bit): mean absolute error overall and per region, plus a difference image.

python -I tools/imgdiff.py reference.bmp test.bmp [--grid N] [--out diff.bmp]

Errors are per channel (0..255), averaged over pixels. The second image is scaled (nearest) to the first when
their sizes differ. The difference image shows |a - b| x 4 per channel.
"""
import argparse
import struct
import sys


def read_bmp(path):
    """Returns (w, h, pixels) with pixels as (r, g, b) tuples, rows top first."""
    with open(path, "rb") as f:
        d = f.read()
    if d[:2] != b"BM":
        raise ValueError(f"{path}: not a BMP")
    off = struct.unpack_from("<I", d, 10)[0]
    w, h = struct.unpack_from("<ii", d, 18)
    bpp, comp = struct.unpack_from("<HI", d, 28)
    if bpp not in (24, 32) or comp not in (0, 3):
        raise ValueError(f"{path}: {bpp}-bit compression {comp} not supported")
    top_down = h < 0
    h = abs(h)
    step = bpp // 8
    row = (w * step + 3) & ~3
    px = [None] * (w * h)
    for y in range(h):
        src = off + (y if top_down else h - 1 - y) * row
        for x in range(w):
            b, g, r = d[src + x * step: src + x * step + 3]
            px[y * w + x] = (r, g, b)
    return w, h, px


def write_bmp(path, w, h, px):
    row = (w * 3 + 3) & ~3
    data = bytearray()
    for y in range(h - 1, -1, -1):
        line = bytearray()
        for x in range(w):
            r, g, b = px[y * w + x]
            line += bytes((b, g, r))
        data += line + bytes(row - len(line))
    hdr = struct.pack("<2sIHHI", b"BM", 54 + len(data), 0, 0, 54)
    info = struct.pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, len(data), 2835, 2835, 0, 0)
    with open(path, "wb") as f:
        f.write(hdr + info + data)


def compare(path_a, path_b, grid=4, out=None):
    wa, ha, pa = read_bmp(path_a)
    wb, hb, pb = read_bmp(path_b)
    scaled = (wa, ha) != (wb, hb)
    if scaled:
        pb = [pb[(y * hb // ha) * wb + x * wb // wa] for y in range(ha) for x in range(wa)]
    sums = [[0.0] * grid for _ in range(grid)]
    counts = [[0] * grid for _ in range(grid)]
    total = 0.0
    diff = []
    for y in range(ha):
        gy = y * grid // ha
        for x in range(wa):
            gx = x * grid // wa
            a, b = pa[y * wa + x], pb[y * wa + x]
            d = [abs(a[i] - b[i]) for i in range(3)]
            e = sum(d) / 3.0
            sums[gy][gx] += e
            counts[gy][gx] += 1
            total += e
            diff.append(tuple(min(255, v * 4) for v in d))
    regions = [[sums[j][i] / counts[j][i] if counts[j][i] else 0.0 for i in range(grid)] for j in range(grid)]
    if out:
        write_bmp(out, wa, ha, diff)
    return {"mean": total / (wa * ha), "regions": regions, "scaled": scaled, "size": (wa, ha)}


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("reference")
    ap.add_argument("test")
    ap.add_argument("--grid", type=int, default=4)
    ap.add_argument("--out")
    if not argv:
        ap.print_usage()
        return 2
    a = ap.parse_args(argv)
    r = compare(a.reference, a.test, a.grid, a.out)
    print(f"size {r['size'][0]}x{r['size'][1]}{' (test image scaled)' if r['scaled'] else ''}  mean error {r['mean']:.2f}")
    for row in r["regions"]:
        print("  " + " ".join(f"{v:6.2f}" for v in row))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
