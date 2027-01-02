#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""hibernate.py: a session of macOS that goes on from the drive (hibernate.c), with images in the form in which its kernel writes them (session.py): laid out right, byte by byte; marked as used before anything of the kernel is written over; damaged in every way, it is not taken, and nothing is written where it may not. Then the one write itself (nvme.c), with a made-up NVMe drive.
XNU=<its folder>: compares the places in the image's head with Apple's own header, too"""
import os, random, struct, subprocess, sys
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import session
from session import BLOCK, FIELDS, HEAD, PAGE, TAG, USED, get, noise, u32, u64, usual
from common import HERE, T, all_of, build, check, check_all, end, run
program = build("hibernate-test", "hibernate-test.c", "../hibernate.c"); SIZE = 24 << 20; r = random.Random(7)
def write(name, b): open(f"{T}/{name}", "wb").write(b); return f"{T}/{name}"
NAMES = ("result", "writes", "page", "entry", "marked", "aside", "clock")
def cases(drive, lines):
    """One answer for each line of words (hibernate-test.c); the lines go to several programs"""
    part = max(1, (len(lines) + 7) // 8)
    def some(at):
        q = subprocess.run([program, drive], input="\n".join(" ".join(l) for l in lines[at:at + part]) + "\n", capture_output=True, text=True); return q.stdout.splitlines() if not q.returncode else [f"CRASH{q.returncode} 0 0 0 0 0 0 |{q.stderr[:900]!r}| CRASH"] * len(lines[at:at + part])
    out = [l for part_ in all_of(some, range(0, len(lines), part)) for l in part_]; assert len(out) == len(lines), (len(out), len(lines))
    return [{**dict(zip(NAMES, l.split("|")[0].split())), "why": l.split("|")[1], "own": l.split("|")[2].strip()} for l in out]
def on_drive(s, name): return write(name, s.write(bytearray(random.Random(3).randbytes(1 << 20) * (SIZE >> 20))))
def whole(s, name, words=()):
    """The answer of one that has to be ready, and what is wrong in the memory, byte by byte"""
    drive = on_drive(s, name); a, = cases(drive, [[f"where:{s.where}", f"dump:{T}/{name}.out", *words]])
    if a["result"] != "ready": return a, f"{a['result']}: {a['why']} {a['own']}"
    m = open(f"{T}/{name}.out", "rb").read(); wrong = [f"byte {at:#x} of the memory" for at, want in s.expect(int(a["page"])) if m[at:at + len(want)] != want]
    return a, wrong[0] if wrong else a["own"]
def pieces(seed, n, most=0x40000, total=0x700000):
    """n places for the file on the drive, in any order, that do not touch"""
    q = random.Random(seed); sizes = [q.randrange(1, most // BLOCK) * BLOCK for _ in range(n - 1)]; sizes.append(max(total - sum(sizes), BLOCK)); at = 0x100000; out = []
    for s in sizes: at += q.randrange(0, 3) * BLOCK; out.append((at, s)); at += s
    q.shuffle(out); assert at <= SIZE; return out

if os.environ.get("XNU"):
    x = os.environ["XNU"]; write("o.c", ("#include <stdio.h>\n#include <stddef.h>\n#include <IOKit/IOHibernatePrivate.h>\nint main(void) { printf(\"%zu\", sizeof(IOHibernateImageHeader));" + "".join(f' printf(" %zu", offsetof(IOHibernateImageHeader, {f}));' for f in FIELDS) + " }\n").encode())
    subprocess.run(["clang", "-arch", "arm64", *(f"-I{x}/{d}" for d in ("iokit", "EXTERNAL_HEADERS", "osfmk")), "-o", f"{T}/o", f"{T}/o.c"], check=True); check("the places in the image's head are those of XNU's IOHibernatePrivate.h", run(f"{T}/o"), " ".join(map(str, [HEAD, *(at for at, _ in FIELDS.values())])))

# ---- good ones ----
def good(what, s, words=(), more=None):
    a, wrong = whole(s, what.replace(" ", "-").replace("/", "-")[:40], words); check(what, (wrong, a["writes"], a["entry"], a["clock"], *([more(a)] if more else [])), ("fine", "1", f"{s.entry:x}", f"{(s.clock - 1000) % 2 ** 64:x}", *([True] if more else []))); return a
plain = usual(); a = good("an image in one piece on the drive", plain, more=lambda a: (a["marked"], a["aside"]) == ("1", "0"))
good("in two", usual(2, pieces(2, 2))); good("in three: the third is not in the head any more", usual(3, pieces(3, 3))); good("in four", usual(3, pieces(4, 4)))
good("in 300: their list takes two blocks", usual(4, pieces(5, 300, 0x8000))); good("in 1500 of one block each, backwards, behind a longer one", usual(5, [(0x900000, 0x10000), *((0x100000 + (1499 - i) * BLOCK, BLOCK) for i in range(1500)), (0xa00000, 0x400000)]))
good("blocks of 16 KiB", usual(6, pieces(6, 5), block=16384)); good("a picture of the screen in it", usual(7, picture={p: noise(r, PAGE) for p in range(0x43000000 // PAGE, 0x43000000 // PAGE + 20)})); good("a second bank of memory, far below", usual(8, below=[(0x400, 0x4ff)], low={0x410 + i: noise(r, 4) for i in range(30)}))
good("nothing but the kernel's pieces and one page", usual(9, wired=1, spread=0)); good("an entry without the mark is for EL1", usual(10, mark=b"XNUatEL1"), more=lambda a: a["marked"] == "0"); good("an entry within a page of 4 KiB that has the mark", usual(11, entry=0x5010), more=lambda a: a["marked"] == "1")
check("the first number alone, without a colon", cases(f"{T}/an-image-in-one-piece-on-the-drive", [[f"where:{plain.where.split(':')[0]}"]])[0]["result"], "ready")

# ---- where it lies in the memory. The room as large as wanted, and what the kernel needs in it ----
n = (plain.size1 + PAGE - 1) // PAGE + 1; low = 0x42800000 // PAGE; room = lambda pages: [f"room:{low * PAGE:#x}:{(low + pages) * PAGE:#x}"]; put_aside = lambda k: lambda a: (int(a["page"]) - low, int(a["aside"])) == k
near = lambda seed, wired=(), kept=(): usual(seed, spread=0, low={low + p: noise(r, 4) for p in wired}, kept=[low + p for p in kept]); fit = lambda s: (s.size1 + PAGE - 1) // PAGE + 1
s = near(20); good("a room that is just large enough", s, room(fit(s)), put_aside((0, 0))); s = near(21, wired=range(0, 200, 3)); good("on pages that the image brings, as there is no other place", s, room(fit(s)), put_aside((0, len(range(0, min(200, fit(s)), 3)))))
s = near(22, wired=range(4)); good("behind them, if there is room", s, room(fit(s) + 4), put_aside((4, 0))); s = near(23, kept=[0]); good("up by a page, over itself", s, room(fit(s) + 1), put_aside((1, 0))); s = near(24, wired=[3, 5, 60], kept=[1, fit(plain) + 9]); good("as few as possible", s, room(2 * fit(s) + 20), lambda a: int(a["aside"]) <= 1)
s = near(25, kept=[5]); d = on_drive(s, "kept"); check("not on a page that the kernel needs as it is (its stack), and there is no other place", [(a["result"], a["why"], a["own"]) for a in cases(d, [[f"where:{s.where}", *room(fit(s))]])], [("refused", "there is no room for it in the memory", "fine")])
tight = lambda more: usual(26, wired=512, spread=0, low={p: noise(r, 4) for p in range(0x41000000 // PAGE, 0x44000000 // PAGE - more)}); found = {}
for more in (60, 1000): s = tight(more); a, = cases(on_drive(s, f"tight-{more}"), [[f"where:{s.where}", *room(fit(s))]]); found[more] = (a["result"], a["why"], a["own"])
check("too few free pages for what the kernel has to put aside, and enough of them", found, {60: ("refused", "there is no room for it in the memory", "fine"), 1000: ("ready", "", "fine")})
tiny = usual(5, [(0x100000 + (1499 - i) * BLOCK, BLOCK) for i in range(1500)] + [(0x800000, 0x400000)]); check("a file whose first two parts do not hold the list of the others", cases(on_drive(tiny, "tiny"), [[f"where:{tiny.where}"]])[0]["why"], "its file is in too many small parts")

# ---- none ----
drive = on_drive(plain, "plain"); W = f"where:{plain.where}"; at = lambda place, b: f"{plain.on(place)}:{b.hex()}"
def change(name, v): where, form = FIELDS[name]; return at(where, struct.pack("<" + form, v))
rows = [(w, [f"where:{w}"]) for w in ("", ":0", "x", "0", "4000", "100800", "100001", "200000", f"{SIZE:x}", f"{SIZE - 1:x}", "ffffffffffff000", "fffffffffffff000", "ffffffffffffffff", "0000000000000100000", "100000x", "-100000", "100000 ")][:-1] + [(hex(v), [W, change("signature", v)]) for v in (USED, 0xf1e0be9d, 0xfcddfcdd, 0, 0x73696d64)]
check_all("no image there, or one that is used: the drive is not written", [(w, (a["result"], a["writes"], a["own"]), ("none", "0", "fine")) for (w, _), a in zip(rows, cases(drive, [l for _, l in rows]))])

# ---- damaged ones: each is refused for its own reason, marked as used, and nothing is written elsewhere ----
seg = lambda i, page, count=1: at(FIELDS["hibSegInfo"][0] + 16 * i + 4, u32(page, count)); page0 = 0x40800000 // PAGE; ext = lambda i, *v: at(FIELDS["fileExtentMap"][0] + 16 * i, u64(*v)); m = plain.map_at; g = lambda name: get(plain.head, name); S1 = plain.size1
FORM, SHORT, PART, MAP, PACKED, OUT, FIT, SUM, KEY = "its head is damaged, or of another version of macOS", "its file is shorter than it says", "a part of its file is not on the drive", "its map of the memory is damaged", "its packed pages are damaged", "a piece of the kernel is outside of the memory", "the kernel's pieces do not fit together", "the sum of the kernel's pieces is wrong", "it is encrypted, and nobody has its key"
LOADER, FREE, ENTRY, STACK, TWICE, LONG, MORE, ROOM = "a piece of the kernel would lie on the boot loader", "a piece of the kernel is not kept free for it", "it does not say where the kernel is entered", "the kernel has no stack", "it brings a page that its map does not have", "it is longer than what is in it", "it is of a machine with more memory", "there is no room for it in the memory"
run0, tag0 = plain.runs[0], plain.tags[0]; first = min(plain.wired); code = g("restore1CodePhysPage"); word = lambda i: plain.block + i * PAGE + 4 * ((g("restore1CodeVirt") + i) & 4095); free_page = page0 + 600
rows = [("encryptStart", KEY, [change("encryptStart", 4096)]), ("encryptEnd", KEY, [change("encryptEnd", 1)]), ("encrypted by the drive", KEY, [change("options", 0x10)]),
    *((f"image1Size {v:#x}", w, [change("image1Size", v)]) for v, w in ((0, FORM), (4096, FORM), (S1 - 1, FORM), (S1 - 4096, PACKED), (S1 + 4096, LONG if get(plain.head, "imageSize") >= S1 + 8192 else LONG), (get(plain.head, "imageSize") + 4096, FORM), (1 << 63, FORM), (2 ** 64 - 4096, FORM))),
    ("imageSize over the file's end", SHORT, [change("imageSize", 0x800000 + 4096)]), ("imageSize 0", FORM, [change("imageSize", 0)]), ("image1Size as large as the file", LONG, [change("image1Size", 0x800000), change("imageSize", 0x800000)]), ("more than there is memory", ROOM, [change("image1Size", 1 << 30), change("imageSize", 1 << 30)]),
    *((f"pages of the kernel {v}", w, [change("restore1PageCount", v)]) for v, w in ((0, None), (5, None), (7, None), (2 ** 32 - 1, FORM))), *((f"segmentsFileOffset {v}", FORM, [change("segmentsFileOffset", v)]) for v in (0, 1608, 4092, 8192, 2 ** 32 - 4)),
    *((f"map of {v} bytes", None if v < 1 << 20 else FORM, [change("bitmapSize", v)]) for v in (0, 24, g("bitmapSize") - 4, g("bitmapSize") + 4, g("bitmapSize") + 1, 1 << 20, 2 ** 32 - 4)), *((f"a picture of {v} bytes that is not there", None, [change("previewSize", v), change("previewPageListSize", 8)]) for v in (4, 8, PAGE, PAGE + 8, 2 ** 32 - 8)),
    ("deviceBase", FORM, [change("deviceBase", 4096)]), *((f"blocks of {v}", None if v in (8192, 16384) else FORM, [change("deviceBlockSize", v)]) for v in (0, 512, 4097, 8192, 12288, 16384, 1 << 21, 1 << 31)), *((f"a list of {v} bytes", None if v == 48 else FORM, [change("fileExtentMapSize", v)]) for v in (0, 16, 33, 48, (1 << 20) + 16, 2 ** 32 - 16)),
    ("the sum", SUM, [change("restore1Sum", g("restore1Sum") ^ 1)]), *((f"a changed word in page {i} of the kernel", SUM, [at(word(i), bytes([plain.file[word(i)] ^ 0x10]))]) for i in range(plain.count)),
    # places on the drive
    *((f"the file at {a:#x}, {n:#x} bytes", w, [ext(0, a, n)]) for a, n, w in ((0x101000, 0x800000, FORM), (0x100000, 0, PART), (0x100000, 0x800001, PART), (0x100000, SIZE, PART), (0x100000, 2 ** 64 - 4096, PART), (0x100000, 4096, SHORT), (0x100000, 0x100000, SHORT))), ("a second place, but no end", FORM, [ext(1, 0x900000, 4096)]),
    # the kernel's pieces
    *((f"a piece on the boot loader, {a:#x}", w, [seg(2, a // PAGE, 2)]) for a, w in ((0x40400000, OUT), (0x4047c000, OUT), (0x42000000, LOADER), (0x421fc000, LOADER), (0x41ffc000, LOADER))), *((f"a piece at page {p:#x}, {n:#x} pages", w, [seg(2, p, n)]) for p, n, w in ((0, 2, OUT), (page0 - 1, 2, OUT), (0x44000000 // PAGE, 2, OUT), (0x44000000 // PAGE - 1, 2, OUT), (2 ** 32 - 1, 2, OUT), (page0 + 40, 2 ** 32 - 1, OUT), (page0 + 40, 3, FIT), (page0 + 40, 1, FIT), (page0 + 40, 0, FIT), (free_page, 2, FREE), (page0 + 100, 2, FREE), (page0 + 21, 2, FIT), (page0 + 1, 2, FIT))),
    ("one piece too many", FIT, [seg(3, page0 + 61, 1)]), ("the code outside of the memory", "the kernel's code is outside of the memory", [change("restore1CodePhysPage", 5)]), ("the code in no piece", ENTRY, [change("restore1CodePhysPage", page0 + 21), change("restore1StackOffset", (page0 + 62 - page0 - 21) * PAGE)]), ("the entry behind the code", ENTRY, [change("restore1CodeOffset", 3 * PAGE)]), ("the entry at an odd place", ENTRY, [change("restore1CodeOffset", 0x2002)]), ("the entry far away", ENTRY, [change("restore1CodeOffset", 2 ** 32 - 4)]),
    *((f"the stack {v:#x}", STACK, [change("restore1StackOffset", v)]) for v in ((page0 + 601 - code) * PAGE, g("restore1StackOffset") + 8, 2 ** 32 - 16, (0x44000000 // PAGE - code) * PAGE + 16, (first - code) % 2 ** 18 * PAGE)),
    # the map
    *((f"the map: {what}", w, [at(m + o, u32(v))]) for what, o, v, w in (("size", 0, g("bitmapSize") - 4, MAP), ("pages", 4, 1, MAP), ("no bank", 8, 0, MAP), ("two banks", 8, 2, MAP), ("very many", 8, 2 ** 32 - 1, MAP), ("begins later", 12, page0 + 32, MAP), ("begins behind its end", 12, 0x44000000 // PAGE, MAP), ("ends later", 16, 0x44000000 // PAGE + 31, MAP), ("ends at the very end", 16, 2 ** 32 - 1, MAP), ("words", 20, 1, MAP), ("very many words", 20, 2 ** 32 - 1, MAP))), ("all is free", TWICE, [at(m + 24, b"\xff" * 448)]),
    # the packed pages
    ("a run that is empty", LONG, [at(run0 + 4, u32(0))]), ("a run that is too long", None, [at(run0 + 4, u32(2 ** 31))]), ("one page more in a run", None, [at(run0 + 4, u32(struct.unpack_from("<I", plain.file, run0 + 4)[0] + 1))]), ("a page outside of the memory", TWICE, [at(run0, u32(3))]), ("a page at the very end", None, [at(run0, u32(2 ** 32 - 1))]), ("a page twice", TWICE, [at(plain.runs[1], u32(first))]), ("a page of the kernel's pieces", FREE, [at(plain.runs[-1], u32(code))]), ("the page of the stack", STACK, [at(plain.runs[-1], u32(page0 + 61))]), ("a page that is free", TWICE, [at(run0, u32(free_page))]),
    *((f"a tag {v:#x}", w, [at(tag0, u32(v))]) for v, w in ((0, PACKED), (TAG, PACKED), (TAG | 0x4001, PACKED), (TAG | 0x7fff, PACKED), (TAG | 0x800004, PACKED), (0x54000004, PACKED), (TAG | 0x10004, PACKED), (TAG | (struct.unpack_from("<I", plain.file, tag0)[0] & 0x7fff) + 4, None)))]
answers = cases(drive, [[W, *l] for _, _, l in rows]); check_all("a damaged image: refused for its own reason, marked as used, and nothing written elsewhere", [(w, (a["result"], a["writes"], a["own"], a["why"] if why else None), ("refused", "1", "fine", why)) for (w, why, _), a in zip(rows, answers)])
check("each reason comes up, or is looked at below", set(a["why"] for a in answers) >= {FORM, SHORT, PART, MAP, PACKED, OUT, FIT, SUM, KEY, LOADER, FREE, ENTRY, STACK, TWICE, LONG, ROOM})
many = usual(4, pieces(5, 300, 0x8000)); d = on_drive(many, "many"); entry = lambda i, *v: f"{many.on(many.block + 16 * (i - 2))}:{u64(*v).hex()}"; far = [("beyond the drive", PART, [entry(200, SIZE, 4096)]), ("over its end", PART, [entry(299, SIZE - 4096, 8192)]), ("not whole blocks", PART, [entry(2, 0x200000, 4095)]), ("empty in the middle", PART, [entry(150, 0, 0)]), ("no end", FORM, [entry(300, 0x200000, 4096)]), ("at the very end of all numbers", PART, [entry(77, 2 ** 64 - 4096, 4096)]), ("very long", PART, [entry(77, 0x200000, 2 ** 63)])]
check_all("the same in the list behind the head", [(w, (a["result"], a["writes"], a["own"], a["why"]), ("refused", "1", "fine", why)) for (w, why, _), a in zip(far, cases(d, [[f"where:{many.where}", *l] for _, _, l in far]))])
shot = usual(7, picture={p: noise(r, PAGE) for p in range(0x43000000 // PAGE, 0x43000000 // PAGE + 20)}); d = on_drive(shot, "shot"); begin = shot.map_at - shot.shot; q = lambda o, *v: f"{shot.on(begin + o)}:{u32(*v).hex()}"
rows = [("a page outside of the memory", [q(0, 1)]), ("a run that is too long", [q(4, 2 ** 31)]), ("one more", [q(4, 2)]), ("ends early", [q(8, 0, 0)]), ("no end", [q(160, 0x43000000 // PAGE + 30, 1)]), ("a page twice", [q(8, 0x43000000 // PAGE)]), ("a longer list", [f"{shot.on(140)}:{u32(2 ** 32 - 8).hex()}"]), ("an odd list", [f"{shot.on(140)}:{u32(7).hex()}"])]
check_all("a damaged picture of the screen", [(w, (a["result"], a["writes"], a["own"]), ("refused", "1", "fine")) for (w, _), a in zip(rows, cases(d, [[f"where:{shot.where}", *l] for _, l in rows]))])
banks = usual(8, below=[(0x400, 0x4ff)], low={0x410 + i: noise(r, 4) for i in range(30)}); d = on_drive(banks, "banks"); found = cases(d, [[f"where:{banks.where}", w] for w in (f"{banks.on(banks.map_at + 16)}:{u32(0x40a00000 // PAGE).hex()}", "high:0x43000000", "low:0x40828000")]); check("two banks that lie on each other; a machine with less memory than the image's; one whose kernels lie higher", [(x["result"], x["why"], x["own"]) for x in found], [("refused", w, "fine") for w in (MAP, MORE, OUT)])

# ---- the drive fails ----
reads = cases(drive, [[W, f"read:{n}"] for n in range(1, 8)]); check_all("the n-th read fails, and all after it: never ready, and nothing written elsewhere", [(n, (a["result"], a["own"]), ("stays", "fine")) for n, a in enumerate(reads[:3], 1)]); check("what is not read at all is not written", (reads[0]["writes"], reads[0]["why"]), ("0", "the drive did not read"))
cannot = "it could not be marked as used on the drive"; rows = [("no write", "none", "0", "a session on this kind of drive cannot be marked as used"), ("the write fails", "fail", "1", cannot), ("the drive says that it wrote, and did not", "lost", "1", cannot), ("it wrote something else", "half", "1", cannot)]; check_all("an image that cannot be marked as used is never ready", [(w, (a["result"], a["writes"], a["why"], a["own"]), ("stays", n, why, "fine")) for (w, _, n, why), a in zip(rows, cases(drive, [[W, f"write:{how}"] for _, how, _, _ in rows]))])
a, b = cases(drive, [[W, "other"], [W, "other", change("signature", USED)]]); check("a start that is for something else marks the image, and leaves a used one alone", [(x["result"], x["writes"], x["why"], x["own"]) for x in (a, b)], [("refused", "1", "this start is for something else", "fine"), ("none", "0", "the image is used, or was never finished", "fine")])
check_all("the word among the boot arguments", [(w, run(program, "word", w), str(v)) for w, v in (("boot-image=0", 1), ("-v boot-image=0", 1), ("boot-image=0 -v", 1), ("a boot-image=0 b", 1), ("", 0), ("boot-image=01", 0), ("boot-image=1", 0), ("my-boot-image=0", 0), ("boot-image", 0), ("boot-image=", 0), ("boot-image=00 boot-image=0", 1))])

# ---- wrong bytes anywhere ----
def anywhere(s, seed):
    q = random.Random(seed); out = []
    for _ in range(q.choice((1, 1, 2, 4))):
        where = q.choice((q.randrange(HEAD), q.randrange(16), FIELDS["hibSegInfo"][0] + q.randrange(48), FIELDS["fileExtentMapSize"][0] + q.randrange(36), s.map_at + q.randrange(24), s.map_at + q.randrange(480), q.choice(s.runs) + q.randrange(8), q.choice(s.tags) + q.randrange(4), s.block + q.randrange(max(1, len(s.lists) - 32)), s.end_at + q.randrange(8)))
        if not 88 <= where < 92: out.append(f"{s.on(where)}:{bytes([q.choice((q.randrange(256), 0, 255, 1, 128))]).hex()}")
    return out
for s, name, count in ((plain, "plain", 900), (many, "many", 500), (shot, "shot", 300)):
    found = cases(f"{T}/{name}", [[f"where:{s.where}", *anywhere(s, i)] for i in range(count)]); check_all(f"wrong bytes anywhere, {name}: no bad access, no write elsewhere, marked in every case", [(i, (a["own"], a["writes"], a["result"] in ("ready", "refused")), ("fine", "1", True)) for i, a in enumerate(found)])

# ---- the drive's own command ----
nvme = build("nvme-test", "nvme-test.c", "../nvme.c")
for shift in (9, 12): check(f"the one write, on a made-up drive with blocks of {1 << shift} bytes", run(nvme, shift), "fine")
end()
