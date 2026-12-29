#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""recovery-part.py make <raw disk image of Recovery> <partition to write> [bytes of the partition]    recovery-part.py check <partition> [disk image]
The contents of the partition with Recovery, as recovery.c reads them: "PIRECOV1", u64 bytes, u32 1048576, u32 pieces, a CRC-32 for each piece; the disk from 1 MiB on. Without a size the file ends with the disk, at a whole MiB."""
import os, struct, sys, zlib
MIB = 1 << 20
def make(disk, out, room=None):
    size = os.path.getsize(disk); n = (size + MIB - 1) // MIB; room = room or MIB + n * MIB; sums = []
    if not size or size % 512 or MIB + size > room or n > 2047: sys.exit(f"{disk}: {size} bytes do not go into such a partition")
    with open(disk, "rb") as f, open(out, "xb") as g:
        g.truncate(room)
        for i in range(n):
            d = f.read(MIB); sums.append(zlib.crc32(d))
            if d.count(0) != len(d): g.seek(MIB + i * MIB); g.write(d)
        g.seek(0); g.write(b"PIRECOV1" + struct.pack("<Q2I", size, MIB, n) + struct.pack(f"<{n}I", *sums))
def check(part, disk=None):
    with open(part, "rb") as f:
        head = f.read(24); size, piece, n = struct.unpack("<Q2I", head[8:])
        if head[:8] != b"PIRECOV1" or piece != MIB or n != (size + MIB - 1) // MIB: sys.exit(f"{part}: no Recovery in it")
        sums = struct.unpack(f"<{n}I", f.read(4 * n)); f.seek(MIB); g = open(disk, "rb") if disk else None
        for i in range(n):
            d = f.read(min(MIB, size - i * MIB))
            if zlib.crc32(d) != sums[i]: sys.exit(f"piece {i} is damaged")
            if g and g.read(MIB) != d: sys.exit(f"piece {i} is another than the disk's")
    return size, n
if __name__ == "__main__":
    if len(sys.argv) > 3 and sys.argv[1] == "make": make(sys.argv[2], sys.argv[3], int(sys.argv[4], 0) if len(sys.argv) > 4 else None)
    elif len(sys.argv) < 3 or sys.argv[1] != "check": sys.exit(__doc__)
    print("%d bytes in %d pieces, right" % check(*(sys.argv[2:4] if sys.argv[1] == "check" else (sys.argv[3], sys.argv[2]))))
