#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""partition.py: the partition in place of the flash chip (partition.c), on a made-up drive (store.py): its place in the table; the two marks in every pairing, by rules that are written here a second time; the mark cut off at every step of every write; a drive that does not read once, at some blocks, or not any more; a chip's contents byte by byte; what a person is told. At the end settings.py and stage.py once more, with the partition behind the reads."""
import hashlib, itertools, os, random, struct, subprocess, sys
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import chip, img4, store
from store import BLOCK, FIRST, MARKS, NOBODY, OTHER, OURS, SECTORS, SERIAL, SIZE, STORE, TYPE, mark, owner, table
from common import HERE, T, all_of, build, check, check_all, end, run
program = build("partition-test", "partition-test.c", *(f"../{s}.c" for s in ("partition", "stage", "settings", "boot", "machine")))
READ, TABLE, NONE, MANY, LENGTH, START, UNMARKED, MARK_UNREAD, NEWER, CLASH, NOT_MINE, FILLED, ZEROS, UNSURE, FAILING, BANKS, STRANGE, NAMELESS, OWNER, LARGE = range(-1, -21, -1)
def write(name, b): open(f"{T}/{name}", "wb").write(b); return f"{T}/{name}"
NAMES = ("error", "whose", "store", "start", "unread", "settings", "firmware", "reads", "other", "choice", "bank", "generation", "iboot", "told")
def cases(drive, lines):
    """One answer for each line of words (partition-test.c), by name; the lines go to several programs"""
    lines = [" ".join(l) for l in lines]; part = max(1, (len(lines) + 3) // 4)
    def some(at): r = subprocess.run([program, "cases", drive], input="\n".join(lines[at:at + part]) + "\n", capture_output=True, text=True); return r.stdout.splitlines() if not r.returncode else [f"CRASH {r.returncode} {r.stdout[-300:]} {r.stderr[:900]}"] * len(lines[at:at + part])
    out = [l for part_ in all_of(some, range(0, len(lines), part)) for l in part_]; assert len(out) == len(lines), out[-1]
    return [{k: int(v) if v.lstrip("-").isdigit() and k != "store" else v for k, v in zip(NAMES, l.split())} if "CRASH" not in l else {"error": l} for l in out]
AT = FIRST * 512; A, B = AT + MARKS, AT + MARKS + BLOCK; ME, STRANGER = owner(), owner("fedcba9876543210"); blank = write("blank", store.drive())
def put(at, b): return f"{at}:{b.hex()}"
def marks(a, b): return [f"bad:{at}" if m is None else put(at, m) for at, m in ((A, a), (B, b))]

# ---- the values that the layout names ----
sums = [struct.unpack("<I", m[-4:])[0] for m in (mark(1), mark(2), mark(3, ME))]
check("the marks' checksums and the owner of 0123456789abcdef", ([f"{s:08x}" for s in sums], ME.hex()), (["48727bca", "62db5eda", "ef78482a"], "5749db65186e63624685d8c7d6e1341b"))
check_all("whose number it is", [(s, run(program, "owner", s), f"0 {owner(s.lower()).hex()}") for s in (SERIAL, "10000000ABCDEF01", "ffffffffffffffff")] + [(s, run(program, "owner", s), f"{OWNER} {NOBODY.hex()}") for s in ("", "12345678", "0123456789abcde", "0123456789abcdef0", "0123456789abcdeg", "0123456789abcde ", "0123456789abcdef" * 2)])
check_all("the drive's own number", [(s, run(program, "drive", s), w) for s, w in (("ABC 12              ", "0 ABC 12|"), ("  X" + " " * 17, "0   X|"), ("0123456789abcdefghij", "0 0123456789abcdefghij|"), (" " * 20, f"{NAMELESS} |"), ("", f"{NAMELESS} |"))])

# ---- the table ----
mine = marks(mark(3, ME), mark(4, ME)); at = lambda first, n=SECTORS: (TYPE, first, n); T_ = lambda *parts, **k: [put(512, table(*parts, **k))] + mine
def moved(first): return [put(first * 512 + MARKS, mark(3, ME) + mark(4, ME))]
rows = [("one", T_(OURS), 0), ("sectors of 4096 bytes", [put(512, bytes(3584) + table(OURS)[:512])] + mine, LARGE), ("no table at either place", [put(512, bytes(4096))] + mine, TABLE), ("both: the one for 512 counts", T_(OURS) + [put(4096, b"EFI PART")], TABLE), ("behind another", T_(OTHER, OURS), 0), ("none", T_(OTHER), NONE), ("an empty table", T_(), NONE), ("two", T_(OURS, OTHER, at(FIRST + SECTORS)), MANY), ("two at one place", T_(OURS, OURS), MANY), ("three", T_(OURS, OURS, OURS), MANY), ("two, one of a wrong size", T_(OURS, at(9, 9)), MANY),
    ("a sector too short", T_(at(FIRST, SECTORS - 1)), LENGTH), ("a sector too long", T_(at(FIRST, SECTORS + 1)), LENGTH), ("8 MiB", T_(at(FIRST, SECTORS // 2)), LENGTH), ("nothing long", T_(at(FIRST, 0)), LENGTH), ("ends before it begins", T_(at(FIRST, -5)), LENGTH),
    *((f"begins {n} sectors on", T_(at(FIRST + n)) + moved(FIRST + n), START if n % 8 else 0) for n in (1, 2, 4, 7, 8, 16)), *((f"in row {n}", T_(OURS, row=n), 0) for n in (0, 3, 4, 27, 28, 59, 127)), ("a head of 512 bytes", T_(OURS, head=512), 0), ("a head of 88 bytes", T_(OURS, head=512) + [put(512 + 12, struct.pack("<I", 88))], TABLE), ("no table", [put(512, bytes(512))], TABLE), ("128 rows, but a number of 126", T_(OURS, count=126), TABLE), ("the drive's first block does not read", mine + ["bad:0"], READ), ("a later one of the table", mine + ["bad:8192"], READ)]
check_all("the partition in the table", [(w, r["error"], want) for (w, _, want), r in zip(rows, cases(blank, [l for _, l, _ in rows]))])
whole = table(OURS, OTHER); spots = [*(n for n in range(92) if not 16 <= n < 20), 16, 19, *range(512 + 128, 512 + 128 + 48), 512, 16895]
check_all("a table with one wrong byte is none", [(n, r["error"], TABLE) for n, r in zip(spots, cases(blank, [[put(512 + n, bytes([whole[n] ^ 4]))] for n in spots]))])
r, = cases(blank, [[]]); check("a new partition: nobody's, blank, good for an installation", [r[k] for k in ("error", "whose", "store", "start", "unread", "other", "choice", "bank", "iboot")], [0, "nobody", STORE.hex(), AT, 0, 0, 0, "fresh", 0])

# ---- the marks: the rules of the layout, a second time ----
def one(m):
    """None: not read; 0: not whole; "newer"; else (serial, store, owner)"""
    if m is None: return None
    if m[:8] != b"PNORMARK" or struct.unpack("<I", m[-4:])[0] != store.zlib.crc32(m[:-4]): return 0
    version, flags, serial, id_, whose = struct.unpack_from("<2IQ16s16s", m, 8); return "newer" if version != 1 or flags or not serial or any(m[56:-4]) else (serial, id_, whose)
def expect(a, b, contents="blank"):
    copies = [one(a), one(b)]; there = [c for c in copies if c]
    if not there: return MARK_UNREAD if None in copies else UNMARKED
    if "newer" in there: return NEWER
    if len(there) == 2 and (there[0][0] == there[1][0] or there[0][1] != there[1][1] or len({c[2] for c in there} - {NOBODY}) == 2): return CLASH
    _, _, whose = max(there); return NOT_MINE if whose not in (NOBODY, ME) else 0 if whose == ME or contents == "blank" else FILLED if contents == "something" else ZEROS
KINDS = {"ff": b"\xff" * BLOCK, "zeros": bytes(BLOCK), "not read": None, "nobody 1": mark(1), "nobody 2": mark(2), "nobody 9": mark(9), "mine 3": mark(3, ME), "mine 4": mark(4, ME), "another's 3": mark(3, STRANGER), "another's 5": mark(5, STRANGER), "highest": mark(2 ** 64 - 1, ME), "another store 2": mark(2, store=bytes(16)), "another store 6": mark(6, ME, store=STORE[::-1]),
    "version 2": mark(7, ME, version=2), "version 0": mark(7, version=0), "a flag": mark(7, flags=1 << 31), "serial 0": mark(0, ME), "more at 56": mark(7, more=[(56, 1)]), "more at 4091": mark(7, ME, more=[(4091, 128)]), "another word": mark(7, ME, magic=b"PNORMARX"), "a wrong sum": mark(7, ME)[:-1] + b"\0", "a wrong byte": mark(7, ME)[:30] + b"\7" + mark(7, ME)[31:]}
pairs = list(itertools.product(KINDS, KINDS)); found = cases(blank, [marks(KINDS[a], KINDS[b]) for a, b in pairs]); want = [expect(KINDS[a], KINDS[b]) for a, b in pairs]
check("each answer of the marks comes up", set(want), {0, UNMARKED, MARK_UNREAD, NEWER, CLASH, NOT_MINE}); check_all("the two marks in every pairing", [(p, r["error"], w) for p, r, w in zip(pairs, found, want)])
def counts(a, b): return max(c for c in (one(a), one(b)) if c)
check_all("whose it is, and which store, by the one that counts", [(p, (r["whose"], r["store"]), ("named" if c[2] != NOBODY else "nobody", c[1].hex())) for p, r, w in zip(pairs, found, want) if w == 0 for c in [counts(*(KINDS[k] for k in p))]])
some = [p for p, w in zip(pairs, want) if w in (0, NOT_MINE)]
for what, name, change in (("something", "one byte that is not ff", [put(AT + 0x900001, b"\0")]), ("something", "the last byte before the marks", [put(A - 1, b"\xfe")]), ("something", "the first byte", [put(AT, b"H")])): check_all(f"contents without an owner, {name}", [(p, r["error"], expect(*(KINDS[k] for k in p), what)) for p, r in zip(some, cases(blank, [change + marks(*(KINDS[k] for k in p)) for p in some]))])
zeros = write("zeros", store.drive(bytes(MARKS))); check("zeros in place of ff", [r["error"] for r in cases(zeros, [[], [put(AT + 5, b"\1")], mine])], [ZEROS, FILLED, 0]); r = cases(zeros, [mine])[0]; check("the same with this Pi's name: no settings, and not written over", (r["choice"], r["iboot"]), (STRANGE, 0))

# ---- the power goes while a mark is written ----
F, Z = b"\xff" * BLOCK, bytes(BLOCK); new = lambda n, o=NOBODY: mark(n, o, store=STORE[::-1])
writes = [("laying out, copy A", 0, mark(1), F, F), ("laying out, copy B", 1, mark(2), F, mark(1)), ("laying out over zeros", 0, mark(1), Z, Z), ("this Pi's name, first copy", 0, mark(3, ME), mark(1), mark(2)), ("this Pi's name, second copy", 1, mark(4, ME), mark(2), mark(3, ME)), ("a broken copy anew", 1, mark(4, ME), F, mark(3, ME)), ("taking away, first copy", 0, F, mark(3, ME), mark(4, ME)), ("taking away, second copy", 1, F, mark(4, ME), F), ("another store over an old one", 0, new(1), F, F)]
steps = sorted({*range(0, 72), *range(72, BLOCK, 64), *range(BLOCK - 8, BLOCK + 1)}); rows = []
for what, which, b, old, beside in writes:
    torn = [(f"{what}, after {n} bytes", b[:n] + old[n:]) for n in steps] + [(f"{what}, only its end from {n}", old[:n] + b[n:]) for n in steps[::6]] + [(f"{what}, sectors {k:08b}", b"".join((b if k >> i & 1 else old)[512 * i:512 * i + 512] for i in range(8))) for k in (1, 2, 128, 129, 254, 127, 85)] + [(f"{what}, then it does not read", None)]
    rows += [(w, (m, beside) if which == 0 else (beside, m)) for w, m in torn]
check_all("a mark that was cut off", [(w, (r["error"], r["unread"]), (expect(*m), sum(x is None for x in m))) for (w, m), r in zip(rows, cases(blank, [marks(*m) for _, m in rows]))])
done = [expect(*m) for w, m in rows if "name" in w or "anew" in w]; check("naming a Pi never leaves a partition that cannot be used", set(done), {0})

# ---- a chip's contents: settings, and two copies of iBoot, each with an approval that names it ----
def program_of(n, kind="illb"): return img4.im4p(kind, b"made up%d" % n * 0x12000)
def ticket(n, kind="illb"): return img4.manifest(img4.machine(img4.ID), img4.entry(kind, img4.prop("DGST", img4.octets(img4.h384(program_of(n, kind))))))
def iboot(n): return img4.img4(program_of(n), ticket(n))
c = chip.make("macos-for-a-long-time"); PLACES = (0x20000, 0x350000)
for i, place in enumerate(PLACES): c.write(i * 0x1000, b"HUFA" + struct.pack("<3I", 1, 3 + i, place)); c.write(place, iboot(i))
named = (mark(3, ME), mark(4, ME)); full = write("full", store.drive(c.data, named)); r, again = cases(full, [[f"to:{T}/came"], []]); good = r; g = c.generation
check("a chip's contents in this Pi's partition", [r[k] for k in ("error", "whose", "unread", "other", "choice", "bank", "generation", "iboot")], [0, "named", 0, 0, 0, "kept", g, 1])
check("read byte by byte as from the chip, and ff for the mark", open(T + "/came", "rb").read() == bytes(c.data[:MARKS]) + b"\xff" * (SIZE - MARKS)); noise = random.Random(1).randbytes(SIZE); cases(write("noise", store.drive(noise, named)), [[f"to:{T}/came"]]); check("the same with 16 MiB of anything", open(T + "/came", "rb").read() == noise[:MARKS] + b"\xff" * (SIZE - MARKS))
check("the copy goes to another place, also into itself", run(program, "move", "-"), "7"); check("reads at the ends", run(program, "edges", full), f"0 -1 0 -1 -1 -1 {c.data[MARKS - 2:MARKS].hex()}ffff"); check("the same drive in another Pi", [r["error"] for r in cases(full, [["serial:fedcba9876543210"], ["serial:0123456789ABCDEF"], ["serial:12345678"]])], [NOT_MINE, 0, OWNER])

# ---- a drive that does not read ----
n = good["reads"]; same = lambda r: {k: v for k, v in r.items() if k != "reads"}
check_all("each read fails once: nothing is lost", [(k + 1, same(r), same(good)) for k, r in enumerate(cases(full, [[f"once:{k}"] for k in range(1, n + 1)]))]); check_all("the drive goes away at some read", [(k + 1, r["error"] in (READ, MARK_UNREAD), True) for k, r in enumerate(cases(full, [[f"dead:{k}"] for k in range(1, n + 1)]))])
p = lambda *places: [f"bad:{AT + x}" for x in places]; bank = lambda back: c.place(back); F0, F1 = PLACES; run_of = lambda at, n: [at + BLOCK * i for i in range(n)]; UNUSED = 0x800000
rows = [("the newest settings", p(bank(0) + 0x3000), dict(settings=1, choice=0, generation=g - 1)), ("their head", p(bank(0)), dict(settings=1, choice=0, generation=g - 1)), ("the two newest", p(bank(0), bank(1) + 0xF000), dict(settings=2, choice=0, generation=g - 2)), ("older ones", p(bank(5)), dict(settings=1, choice=0, generation=g)), ("all settings", p(*(bank(i) + 0x1000 * i for i in range(16))), dict(settings=16, choice=BANKS)), ("all heads", p(*map(bank, range(16))), dict(settings=16, choice=BANKS)),
    ("copy 1 of iBoot", p(F0 + 0x5000), dict(firmware=1, iboot=1)), ("copy 2", p(F1 + 0x5000), dict(firmware=1, iboot=1)), ("both", p(F0 + 0x5000, F1), dict(firmware=2, iboot=0)), ("behind both copies' ends", p(F0 + 0x300000, F1 + 0x300000), dict(firmware=2, iboot=1)), ("the head of copy 1", p(0), dict(firmware=1, iboot=1)), ("both heads", p(0, 0x1000), dict(firmware=2, iboot=0)), ("the last block of iBoot", p(0x67F000), dict(firmware=1, iboot=1)),
    ("between iBoot and the settings", p(0x680000, 0x6FF000), dict(firmware=0, settings=0, iboot=1, choice=0, generation=g)), ("behind the settings", p(UNUSED, MARKS - BLOCK), dict(firmware=0, settings=0, generation=g)), ("64 where nothing lies", p(*run_of(UNUSED, 64)), dict(unread=64, generation=g)), ("65", p(*run_of(UNUSED, 65)), dict(error=FAILING)), ("16 where something lies, and 9 more", p(*run_of(0x670000, 8), *run_of(0x680000, 9), *run_of(bank(3), 8)), dict(error=0, unread=25, firmware=8, settings=8, iboot=1)),
    ("17 where something lies", p(*run_of(0x670000, 8), *run_of(bank(3), 9)), dict(error=FAILING)), ("mark A", p(MARKS), dict(error=0, whose="named", unread=1, generation=g)), ("mark B", p(MARKS + BLOCK), dict(error=0, whose="named", unread=1, generation=g)), ("both marks", p(MARKS, MARKS + BLOCK), dict(error=MARK_UNREAD))]
check_all("blocks that do not read: ff in the memory, and what is left of the rest", [(w, {k: r[k] for k in want}, want) for (w, _, want), r in zip(rows, cases(full, [l for _, l, _ in rows]))]); check_all("the memory is the drive's in all other places", [(w, r["other"], 0) for (w, _, want), r in zip(rows, cases(full, [l for _, l, _ in rows])) if not want.get("error")])
nobody = [("a block of nobody's partition", p(0x900000), UNSURE), ("one in the settings", p(0x700000), UNSURE), ("one in the firmware", p(0), UNSURE), ("the last one", p(MARKS - BLOCK), UNSURE), ("one of its marks", p(MARKS), 0), ("the other", p(MARKS + BLOCK), 0), ("a mark and a block", p(MARKS, 0x900000), UNSURE)]; check_all("whether it is blank has to be certain", [(w, r["error"], want) for (w, _, want), r in zip(nobody, cases(blank, [l for _, l, _ in nobody]))])
r = cases(blank, [mine + p(0x712000), mine + p(0x5000), mine + p(0x900000)]); check("this Pi's, without any settings yet", [(x["error"], x["choice"], x["bank"]) for x in r], [(0, 0, "fresh"), (0, 0, "fresh"), (0, 0, "fresh")])
S0, S1, SF = 0x700000, 0x710000, 0x7F0000; head_of = lambda at, n=1: put(AT + at, c.data[bank(0):bank(0) + 0x1000 * n]); some_byte = lambda at: put(AT + at, b"\0")      # the power went at the very first save, or later?
rows = [("one block of the first bank", p(S0 + 0x3000), 0), ("its head", p(S0), 0), ("all of it", p(*run_of(S0, 16)), 0), ("a block, and the rest was written", [head_of(S0, 3)] + p(S0 + 0x3000), 0), ("its last block", p(S1 - BLOCK), 0), ("the last bank", p(SF + 0xF000), 0), ("two banks", p(S0, S1), BANKS), ("the end of one and the start of the next", p(S1 - BLOCK, S1), BANKS),
    ("another has contents", [head_of(S1, 3)] + p(S0), BANKS), ("one byte in the next", [some_byte(S1)] + p(S0), BANKS), ("one byte in the last", [some_byte(0x7FFFFF)] + p(S0), BANKS), ("one byte before the settings, and one behind", [some_byte(S0 - 1), some_byte(0x800000)] + p(S0), 0)]
check_all("no whole settings, and blocks that do not read: only the very first save may be begun anew", [(w, (r["error"], r["choice"], r["bank"], r["settings"] > 0), (0, want, "-" if want else "fresh", True)) for (w, _, want), r in zip(rows, cases(blank, [mine + l for _, l, _ in rows]))])

# ---- iBoot: a copy counts only if its approval names just what lies there, and macOS is told the approval of the one that counts ----
told = lambda i, number: (1, f"{number}:{hashlib.sha384(ticket(i)).hexdigest()}"); none = (0, "none"); head = lambda i, b, at=0: put(AT + i * 0x1000 + at, b); numbers = lambda *n: [head(i, struct.pack("<I", x), 8) for i, x in enumerate(n)]; bent = lambda i, at=0x5000: put(AT + PLACES[i] + at, b"\xee"); gone = lambda at: f"bad:{AT + at}"; behind = len(iboot(1)) - len(ticket(1))
rows = [("both whole", [], told(1, 4)), ("the first is newer", numbers(9, 4), told(0, 9)), ("both of one number", numbers(4, 4), told(0, 4)), ("a byte of the newer", [bent(1)], told(0, 3)), ("a byte of the older", [bent(0)], told(1, 4)), ("a byte of the newer, which is the first", [*numbers(9, 4), bent(0)], told(1, 4)), ("a byte of the first of one number", [*numbers(4, 4), bent(0)], told(1, 4)), ("a byte of both", [bent(0), bent(1)], none), ("its last byte", [bent(1, behind - 5)], told(0, 3)),
    ("a block of the newer does not read", [gone(F1 + 0x5000)], told(0, 3)), ("a block of the older", [gone(F0 + 0x5000)], told(1, 4)), ("of both", [gone(F0 + 0x5000), gone(F1 + 0x5000)], none), ("a byte of the newer, a block of the older", [bent(1), gone(F0 + 0x5000)], none), ("a byte of the newer, a block where nothing lies", [bent(1), gone(0x10000)], told(0, 3)), ("the head of the newer does not read", [gone(0x1000)], told(0, 3)), ("nor does a block of the older", [gone(0x1000), gone(F0)], none),
    ("the newer with the other's approval", [put(AT + F1 + behind, ticket(0))], told(0, 3)), ("the newer is of another kind", [put(AT + F1 + iboot(1).index(b"illb"), b"ibot"), put(AT + F1 + behind, ticket(1, "ibot"))], told(0, 3)), ("the newer head is of another version", [head(1, b"\2", 4)], told(0, 3)), ("no head", [head(0, b"X"), head(1, b"X")], none)]
found = cases(full, [l for _, l, _ in rows]); check_all("whether a copy of iBoot is whole", [(w, r["iboot"], want[0]) for (w, _, want), r in zip(rows, found)]); check_all("macOS is told the approval of the one that is", [(w, r["told"], want[1]) for (w, _, want), r in zip(rows, found)]); check_all("the memory stays as the drive is", [(w, r["other"], 0) for (w, _, _), r in zip(rows, found)])

# ---- handover.c: the same for a test of macOS's driver, as files ----
subprocess.run(["bash", f"{HERE}/handover.sh", f"{T}/handover"], check=True); os.makedirs(f"{T}/hand")
def hand(image, *more, serial="0123456789abcdef"):
    for f in os.listdir(f"{T}/hand"): os.remove(f"{T}/hand/{f}")
    r = subprocess.run([f"{T}/handover", image, serial, f"{T}/hand", *more], capture_output=True, text=True); return r.returncode, r.stdout, {f: open(f"{T}/hand/{f}", "rb").read() for f in os.listdir(f"{T}/hand")}
code, said, f = hand(full, "MADE UP 0001"); lengths = {"memory.bin": 1 << 24, "memory": 16, "drive-serial": 40, "disk-uuid": 16, "partition-uuid": 16, "partition-start": 8, "partition-size": 8, "store-id": 16, "layout-version": 4, "state": 4, "reason": 128, "pitaya-nor-owner": 16, "nor-choice": 128, "nvram-current-bank": 4, "nvram-proxy-data": 65536}
check("handover: a drive in use", (code, {k: len(v) for k, v in f.items()}), (0, lengths)); image = open(full, "rb").read()
check("handover: what the files say", (f["memory.bin"] == image[AT:AT + (1 << 24)], f["memory"], f["drive-serial"].rstrip(b"\0"), f["partition-start"], f["partition-size"], f["pitaya-nor-owner"], f["state"], f["reason"].strip(b"\0"), struct.unpack("<I", f["nvram-current-bank"])[0]),
    (True, struct.pack("<2Q", 0, 1 << 24), b"MADE UP 0001", struct.pack("<Q", AT), struct.pack("<Q", 1 << 24), ME, bytes(4), b"", (bank(0) - 0x700000) >> 16)); check("handover: the newest bank", f["nvram-proxy-data"] == c.data[bank(0):bank(0) + 65536])
code, said, f = hand(full, f"bad={AT + bank(0) + 0x3000}"); check("handover: a block that does not read", (code, "that do not read: 1" in said, f["memory.bin"][bank(0) + 0x3000:bank(0) + 0x4000] == b"\xff" * 4096, struct.unpack("<I", f["nvram-current-bank"])[0]), (0, True, True, (bank(1) - 0x700000) >> 16))
new = write("new", store.drive(b"", (mark(1), mark(2)))); code, said, f = hand(new); check("handover: a new one", (code, "nobody's" in said, f.get("nvram-current-bank")), (0, True, bytes(4)))
check("handover: it stops with the words of planckBoot", [(r[0], r[1].split(":")[0], r[2]) for r in (hand(full, serial="fedcba9876543210"), hand(write("bare", store.drive(b"", (b"\xff" * 4096, b"\xff" * 4096)))))], [(1, f"STOPS {NOT_MINE}", {}), (1, f"STOPS {UNMARKED}", {})])

# ---- the words ----
words = [l.split("|") for l in run(program, "words").split("\n")]; check("each error has words of its own, and says what helps", ([int(w[0]) for w in words], len({w[1] for w in words}), all(w[1] and w[2].endswith((".", "?")) for w in words)), (list(range(-1, -21, -1)), 20, True)); check("nobody is sent to the other store", [w for w in words if "settings=" in w[1] + w[2]], [])

# ---- the tests of the settings and of the stages, with the partition behind the reads ----
for part in ("settings.py", "stage.py"):
    r = subprocess.run([sys.executable, "-B", f"{HERE}/{part}"], capture_output=True, text=True, env={**os.environ, "STORE": "partition"}); said = r.stdout.splitlines() or [""]
    for l in said[:-1]: print(l.replace("right: ", "right: from the partition: ", 1))
    check(f"{part}, all of it, from the partition", (r.returncode, said[-1], r.stderr), (0, "ALL RIGHT", ""))
end()
