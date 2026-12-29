#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""gpt.py <drive image> <isc|efi|apfs|image|recovery>=<contents>...: a drive with 512-byte blocks and these partitions, one behind the other. It says where each begins, and its size"""
import os, struct, sys, uuid, zlib
TYPE = {"isc": "69646961-6700-11AA-AA11-00306543ECAC", "efi": "C12A7328-F81F-11D2-BA4B-00A0C93EC93B", "apfs": "7C3457EF-0000-11AA-AA11-00306543ECAC", "image": "50495245-434F-5645-5259-494D41474531", "recovery": "52637672-7900-11AA-AA11-00306543ECAC"}
at, rows, parts = 2048, b"", []
for a in sys.argv[2:]:
    kind, name = a.split("=", 1); n = (os.path.getsize(name) + 4095) // 4096 * 8; rows += uuid.UUID(TYPE[kind]).bytes_le + uuid.uuid4().bytes_le + struct.pack("<3Q", at, at + n - 1, 0) + bytes(72); parts.append((at, name)); print(at * 512, n * 512); at += n
total = at + 2048; e = rows.ljust(16384, b"\0")
h = bytearray(struct.pack("<8s4I4Q16sQ3I", b"EFI PART", 0x10000, 92, 0, 0, 1, total - 1, 34, total - 34, uuid.uuid4().bytes_le, 2, 128, 128, zlib.crc32(e))); h[16:20] = struct.pack("<I", zlib.crc32(h))
with open(sys.argv[1], "xb") as f:
    f.truncate(total * 512); f.seek(512); f.write(h); f.seek(1024); f.write(e)
    for a, name in parts:
        with open(name, "rb") as g:                     # only what is not zero: the images have holes
            at = 0
            while b := g.read(1 << 20):
                if b.count(0) != len(b): f.seek(a * 512 + at); f.write(b)
                at += len(b)
