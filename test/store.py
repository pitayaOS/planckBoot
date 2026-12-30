# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""A made-up drive with the partition PitayaNOR, for partition.py and pack-test.py: its mark, written a second time and in another way than in partition.c, a table, and the drive."""
import hashlib, struct, uuid, zlib
TYPE, EFI = uuid.UUID("DDD47AC9-C75D-45FE-A2A2-D4783A985CAE").bytes_le, uuid.UUID("C12A7328-F81F-11D2-BA4B-00A0C93EC93B").bytes_le
SIZE, MARKS, BLOCK, SECTORS, NOBODY = 1 << 24, 0xFFE000, 4096, 32768, bytes(16)
SERIAL, STORE, DISK, OWN = "0123456789abcdef", bytes(range(16)), bytes(range(0x40, 0x50)), bytes(range(0x60, 0x70))
FIRST = 4096                                             # the partition's first sector on the made-up drive
def owner(serial=SERIAL): return hashlib.sha256(b"PitayaNOR owner\n" + serial.encode()).digest()[:16]
def mark(serial, belongs_to=NOBODY, store=STORE, version=1, flags=0, magic=b"PNORMARK", more=()):
    b = bytearray(struct.pack("<8s2IQ16s16s", magic, version, flags, serial, store, belongs_to).ljust(BLOCK - 4, b"\0"))
    for at, v in more: b[at] = v
    return bytes(b) + struct.pack("<I", zlib.crc32(b))
def table(*parts, row=1, count=128, at=2, head=92, end=1 << 17):
    """The sectors 1 to 33: the head, and the rows from `row` on. parts: (type, first sector, number of sectors)"""
    rows = bytes(128 * row) + b"".join(kind + (OWN if i == 0 else hashlib.md5(b"%d" % i).digest()) + struct.pack("<3Q", first, (first + n - 1) % 2 ** 64, 0) + bytes(72) for i, (kind, first, n) in enumerate(parts)); rows = rows.ljust(count * 128, b"\0")
    h = bytearray(struct.pack("<8s4I4Q16sQ3I", b"EFI PART", 0x10000, head, 0, 0, 1, end - 1, 34, end - 34, DISK, at, count, 128, zlib.crc32(rows)).ljust(head, b"\0")); h[16:20] = struct.pack("<I", zlib.crc32(h))
    return (h.ljust(512 * (at - 1), b"\0") + rows).ljust(33 * 512, b"\0")
OURS, OTHER = (TYPE, FIRST, SECTORS), (EFI, 2048, 2048)
def drive(contents=b"", marks=None, end=FIRST + SECTORS + 2048):
    """contents: of the chip; what is missing is ff"""
    b = bytearray(end * 512); b[512:512 * 34] = table(OURS, OTHER, end=end); at = FIRST * 512; b[at:at + SIZE] = contents[:MARKS].ljust(MARKS, b"\xff") + b"".join(marks or (mark(1), mark(2))); return b
