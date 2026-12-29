#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""pack.py: macos.img, the one file that a Raspberry Pi 5's firmware starts: planckBoot, the kernel with its drivers and three device trees, for every start from Recovery to macOS.

  pack.py --kernel <kernel collection> --loader <what build.sh made> --recovery <tree.dts> --update <tree.dts> --macos <tree.dts> --build <build of macOS, e.g. 25G450> <macos.img to write>

--build is the build that the collection's drivers are for: planckBoot does not start the installer's second stage if Apple has sent another one; an installed macOS is not compared. --add-recovery, --add-update, --add-first, --add-macos: more boot arguments for that stage, with an equals sign, as they begin with a dash: --add-macos="-v".
--trust-cache: a list of the programs that macOS shall trust although they are not Apple's; with it the installed macOS checks programs' signatures.
--adtc: where adtc is, which turns a .dts into Apple's form of a device tree (github.com/pitayaOS/adtc); --cc: a compiler for bare AArch64; --time: seconds since 1970, for the same image twice.
Nothing of a board goes in: its numbers, its memory and its screen are left empty, and planckBoot fills them in at each start."""
import argparse, os, re, struct, subprocess, sys, tempfile, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
BASE = 0x43000000                                # where the kernel's memory begins: its virtual base modulo 32 MiB
HEADER = 0x4000                                  # the collection lies one page behind it
PRAM = BASE - 0x80000                            # 512 KiB in which the kernel leaves its last words
LOADER, LOADER_MOST = 0x41000000, 0x70000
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
NEEDED = {"recovery": [EVERY], "update": [EVERY, APPROVED], "macos": [EVERY, APPROVED, INSTALLED]}
CLOCKS = ("timebase-frequency", "fixed-frequency")

# What every stage gets, and what each has beside it. UNCHECKED switches macOS's check of program signatures off (Using.md, Security)
COMMON = "debug=0xa serial=3 -noprogress -v cpus=4 -no_sigsys fips_mode=0x40 -wdt-no-iokit dk=0 wdt=-1 vcmirror=0 bcm2712-full-clocks=1"
STAGES = {"recovery": "dyld_flags=0x9 bcm2712-display-dark=0", "update": "dyld_flags=0x9 -restore rd=md0", "first": "", "macos": "serial_restart=1 hevc=decoder iommu=decoder v3dmetal=2 v3dgl=1"}

UNCHECKED = "amfi_get_out_of_my_way=1 amfi_allow_any_signature=1"
OWN_ROOM = 0x1000                                # at the end of TRUST_ROOM, for a list of programs that are not Apple's (fetch.c)

def own_list(path):
    """A trust cache's module, version 2: u32 2, a uuid, u32 number, then for each program 20 bytes of its fingerprint, its kind and flags, in rising order"""
    if not path: return b""
    b = open(path, "rb").read(); n = struct.unpack_from("<I", b, 20)[0] if len(b) >= 48 else 0; rows = [b[24 + 24 * i:44 + 24 * i] for i in range(min(n, OWN_ROOM))]
    if not n or struct.unpack_from("<I", b)[0] != 2 or len(b) != 24 + 24 * n or len(b) > OWN_ROOM or any(x >= y for x, y in zip(rows, rows[1:])): sys.exit(f"{path} is no trust cache of version 2 with 1 to {(OWN_ROOM - 24) // 24} programs in rising order")
    return b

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

def tree(o, stage, folder, *places):
    """The tree of one stage, as the kernel gets it"""
    source, encoded = os.path.abspath(getattr(o, stage)), f"{folder}/{stage}.adt"
    if subprocess.run([o.adtc, "-q", "-I", "dts", "-O", "adt", "-i", os.path.dirname(source), "-o", encoded, source]).returncode: sys.exit(f"{source}: adtc does not encode it")
    root, _ = read_node(open(encoded, "rb").read())
    try: fill(root, stage, o.time, *places)
    except Wrong as e: sys.exit(f"{source}: {e}")
    return write_node(root)
def fill(root, stage, now, lists, none, policy):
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
    put(root, "chosen/memory-map", "TrustCache", u64(*lists) if stage == "macos" else None); put(root, "chosen", "boot-uuid", None if stage == "update" else bytes(37))
    # Recovery: no list yet, but the kernel takes later ones that Apple has signed only if the entry is there. It reads the address also with length 0: zeros have to lie there
    if stage == "recovery": child(root, "chosen/memory-map")[0].append(["TrustCache", u64(none, 0), 0])
    if stage == "macos": put(root, "chosen/boot-object-manifests", "lpol", u64(*policy)); put(root, "chosen/boot-object-manifests", "ibot", None)
    else: chosen[1][:] = [c for c in chosen[1] if title(c) != "boot-object-manifests"]
    io = child(root, "arm-io")
    if stage != "macos": io[1][:] = [c for c in io[1] if title(c) not in ("hevc", "iommu-codec")]      # nobody plays films there
    parts = {title(c): c for c in io[1]}
    for node, sizes in RADIO.items():                                           # Wi-Fi and Bluetooth, if the tree has them: planckBoot fills them in
        if node in parts:
            for name, size in sizes.items(): put(root, f"arm-io/{node}", name, bytes(size))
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
        cpus[1].append(([[k, own.get(k, v), 0] for k, v, _ in first[0]], []))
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

def lay_out(o, folder):
    """All of the kernel's memory: (its bytes, entry, address of the boot arguments)"""
    memory, entry, virtual = kernel(o.kernel)
    def add(b): memory.extend(bytes(-len(memory) % PAGE)); at = BASE + len(memory); memory.extend(b); memory.extend(bytes(-len(memory) % PAGE)); return at, len(b)
    own = own_list(o.trust_cache); lists, policy = add(bytes(TRUST_ROOM - OWN_ROOM) + own.ljust(OWN_ROOM, b"\0")), add(bytes(POLICY_ROOM)); none, _ = add(bytes(PAGE)); trees = [add(tree(o, s, folder, lists, none, policy)) for s in ("recovery", "update", "macos")]
    memory.extend(bytes(max(0, 0x4000000 - len(memory)))); at = BASE + len(memory)
    line = COMMON.encode(); more = [" ".join(f"{'' if own and s in ('first', 'macos') else UNCHECKED} {STAGES[s]} {getattr(o, 'add_' + s)}".split()).encode() for s in STAGES]
    if any(len(m) > 255 or len(line) + 1 + len(m) >= 900 for m in more): sys.exit("too many boot arguments")
    if not 0 < len(o.build) < 16: sys.exit("--build: such as 25G450")
    # XNU's boot_args, version 2; the size of the memory stays 0. Behind them planckBoot's table (one.c, struct table)
    b = struct.pack("<HH4x4Q", 2, 2, virtual - HEADER, BASE, 0, up(at + 1152)) + struct.pack("<6Q8x", *SCREEN) + struct.pack("<QI", virtual - HEADER + trees[2][0] - BASE, trees[2][1]) + line.ljust(1024, b"\0")
    b = b.ljust(0x800, b"\0") + b"PISTAGES" + b"".join(u64(*t) for t in trees) + b"".join(m.ljust(256, b"\0") for m in more) + o.build.encode().ljust(16, b"\0")
    memory.extend(b); memory.extend(bytes(-len(memory) % PAGE)); return bytes(memory), entry, at, more

def pieces(memory):
    """What is not zero, in pieces of about 1 MiB; and the gaps, which head.S clears"""
    runs = []
    for i in range(0, len(memory), STRETCH):
        if not any(memory[i:i + STRETCH]): continue
        if runs and runs[-1][1] == i and i - runs[-1][0] < PIECE: runs[-1][1] = min(i + STRETCH, len(memory))
        else: runs.append([i, min(i + STRETCH, len(memory))])
    gaps, at = [(PRAM, BASE)], 0
    for a, e in runs + [[len(memory), 0]]:
        if a > at: gaps.append((BASE + at, BASE + a))
        at = e
    return [(BASE + a, memory[a:e]) for a, e in runs], gaps

def head(o, folder):
    subprocess.run([o.cc, "-c", "-march=armv8-a+crc", "-o", f"{folder}/head.o", f"{HERE}/head.S"], check=True)
    subprocess.run([o.cc.removesuffix("gcc") + "objcopy", "-O", "binary", "-j", ".text", f"{folder}/head.o", f"{folder}/head.bin"], check=True); return open(f"{folder}/head.bin", "rb").read()

def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ("kernel", "loader", "recovery", "update", "macos", "build"): a.add_argument(f"--{name}", required=True)
    for name in STAGES: a.add_argument(f"--add-{name}", default="")
    a.add_argument("--trust-cache", default=""); a.add_argument("--adtc", default="adtc"); a.add_argument("--cc", default="aarch64-none-elf-gcc"); a.add_argument("--time", type=int, default=int(time.time())); a.add_argument("out"); o = a.parse_args()
    with tempfile.TemporaryDirectory() as folder: first = head(o, folder); memory, entry, arguments, more = lay_out(o, folder)
    loader = open(o.loader, "rb").read(); parts, gaps = pieces(memory)
    if len(loader) > LOADER_MOST: sys.exit(f"{o.loader} is larger than its place")
    parts = [(to, d + bytes(-len(d) % 32)) for to, d in [(LOADER, loader)] + parts]; at = up(len(first) + 32 + 32 * len(parts) + 16 * len(gaps), 4096); rows, body = b"", bytearray()
    for to, d in parts: rows += u64(to, at + len(body), len(d), zlib.crc32(d)); body += d + bytes(-len(d) % 4096)
    table = struct.pack("<8s2I2Q", b"MACOSIMG", len(parts), len(gaps), entry, arguments) + rows + b"".join(u64(*g) for g in gaps)
    open(o.out, "wb").write((first + table).ljust(at, b"\0") + body)
    print(f"{o.out}: {(at + len(body)) / 1e6:.1f} MB in {len(parts)} pieces\nall stages: {COMMON}"); print("\n".join(f"{s}: {m.decode()}" for s, m in zip(STAGES, more)))
if __name__ == "__main__": main()
