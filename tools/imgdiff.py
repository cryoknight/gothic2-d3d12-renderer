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


def model_boxes(csv_path):
    """The #model rows of a snapshot's -light.csv (#model,id,name,drawnBy,x0,y0,x1,y1; one per draw): per model id,
    its name, who drew it, and the union of its draws' screen boxes (pixels, x1/y1 exclusive)."""
    out = {}
    with open(csv_path, "r", errors="replace") as f:
        for line in f:
            p = line.strip().split(",")
            if len(p) < 8 or p[0] != "#model":
                continue
            try:
                b = tuple(int(round(float(v))) for v in p[4:8])
            except ValueError:
                continue
            m = out.get(p[1])
            if m is None:
                out[p[1]] = {"name": p[2], "drawnBy": p[3], "box": b}
            else:
                o = m["box"]
                m["box"] = (min(o[0], b[0]), min(o[1], b[1]), max(o[2], b[2]), max(o[3], b[3]))
    return out


def compare_models(path_a, path_b, boxes):
    """Mean per-channel error inside each model's screen box (see model_boxes)."""
    wa, ha, pa = read_bmp(path_a)
    wb, hb, pb = read_bmp(path_b)
    if (wa, ha) != (wb, hb):
        pb = [pb[(y * hb // ha) * wb + x * wb // wa] for y in range(ha) for x in range(wa)]
    out = {}
    for mid, m in boxes.items():
        x0, y0, x1, y1 = m["box"]
        x0, y0, x1, y1 = max(0, x0), max(0, y0), min(wa, x1), min(ha, y1)
        total, n = 0.0, 0
        for y in range(y0, y1):
            for x in range(x0, x1):
                a, b = pa[y * wa + x], pb[y * wa + x]
                total += sum(abs(a[i] - b[i]) for i in range(3)) / 3.0
                n += 1
        out[mid] = {"name": m["name"], "drawnBy": m["drawnBy"], "box": (x0, y0, x1, y1), "pixels": n,
                    "mean": total / n if n else 0.0}
    return out


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("reference")
    ap.add_argument("test")
    ap.add_argument("--grid", type=int, default=4)
    ap.add_argument("--out")
    ap.add_argument("--models", help="a snapshot's -light.csv: also report the error inside each model's screen box")
    if not argv:
        ap.print_usage()
        return 2
    a = ap.parse_args(argv)
    r = compare(a.reference, a.test, a.grid, a.out)
    print(f"size {r['size'][0]}x{r['size'][1]}{' (test image scaled)' if r['scaled'] else ''}  mean error {r['mean']:.2f}")
    for row in r["regions"]:
        print("  " + " ".join(f"{v:6.2f}" for v in row))
    if a.models:
        for mid, m in sorted(compare_models(a.reference, a.test, model_boxes(a.models)).items(), key=lambda kv: -kv[1]["mean"]):
            print(f"  model {mid} {m['name']:<20} {m['drawnBy']:<8} box {m['box']} error {m['mean']:.2f}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
