#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""make.py <drawing.png> <mark.h to write>: the mark that planckBoot shows at a start, white on black, as a table for screen.c. The drawing: up to 1024 by 1024 points of 8 bits; only its transparency counts"""
import struct, sys, zlib
words = sys.argv[1:]
if len(words) != 2: sys.exit(__doc__)

def png(path):
    """Its lines: each a list of (red, green, blue, opacity)"""
    b = open(path, "rb").read(); at, data = 8, b""
    if b[:8] != b"\x89PNG\r\n\x1a\n": sys.exit(f"{path} is no PNG")
    while at < len(b):
        n, kind = struct.unpack(">I4s", b[at:at + 8]); body = b[at + 8:at + 8 + n]; at += 12 + n
        if kind == b"IHDR": wide, high, depth, form, _, _, woven = struct.unpack(">IIBBBBB", body)
        if kind == b"IDAT": data += body
    if depth != 8 or form not in (4, 6) or woven or max(wide, high) > 1024: sys.exit(f"{path} has another form")
    n = {4: 2, 6: 4}[form]; raw = zlib.decompress(data); size = wide * n; before = bytearray(size); lines = []
    for y in range(high):
        kind, line = raw[y * (size + 1)], bytearray(raw[y * (size + 1) + 1:(y + 1) * (size + 1)])
        for i in range(size):
            a, u, c = line[i - n] if i >= n else 0, before[i], before[i - n] if i >= n else 0
            if kind == 1: more = a
            elif kind == 2: more = u
            elif kind == 3: more = (a + u) // 2
            elif kind == 4: p = a + u - c; x, y_, z = abs(p - a), abs(p - u), abs(p - c); more = a if x <= y_ and x <= z else u if y_ <= z else c
            else: more = 0
            line[i] = line[i] + more & 255
        lines.append([tuple(line[i:i + 4]) if n == 4 else (line[i],) * 3 + (line[i + 1],) for i in range(0, size, n)]); before = line
    return lines

dots = [[solid >= 128 for *_, solid in line] for line in png(words[0])]
used = [y for y, r in enumerate(dots) if any(r)]
if not used: sys.exit("the drawing is empty")
dots = dots[used[0]:used[-1] + 1]; left = min(r.index(True) for r in dots if any(r)); right = max(len(r) - r[::-1].index(True) for r in dots if any(r)); rows = []
for r in dots:
    r = [False] + r[left:right] + [False]; edges = [x - 1 for x in range(1, len(r)) if r[x] != r[x - 1]]; rows.append([len(edges) // 2] + edges)
with open(words[1], "w") as f:
    f.write(f"""/* The mark, line by line: the number of its stretches, and where each begins and ends. Made by make.py; not under planckBoot's licence, see LICENSE.txt */
#define MARK_ROWS {len(rows)}u
#define MARK_WIDE {right - left}u
static const u16 mark[] = {{
""")
    f.writelines("    " + ", ".join(map(str, r)) + ",\n" for r in rows); f.write("};\n")
print(f"{words[1]}: {len(rows)} lines, {right - left} wide, {2 * sum(map(len, rows))} bytes")
