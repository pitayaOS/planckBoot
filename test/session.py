# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""A session of macOS on a drive, written step by step as hibernate_write_image() does it (XNU: IOHibernateIO.cpp), from made-up memory. For hibernate.py, and for qemu/try.py."""
import random, struct
PAGE, BLOCK, HEAD, MASK = 0x4000, 4096, 1608, 0xffffffff
WAITS, USED, TAG, END = 0x73696d65, 0x7a7a7a7a, 0x53000000, 0x686f0000
READ, WRITE, EXECUTE = 1, 2, 4
# struct IOHibernateImageHeader for arm64: where, and which form. hibernate.py compares it with XNU's own if XNU=<its folder> is given
FIELDS = {"imageSize": (0, "Q"), "image1Size": (8, "Q"), "restore1CodePhysPage": (16, "I"), "restore1CodeVirt": (24, "Q"), "restore1PageCount": (32, "I"), "restore1CodeOffset": (36, "I"), "restore1StackOffset": (40, "I"), "pageCount": (44, "I"), "bitmapSize": (48, "I"),
    "restore1Sum": (52, "I"), "image1Sum": (56, "I"), "image2Sum": (60, "I"), "actualRestore1Sum": (64, "I"), "signature": (88, "I"), "encryptStart": (120, "Q"), "previewSize": (136, "I"), "previewPageListSize": (140, "I"), "handoffPages": (160, "I"), "handoffPageCount": (164, "I"),
    "options": (176, "I"), "lastHibAbsTime": (208, "Q"), "hwClockOffset": (216, "Q"), "kernelSlide": (412, "Q"), "encryptEnd": (456, "Q"), "deviceBase": (464, "Q"), "deviceBlockSize": (472, "I"), "segmentsFileOffset": (476, "I"), "hibSegInfo": (676, "160s"), "fileExtentMapSize": (1572, "I"), "fileExtentMap": (1576, "32s")}
u32 = lambda *v: struct.pack(f"<{len(v)}I", *v); u64 = lambda *v: struct.pack(f"<{len(v)}Q", *v)

def put(head, **values):
    for name, v in values.items(): at, form = FIELDS[name]; struct.pack_into("<" + form, head, at, v)
def get(head, name): at, form = FIELDS[name]; return struct.unpack_from("<" + form, head, at)[0]
def sum_page(page, number): return struct.unpack_from("<I", page, 4 * (number & (PAGE // 4 - 1)))[0]           # hibernate_sum_page()

class Session:
    """pieces: [(page, contents, protection)], the first with EXECUTE has the entry, `entry` bytes from its beginning. stack: the page number behind it. wired: {page: contents}; a page is PAGE bytes as they are, 4 bytes that fill it, or packed ones of any other length.
    free: pages whose contents nobody needs; all others of the banks are the kernel's. picture: {page: contents}. extents: where the file lies on the drive, [(byte, bytes)]"""
    def __init__(self, banks, pieces, entry, stack, wired, free, extents, picture=None, rest=b"image2" * 999, block=BLOCK, clock=5000, virt=0xfffffe0007004000, **head):
        code = next(p for p in pieces if p[2] & EXECUTE); lay = [*extents, (0, 0)]; lists = b"".join(u64(*e) for e in lay)
        self.banks, self.pieces, self.extents, self.entry, self.wired, self.clock, self.picture = banks, pieces, extents, code[0] * PAGE + entry, wired, clock, picture or {}
        f = bytearray(block) + lists[32:]; at = len(f)
        first = b"".join(p[1] for p in pieces); count = len(first) // PAGE; f += first                          # the pieces, one behind the other
        restore = sum(sum_page(first[i * PAGE:(i + 1) * PAGE], (virt + i) & MASK) for i in range(count)) & MASK
        shot = b""; listed = 0
        if picture: runs = b"".join(u32(p, 1) for p in sorted(picture)) + u32(0, 0); listed = len(runs); shot = runs + b"".join(picture[p] for p in sorted(picture))
        f += shot; self.map_at = len(f); words = []; total = 0                                                  # the map: a set bit is a page that may be written over
        for a, b in banks:
            n = (b - a + 32) // 32; bits = [0] * n; total += b - a + 1
            for p in range(a, a + 32 * n):
                if p in free or p > b: bits[(p - a) // 32] |= 0x80000000 >> (p - a) % 32
            words += [a, b, n, *bits]
        m = u32(12 + 4 * len(words), total, len(banks), *words); f += m; self.pages_at = len(f); self.tags = []; self.runs = []
        order = sorted(wired); i = 0
        while i < len(order):                                                                                   # runs of pages: the first one and how many, then each with its tag
            n = 1
            while i + n < len(order) and order[i + n] == order[i] + n: n += 1
            self.runs.append(len(f)); f += u32(order[i], n)
            for p in order[i:i + n]: c = wired[p]; self.tags.append(len(f)); f += u32(TAG | len(c)) + c + bytes(-len(c) % 4)
            i += n
        self.end_at = len(f); f += u32(order[-1] + 1 if order else 0, 0); f += bytes(-len(f) % block); size1 = len(f); f += rest; f += bytes(-len(f) % block); h = bytearray(HEAD)
        put(h, imageSize=len(f), image1Size=size1, restore1CodePhysPage=code[0], restore1CodeVirt=virt, restore1PageCount=count, restore1CodeOffset=entry, restore1StackOffset=(stack - code[0]) * PAGE, pageCount=len(wired), bitmapSize=len(m), restore1Sum=restore, signature=WAITS, previewSize=len(shot),
            previewPageListSize=listed, hwClockOffset=clock, deviceBlockSize=block, segmentsFileOffset=at, hibSegInfo=b"".join(u32(0, p, len(c) // PAGE, how) for p, c, how in pieces).ljust(160, b"\0"), fileExtentMapSize=len(lists), fileExtentMap=lists[:32])
        put(h, **head); f[:HEAD] = h; self.file, self.head, self.size1, self.lists, self.count, self.block, self.shot = bytes(f), bytes(h), size1, lists, count, block, len(shot)
        assert sum(n for _, n in extents) >= len(f), (len(f), extents)
        self.where = f"{extents[0][0]:x}:0"
    def spots(self):                                                                                            # where on the drive a byte of the file is
        at = 0
        for start, n in self.extents: yield at, start, n; at += n
    def on(self, at): return next(start + at - a for a, start, n in self.spots() if a <= at < a + n)
    def write(self, drive):
        for at, start, n in self.spots(): drive[start:start + min(n, max(0, len(self.file) - at))] = self.file[at:at + n]
        return drive
    def expect(self, page, counter=1000):
        """What has to lie in the memory: the image, by the places that hibernate_kernel_entrypoint() works out; the page for the handoff; the pieces"""
        whole = (self.size1 + PAGE - 1) // PAGE; h = bytearray(self.head); put(h, handoffPages=page + whole, handoffPageCount=1, actualRestore1Sum=get(h, "restore1Sum"), hwClockOffset=(self.clock - counter) % 2 ** 64)
        lists = FIELDS["fileExtentMap"][0]; code = lists + len(self.lists); shot = code + self.count * PAGE; m = shot + self.shot; size = get(h, "bitmapSize"); out = [(0, bytes(h[:lists])), (lists, self.lists), (code, b"".join(p[1] for p in self.pieces)), (m, self.file[self.map_at:self.map_at + size]), (m + size, self.file[self.pages_at:self.size1])]
        if self.shot: out.append((shot, self.file[self.map_at - self.shot:self.map_at]))
        return [*out, (whole * PAGE, u32(END, 0).ljust(PAGE, b"\0")), ((whole + 1) * PAGE, b"".join(p[1] for p in self.pieces))]

def noise(r, n): return r.randbytes(n)
def contents(r):
    k = r.random(); return noise(r, PAGE) if k < .3 else noise(r, 4) if k < .5 else noise(r, r.randrange(5, PAGE))
def usual(seed=1, extents=((0x100000, 0x800000),), wired=300, spread=40, entry=0x2000, mark=b"XNUatEL2", base=0x40000000, code=None, **more):
    """A small machine as in hibernate-test.c: its memory from 40800000 to 44000000, or from `base` + 800000 on. The kernel's pieces and its stack in the first 2 MiB, wired pages behind that, `spread` of them anywhere above. code: the piece with the entry, a program"""
    r = random.Random(seed); first, last = (base + 0x800000) // PAGE, (base + 0x4000000) // PAGE - 1; text = bytearray(code or noise(r, 3 * PAGE)); text[(entry & ~4095) + 8:(entry & ~4095) + 16] = mark
    pieces = [(first + 9, noise(r, PAGE), READ), (first + 20, bytes(text), READ | EXECUTE), (first + 40, noise(r, 2 * PAGE), READ | WRITE)]; stack = first + 62; taken = {p + i for p, c, _ in pieces for i in range(len(c) // PAGE)} | {stack - 1, stack - 2}
    pages = [p for p in range(first, first + 512) if p not in taken][:wired]; top = (base + 0x1000000) // PAGE; low = more.pop("low", {}); apart = {*low, *(more.get("picture") or ()), *more.get("kept", ())}
    far = r.sample([p for p in range(top + 16, last) if p not in apart], spread)
    free = set(range(first, last + 1)) - taken - set(pages) - set(far) - apart; more.pop("kept", 0)                  # kept: pages that are neither free nor in the image
    memory = {**{p: contents(r) for p in [*pages, *far]}, **low}
    return Session([*more.pop("below", []), (first, last)], pieces, entry, stack, memory, free, list(extents), **more)
