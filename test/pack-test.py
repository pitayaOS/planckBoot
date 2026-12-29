#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""pack-test.py: pack.py makes a macos.img of a made-up kernel collection, a made-up loader and three made-up trees; the image is unpacked here as head.S does it, and what then lies in the memory is looked at. Then what pack.py has to refuse. And handoff.c, on the trees that come out.
With aarch64-none-elf-gcc or adtc in the PATH these are used (ADTC=<path>: where adtc is), otherwise Apple's clang and adt.py. With that compiler planckBoot itself is built, too. No instruction of head.S or of the loader is run here."""
import hashlib, os, re, shutil, struct, subprocess, sys, zlib
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import adt
from common import HERE, SOURCE, T, all_of, build, check, check_all, end, run
u32, u64 = (lambda *v: struct.pack(f"<{len(v)}I", *v)), (lambda *v: struct.pack(f"<{len(v)}Q", *v)); up = lambda n, to: (n + to - 1) // to * to
def write(name, b): open(f"{T}/{name}", "wb" if isinstance(b, bytes) else "w").write(b); return f"{T}/{name}"
def tool(name, text): f = write(name, text); os.chmod(f, 0o755); return f

# ---- the tools: the real ones, or stand-ins ----
gcc, adtc = shutil.which("aarch64-none-elf-gcc"), os.environ.get("ADTC") or shutil.which("adtc"); stand_in = tool("adtc", f'#!/bin/sh\nexec "{sys.executable}" -B "{HERE}/adt.py" "$@"\n')
print(f"head.S is assembled by {'aarch64-none-elf-gcc' if gcc else 'clang'}; the trees are made by {'adtc' if adtc else 'adt.py, a stand-in for adtc'}", flush=True); adtc = adtc or stand_in
if not gcc:
    gcc = tool("bare-gcc", '#!/bin/sh\nexec clang --target=aarch64-none-elf "$@"\n')
    tool("bare-objcopy", f'''#!{sys.executable}
import struct, sys                               # -O binary -j .text <object> <file>: the section .text of an ELF file
b = open(sys.argv[-2], "rb").read(); at, = struct.unpack_from("<Q", b, 40); size, count, names = struct.unpack_from("<3H", b, 58); rows = [struct.unpack_from("<2I4Q", b, at + i * size) for i in range(count)]
text = [r for r in rows if b[rows[names][4] + r[0]:].startswith(b".text\\0")][0]; open(sys.argv[-1], "wb").write(b[text[4]:text[4] + text[5]])
''')

# ---- what goes in ----
V, BASE, HEADER, LOADER = 0xFFFFFE0007004000, 0x43000000, 0x4000, 0x41000000; pattern = lambda name, n: b"".join(hashlib.sha512(b"%s %d" % (name.encode(), i)).digest() for i in range(up(n, 64) // 64))[:n]
def collection(magic=0xFEEDFACF, kind=12, entry=V + 0x8010):
    """A Mach-O file of the kind of a kernel collection, with three segments, one of them larger in memory than in the file, and one that is empty"""
    segments = [(b"__TEXT", V, 0x9000, 0x9000), (b"__DATA", V + 0x500000, 0x240000, 0x14000), (b"__EMPTY", V + 0x800000, 0, 0), (b"__LINKEDIT", V + 0x900000, 0x4000, 0x3210)]; commands, body = b"", bytearray(pattern("text", 0x9000)); offset = 0
    for name, v, size, there in segments:
        commands += struct.pack("<2I16s4Q4I", 0x19, 72, name, v, size, offset, there, 7, 7, 0, 0)
        if offset: body += pattern(name.decode(), there)
        offset = len(body)
    commands += u32(0x5, 16 + 272, 6, 68) + u64(*range(32), entry) + u64(0); head = u32(magic, 0x0100000C, 2, kind, 5, len(commands), 0, 0) + commands; body[:len(head)] = head; return bytes(body), segments
def tree(name, **change):
    """A tree with all that pack.py asks for, and values of some other board in it, which may not go into the image. change: a word of the text, and another in its place"""
    t = f'''/dts-v1/;
device-tree {{
    name = "device-tree"; compatible = "Made,Up", "Example"; which = "{name}"; #address-cells = <2>;
    chosen {{
        name = "chosen"; dram-base = <0x40000000 0>; dram-size = <0xc0000000 0x1>; random-seed = "not random"/256; nvram-proxy-data = "a = 1"/65536; nvram-current-bank = <5>; unique-chip-id = <1 2>; utc-time = <0 0>; boot-uuid = "11111111-2222-4333-8444-555555555555";
        boot-nonce = <1 2>; boot-manifest-hash = "m"/48; apfs-preboot-uuid = "p"/37; boot-objects-path = "o"/140; root-snapshot-name = "s"/85;
        secure-boot-hashes {{ name = "secure-boot-hashes"; sfr-manifest-hash = "f"/48; system-volume-auth-blob = "v"/208; base-system-volume-auth-blob = "b"/208; }};
        asmb {{ name = "asmb"; lp-nsih = "1"/48; lp-lpnh = "2"/48; lp-rpnh = "3"/48; lp-spih = "4"/48; lp-stng = "5"/8; lp-smb0 = <1>; lp-smb1 = <1>; lp-smb2 = <1>; lp-hrlp = ""/1; }};
        memory-map {{ name = "memory-map"; PiDisk = <1 0 2 0>; RAMDisk = <3 0 4 0>; TrustCache = <5 0 6 0>; other = <7 0 8 0>; }};
        boot-object-manifests {{ name = "boot-object-manifests"; lpol = <0 0 0 0>; ibot = <0 0 0 0>; }};
    }};
    cpus {{ name = "cpus"; cpu0 {{ name = "cpu0"; state = "running"; reg = <0>; l2-cache-id = <0>; cluster-core-id = <0>; psci-entry-addr = <0 0>; timebase-frequency = <54000000>; fixed-frequency = <54000000>; }}; }};
    arm-io {{ name = "arm-io"; rp1 {{ name = "rp1"; ethernet {{ name = "ethernet"; local-mac-address = [02 03 04 05 06 07]; }}; }}; }};
    pram {{ name = "pram"; reg = <0 0 0 0>; }};
}};
'''
    for a, b in change.get("change", {}).items():
        if t.count(a) != 1: sys.exit(f"the test's own tree: {a}")
        t = t.replace(a, b)
    return t
if shutil.which("aarch64-none-elf-gcc"):
    r = subprocess.run(["bash", SOURCE + "/build.sh", T + "/built/launch.bin"], capture_output=True, text=True); check("planckBoot itself builds, without a warning", (r.returncode, r.stderr), (0, ""))
else: print("not looked at: whether planckBoot itself builds, as there is no aarch64-none-elf-gcc")
data, segments = collection(); kernel, loader_bytes = write("kernel", data), pattern("loader", 70001); loader = write("loader", loader_bytes); trees = {s: write(f"{s}.dts", tree(s)) for s in ("recovery", "update", "macos")}
def pack(out, **other):
    """pack.py, with these words in place of the usual ones; a list: all of them"""
    o = {"kernel": kernel, "loader": loader, **trees, "build": "99Z999", "time": "1700000000", "adtc": adtc, "cc": gcc, **other}
    r = subprocess.run([sys.executable, "-B", SOURCE + "/pack.py", *(w for k, v in o.items() for w in (f"--{k.replace('_', '-')}", v) if v is not None), f"{T}/{out}"], capture_output=True, text=True); return r.returncode, r.stdout, r.stderr
if adtc != stand_in: subprocess.run([adtc, "-q", "-I", "dts", "-O", "adt", "-o", T + "/real", trees["macos"]], check=True); check("adt.py makes of a tree what adtc makes of it", adt.binary(tree("macos")) == open(T + "/real", "rb").read())
code, said, error = pack("macos.img", add_first="one=1  two=2", add_macos="three=3"); check("pack.py makes an image", (code, error), (0, "")); image = open(T + "/macos.img", "rb").read() if not code else sys.exit(end())
check("the same once more, byte for byte", pack("again.img", add_first="one=1 two=2", add_macos="three=3")[0] == 0 and open(T + "/again.img", "rb").read() == image)

# ---- unpacked, as head.S does it ----
at = image.index(b"MACOSIMG"); count, holes, entry, arguments = struct.unpack_from("<2I2Q", image, at + 8); rows = [struct.unpack_from("<4Q", image, at + 32 + 32 * i) for i in range(count)]; gaps = [struct.unpack_from("<2Q", image, at + 32 + 32 * count + 16 * i) for i in range(holes)]
check("the table lies right behind the head's code, aligned", (at % 4, image[at + 32 + 32 * count + 16 * holes:rows[0][1]].strip(b"\0")), (0, b""))
check_all("each piece: in the file, aligned for head.S, its sum", [(hex(to), (start % 4096, size % 32, to % 32, start + size <= len(image), zlib.crc32(image[start:start + size])), (0, 0, 0, True, crc)) for to, start, size, crc in rows]); check_all("each gap: aligned for head.S", [(hex(a), (a % 32, b % 32, a < b), (0, 0, True)) for a, b in gaps])
check("the first piece is the loader", (rows[0][0], image[rows[0][1]:][:len(loader_bytes)]), (LOADER, loader_bytes)); PRAM = BASE - 0x80000; memory = bytearray(b"\xee" * (max(to + size for to, _, size, _ in rows) - PRAM)); places = []
for to, start, size, _ in rows[1:]: memory[to - PRAM:to - PRAM + size] = image[start:start + size]; places.append((to, to + size))
for a, b in gaps: memory[a - PRAM:b - PRAM] = bytes(b - a); places.append((a, b))
places.sort(); check("pieces and gaps fill the kernel's memory without a hole and without lying upon each other", (places[0][0], [a[1] for a in places[:-1]]), (PRAM, [b[0] for b in places[1:]])); there = lambda a, n: bytes(memory[a - PRAM:a - PRAM + n]); number = lambda a, n=8: int.from_bytes(there(a, n), "little")
place = lambda v: BASE + HEADER + v - V; offsets = [0, 0x9000, 0x1D000, 0x1D000]
check_all("the kernel's segments, and zeros behind what the file has of them", [(name.decode(), there(place(v), size) == data[o:o + n] + bytes(size - n), True) for (name, v, size, n), o in zip(segments, offsets)]); check("its entry", entry, place(V + 0x8010))

# ---- what the kernel is told ----
A = arguments; top = up(A + 1152, 0x4000); virtual = lambda a: V - HEADER + a - BASE
check("the boot arguments: version, bases, no size of the memory, the top", (there(A, 4), [number(A + i) for i in (8, 16, 24, 32)]), (b"\2\0\2\0", [V - HEADER, BASE, 0, top])); check("a screen, if the firmware has none", [number(A + 40 + 8 * i) for i in range(6)], [0x3F400000, 0, 7680, 1920, 1080, 32])
line = there(A + 108, 1024).split(b"\0")[0].decode(); check("the arguments for all stages", f"all stages: {line}\n" in said and len(line) > 20); check("the table for planckBoot", there(A + 0x800, 8), b"PISTAGES"); table = [(number(A + 0x808 + 16 * i), number(A + 0x810 + 16 * i)) for i in range(3)]
more = [there(A + 0x838 + 256 * i, 256).rstrip(b"\0").decode() for i in range(4)]; check("the arguments of each stage, with those that were added", ([f"\n{s}: {m}" in said for s, m in zip(("recovery", "update", "first", "macos"), more)], more[2], more[3].endswith(" three=3")), ([True] * 4, "one=1 two=2", True)); check("the build", there(A + 0xC38, 16), b"99Z999".ljust(16, b"\0"))
check("the tree for the kernel is that of macOS", (number(A + 96), number(A + 104, 4)), (virtual(table[2][0]), table[2][1])); check("the page ends with zeros", there(A + 0xC48, top - A - 0xC48).strip(b"\0"), b"")
made = {}
for i, stage in enumerate(("recovery", "update", "macos")):
    start, size = table[i]; b = there(start, size); t, length = adt.read(b); made[stage] = b; c, m = t["chosen"], t["chosen/memory-map"]; check(f"{stage}: its own tree, whole, at a page", (start % 0x4000, length, t[""]["which"]), (0, size, stage.encode() + b"\0"))
    check(f"{stage}: nothing of a board is in it", [(k, len(v), v.strip(b"\0")) for k, v in (*((k, c[k]) for k in ("dram-size", "random-seed", "nvram-proxy-data", "nvram-current-bank", "unique-chip-id")), ("serial-number", t[""]["serial-number"]), ("local-mac-address", t["arm-io/rp1/ethernet"]["local-mac-address"]))],
        [("dram-size", 8, b""), ("random-seed", 256, b""), ("nvram-proxy-data", 65536, b""), ("nvram-current-bank", 4, b""), ("unique-chip-id", 8, b""), ("serial-number", 32, b""), ("local-mac-address", 6, b"")])
    check(f"{stage}: only the room that this stage needs", (sorted(k for k in m if k in ("PiDisk", "RAMDisk", "TrustCache")), "boot-uuid" in c, "chosen/boot-object-manifests" in t), {"recovery": (["PiDisk"], True, False), "update": (["RAMDisk"], False, False), "macos": (["TrustCache"], True, True)}[stage])
    cores = [t[f"cpus/cpu{n}"] for n in range(4)]; check(f"{stage}: four cores, the counter at 24 MHz", ([(c_["state"], c_["reg"], c_["l2-cache-id"], c_["psci-entry-addr"], c_["timebase-frequency"], c_["fixed-frequency"]) for c_ in cores], len([p for p in t if p.startswith("cpus/")])), ([(b"halted\0" if n else b"running\0", u32(n * 0x100), u32(n), u64(LOADER + 0x30), u32(24000000), u32(24000000)) for n in range(4)], 4))
    check(f"{stage}: the time, the place of the last words, room for the bootloader's settings", (c["utc-time"], t["pram"]["reg"], t["chosen/bootloader"]), (u64(1700000000), u64(PRAM, BASE - PRAM), {"name": b"bootloader\0", "room": bytes(480)})); check(f"{stage}: the rest as it was", (m["other"], c["dram-base"], t[""]["compatible"]), (u32(7, 0, 8, 0), u32(0x40000000, 0), b"Made,Up\0Example\0"))
t, _ = adt.read(made["macos"]); (a, n), (p, q) = struct.unpack("<2Q", t["chosen/memory-map"]["TrustCache"]), struct.unpack("<2Q", t["chosen/boot-object-manifests"]["lpol"]); used = [(place(v), place(v) + s) for _, v, s, _ in segments if s] + [(s, s + n_) for s, n_ in table] + [(A, top)]
check("macOS: empty room for Apple's lists and the policy, where nothing else lies", (a % 0x4000, n, there(a, n).strip(b"\0"), p % 0x4000, q, there(p, q).strip(b"\0"), any(x < a + n and a < y or x < p + q and p < y for x, y in used), "ibot" in t["chosen/boot-object-manifests"]), (0, 0x100000, b"", 0, 0x4000, b"", False, False))

# ---- what has to be refused, without an image ----
def other(name, a, b): return write(name, tree("macos", change={a: b}))
wrong = [("no Mach-O", {"kernel": write("k1", collection(magic=0xFEEDFACE)[0])}, "no kernel collection"), ("a kernel, but no collection", {"kernel": write("k2", collection(kind=2)[0])}, "no kernel collection"), ("a loader that is too large", {"loader": write("l1", bytes(0x70001))}, "larger than its place"), ("no build", {"build": ""}, "--build"), ("a build that is no build", {"build": "x" * 16}, "--build"),
    ("too many arguments for a stage", {"add_first": "x" * 256}, "too many"), ("a counter of another speed", {"macos": other("t1", "timebase-frequency = <54000000>", "timebase-frequency = <24000000>")}, "timebase-frequency"), ("a tree with a serial number", {"macos": other("t2", 'which = "macos";', 'which = "macos"; serial-number = "0123456789abcdef"/32;')}, "serial number"),
    ("a tree without the memory map", {"macos": other("t3", 'name = "memory-map";', 'name = "memory-maq";')}, "memory-map"), ("no room for the time", {"macos": other("t4", "utc-time = <0 0>;", "")}, "utc-time"), ("a value of another length", {"recovery": other("t6", "PiDisk = <1 0 2 0>", "PiDisk = <1 0>")}, "PiDisk"), ("no room for the approval in the second stage", {"update": write("t7", tree("update", change={'boot-manifest-hash = "m"/48;': ""}))}, "chosen/boot-manifest-hash has nothing where 48"), ("too few random numbers", {"recovery": write("t8", tree("recovery", change={'"not random"/256': '"not random"/16'}))}, "chosen/random-seed has 16 bytes where 256"),
    ("no room for the policy's values", {"macos": other("t9", 'lp-hrlp = ""/1;', "")}, "chosen/asmb/lp-hrlp"), ("a tree of several files", {"macos": other("t10", "/dts-v1/;", '/dts-v1/;\n/include/ "x.dtsi"')}, "/include/"), ("a placeholder", {"macos": other("t11", "dram-size = <0xc0000000 0x1>", 'dram-size = placeholder("x")')}, "placeholder"), ("no tree", {"update": T + "/none"}, "none"), ("no tree for macOS", {"macos": None}, "--macos")]
def refuse(w): out = f"wrong {w[0]}.img"; code, said, error = pack(out, **w[1]); return w[0], (code != 0, w[2] in error, os.path.exists(f"{T}/{out}")), (True, True, False)
check_all("what pack.py has to refuse, with the reason and without an image", all_of(refuse, wrong)); fits = pack("fits.img", loader=write("l2", bytes(0x70000)), add_first="x" * 255)[0]; check("a loader and arguments that just fit", fits, 0)

# ---- the bootloader's settings, from the firmware's tree into Apple's ----
program = build("handoff-test", "handoff-test.c"); K = "chosen/bootloader"; FIVE = {"name": b"bootloader\0", "boot-mode": bytes([0, 0, 0, 6]), "partition": bytes([0, 0, 0, 2]), "build-timestamp": struct.pack(">I", 1700000000), "update-timestamp": struct.pack(">I", 1700000001), "version": b"made up\0"}
def fdt(name, *words): subprocess.run([sys.executable, "-B", HERE + "/fdt.py", f"{T}/{name}", *words], check=True); return f"{T}/{name}"
def handed(stage, tree_, **env):
    out = f"{T}/out {stage} {os.path.basename(tree_)} {env}"; n = run(program, tree_, f"{T}/{stage}.adt", out, **env)
    if not re.fullmatch(r"-?\d+", n): return n, {}, False
    b = open(out, "rb").read(); os.unlink(out); after, length = adt.read(b); before = adt.read(made[stage])[0]; before.pop(K); return n, after.pop(K, None), after == before and length == len(b)
for stage in made: write(f"{stage}.adt", made[stage]); check(f"{stage}: what macOS is told of the bootloader, and nothing more", handed(stage, fdt("fdt", "count=7")), ("5", FIVE, True))
rows = [("with a signed one", ["signed=1"], ("6", {**FIVE, "signed": bytes([0, 0, 0, 1])}, True)), ("one is missing", ["without=partition"], ("4", {k: v for k, v in FIVE.items() if k != "partition"}, True)), ("a version of no letters", ["version="], ("5", {**FIVE, "version": b"\0"}, True)), ("the longest version", ["version=" + "v" * 127], ("5", {**FIVE, "version": b"v" * 127 + b"\0"}, True))] + [(w, x, ("0", None, True)) for w, x in (("a longer one", ["version=" + "v" * 128]), ("a version with a tab", ["version=a\tb"]), ("a number of eight bytes", ["long=partition"]), ("two such nodes", ["twice=bootloader"]), ("no such node", ["without=bootloader"]), ("nothing chosen", ["without=chosen"]))]
rows = [(what, handed("macos", fdt(f"fdt{i}", *words)), want) for i, (what, words, want) in enumerate(rows)] + [("no tree", handed("macos", "-"), ("0", None, True)), ("no tree at all, but a file", handed("macos", loader), ("0", None, True))]; check_all("other trees of the firmware: all or nothing", rows)
def harm(seed):
    n, node, rest = handed("macos", T + "/fdt", HARM=seed); return seed, (n if "CRASH" in n else "", rest, node is None or set(node) <= set(FIVE) | {"signed"} and len(node) == int(n) + 1), ("", True, True)
check_all("damaged trees of the firmware: no bad access, Apple's tree stays whole", all_of(harm, range(1, 301)))
def harm_apple(seed): n = run(program, T + "/fdt", T + "/macos.adt", f"{T}/bent{seed}", HARM_APPLE=seed); return seed, n if not re.fullmatch(r"-?\d+", n) else "", ""
check_all("damaged trees of Apple's: no bad access", all_of(harm_apple, range(1, 301))); end()
