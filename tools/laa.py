"""Set or clear the Large Address Aware (4GB) flag of a 32-bit exe and fix its PE checksum.

CLI: python -I tools/laa.py on|off|status <exe>
"""
import os
import struct
import sys

# `python -I` leaves the script's own folder off sys.path; sibling modules live there.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import exeinfo  # noqa: E402

LAA = exeinfo.IMAGE_FILE_LARGE_ADDRESS_AWARE


def pe_checksum(data, checksum_offset):
    """Windows PE checksum (same result as imagehlp's MapFileAndCheckSum)."""
    length = len(data)
    padded = data + b"\0" if length % 2 else data
    words = struct.unpack("<%dH" % (len(padded) // 2), padded)
    skip = checksum_offset // 2
    total = 0
    for i, w in enumerate(words):
        if i == skip or i == skip + 1:
            continue
        total += w
        total = (total & 0xFFFF) + (total >> 16)
    return ((total & 0xFFFF) + length) & 0xFFFFFFFF


def set_laa(path, enable):
    """Set (enable=True) or clear the LAA flag, rewrite the checksum, return the new checksum."""
    with open(path, "rb") as f:
        data = bytearray(f.read())
    chars_off, sum_off = exeinfo.pe_header_offsets(data)
    chars = struct.unpack_from("<H", data, chars_off)[0]
    chars = chars | LAA if enable else chars & ~LAA
    struct.pack_into("<H", data, chars_off, chars)
    checksum = pe_checksum(bytes(data), sum_off)
    struct.pack_into("<I", data, sum_off, checksum)
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(data)
    try:
        os.replace(tmp, path)   # the exe is either old or new, never half-written
    except OSError:
        os.remove(tmp)
        raise
    return checksum


def main(argv):
    if len(argv) != 3 or argv[1] not in ("on", "off", "status"):
        print(__doc__)
        return 2
    if argv[1] != "status":
        set_laa(argv[2], argv[1] == "on")
    i = exeinfo.identify(argv[2])
    print("build=%s checksum=0x%08X laa=%d" % (i["build"], i["checksum"], i["laa"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
