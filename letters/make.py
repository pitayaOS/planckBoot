#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""Makes letters.h from letters.txt, the drawn letters of the loader's messages.

Usage: make.py [letters.txt [letters.h]]   (without names: both beside this script)

letters.txt has, for each character from 32 to 126, a line with the character, a
space and its code, then eight rows of five signs: '#' a point, '.' none.
"""
import os
import sys

FIRST, LAST = 32, 126
WIDE, HIGH = 5, 8


def fail(where, what):
    sys.exit(f"letters.txt, line {where}: {what}")


def read(path):
    """The drawn characters as {code: [eight rows]}; ends with an error if anything is off."""
    with open(path, encoding="ascii", newline="\n") as f:
        lines = f.read().split("\n")
    while lines and lines[-1] == "":
        lines.pop()

    at = 0
    while at < len(lines) and lines[at].startswith("//"):
        at += 1

    drawn = {}
    while at < len(lines):
        head = lines[at]
        code = FIRST + len(drawn)
        if code > LAST:
            fail(at + 1, f"more than {LAST - FIRST + 1} characters")
        if head != f"{chr(code)} {code}":
            fail(at + 1, f"expected {chr(code) + ' ' + str(code)!r}, found {head!r}")
        rows = lines[at + 1:at + 1 + HIGH]
        if len(rows) != HIGH:
            fail(at + 1, f"{chr(code)!r} has {len(rows)} rows, not {HIGH}")
        for n, row in enumerate(rows):
            if len(row) != WIDE or set(row) - {"#", "."}:
                fail(at + 2 + n, f"{chr(code)!r}, row {n}: {row!r} is not {WIDE} signs of '#' and '.'")
        for other, picture in drawn.items():
            if picture == rows:
                fail(at + 1, f"{chr(code)!r} looks like {chr(other)!r}")
        if not any("#" in row for row in rows) and code != 32:
            fail(at + 1, f"{chr(code)!r} is empty")
        drawn[code] = rows
        at += 1 + HIGH

    if len(drawn) != LAST - FIRST + 1:
        fail(len(lines), f"{len(drawn)} characters, not {LAST - FIRST + 1}")
    return drawn


def table(drawn):
    out = [
        "/* Copyright 2026 Alex Garcia",
        " * SPDX-License-Identifier: Apache-2.0",
        " *",
        " * Made by make.py from letters.txt: change the pictures there, not the numbers here.",
        f" * The characters {FIRST} to {LAST}, one byte for each row from the top; the leftmost of the",
        f" * {WIDE} points is bit {WIDE - 1}, the rightmost bit 0. Row {HIGH - 1} is below the base line. */",
        f"static const u8 letters[{LAST - FIRST + 1}][{HIGH}] = {{",
    ]
    for code, rows in drawn.items():
        numbers = ", ".join(f"0x{int(r.replace('#', '1').replace('.', '0'), 2):02x}" for r in rows)
        out.append(f"\t{{ {numbers} }}, /* {code} '{chr(code)}' */")
    out.append("};")
    return "\n".join(out) + "\n"


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    source = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "letters.txt")
    target = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, "letters.h")
    drawn = read(source)
    with open(target, "w", encoding="ascii") as f:
        f.write(table(drawn))
    print(f"{target}: {len(drawn)} characters")


if __name__ == "__main__":
    main()
