#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""settings.py: the settings in the flash chip (settings.c) against nvram.py, on made-up chips; the iBoot that Apple's installer writes to the chip; the machine in an approval (machine.c); and the sums, SHA-384 and SHA-256, against Python's."""
import hashlib, os, struct, sys
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import chip, img4, nvram
from common import T, all_of, build, check, check_all, end, run
program = build("settings-test", "settings-test.c", "../settings.c", "../machine.c")
def test(*words, **env): return run(program, *words, **env)
def write(name, b): open(f"{T}/{name}", "wb").write(b); return f"{T}/{name}"

# ---- the bank in force ----
def newest(name):
    c = chip.make(name); f = write(name, c.data); have = test("newest", f).split("\n")[0]; os.unlink(f); i, b = nvram.newest([c.data[chip.FIRST + k * chip.BANK:][:chip.BANK] for k in range(chip.BANKS)]); return name, have, "none -1" if i is None else f"bank {i} generation {nvram.intact(b)}"
check_all("the newest whole bank", all_of(newest, chip.CHIPS)); check("a chip that does not read", test("newest", write("short", bytes(chip.FIRST))), "none -2")

# ---- variables ----
values = {"plain": b"some text", "empty": b"", "one": b"1", "plain2": b"longer name", "zeros": bytes(300), "ones": b"\xff" * 200, "mixed": b"\0\xff\0\0\xff\xffa=b\0", "high": b"\x80\x7f\x01", "long": b"x" * 255, "longer": b"x" * 256, "longest": b"x" * 300, "spaces": b" a  b "}
c = chip.Chip(41).save(); c.now = {**values, "boot-volume": b"in the part of the system"}; c.save(); f = write("variables", c.data); have = dict(l.split(" ", 1) for l in test("newest", f, *values, "boot-volume", "plai", "none").split("\n"))
def said(v):
    """The text, if it is one that fits into 256 bytes with its zero; the bytes, if they fit into 256"""
    text = v is not None and len(v) < 256 and all(32 <= x < 127 for x in v); return (f"{len(v)} {v.decode()}" if text else "-1 ") + (f" {len(v)} {v.hex()}" if v is not None and len(v) <= 256 else " -1 ")
check("which bank", have.pop("bank"), "2 generation 43"); check_all("variables, as text and as bytes", [(k, have[k], said({**c.now, "plai": None, "none": None}[k])) for k in have])
check_all("the smallest room that is enough", [(k, test("room", f, k), want) for k, want in (("plain", "10 9"), ("empty", "1 0"), ("mixed", "256 10"), ("long", "256 255"))])
both = nvram.bank({"a": b"1", "twice": b"new", "b": b"2"}, {"twice": b"old", "c": b"3"}, generation=7); d = chip.Chip(); d.write(chip.FIRST, both); f2 = write("both", d.data); check("one that is in both parts: the later counts", test("newest", f2, "twice"), "bank 0 generation 7\ntwice 3 new 3 6e6577")
for name, count, left in (("twice", "2", ({"a": b"1", "b": b"2"}, {"c": b"3"})), ("a", "1", ({"twice": b"new", "b": b"2"}, {"twice": b"old", "c": b"3"})), ("tw", "0", ({"a": b"1", "twice": b"new", "b": b"2"}, {"twice": b"old", "c": b"3"}))): check(f"without {name!r}", (test("drop", f2, name, T + "/out"), open(T + "/out", "rb").read() == nvram.bank(*left, generation=7)), (count, True))
def chip_of(bank): d = chip.Chip(); d.write(chip.FIRST, bank); return bytes(d.data)
rest = {"a": b"pitaya-text=1", "pitaya-text2": b"1", "z": b"9"}
def once(where, value):
    """What counts, and what is left of the bank: all but the word, whichever part it was in"""
    common, system = dict(rest), {"y": b"8"}; (common if where else system)["pitaya-text"] = value; open(T + "/once", "wb").write(chip_of(nvram.bank(common, system, generation=7))); r = test("once", T + "/once", "pitaya-text", T + "/out"); return r, open(T + "/out", "rb").read() == nvram.bank(rest, {"y": b"8"}, generation=7)
check_all("a word for one start: only a plain 1 counts, and it is gone in any case", [((where, v), once(where, v), (want, True)) for where in (0, 1) for v, want in ((b"1", "1"), (b"0", "0"), (b"11", "0"), (b"", "0"), (b"1\0", "0"), (b"\1", "0"), (b"1 ", "0"), (b"\xff", "0"), (b"x" * 300, "0"))])
open(T + "/once", "wb").write(chip_of(nvram.bank(rest, {}, generation=7))); check("without it nothing changes", (test("once", T + "/once", "pitaya-text", T + "/out"), open(T + "/out", "rb").read() == nvram.bank(rest, {}, generation=7)), ("0", True)); check("and at the start after it is not there", test("once", T + "/once", "pitaya-text", T + "/out"), "0")
check_all("damaged variables: no bad access", [(s, r if "CRASH" in r else "", "") for s, r in all_of(lambda s: (s, test("newest", f, *values, HARM=s)), range(1, 301))])

# ---- the iBoot in the chip: two copies, each with a head that has a number; of the higher one the approval counts ----
def iboot(*copies):
    """copies: (which, number, size of its program, its approval)"""
    b = bytearray(b"\xff" * chip.SIZE)
    for which, n, size, ticket in copies: at = (0x20000, 0x350000)[which]; whole = img4.img4(img4.im4p("illb", b"made up " * (size // 8)), ticket); b[which * 0x1000:which * 0x1000 + 16] = b"HUFA" + struct.pack("<3I", 1, n, at); b[at:at + len(whole)] = whole
    return b
one, two = img4.approval(), img4.approval(id=5); says = lambda n, t: f"copy {n} approval {hashlib.sha384(t).hexdigest()}"; both = iboot((0, 3, 0x90000, one), (1, 4, 0x90000, two))
def changed(b, at, new): b = bytearray(b); b[at:at + len(new)] = new; return b
rows = [("one copy", iboot((0, 1, 64, one)), says(1, one)), ("only the second", iboot((1, 1, 64, one)), says(1, one)), ("the second is newer", both, says(4, two)), ("the first is newer", iboot((0, 9, 0x200, one), (1, 4, 0x9000, two)), says(9, one)), ("the newer one is damaged", changed(both, 0x350000, b"\0"), says(3, one)), ("its head is another word", changed(both, 0x1000, b"HUFB"), says(3, one)), ("a head of another version", changed(both, 0x1004, b"\2"), says(3, one)),
    ("a copy at another place", changed(both, 0x100C, struct.pack("<I", 0x350010)), says(3, one)), ("a number that is blank", changed(both, 0x1008, b"\xff" * 4), says(3, one)), ("longer than its place", changed(both, 0x350002, b"\x7f\xff\xff"), says(3, one)), ("a blank chip", iboot(), "none -1")]
check_all("the approval of the iBoot in force", [(what, test("approval", write("iboot", b)), want) for what, b, want in rows]); f = write("iboot", both); reads = 0
while test("approval", f, FAIL=reads + 1) == "none -2": reads += 1
check("each read that fails is noticed", (reads > 10, test("approval", f, FAIL=reads + 1)), (True, says(4, two)))

# ---- the machine in an approval, and its one-time number ----
nonce = hashlib.sha384(b"\1\2\3\4\5\6\7\x08").digest(); prop, octets = img4.prop, img4.octets; ticket = lambda *p: img4.manifest(img4.entry("MANP", *p)); E = lambda n: prop("ECID", img4.number(n)); B = lambda b: prop("BNCH", octets(b))
rows = [("a machine and a number", ticket(E(img4.ID), B(nonce[:32])), f"0 {img4.ID:x} 0"), ("the whole sum", ticket(E(1), B(nonce)), "0 1 0"), ("another number", ticket(E(1), B(bytes(32))), "0 1 -1"), ("another one behind it", ticket(E(1), B(nonce[:32]), B(nonce[:31] + b"\0")), "0 1 -1"), ("too short to count", ticket(E(1), B(nonce[:19])), "0 1 -1"), ("the shortest that counts", ticket(E(1), B(nonce[:20])), "0 1 0"), ("neither", ticket(), "-1 0 -1"),
    ("the same machine twice", ticket(E(7), E(7)), "0 7 -1"), ("two machines", ticket(E(7), E(8)), "-1 0 -1"), ("the highest number", ticket(E(2 ** 64 - 1)), f"0 {2 ** 64 - 1:x} -1"), ("one more", ticket(E(2 ** 64)), "-1 0 -1"), ("cut off in it", ticket(E(img4.ID)).split(b"ECID")[0] + b"ECID\x02\x08\x01\x02", "-1 0 -1"), ("nothing", b"", "-1 0 -1")]
check_all("approvals", [(what, test("ticket", write("ticket", b), nonce.hex()), want) for what, b, want in rows])

# ---- sums ----
def sums(n): b = bytes((i * 7 + n) % 251 for i in range(n)); f = write(f"sum{n}", b); return f"{n} bytes", test("sum", f), f"{hashlib.sha384(b).hexdigest()}\n{hashlib.sha256(b).hexdigest()}"
check_all("SHA-384 and SHA-256", all_of(sums, [0, 1, 3, 54, 55, 56, 57, 63, 64, 65, 110, 111, 112, 113, 119, 120, 127, 128, 129, 239, 240, 241, 255, 256, 257, 5000, 100000])); end()
