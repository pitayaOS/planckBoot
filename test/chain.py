#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""chain.py <image of a FAT file system> <name, 11 letters> pieces|high|<which> [number], for machine.sh; the chain of clusters of a file in the root folder.
  pieces: in how many pieces the file lies    high: sets the four highest bits of each of its entries, which do not count (FAT32)    <which> <number>: what stands behind that cluster of the chain, counted from 0, becomes this number"""
import struct, sys
image, name, which = sys.argv[1:4]; f = open(image, "rb" if which == "pieces" else "r+b"); b = f.read(512)
sector, per, kept, copies, roots, small = struct.unpack_from("<HBHBH", b, 11) + struct.unpack_from("<H", b, 22)
wide = not small; size = small or struct.unpack_from("<I", b, 36)[0]; form, width = ("<I", 4) if wide else ("<H", 2); data = (kept + copies * size) * sector + roots * 32
def entry(c): f.seek(kept * sector + c * width); return struct.unpack(form, f.read(width))[0]
def put(c, v): f.seek(kept * sector + c * width); f.write(struct.pack(form, v & (1 << 8 * width) - 1))
def chain(c):
    while 2 <= c < (0xFFFFFF0 if wide else 0xFFF0): yield c; c = entry(c) & 0xFFFFFFF
if wide:
    folder = b""
    for c in chain(struct.unpack_from("<I", b, 44)[0]): f.seek(data + (c - 2) * per * sector); folder += f.read(per * sector)
else: f.seek(data - roots * 32); folder = f.read(roots * 32)
row = next(folder[i:i + 32] for i in range(0, len(folder), 32) if folder[i:i + 11] == name.encode())
own = list(chain(struct.unpack_from("<H", row, 26)[0] | struct.unpack_from("<H", row, 20)[0] << 16))
if which == "pieces": print(1 + sum(after != c + 1 for c, after in zip(own, own[1:])))
elif which == "high":
    for c in own: put(c, entry(c) | 0xA0000000)
else: put(own[int(which)], int(sys.argv[4], 0))
