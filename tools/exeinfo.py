"""Identify a Gothic2.exe build by its PE header checksum.

CLI: python -I tools/exeinfo.py <exe>
"""
import struct
import sys

BUILDS = {
    0x008A3E89: "g2_26fix",
    0x008A3EA9: "g2_26fix_4gb",
    0x008AE133: "g2_27_gog",
}
IMAGE_FILE_LARGE_ADDRESS_AWARE = 0x0020


def pe_header_offsets(data):
    """Return (offset of FileHeader.Characteristics, offset of OptionalHeader.CheckSum)."""
    if data[:2] != b"MZ":
        raise ValueError("not an MZ executable")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("no PE signature")
    if struct.unpack_from("<H", data, pe + 24)[0] != 0x10B:
        raise ValueError("not a PE32 image")
    return pe + 4 + 18, pe + 24 + 64


def identify(path):
    with open(path, "rb") as f:
        data = f.read()
    chars_off, sum_off = pe_header_offsets(data)
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    checksum = struct.unpack_from("<I", data, sum_off)[0]
    chars = struct.unpack_from("<H", data, chars_off)[0]
    return {
        "checksum": checksum,
        "timestamp": struct.unpack_from("<I", data, pe + 8)[0],
        "laa": bool(chars & IMAGE_FILE_LARGE_ADDRESS_AWARE),
        "build": BUILDS.get(checksum, "unknown"),
    }


def main(argv):
    if len(argv) != 2:
        print("usage: exeinfo.py <exe>")
        return 2
    i = identify(argv[1])
    print("build=%s checksum=0x%08X timestamp=0x%08X laa=%d"
          % (i["build"], i["checksum"], i["timestamp"], i["laa"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
