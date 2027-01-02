#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""pack.py: macos.img, the one file that a Raspberry Pi 5's firmware starts: planckBoot, the kernel with its drivers and three device trees, for every start from Recovery to macOS.

  pack.py --kernel <kernel collection> --loader <what build.sh made> --recovery <tree.dts> --update <tree.dts> --macos <tree.dts> --build <build of macOS, e.g. 25G450> <macos.img to write>

--recovery-kernel: a kernel collection of its own for Recovery and the installer's second stage. Then there are two files: recovery.img, beside macos.img, has these two stages, and planckBoot reads it only when it needs them.
Without --recovery and --update macos.img alone is made, for a recovery.img that is there already. With --update alone it has the installer's second stage, too: for a set of its own, with which an update to this version of macOS goes on (Using.md).
--build is the build that the collection's drivers are for: planckBoot does not start the installer's second stage if Apple has sent another one; an installed macOS is not compared. --add-recovery, --add-update, --add-first, --add-macos: more boot arguments for that stage, with an equals sign, as they begin with a dash: --add-macos="-v".
--trust-cache: a list of the programs that macOS shall trust although they are not Apple's; with it the installed macOS checks programs' signatures.
--restore-version: RestoreLongVersion in RestoreVersion.plist of the macOS that is installed. Apple's start page needs it to start another system than Recovery (Using.md).
--password-page: the folder of the graphics bundle, for the page where FileVault asks for the password. It goes into password.img, beside macos.img, and its sum into macOS's tree: the kernel takes no other one, so the two files always change together.
--setup: the number of PitayaSetup's job. With --trust-cache, macOS's protected folders are closed as soon as the settings say pitaya-setup-<the first 8 letters of its volume group>=<this number>.
--set: the name of the folder on FIRMWARE in which this macos.img and its password.img lie, at most 8 letters and digits; without it they lie in no folder.
--slide: the kernel's addresses are other ones at each start, so that nobody can foretell them (Using.md). Only with a kernel that has been started that way. It counts for the stages of --kernel; those of --recovery-kernel, and a recovery.img that is there already, stay as they are.
--session: macOS can go on from a saved session (Using.md, Hibernation). For trials only, and not safe for everyday use: nothing protects a session against being changed or exchanged.
--text: a start shows its text on the screen and on the serial line, for developers; without it the screen shows planckBoot's mark.
--adtc: where adtc is, which turns a .dts into Apple's form of a device tree (github.com/pitayaOS/adtc); --cc: a compiler for bare AArch64; --time: seconds since 1970, for the same image twice.
Nothing of a board goes in: its numbers, its memory and its screen are left empty, and planckBoot fills them in at each start."""
import argparse, hashlib, os, re, stat, struct, subprocess, sys, tempfile, time, zlib

FORM = 2                                         # of recovery.img. Goes up when a planckBoot that knows only the older one would misread it (image.h)
HERE = os.path.dirname(os.path.abspath(__file__))
BASE = 0x43000000                                # where the kernel's memory begins: its virtual base modulo 32 MiB
HEADER = 0x4000                                  # the collection lies one page behind it
PRAM = BASE - 0x80000                            # 512 KiB in which the kernel leaves its last words. As much below them is for planckBoot's copy (one.c, PANIC_AT)
LOADER, LOADER_MOST = 0x41000000, 0x70000
AGREED = b"planckB2"                             # at +0x18 of what build.sh makes: it and head.S fit together (launch.c)
SECOND_MOST, SECOND_TOP = 0x10000000, 0xC0000000 - 0x1004000      # the largest recovery.img that planckBoot reads, and how far it may reach in the memory (one.c, other())
CPU_ENTRY = LOADER + 0x30                        # cores 1 to 3 start here (secondary.S)
PAGE, STRETCH, PIECE = 0x4000, 0x10000, 0x100000
SCREEN = (0x3F400000, 0, 7680, 1920, 1080, 32)   # only if the firmware names none: address, -, bytes in a row, width, height, bits
TRUST_ROOM = 0x100000                            # for Apple's lists of programs, which planckBoot reads from the drive
POLICY_ROOM = 0x4000                             # for the local policy

# What planckBoot fills in at a start, and how many bytes: a tree without a placeholder or room for it would end the start on the board
EVERY = {"chosen": {"dram-base": 8, "dram-size": 8, "random-seed": 256, "nvram-proxy-data": 0x10000, "nvram-current-bank": 4, "unique-chip-id": 8}, "arm-io/rp1/ethernet": {"local-mac-address": 6}}
APPROVED = {"chosen": {"boot-nonce": 8, "boot-manifest-hash": 48}, "chosen/secure-boot-hashes": {"sfr-manifest-hash": 48}}
INSTALLED = {"chosen": {"apfs-preboot-uuid": 37, "boot-objects-path": 140, "root-snapshot-name": 85}, "chosen/secure-boot-hashes": {"system-volume-auth-blob": 208, "base-system-volume-auth-blob": 208},
             "chosen/asmb": {"lp-nsih": 48, "lp-lpnh": 48, "lp-rpnh": 48, "lp-spih": 48, "lp-stng": 8, "lp-smb0": 4, "lp-smb1": 4, "lp-smb2": 4, "lp-hrlp": 1}}
RADIO = {"cyw43455": {"local-mac-address": 6, "firmware": 48}, "bluetooth": {"local-bd-address": 6, "firmware": 16}}
# The node of the partition PitayaNOR, which can stand in for the flash chip, and what goes into /chosen with it; a tree without that node knows only the chip
STORE = {"memory": 16, "drive-serial": 40, "disk-uuid": 16, "partition-uuid": 16, "partition-start": 8, "partition-size": 8, "store-id": 16, "layout-version": 4, "state": 4, "reason": 128}
CHOICE = {"pitaya-nor-owner": 16, "nor-choice": 128}
NEEDED = {"recovery": [EVERY], "update": [EVERY, APPROVED], "macos": [EVERY, APPROVED, INSTALLED]}
CLOCKS = ("timebase-frequency", "fixed-frequency")

# What every stage gets, and what each has beside it. UNCHECKED switches macOS's check of program signatures off (Using.md, Security). Only the everyday start does without: Apple's small system runs scripts that are in none of its lists
COMMON = "bcm2712-full-clocks=1"
# WAITING: Apple's watchdogs do not end a start of Recovery or of the installer, whose services stay busy for ever
WAITING = "-wdt-no-iokit wdt=-1"
STAGES = {"recovery": f"{WAITING} bcm2712-display-dark=0", "update": f"{WAITING} -restore rd=md0", "first": "", "macos": ""}

TEXT = "serial=3 -noprogress -v"                 # with --text: planckBoot and the kernel write on the screen, the kernel also on the serial line
UNCHECKED = "amfi_get_out_of_my_way=1 amfi_allow_any_signature=1"
MIB, PAGE_MOST, PAGE_SUM = 1 << 20, 0x8000000, "pitaya-page-sha256"     # password.img: the largest that planckBoot reads (one.c, password_page()), and the property with its sum
OWN_ROOM = 0x1000                                # at the end of TRUST_ROOM, for a list of programs that are not Apple's (fetch.c)

def own_list(path):
    """A trust cache's module, version 2: u32 2, a uuid, u32 number, then for each program 20 bytes of its fingerprint, its kind and flags, in rising order"""
    if not path: return b""
    b = open(path, "rb").read(); n = struct.unpack_from("<I", b, 20)[0] if len(b) >= 48 else 0; rows = [b[24 + 24 * i:44 + 24 * i] for i in range(min(n, OWN_ROOM))]
    if not n or struct.unpack_from("<I", b)[0] != 2 or len(b) != 24 + 24 * n or len(b) > OWN_ROOM or any(x >= y for x, y in zip(rows, rows[1:])): sys.exit(f"{path} is no trust cache of version 2 with 1 to {(OWN_ROOM - 24) // 24} programs in rising order")
    return b

def common(o): return f"{COMMON} {TEXT if o.text else ''}".strip()

def up(n, to=PAGE): return (n + to - 1) & ~(to - 1)
def u32(*v): return struct.pack(f"<{len(v)}I", *v)
def u64(*v): return struct.pack(f"<{len(v)}Q", *v)

class Wrong(Exception): """What a tree lacks, or has too much"""
# A node of Apple's device tree: (its properties as [name, bytes, whether it is a placeholder], its children). The top bit of a property's length marks a placeholder
def read_node(b, at=0):
    (properties, children), at = struct.unpack_from("<2I", b, at), at + 8
    node = ([], [])
    for _ in range(properties):
        size = struct.unpack_from("<I", b, at + 32)[0]; mark, size = size >> 31, size & 0x7FFFFFFF
        node[0].append([b[at:at + 32].split(b"\0")[0].decode(), bytes(b[at + 36:at + 36 + size]), mark]); at += 36 + up(size, 4)
    for _ in range(children):
        child, at = read_node(b, at); node[1].append(child)
    return node, at
def write_node(node):
    out = u32(len(node[0]), len(node[1]))
    for name, value, _ in node[0]: out += name.encode().ljust(32, b"\0") + u32(len(value)) + value + bytes(-len(value) % 4)
    return out + b"".join(map(write_node, node[1]))
def find(node, name): return next((p for p in node[0] if p[0] == name), None)
def value(node, name): return (find(node, name) or [name, None])[1]
def waits(node, name): return bool((find(node, name) or [name, b"", 0])[2])      # whether it is a placeholder
def title(node): return (value(node, "name") or b"").rstrip(b"\0").decode()
def child(node, path):
    for name in path.split("/") if path else ():
        node = next((c for c in node[1] if title(c) == name), None)
        if node is None: raise Wrong(f"it has no node {path}")
    return node
def need(p, size, what):
    """Whether this property has so many bytes. A placeholder says it at the end of its text: loader/dram-size/0x8"""
    said = re.search(rb"/0x([0-9A-Fa-f]+)\0*$", p[1]) if p and p[2] else None; have = int(said[1], 16) if said else 0 if not p or p[2] else len(p[1])
    if have != size: raise Wrong(f"{what} has {f'{have} bytes' if have else 'nothing'} where {size} are needed")
def put(root, path, name, new):
    """Another value of the same length, also for a placeholder; None: the property goes away"""
    node = child(root, path); p = find(node, name)
    if new is None: node[0][:] = [p for p in node[0] if p[0] != name]; return
    need(p, len(new), f"{path}/{name}"); p[1:] = [new, 0]
def empty(root, path, name): put(root, path, name, bytes(len(value(child(root, path), name) or b"")))
def placeholders(node, path=""):
    """The paths of those that are left"""
    return [path + p[0] for p in node[0] if p[2]] + [x for c in node[1] for x in placeholders(c, f"{path}{title(c)}/")]

def has_store(root): return any(title(c) == "pitaya-nor" for c in root[1])

def tree(o, stage, folder, *places):
    """The tree of one stage, as the kernel gets it"""
    source, encoded = os.path.abspath(getattr(o, stage)), f"{folder}/{stage}.adt"
    if subprocess.run([o.adtc, "-q", "-I", "dts", "-O", "adt", "-i", os.path.dirname(source), "-o", encoded, source]).returncode: sys.exit(f"{source}: adtc does not encode it")
    root, _ = read_node(open(encoded, "rb").read())
    try:
        fill(root, stage, o.time, o.page, o.counters, *places)
        if stage == "macos":                                                        # the kernel takes the graphics files only with this sum
            chosen = child(root, "chosen"); chosen[0][:] = [p for p in chosen[0] if p[0] != PAGE_SUM] + ([[PAGE_SUM, o.page_sum, 0]] if o.page_sum else [])
        if o.restore_version:
            chosen = child(root, "chosen"); m = next((c for c in chosen[1] if title(c) == "manifest-properties"), None)
            if not m: m = ([["name", b"manifest-properties\0", 0]], []); chosen[1].append(m)
            m[0][:] = [p for p in m[0] if p[0] != "love"] + [["love", o.restore_version.encode() + b"\0", 0]]
        if o.meter:                                                                 # one bar on the screen from planckBoot into the kernel. Numbers that count for nothing until planckBoot has written its own
            names = ("progress-meter-start", "progress-meter-end"); chosen = child(root, "chosen"); chosen[0][:] = [p for p in chosen[0] if p[0] not in names] + [[names[0], b"\xff" * 4, 0], [names[1], bytes(4), 0]]
        asks = [n for n, on in (("pitaya-slide", o.slides), ("pitaya-session", o.session and stage == "macos"), ("pitaya-watchdog", o.watched and stage == "macos")) if on]; chosen = child(root, "chosen")      # what planckBoot does only if the image says so, whatever the .dts has
        chosen[0][:] = [p for p in chosen[0] if p[0] not in ("pitaya-slide", "pitaya-session", "pitaya-watchdog")] + [[n, u32(1), 0] for n in asks]
        chosen[0][:] = [p for p in chosen[0] if p[0] != "pitaya-set"] + [["pitaya-set", o.set.encode().ljust(16, b"\0"), 0]] * (stage == "macos")
        if stage == "macos":                                                        # planckBoot writes 2 and 1 there, or takes them out
            chosen = child(root, "chosen"); names = ("pitaya-text", "text-start"); chosen[0][:] = [p for p in chosen[0] if p[0] not in names] + [[name, bytes(4), 0] for name in names]
        if o.setup and stage == "macos":
            chosen = child(root, "chosen"); chosen[0][:] = [p for p in chosen[0] if p[0] != "pitaya-setup"] + [["pitaya-setup", u32(o.setup), 0]]
    except Wrong as e: sys.exit(f"{source}: {e}")
    return write_node(root)
def fill(root, stage, now, page, counters, lists, none, policy):
    """The values that are the same for every board, and room where planckBoot fills in what is the board's or the drive's"""
    chosen = child(root, "chosen")
    for path, names in ((p, n) for part in NEEDED[stage] for p, n in part.items()):
        for name, size in names.items():
            p = find(child(root, path), name); need(p, size, f"{path}/{name}")
            if p[2] and name != "dram-base": p[1:] = [bytes(size), 0]           # that one planckBoot only reads
    for name in ("dram-size", "random-seed", "nvram-proxy-data", "nvram-current-bank", "unique-chip-id"): empty(root, "chosen", name)
    empty(root, "arm-io/rp1/ethernet", "local-mac-address"); put(root, "chosen", "utc-time", u64(now)); put(root, "pram", "reg", u64(PRAM, BASE - PRAM))
    # Each only where that stage has it: Recovery's disk, the second stage's RAM disk, macOS's lists and policy
    put(root, "chosen/memory-map", "PiDisk", bytes(16) if stage == "recovery" else None); put(root, "chosen/memory-map", "RAMDisk", bytes(16) if stage == "update" else None)
    places = child(root, "chosen/memory-map")[0]; places[:] = [p for p in places if p[0] != "PitayaPage"] + ([["PitayaPage", bytes(16), 0]] if stage == "macos" and page else [])
    put(root, "chosen/memory-map", "TrustCache", u64(*lists) if stage == "macos" else None); put(root, "chosen", "boot-uuid", None if stage == "update" else bytes(37))
    # Recovery: no list yet, but the kernel takes later ones that Apple has signed only if the entry is there. It reads the address also with length 0: zeros have to lie there
    if stage == "recovery": child(root, "chosen/memory-map")[0].append(["TrustCache", u64(none, 0), 0])
    # Where planckBoot has laid the last panic's log (panic.c); zeros: there is none. In every tree, whatever its .dts says
    places = child(root, "chosen/memory-map")[0]; places[:] = [p for p in places if p[0] != "PitayaPanicLog"] + [["PitayaPanicLog", bytes(16), 0]]
    if stage == "macos": put(root, "chosen/boot-object-manifests", "lpol", u64(*policy)); put(root, "chosen/boot-object-manifests", "ibot", None)
    else: chosen[1][:] = [c for c in chosen[1] if title(c) != "boot-object-manifests"]
    io = child(root, "arm-io")
    if stage != "macos": io[1][:] = [c for c in io[1] if title(c) not in ("hevc", "iommu-codec")]; root[1][:] = [c for c in root[1] if title(c) != "sound"]      # nobody plays films or music there
    parts = {title(c): c for c in io[1]}
    for node, sizes in RADIO.items():                                           # Wi-Fi and Bluetooth, if the tree has them: planckBoot fills them in
        if node in parts:
            for name, size in sizes.items(): put(root, f"arm-io/{node}", name, bytes(size))
    store = has_store(root)                                                     # planckBoot fills this node in, or takes it out, as planck.txt says at the start
    for name, size in STORE.items() if store else (): put(root, "pitaya-nor", name, bytes(size))
    for name, size in CHOICE.items():
        if find(chosen, name) or (store and name == "pitaya-nor-owner"): put(root, "chosen", name, bytes(size))
    # The chip's stepping, c0 or d0: planckBoot puts the letter in. If the firmware does not say it, "?0" keeps the pins' driver from starting, as the pins of the two differ
    if "gpio" in parts: need(find(parts["gpio"], "pin-layout"), 3, "arm-io/gpio/pin-layout")
    if "gpio" in parts and waits(parts["gpio"], "pin-layout"): put(root, "arm-io/gpio", "pin-layout", b"?0\0")
    if "firmware" in parts and waits(parts["firmware"], "supply-milliamps"): put(root, "arm-io/firmware", "supply-milliamps", None)     # planckBoot does not know it, and it need not be there
    cpus = child(root, "cpus"); have = [title(c) for c in cpus[1]]; alone = have == ["cpu0"]
    if not alone and have != [f"cpu{n}" for n in range(4)]: raise Wrong("cpus has to have cpu0 alone, or cpu0 to cpu3")
    first = cpus[1][0]
    for core in map(title, cpus[1]):
        put(root, f"cpus/{core}", "psci-entry-addr", u64(CPU_ENTRY))
        for key in CLOCKS:                                                      # head.S sets the counter to 24 MHz, as on every Apple silicon Mac: Apple's Swift runtime counts on it
            if value(child(cpus, core), key) not in (u32(54000000), u32(24000000)): raise Wrong(f"cpus/{core}/{key} has to be <24000000> or <54000000>")
            put(root, f"cpus/{core}", key, u32(24000000))
    for n in range(1, 4) if alone else ():
        own = {"name": f"cpu{n}".encode() + b"\0", "state": b"halted\0", "reg": u32(n * 0x100), "l2-cache-id": u32(n), "cluster-core-id": u32(n)}
        cpus[1].append(([[k, own.get(k, v), 0] for k, v, _ in first[0] if k not in ("interrupts", "interrupt-parent")], []))      # those are made below, for each core its own
    gic = find(child(root, "arm-io/interrupt-controller"), "AAPL,phandle"); need(gic, 4, "arm-io/interrupt-controller/AAPL,phandle")
    for n, core in enumerate(cpus[1]) if counters else ():                      # the kernel looks for the interrupt of a core's counters, SPI 16 + n, in second place, as on Apple's chips; the first is the one between the cores. Only for a kernel that knows what to do with it
        if not find(core, "interrupts"): core[0].extend([["interrupts", u32(0, 0, 0x40, n, 48 + n, 1, 0x60, n), 0], ["interrupt-parent", gic[1], 0]])
    chosen[1].append(([["name", b"bootloader\0", 0], ["room", bytes(480), 0]], []))    # for what the board's own firmware says of its start (handoff.c)
    number = find(root, "serial-number")
    if number and not number[2] and any(number[1]): raise Wrong("it has a serial number: a tree for every board has a placeholder there")
    if number: put(root, "", "serial-number", bytes(32))
    else: root[0].append(["serial-number", bytes(32), 0])
    if left := placeholders(root): raise Wrong(f"nothing fills in {', '.join(left)}")

def kernel(path):
    """The collection as it lies in memory from BASE on, its entry, and its virtual base"""
    data = open(path, "rb").read(); magic, _, _, kind, commands = struct.unpack_from("<5I", data)
    if magic != 0xFEEDFACF or kind != 12: sys.exit(f"{path} is no kernel collection")
    segments, entry, at = [], None, 32
    for _ in range(commands):
        command, size = struct.unpack_from("<2I", data, at)
        if command == 0x19: segments.append(struct.unpack_from("<4Q", data, at + 24))
        elif command == 0x5: entry = struct.unpack_from("<Q", data, at + 16 + 32 * 8)[0]
        at += size
    virtual = next(v for v, _, f, n in segments if f == 0 and n); place = lambda v: HEADER + v - virtual
    memory = bytearray(max(place(v + s) for v, s, _, _ in segments if s))
    for v, s, f, n in segments:
        if s: memory[place(v):place(v) + n] = data[f:f + n]
    return memory, BASE + place(entry), virtual

TREES = ("recovery", "update", "macos")          # the first start after the installation has macOS's
def lay_out(o, folder, collection, stages):
    """All of the kernel's memory for these stages: (its bytes, entry, address of the boot arguments, the stages' words)"""
    code = open(collection, "rb").read(); o.slides = o.slide and collection == o.kernel; o.watched = b"io.xcr.BroadcomBCM2712Watchdog" in code; o.counters = b"\0cpu_counters\0" in code           # the kernel's own boot argument for that part of it
    memory, entry, virtual = kernel(collection)
    def add(b): memory.extend(bytes(-len(memory) % PAGE)); at = BASE + len(memory); memory.extend(b); memory.extend(bytes(-len(memory) % PAGE)); return at, len(b)
    installed = "macos" in stages; own = own_list(o.trust_cache); lists, policy = (add(bytes(TRUST_ROOM - OWN_ROOM) + own.ljust(OWN_ROOM, b"\0")), add(bytes(POLICY_ROOM))) if installed else ((0, 0), (0, 0)); none, _ = add(bytes(PAGE))
    made = {s: tree(o, s, folder, lists, none, policy) for s in TREES if s in stages}; stores = {has_store(read_node(t)[0]) for t in made.values()}
    trees = [add(made[s]) if s in made else (0, 0) for s in TREES]; own_tree = next(t for t in reversed(trees) if t[1])
    memory.extend(bytes(max(0, 0x4000000 - len(memory)))); at = BASE + len(memory)
    line = common(o).encode(); more = [" ".join(f"{'' if own and s == 'macos' else UNCHECKED} {STAGES[s]} {getattr(o, 'add_' + s)}".split()).encode() if s in stages else b"" for s in STAGES]
    if any(len(m) > 255 or len(line) + 1 + len(m) >= 900 for m in more): sys.exit("too many boot arguments")
    if not 0 < len(o.build) < 16: sys.exit("--build: such as 25G450")
    # XNU's boot_args, version 2; the size of the memory stays 0. Behind them planckBoot's table (one.c, struct table)
    b = struct.pack("<HH4x4Q", 2, 2, virtual - HEADER, BASE, 0, up(at + 1152)) + struct.pack("<6Q8x", *SCREEN) + struct.pack("<QI", virtual - HEADER + own_tree[0] - BASE, own_tree[1]) + line.ljust(1024, b"\0")
    b = b.ljust(0x800, b"\0") + b"PISTAGES" + b"".join(u64(*t) for t in trees) + b"".join(m.ljust(256, b"\0") for m in more) + o.build.encode().ljust(16, b"\0")
    memory.extend(b); memory.extend(bytes(-len(memory) % PAGE)); return bytes(memory), entry, at, more, stores

def pieces(memory):
    """What is not zero, in pieces of about 1 MiB; and the gaps, which head.S clears. Not PRAM: there the last kernel may have left its last words, which planckBoot keeps for macOS (panic.c)"""
    runs = []
    for i in range(0, len(memory), STRETCH):
        if not any(memory[i:i + STRETCH]): continue
        if runs and runs[-1][1] == i and i - runs[-1][0] < PIECE: runs[-1][1] = min(i + STRETCH, len(memory))
        else: runs.append([i, min(i + STRETCH, len(memory))])
    gaps, at = [], 0
    for a, e in runs + [[len(memory), 0]]:
        if a > at: gaps.append((BASE + at, BASE + a))
        at = e
    return [(BASE + a, memory[a:e]) for a, e in runs], gaps

def in_file(parts, before):
    """Their rows for the table, their bytes, and where these begin in the file: behind the rows and `before` more bytes. Sizes are multiples of 32"""
    parts = [(to, d + bytes(-len(d) % 32)) for to, d in parts]; at = up(before + 32 * len(parts), 4096); rows, body = b"", bytearray()
    for to, d in parts: rows += u64(to, at + len(body), len(d), zlib.crc32(d)); body += d + bytes(-len(d) % 4096)
    return rows, body, at

def head(o, folder):
    subprocess.run([o.cc, "-c", "-march=armv8-a+crc", "-o", f"{folder}/head.o", f"{HERE}/head.S"], check=True)
    subprocess.run([o.cc.removesuffix("gcc") + "objcopy", "-O", "binary", "-j", ".text", f"{folder}/head.o", f"{folder}/head.bin"], check=True); return open(f"{folder}/head.bin", "rb").read()

def page_of(bundle):
    """password.img: the files of the graphics bundle in one piece, for the page where FileVault asks for the password. "GPUPAGE1", u32 files, u32 0; for each a path of 176 bytes, u64 offset, u64 size; the contents; zeros up to a whole MiB. In front of it the head of
    recovery-part.py, which planckBoot checks. The kernel makes the folders and files anew, so what it could not make as it was stops here. Also the SHA-256 of what the kernel gets"""
    top = os.path.basename(os.path.abspath(bundle)); found = []
    def look(folder, path):
        names = sorted(os.listdir(folder))
        if not names: sys.exit(f"{bundle}: {path} is empty")
        for name in names:
            real, there = f"{folder}/{name}", f"{path}/{name}"; mode = os.lstat(real).st_mode
            if stat.S_ISDIR(mode): look(real, there)
            elif stat.S_ISREG(mode): found.append((there, open(real, "rb").read()))
            else: sys.exit(f"{bundle}: {there} is neither a file nor a folder")
    if not top.endswith(".bundle") or not os.path.isdir(bundle) or os.path.islink(bundle): sys.exit(f"{bundle} is not a bundle")
    look(bundle, top); found.sort(key=lambda f: f[0].encode()); at = 16 + 192 * len(found); table, body = b"", b""
    if len(found) > 64: sys.exit(f"{bundle} has {len(found)} files, and there is room for 64")
    for path, b in found:
        if not re.fullmatch(r"[A-Za-z0-9._+/-]{1,175}", path): sys.exit(f"{bundle}: {path} has a letter that is not allowed, or more than 175")
        if not b: sys.exit(f"{bundle}: {path} is empty")
        table += struct.pack("<176s2Q", path.encode(), at + len(body), len(b)); body += b + bytes(-len(b) % 16)
    b = struct.pack("<8s2I", b"GPUPAGE1", len(found), 0) + table + body; b += bytes(-len(b) % MIB); n = len(b) // MIB
    if MIB + len(b) > PAGE_MOST: sys.exit(f"{bundle} is too large: planckBoot reads {PAGE_MOST // MIB} MiB")
    return (b"PIRECOV1" + struct.pack(f"<Q2I{n}I", len(b), MIB, n, *(zlib.crc32(b[i * MIB:(i + 1) * MIB]) for i in range(n)))).ljust(MIB, b"\0") + b, hashlib.sha256(b).digest()

def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("kernel", "loader", "macos", "build"): a.add_argument(f"--{name}", required=True)
    for name in ("recovery", "update", "recovery-kernel"): a.add_argument(f"--{name}")
    for name in STAGES: a.add_argument(f"--add-{name}", default="")
    a.add_argument("--restore-version", default=""); a.add_argument("--setup", type=int, default=0); a.add_argument("--trust-cache", default=""); a.add_argument("--password-page", default=""); a.add_argument("--text", action="store_true"); a.add_argument("--set", default=""); a.add_argument("--slide", action="store_true"); a.add_argument("--session", action="store_true"); a.add_argument("--adtc", default="adtc"); a.add_argument("--cc", default="aarch64-none-elf-gcc"); a.add_argument("--time", type=int, default=int(time.time())); a.add_argument("out"); o = a.parse_args()
    if o.restore_version and not re.fullmatch(r"\d+(\.\d+){4},\d+", o.restore_version): a.error("--restore-version is RestoreLongVersion of macOS's RestoreVersion.plist, such as 1.2.345.0.0,0")
    if not re.fullmatch(r"[0-9A-Za-z]{0,8}", o.set): a.error("--set is a name of at most 8 letters and digits")
    if o.setup not in range(100000): a.error("--setup is a number from 1 to 99999")
    if (o.recovery or o.recovery_kernel) and not (o.recovery and o.update): a.error("with Recovery the installer's second stage comes along: --recovery and --update; --recovery-kernel only with both")
    second, beside = (f"{os.path.dirname(o.out) or '.'}/{name}" for name in ("recovery.img", "password.img")); small = ("recovery", "update"); stages = ("first", "macos") if o.recovery_kernel or not o.update else tuple(STAGES) if o.recovery else ("update", "first", "macos")
    if o.recovery_kernel and os.path.basename(o.out).lower() == "recovery.img": a.error("recovery.img is the name of the second file: name the first one macos.img")
    if o.password_page and os.path.basename(o.out).lower() == "password.img": a.error("password.img is the name of the file with the graphics files: name this one macos.img")
    with tempfile.TemporaryDirectory() as folder:
        kernel = open(o.kernel, "rb").read(); knows, sums = b"PitayaPage\0" in kernel, PAGE_SUM.encode() + b"\0" in kernel       # a kernel that asks for the sum takes nothing without one, so it gets no room for it either
        if o.password_page and not (knows and sums): sys.exit(f"{o.kernel} has no kernel that takes a password.img")
        page, o.page_sum = page_of(o.password_page) if o.password_page else (b"", b""); o.page = knows and (not sums or bool(o.page_sum))
        o.meter = all(b"progress-meter-start\0" in open(k, "rb").read() for k in (o.kernel, o.recovery_kernel) if k)
        first = head(o, folder); memory, entry, arguments, more, stores = lay_out(o, folder, o.kernel, stages)
        if o.recovery_kernel: other = lay_out(o, folder, o.recovery_kernel, small); stores |= other[4]
    if len(stores) > 1: sys.exit("pitaya-nor has to be in all three trees or in none: an installation begins with one of them and goes on with the others")
    loader = open(o.loader, "rb").read(); parts, gaps = pieces(memory)
    if len(loader) > LOADER_MOST: sys.exit(f"{o.loader} is larger than its place")
    if loader[0x18:0x20] != AGREED: sys.exit(f"{o.loader} is of another planckBoot than this pack.py: run build.sh again")
    where = arguments - BASE + 0x800 + 8 + 48 + 4 * 256 + 16; memory = memory[:where] + u32(zlib.crc32(loader, zlib.crc32(memory))) + memory[where + 4:]; parts, gaps = pieces(memory)       # its number, by which planckBoot knows whether the starts before were of this file
    rows, body, at = in_file([(LOADER, loader)] + parts, len(first) + 32 + 16 * len(gaps))
    table = struct.pack("<8s2I2Q", b"MACOSIMG", len(parts) + 1, len(gaps), entry, arguments) + rows + b"".join(u64(*g) for g in gaps)
    whole = (first + table).ljust(at, b"\0") + body; told = f"{o.out}: {(at + len(body)) / 1e6:.1f} MB in {len(parts) + 1} pieces"
    if o.recovery_kernel:
        memory, entry, arguments, words, _ = other; parts, gaps = pieces(memory); more = [a or b for a, b in zip(more, words)]
        rows, body, at = in_file(parts, 64 + 16 * len(gaps)); rest = rows + b"".join(u64(*g) for g in gaps); top = up(arguments + 1152)
        if at + len(body) > SECOND_MOST or top > SECOND_TOP: sys.exit("Recovery's kernel collection is too large")
        start = lambda s: struct.pack("<8s4I4Q", b"PLANCKRC", FORM, len(parts), len(gaps), s, entry, arguments, top, at + len(body)).ljust(64, b"\0")
        open(second, "wb").write((start(zlib.crc32(start(0) + rest)) + rest).ljust(at, b"\0") + body); told += "\n" + (f"{second}: {(at + len(body)) / 1e6:.1f} MB in {len(parts)} pieces")
    elif not o.recovery: told += "\nfor Recovery and the installer planckBoot needs a recovery.img beside it"
    if page: open(beside, "wb").write(page); told += f"\n{beside}: {len(page) / 1e6:.1f} MB"
    open(o.out, "wb").write(whole); print(told)                                 # last: nothing new is there if the other file could not be made
    print(f"all stages: {common(o)}"); print("\n".join(f"{s}: {m.decode()}" for s, m in zip(STAGES, more) if s in stages or o.recovery_kernel))
if __name__ == "__main__": main()
