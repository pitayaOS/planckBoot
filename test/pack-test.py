#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""pack-test.py: pack.py makes a macos.img of a made-up kernel collection, a made-up loader and three made-up trees, each of one file and of several with placeholders; the image is unpacked here as head.S does it, and what then lies in the memory is looked at. Then what pack.py has to refuse. And handoff.c and panic.c, on the trees that come out.
With aarch64-none-elf-gcc or adtc in the PATH these are used (ADTC=<path>: where adtc is), otherwise Apple's clang and adt.py. With that compiler planckBoot itself is built, too. No instruction of head.S or of the loader is run here."""
import hashlib, os, random, re, shutil, struct, subprocess, sys, zlib
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import adt, store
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
        name = "chosen"; dram-base = <0x40000000 0>; dram-size = <0xc0000000 0x1>; random-seed = "not random"/256; nvram-proxy-data = "a = 1"/65536; nvram-current-bank = <5>; unique-chip-id = <1 2>; utc-time = <0 0>; embedded-panic-log-size = <0x80000>; boot-uuid = "11111111-2222-4333-8444-555555555555";
        boot-nonce = <1 2>; boot-manifest-hash = "m"/48; apfs-preboot-uuid = "p"/37; boot-objects-path = "o"/140; root-snapshot-name = "s"/85;
        secure-boot-hashes {{ name = "secure-boot-hashes"; sfr-manifest-hash = "f"/48; system-volume-auth-blob = "v"/208; base-system-volume-auth-blob = "b"/208; }};
        asmb {{ name = "asmb"; lp-nsih = "1"/48; lp-lpnh = "2"/48; lp-rpnh = "3"/48; lp-spih = "4"/48; lp-stng = "5"/8; lp-smb0 = <1>; lp-smb1 = <1>; lp-smb2 = <1>; lp-hrlp = ""/1; }};
        memory-map {{ name = "memory-map"; PiDisk = <1 0 2 0>; RAMDisk = <3 0 4 0>; TrustCache = <5 0 6 0>; other = <7 0 8 0>; }};
        boot-object-manifests {{ name = "boot-object-manifests"; lpol = <0 0 0 0>; ibot = <0 0 0 0>; }};
    }};
    cpus {{ name = "cpus"; cpu0 {{ name = "cpu0"; state = "running"; reg = <0>; l2-cache-id = <0>; cluster-core-id = <0>; psci-entry-addr = <0 0>; timebase-frequency = <54000000>; fixed-frequency = <54000000>; }}; }};
    arm-io {{ name = "arm-io"; interrupt-controller {{ name = "interrupt-controller"; AAPL,phandle = <7>; }}; cyw43455 {{ name = "cyw43455"; local-mac-address = [02 08 08 08 08 08]; firmware = "f"/48; other = <9>; }}; bluetooth {{ name = "bluetooth"; local-bd-address = [08 08 08 08 08 02]; firmware = "f"/16; }}; rp1 {{ name = "rp1"; ethernet {{ name = "ethernet"; local-mac-address = [02 03 04 05 06 07]; }}; }}; }};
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
data, segments = collection(); older = write("older", data); kernel, loader_bytes = write("kernel", data + b"\0cpu_counters\0".ljust(16384, b"\0")), pattern("loader", 70001); loader_bytes = loader_bytes[:0x18] + b"planckB2" + loader_bytes[0x20:]; loader = write("loader", loader_bytes); trees = {s: write(f"{s}.dts", tree(s)) for s in ("recovery", "update", "macos")}
def pack(out, **other):
    """pack.py, with these words in place of the usual ones; a list: all of them"""
    o = {"kernel": kernel, "loader": loader, **trees, "build": "99Z999", "time": "1700000000", "adtc": adtc, "cc": gcc, **other}
    r = subprocess.run([sys.executable, "-B", SOURCE + "/pack.py", *(w for k, v in o.items() if v is not None for w in ([f"--{k.replace('_', '-')}"] + [v] * (v is not True))), f"{T}/{out}"], capture_output=True, text=True); return r.returncode, r.stdout, r.stderr

# ---- the same trees as github.com/pitayaOS/DeviceTrees has them: of several files, with placeholders and four cores ----
EVERY = {"dram-size": 8, "random-seed": 256, "nvram-proxy-data": 65536, "nvram-current-bank": 4, "unique-chip-id": 8, "utc-time": 8, "local-mac-address": 6}; APPROVED = {"boot-nonce": 8, "boot-manifest-hash": 48, "sfr-manifest-hash": 48}
ASKED = {"recovery": {**EVERY, "boot-uuid": 37, "PiDisk": 16}, "update": {**EVERY, **APPROVED, "RAMDisk": 16},
    "macos": {**EVERY, **APPROVED, "boot-uuid": 37, "TrustCache": 16, "lpol": 16, "apfs-preboot-uuid": 37, "boot-objects-path": 140, "root-snapshot-name": 85, "system-volume-auth-blob": 208, "base-system-volume-auth-blob": 208, "lp-nsih": 48, "lp-lpnh": 48, "lp-rpnh": 48, "lp-spih": 48, "lp-stng": 8, "lp-smb0": 4, "lp-smb1": 4, "lp-smb2": 4, "lp-hrlp": 1}}
NUMBER = {"recovery": 'serial-number = placeholder("loader/serial-number/0x20"); ', "update": 'serial-number = ""/32; ', "macos": ""}
for folder in ("boards", "parts"): os.makedirs(f"{T}/{folder}")
write("parts/radio.dtsi", """// the pins, the firmware and the radio chip
gpio { name = "gpio"; pin-layout = placeholder("loader/pin-layout/0x3"); };     /* c0 or d0 */
firmware { name = "firmware"; other = <10>; supply-milliamps = placeholder("loader/supply-milliamps/0x4"); };
cyw43455 { name = "cyw43455"; local-mac-address = placeholder("loader/wifi-mac-address/0x6"); firmware = placeholder("loader/wifi-firmware/0x30"); other = <9>; };
bluetooth { name = "bluetooth"; local-bd-address = placeholder("loader/local-bd-address/0x6"); firmware = placeholder("loader/bluetooth-firmware/0x10"); };
""")
write("parts/cores.dtsi", 'cpus { name = "cpus";\n/include/ "four.dtsi"\n};\n')      # that one lies in the other folder, beside the .dts
def four(speed): return "".join(f'cpu{n} {{ name = "cpu{n}"; state = "{"halted" if n else "running"}"; reg = <{n * 0x100}>; l2-cache-id = <{n}>; cluster-core-id = <{n}>; psci-entry-addr = placeholder("loader/psci-entry-addr/0x8"); timebase-frequency = <{speed[n]}>; fixed-frequency = <{speed[n]}>; own = <{n + 70}>; }};\n' for n in range(4))
write("boards/four.dtsi", four([24000000, 54000000, 24000000, 54000000]))
write("parts/three.dtsi", 'cpus { name = "cpus";\n/include/ "3.dtsi"\n};\n'); write("boards/3.dtsi", "".join(re.findall(r"cpu[023] \{.*?\};\s*", open(T + "/boards/four.dtsi").read(), re.S)))
write("parts/wrong.dtsi", open(T + "/parts/radio.dtsi").read().replace('placeholder("loader/pin-layout/0x3")', '"d0x"'))
def parted(stage, cores="cores", **change):
    t = tree(stage)
    for a, b in ((r"cyw43455 \{ name.*?\}; bluetooth \{ name.*?\}; ", '\n/include/ "../parts/radio.dtsi"\n'), (r"(?m)^    cpus \{.*$", f'/include/ "../parts/{cores}.dtsi"'), (r"reg = <0 0 0 0>", 'reg = placeholder("loader/pram/0x10")'), (r'(?=which = )', NUMBER[stage]),
        *((rf"(?<=[ {{]){name} = [^;]*;", f'{name} = placeholder("loader/{name}/{size:#x}");') for name, size in ASKED[stage].items()), *change.get("change", {}).items()):
        t, n = re.subn(a, lambda m: b, t)
        if n != 1: sys.exit(f"the test's own tree: {n} times {a}")
    return t
parts = {s: write(f"boards/{s}.dts", parted(s)) for s in trees}
if adtc != stand_in:
    for name, path in (("a tree", trees["macos"]), ("one of several files, with placeholders,", parts["macos"])):
        for by, out in ((adtc, "real"), (stand_in, "ours")): subprocess.run([by, "-q", "-I", "dts", "-O", "adt", "-i", os.path.dirname(path), "-o", f"{T}/{out}", path], check=True)
        check(f"adt.py makes of {name} what adtc makes of it", open(T + "/ours", "rb").read() == open(T + "/real", "rb").read())
code, said, error = pack("macos.img", add_first="one=1  two=2", add_macos="three=3"); check("pack.py makes an image", (code, error), (0, "")); image = open(T + "/macos.img", "rb").read() if not code else sys.exit(end())
check("the same once more, byte for byte", pack("again.img", add_first="one=1 two=2", add_macos="three=3")[0] == 0 and open(T + "/again.img", "rb").read() == image)

# ---- unpacked, as head.S does it ----
at = image.index(b"MACOSIMG"); count, holes, entry, arguments = struct.unpack_from("<2I2Q", image, at + 8); rows = [struct.unpack_from("<4Q", image, at + 32 + 32 * i) for i in range(count)]; gaps = [struct.unpack_from("<2Q", image, at + 32 + 32 * count + 16 * i) for i in range(holes)]
check("the table lies right behind the head's code, aligned", (at % 4, image[at + 32 + 32 * count + 16 * holes:rows[0][1]].strip(b"\0")), (0, b""))
check_all("each piece: in the file, aligned for head.S, its sum", [(hex(to), (start % 4096, size % 32, to % 32, start + size <= len(image), zlib.crc32(image[start:start + size])), (0, 0, 0, True, crc)) for to, start, size, crc in rows]); check_all("each gap: aligned for head.S", [(hex(a), (a % 32, b % 32, a < b), (0, 0, True)) for a, b in gaps])
check("the first piece is the loader", (rows[0][0], image[rows[0][1]:][:len(loader_bytes)]), (LOADER, loader_bytes)); PRAM = BASE - 0x80000; memory = bytearray(b"\xee" * (max(to + size for to, _, size, _ in rows) - PRAM)); places = []
for to, start, size, _ in rows[1:]: memory[to - PRAM:to - PRAM + size] = image[start:start + size]; places.append((to, to + size))
for a, b in gaps: memory[a - PRAM:b - PRAM] = bytes(b - a); places.append((a, b))
places.sort(); check("pieces and gaps fill the kernel's memory without a hole and without lying upon each other", (places[0][0], [a[1] for a in places[:-1]]), (BASE, [b[0] for b in places[1:]])); check("the last kernel's last words stay where they are", bytes(memory[:BASE - PRAM]) == b"\xee" * (BASE - PRAM), True); there = lambda a, n: bytes(memory[a - PRAM:a - PRAM + n]); number = lambda a, n=8: int.from_bytes(there(a, n), "little")
place = lambda v: BASE + HEADER + v - V; offsets = [0, 0x9000, 0x1D000, 0x1D000]
check_all("the kernel's segments, and zeros behind what the file has of them", [(name.decode(), there(place(v), size) == data[o:o + n] + bytes(size - n), True) for (name, v, size, n), o in zip(segments, offsets)]); check("its entry", entry, place(V + 0x8010))

# ---- what the kernel is told ----
A = arguments; top = up(A + 1152, 0x4000); virtual = lambda a: V - HEADER + a - BASE
check("the boot arguments: version, bases, no size of the memory, the top", (there(A, 4), [number(A + i) for i in (8, 16, 24, 32)]), (b"\2\0\2\0", [V - HEADER, BASE, 0, top])); check("a screen, if the firmware has none", [number(A + 40 + 8 * i) for i in range(6)], [0x3F400000, 0, 7680, 1920, 1080, 32])
line = there(A + 108, 1024).split(b"\0")[0].decode(); check("the arguments for all stages", f"all stages: {line}\n" in said and len(line) > 20); check("the table for planckBoot", there(A + 0x800, 8), b"PISTAGES"); table = [(number(A + 0x808 + 16 * i), number(A + 0x810 + 16 * i)) for i in range(3)]
more = [there(A + 0x838 + 256 * i, 256).rstrip(b"\0").decode() for i in range(4)]; check("the arguments of each stage, with those that were added", ([f"\n{s}: {m}" in said for s, m in zip(("recovery", "update", "first", "macos"), more)], more[2].endswith(" one=1 two=2"), more[3].endswith(" three=3")), ([True] * 4, True, True)); check("the build", there(A + 0xC38, 16), b"99Z999".ljust(16, b"\0"))
check("the tree for the kernel is that of macOS", (number(A + 96), number(A + 104, 4)), (virtual(table[2][0]), table[2][1])); check("the page ends with zeros", there(A + 0xC4C, top - A - 0xC4C).strip(b"\0"), b"")
def its_number(name): b = open(f"{T}/{name}", "rb").read(); i = b.index(b"PISTAGES"); return b[i + 0x448:i + 0x44C]
own = its_number("macos.img"); others = [its_number("n.img") for change in ({"add_macos": "three=4", "add_first": "one=1 two=2"}, {"loader": write("l3", loader_bytes[:-1] + b"!"), "add_macos": "three=3", "add_first": "one=1 two=2"}) if pack("n.img", **change)[0] == 0]
check("the number of the file: the same for the same one, another one for another word or another planckBoot", (len({own, *others}), own != bytes(4), its_number("again.img") == own), (3, True, True))
made = {}
for i, stage in enumerate(("recovery", "update", "macos")):
    start, size = table[i]; b = there(start, size); t, length = adt.read(b); made[stage] = b; c, m = t["chosen"], t["chosen/memory-map"]; check(f"{stage}: its own tree, whole, at a page", (start % 0x4000, length, t[""]["which"]), (0, size, stage.encode() + b"\0"))
    check(f"{stage}: nothing of a board is in it", [(k, len(v), v.strip(b"\0")) for k, v in (*((k, c[k]) for k in ("dram-size", "random-seed", "nvram-proxy-data", "nvram-current-bank", "unique-chip-id")), ("serial-number", t[""]["serial-number"]), ("local-mac-address", t["arm-io/rp1/ethernet"]["local-mac-address"]))],
        [("dram-size", 8, b""), ("random-seed", 256, b""), ("nvram-proxy-data", 65536, b""), ("nvram-current-bank", 4, b""), ("unique-chip-id", 8, b""), ("serial-number", 32, b""), ("local-mac-address", 6, b"")])
    check(f"{stage}: only the room that this stage needs", (sorted(k for k in m if k in ("PiDisk", "RAMDisk", "TrustCache")), "boot-uuid" in c, "chosen/boot-object-manifests" in t), {"recovery": (["PiDisk", "TrustCache"], True, False), "update": (["RAMDisk"], False, False), "macos": (["TrustCache"], True, True)}[stage])
    cores = [t[f"cpus/cpu{n}"] for n in range(4)]; check(f"{stage}: four cores, the counter at 24 MHz", ([(c_["state"], c_["reg"], c_["l2-cache-id"], c_["psci-entry-addr"], c_["timebase-frequency"], c_["fixed-frequency"]) for c_ in cores], len([p for p in t if p.startswith("cpus/")])), ([(b"halted\0" if n else b"running\0", u32(n * 0x100), u32(n), u64(LOADER + 0x30), u32(24000000), u32(24000000)) for n in range(4)], 4))
    check(f"{stage}: each core has the interrupt of its counters, in second place", [(c_["interrupts"], c_["interrupt-parent"]) for c_ in cores], [(u32(0, 0, 0x40, n, 48 + n, 1, 0x60, n), u32(7)) for n in range(4)])
    check(f"{stage}: the time, the place of the last words, room for the bootloader's settings", (c["utc-time"], t["pram"]["reg"], t["chosen/bootloader"]), (u64(1700000000), u64(PRAM, BASE - PRAM), {"name": b"bootloader\0", "room": bytes(480)})); check(f"{stage}: the rest as it was", (m["other"], c["dram-base"], t[""]["compatible"]), (u32(7, 0, 8, 0), u32(0x40000000, 0), b"Made,Up\0Example\0"))
z, none = struct.unpack("<2Q", adt.read(made["recovery"])[0]["chosen/memory-map"]["TrustCache"]); check("Recovery: a list of length 0, and a page of zeros where it would lie", (z % 0x4000, BASE < z < A, none, there(z, 0x4000).strip(b"\0"), any(s < z + 0x4000 and z < s + n_ for s, n_ in table)), (0, True, 0, b"", False))
films = {s: write(f"films-{s}.dts", tree(s, change={"arm-io {": "sound { name = \"sound\"; dma-requests = <1 2>; }; arm-io { hevc { name = \"hevc\"; }; iommu-codec { name = \"iommu-codec\"; };"})) for s in ("recovery", "update", "macos")}
t, _ = adt.read(made["macos"]); (a, n), (p, q) = struct.unpack("<2Q", t["chosen/memory-map"]["TrustCache"]), struct.unpack("<2Q", t["chosen/boot-object-manifests"]["lpol"]); used = [(place(v), place(v) + s) for _, v, s, _ in segments if s] + [(s, s + n_) for s, n_ in table] + [(A, top)]
check("macOS: empty room for Apple's lists and the policy, where nothing else lies", (a % 0x4000, n, there(a, n).strip(b"\0"), p % 0x4000, q, there(p, q).strip(b"\0"), any(x < a + n and a < y or x < p + q and p < y for x, y in used), "ibot" in t["chosen/boot-object-manifests"]), (0, 0x100000, b"", 0, 0x4000, b"", False, False))

# ---- the last panic's log: room for its place in every tree, and what panic.c makes of it. The copy lies where nothing else does ----
constant = lambda file, pattern: int(re.search(pattern, open(f"{SOURCE}/{file}").read())[1], 16); AT, MOST = constant("one.c", r"#define PANIC_AT (0x\w+?)ul"), constant("one.c", r"#define PANIC_MOST (0x\w+?)u")
check("the copy is as large as the log, behind planckBoot's stack and before the log", (MOST, constant("launch.c", r"ldr x9, =(0x\w+)") <= AT, AT + MOST <= PRAM, any(a < AT + MOST and AT < e for a, e in [*places, (LOADER, LOADER + rows[0][2])])), (BASE - PRAM, True, True, False))
judge = build("panic-test", "panic-test.c", "../panic.c")
for stage, b in made.items():
    before = adt.read(b)[0]; n = run(judge, "tree", write("panic.in", b), T + "/panic.out"); after, length = adt.read(open(T + "/panic.out", "rb").read()); empty = before["chosen/memory-map"]["PitayaPanicLog"]; before["chosen/memory-map"]["PitayaPanicLog"] = u64(PRAM - 0x80000, 0x80000)
    check(f"{stage}: no panic's log yet; with one its place is in the tree, and nothing else is changed", (empty, n, length, after == before), (bytes(16), "kept", len(b), True))

# ---- text on the screen ----
o = [*(w for k, v in {"kernel": kernel, "loader": loader, **trees, "build": "99Z999", "time": "1700000000", "adtc": adtc, "cc": gcc}.items() for w in (f"--{k}", v))]
r = subprocess.run([sys.executable, "-B", SOURCE + "/pack.py", *o, "--text", f"{T}/text.img"], capture_output=True, text=True); text = r.stdout.split("all stages: ")[-1].split("\n")[0].split()
check("a start shows text only with --text", (r.returncode, [w in line.split() for w in ("-v", "-noprogress")], [w in text for w in ("-v", "-noprogress")]), (0, [False, False], [True, True]))

# ---- a list of programs that are not Apple's ----
def module(hashes, version=2): return struct.pack("<I", version) + b"made up list 001" + struct.pack("<I", len(hashes)) + b"".join(h + bytes([2, 0, 0, 0]) for h in hashes)
def look_in(name):
    b = open(f"{T}/{name}", "rb").read(); at = b.index(b"MACOSIMG"); n, _, _, args = struct.unpack_from("<2I2Q", b, at + 8); parts = sorted(struct.unpack_from("<4Q", b, at + 32 + 32 * i) for i in range(n))
    def look(a, size): out = bytearray(size); [out.__setitem__(slice(max(a, to) - a, min(a + size, to + z) - a), b[s + max(a, to) - to:s + min(a + size, to + z) - to]) for to, s, z, _ in parts if to < a + size and a < to + z]; return bytes(out)
    return look, [look(args + 0x838 + 256 * i, 256).rstrip(b"\0").decode() for i in range(4)], [adt.read(look(*t))[0] if t[1] else None for t in (struct.unpack("<2Q", look(args + 0x808 + 16 * i, 16)) for i in range(3))]
hashes = sorted(hashlib.sha256(bytes([i])).digest()[:20] for i in range(169)); code, said, error = pack("own.img", trust_cache=write("own", module(hashes))); look, words, its = look_in("own.img"); a, n = struct.unpack("<2Q", its[2]["chosen/memory-map"]["TrustCache"])
check("a list of our own lies at the end of its room", (code, look(a, n - 4096).strip(b"\0"), look(a + n - 4096, 4096)), (0, b"", module(hashes).ljust(4096, b"\0")))
check("with it the installed macOS checks signatures, the other stages do not", ["amfi" in w for w in words], [True, True, True, False]); check("without it no stage does", ["amfi" in w for w in more], [True] * 4)
code = pack("setup.img", setup="70000", trust_cache=f"{T}/own")[0]; check("the number of PitayaSetup's job is only in macOS's tree, and only if it is given", (code, [t["chosen"].get("pitaya-setup") for t in look_in("setup.img")[2]] if not code else None, [t["chosen"].get("pitaya-setup") for t in its]), (0, [None, None, struct.pack("<I", 70000)], [None] * 3))
check("no number that PitayaSetup would not take", [pack("setup2.img", setup=n)[0] for n in ("-1", "100000", "x")], [2] * 3)
meters = lambda trees_: [(t["chosen"].get("progress-meter-start"), t["chosen"].get("progress-meter-end")) for t in trees_]; knows = write("knows", open(kernel, "rb").read() + b"progress-meter-start\0".ljust(16384, b"\0")); code = pack("meter.img", kernel=knows)[0]
check("one bar into the kernel: only if the kernel knows it, and with numbers that count for nothing yet", (code, meters(look_in("meter.img")[2]) if not code else None, meters(its)), (0, [(b"\xff" * 4, bytes(4))] * 3, [(None, None)] * 3))
code = pack("page.img", kernel=write("page", open(kernel, "rb").read() + b"PitayaPage\0".ljust(16384, b"\0")))[0]; pages = lambda trees_: [t["chosen/memory-map"].get("PitayaPage") for t in trees_]; check("room for the volume of FileVault's page, in macOS's tree alone, and only if macOS's collection knows it", (code, pages(look_in("page.img")[2]) if not code else None, pages(its)), (0, [None, None, bytes(16)], [None] * 3))
summed = write("summed", open(kernel, "rb").read() + b"PitayaPage\0pitaya-page-sha256\0".ljust(16384, b"\0")); FILES = {"Contents/Info.plist": b"<plist/>", "Contents/MacOS/Made-up_1+2": bytes(range(1, 252)) * 5000, "Contents/_CodeSignature/CodeResources": b"seal" * 9, "Contents/MacOS.txt": b"x" * 16}
def bundle(name, files, more=lambda f: None):
    f = f"{T}/{name}/Made.bundle"; [(os.makedirs(os.path.dirname(f"{f}/{k}"), exist_ok=True), open(f"{f}/{k}", "wb").write(v)) for k, v in files.items()]; more(f); return f
def told(name): return [(t["chosen/memory-map"].get("PitayaPage"), t["chosen"].get("pitaya-page-sha256")) for t in look_in(name)[2]]
def unpacked(name):
    """By the kernel's words for it, not by pack.py's"""
    b = open(f"{T}/{name}", "rb").read(); size, piece, n = struct.unpack_from("<Q2I", b, 8); d = b[1 << 20:]; assert (b[:8], piece, size, size % (1 << 20), n) == (b"PIRECOV1", 1 << 20, len(d), 0, size >> 20) and struct.unpack_from(f"<{n}I", b, 24) == tuple(zlib.crc32(d[i << 20:(i + 1) << 20]) for i in range(n))
    magic, count, none = struct.unpack_from("<8s2I", d); assert (magic, none) == (b"GPUPAGE1", 0); end = 16 + 192 * count; files = {}
    for i in range(count): path, at, size = struct.unpack_from("<176s2Q", d, 16 + 192 * i); assert at >= end and not at % 16 and not any(d[end:at]) and path[-1] == 0; files[path.rstrip(b"\0").decode()] = d[at:at + size]; end = at + size
    assert not any(d[end:]) and list(files) == sorted(files) and len(files) == count; return files, hashlib.sha256(d).digest()
good = bundle("good", FILES); codes = [pack("sum1.img", kernel=summed, password_page=good)[0], pack("sum2.img", kernel=summed)[0]]; os.makedirs(T + "/again", exist_ok=True); codes += [pack("again/macos.img", kernel=summed, password_page=good)[0]]
check("password.img has the bundle's files, and its sum is in macOS's tree alone; a kernel that asks for the sum gets no room for it without one", (codes, unpacked("password.img")[0], told("sum1.img"), told("sum2.img")) if not any(codes) else codes, ([0] * 3, {"Made.bundle/" + k: v for k, v in FILES.items()}, [(None, None)] * 2 + [(bytes(16), unpacked("password.img")[1])], [(None, None)] * 3))
check("the same bundle gives the same file", open(T + "/again/password.img", "rb").read() == open(T + "/password.img", "rb").read(), True)
check("room for the two words of a start with a login in text, in macOS's tree alone", [[t["chosen"].get(k) for k in ("pitaya-text", "text-start")] for t in its], [[None, None], [None, None], [bytes(4), bytes(4)]])
code = pack("love.img", restore_version="25.7.450.0.0,0")[0]; love = lambda trees_: [t.get("chosen/manifest-properties", {}).get("love") for t in trees_]; check("the version of macOS is in all three trees, and only if it is given", (code, love(look_in("love.img")[2]) if not code else None, love(its)), (0, [b"25.7.450.0.0,0\0"] * 3, [None] * 3))
check("no other form of a version", [pack("love2.img", restore_version=v)[0] for v in ("25.7.450", "26.7.5", "25.7.450.0.0", "25.7.450.0.0,x", " 25.7.450.0.0,0")], [2] * 5)

code = pack("films.img", **films)[0]; check("the film decoder and the sound are only in macOS's tree", (code, [[p for p in t if "hevc" in p or "iommu" in p or p == "sound"] for t in look_in("films.img")[2]] if not code else None), (0, [[], [], ["sound", "arm-io/hevc", "arm-io/iommu-codec"]]))

# ---- two files: Recovery and the second stage with a kernel collection of their own ----
other = write("other.kc", open(kernel, "rb").read()[:-1] + b"\x77"); code, said, error = pack("two.img", recovery_kernel=other, add_recovery="four=4", add_macos="three=3"); check("two files", (code, error), (0, "")); small = open(f"{T}/recovery.img", "rb").read()
_, words, its = look_in("two.img") if not code else (0, [], []); check("macos.img has only macOS's words and tree", ([bool(w) for w in words], words[3].endswith(" three=3")), ([False, False, True, True], True))
b = open(f"{T}/two.img", "rb").read(); at = b.index(b"MACOSIMG"); n, _, _, args = struct.unpack_from("<2I2Q", b, at + 8); look, _, _ = look_in("two.img"); check("and no other tree", [struct.unpack("<2Q", look(args + 0x808 + 16 * i, 16)) == (0, 0) for i in range(3)], [True, True, False])
check("macos.img alone, for a recovery.img that is there", (pack("alone.img", recovery=None, update=None, add_macos="three=3")[0], open(f"{T}/alone.img", "rb").read() == b), (0, True)); check("an older planckBoot is refused, and a second file over the first one", [pack("x.img", loader=write("old", pattern("loader", 70001)))[0], pack("Recovery.IMG", recovery_kernel=other)[0]], [1, 2]); check("one half of them is refused", [pack("x.img", update=None)[0], pack("x.img", recovery=None, update=None, recovery_kernel=other)[0], pack("recovery.img", recovery_kernel=other)[0]], [2, 2, 2])
magic, form, count, holes, _, begin, args, top, told = struct.unpack_from("<8s4I4Q", small); all_ = 64 + 32 * count + 16 * holes; rows = [struct.unpack_from("<4Q", small, 64 + 32 * i) for i in range(count)]
reader = build("image-test", "image-test.c", "../image.c"); HIGH = 0xBE000000
def tell(*cases, high=HIGH): r = subprocess.run([reader, f"{T}/recovery.img", hex(BASE), hex(high), f"{T}/laid"], input="".join(f"{n} {' '.join(w)}\n" for n, *w in cases), capture_output=True, text=True); return [tuple(l.split()[:2]) for l in r.stdout.splitlines()] if not r.returncode else r.stderr[:300]
check("recovery.img is right", (tell((len(small),)), form, told), ([("0", "0")], 2, len(small))); laid = open(f"{T}/laid", "rb").read(); there = lambda a, n: laid[a - BASE:a - BASE + n]
check("laid out: the arguments, the words, the build", (there(args, 4), there(args + 0x800, 8), [there(args + 0x838 + 256 * i, 256).rstrip(b"\0").decode().split()[-1:] for i in range(4)], there(args + 0xC38, 16).rstrip(b"\0"), len(laid)), (b"\2\0\2\0", b"PISTAGES", [["four=4"], ["rd=md0"], [], []], b"99Z999", top - BASE))
of = [struct.unpack("<2Q", there(args + 0x808 + 16 * i, 16)) for i in range(3)]; seen = [adt.read(there(*t))[0] if t[1] else None for t in of]; check("Recovery's tree and the second stage's, and no other", ["PiDisk" in seen[0]["chosen/memory-map"], "RAMDisk" in seen[1]["chosen/memory-map"], seen[2]], [True, True, None])
check_all("its own kernel, and zeros in the gaps", [(name.decode(), there(place(v), size) == open(other, "rb").read()[o:o + n] + bytes(size - n), True) for (name, v, size, n), o in zip(segments, offsets)]); check("nothing is left as it was", b"\xee" * 64 in laid, False)
S = str(len(small)); flip = lambda at: f"{at}:{small[at] ^ 0x10}"; number = lambda at, v, n=8: [f"{at + i}:{v >> 8 * i & 255}" for i in range(n)]; R = lambda i, k: 64 + 32 * i + 8 * k
check_all("each byte of the head and the rows", [(k, a[0] != "0", True) for k, a in enumerate(tell(*((S, flip(k)) for k in range(all_))))]); check_all("a byte in each piece, first, middle and last", [((i, k), a, ("-4", str(i + 1))) for (i, k), a in zip([(i, k) for i in range(count) for k in range(3)], tell(*((S, flip(rows[i][1] + (0, rows[i][2] // 2, rows[i][2] - 1)[k])) for i in range(count) for k in range(3))))])
check("cut off, and longer", [a for a, _ in tell((0,), (63,), (64,), (all_ - 1,), (all_,), (len(small) - 1,), (len(small) + 4096,))], ["-1", "-1"] + ["-4"] * 5); check("other forms, and other files", [a for a, _ in tell((S, "8:1"), (S, "8:3"), (S, "0:77"))], ["-2", "-3", "-1"])
check("larger than its place", tell((S,), high=top - 1), [("-5", "0")]); far = [("a piece below the kernel's memory", R(0, 0), BASE - 32), ("behind the top", R(count - 1, 0), top), ("over the one before", R(1, 0), rows[0][0]), ("not aligned", R(1, 0), rows[1][0] + 8), ("without bytes", R(0, 2), 0), ("so large that the sum of both runs over", R(0, 2), 2 ** 64 - 32), ("from behind the file", R(0, 1), len(small)), ("from the head", R(0, 1), 0), ("from so far that it runs over", R(0, 1), 2 ** 64 - 32),
    ("a gap below", 64 + 32 * count, 0x41000000), ("a gap to behind the top", 64 + 32 * count + 8 + 16 * (holes - 1), top + 32), ("a gap that ends before it begins", 64 + 32 * count + 8, 32), ("an entry elsewhere", 24, 0x41000000), ("arguments elsewhere", 32, 0x1000), ("arguments at the very top", 32, top), ("arguments behind the top", 32, top + 4096), ("a top above its place", 40, HIGH + 1)]
check_all("a head that lies, although its sum is right", [(w, a[0] in ("-4", "-5"), True) for (w, _, _), a in zip(far, tell(*((S, *number(at, v), "sum") for _, at, v in far)))]); check("the test's own sums are right", tell((S, "sum")), [("0", "0")]); check("numbers of rows that no file has", [a for a, _ in tell(*((S, *number(12, n, 4), "sum") for n in (0, 4097, 2 ** 32 - 1)), *((S, *number(16, n, 4), "sum") for n in (4097, 2 ** 32 - 1)))], ["-4"] * 5)

# ---- Wi-Fi and Bluetooth: room for planckBoot, if the tree has the nodes ----
def its_trees(name):
    b = open(f"{T}/{name}", "rb").read(); at = b.index(b"MACOSIMG"); n, _, _, args = struct.unpack_from("<2I2Q", b, at + 8); parts = sorted(struct.unpack_from("<4Q", b, at + 32 + 32 * i) for i in range(n))
    def look(a, size): return b"".join(b[s + max(a, to) - to:s + min(a + size, to + z) - to] for to, s, z, _ in parts if to < a + size and a < to + z)
    return [look(*struct.unpack("<2Q", look(args + 0x808 + 16 * i, 16))) for i in range(3)]
ASKS = ("pitaya-slide", "pitaya-session"); asks = lambda name: [[adt.read(t)[0]["chosen"].get(k) for k in ASKS] for t in its_trees(name)]; one32 = struct.pack("<I", 1); given = write("asks.dts", tree("macos", change={"utc-time = <0 0>;": "utc-time = <0 0>; pitaya-slide = <1>; pitaya-session = <1>;"}))
check("other addresses and saved sessions: only if asked for, whatever the tree has", [(pack("asks.img", **w)[0], asks("asks.img")) for w in ({}, {"macos": given}, {"slide": True}, {"session": True}, {"slide": True, "session": True})], [(0, [[None, None]] * 3), (0, [[None, None]] * 3), (0, [[one32, None]] * 3), (0, [[None, None], [None, None], [None, one32]]), (0, [[one32, None], [one32, None], [one32, one32]])])
# ---- a complete macos.img, read by another planckBoot: the set for another version of macOS ----
code = pack("other.img", recovery=None, set="27A100", add_update="five=5")[0]; W = open(f"{T}/other.img", "rb").read(); look, words, its = look_in("other.img"); check("a set of its own: macOS and the installer's second stage, no Recovery", (code, [t is not None for t in its], [w.split()[-1:] for w in words][1]), (0, [False, True, True], ["five=5"]))
check("Recovery never without the second stage", [pack("x.img", update=None)[0], pack("x.img", update=None, recovery_kernel=kernel)[0], pack("x.img", recovery=None, recovery_kernel=kernel)[0]], [2] * 3)
def whole(b, *cases, high=HIGH):
    f = write(f"whole{len(b)}", b); r = subprocess.run([reader, f, hex(BASE), hex(high), f"{T}/wholelaid"], input="".join(f"{n} {' '.join(w)}\n" for n, *w in cases), capture_output=True, text=True, env={**os.environ, "WHOLE": "1"}); return [tuple(l.split()) for l in r.stdout.splitlines()] if not r.returncode else (r.stdout + r.stderr)[:300]
L = str(len(W)); at = W.index(b"MACOSIMG"); pieces_, gaps_, entry_, args_ = struct.unpack_from("<2I2Q", W, at + 8); rows_ = [struct.unpack_from("<4Q", W, at + 32 + 32 * i) for i in range(pieces_)]; end_ = (args_ + 1152 + 0x3FFF) & ~0x3FFF
r = whole(W, (L,)); check("it is right, and says where it begins", r, [("0", "0", f"{entry_:x}", f"{args_:x}", f"{max(end_, max(t + z for t, _, z, _ in rows_)):x}")])
laid_ = open(f"{T}/wholelaid", "rb").read(); check("laid out: the same memory that head.S makes of it, without its planckBoot", (laid_ == look(BASE, len(laid_)), len(laid_) > 0x4000000 - 1), (True, True))
def mended(b, k): b = bytearray(b); to, frm, size, _ = struct.unpack_from("<4Q", b, at + 32 + 32 * k); struct.pack_into("<Q", b, at + 32 + 32 * k + 24, zlib.crc32(b[frm:frm + size])); return bytes(b)
first_, bent = rows_[0][1], lambda where, v: bytes(W[:where]) + v + bytes(W[where + len(v):]); q = lambda v: struct.pack("<Q", v); field = lambda i, k: at + 32 + 32 * i + 8 * k
cases_ = [("one wrong byte in a piece", bent(rows_[2][1] + 100, bytes([W[rows_[2][1] + 100] ^ 1])), ("-4", "3")), ("in its planckBoot", bent(first_ + 100, bytes([W[first_ + 100] ^ 1])), ("-4", "1")), ("another planckBoot", mended(bent(first_ + 0x18, b"planckB1"), 0), ("-2", "0")), ("no such file", bent(at, b"MACOSIMH"), ("-1", "0")), ("cut short", W[:-4096], ("-4", "0")),
    ("no pieces", bent(at + 8, struct.pack("<I", 0)), ("-4", "0")), ("too many", bent(at + 8, struct.pack("<I", 5000)), ("-4", "0")), ("a first piece that is no planckBoot", bent(field(0, 0), q(BASE)), ("-4", "0")), ("a piece below the kernel", bent(field(1, 0), q(0x42000000)), ("-4", "0")), ("one over another", bent(field(2, 0), q(rows_[1][0])), ("-4", "0")), ("one that is not in the file", bent(field(2, 1), q(len(W))), ("-4", "0")),
    ("one too long for the file", bent(field(pieces_ - 1, 2), q(1 << 40)), ("-4", "0")), ("arguments below the kernel", bent(at + 24, q(0x42000000)), ("-4", "0")), ("arguments askew", bent(at + 24, q(args_ + 8)), ("-4", "0")), ("entered outside", bent(at + 16, q(0x42000000)), ("-4", "0")), ("a gap that ends before it begins", bent(at + 32 + 32 * pieces_ + 8, q(0)), ("-4", "0")), ("recovery.img in its place", small, ("-1", "0")), ("nothing", b"\0" * 64, ("-1", "0"))]
check_all("one that is not right", [(what, whole(b, (str(len(b)),))[0][:2], want) for what, b, want in cases_]); check("no room for it", whole(W, (L,), high=0x46000000)[0][0], "-5")
def harm_whole(seed): r = random.Random(seed); w = [f"{at + r.randrange(32 + 32 * pieces_ + 16 * gaps_)}:{r.randrange(256)}" for _ in range(r.randrange(1, 6))]; h = whole(W, (L, *w)); return seed, "" if isinstance(h, list) else h, ""
check_all("damaged tables: no bad access", all_of(harm_whole, range(1, 61)))
sets = lambda name: [adt.read(t)[0]["chosen"].get("pitaya-set") for t in its_trees(name)]; check("the folder of a set: in macOS's tree, and none without a name", [(pack("set.img", **w)[0], sets("set.img")) for w in ({}, {"set": "26C91"}, {"set": "25B5062e"})], [(0, [None, None, v.ljust(16, b"\0")]) for v in (b"", b"26C91", b"25B5062e")])
check("the watchdog in a start on trial: only if its driver is in the kernel collection, and only for macOS", [(pack("dog.img", kernel=k)[0], [adt.read(t)[0]["chosen"].get("pitaya-watchdog") for t in its_trees("dog.img")]) for k in (kernel, write("dog", open(kernel, "rb").read() + b"io.xcr.BroadcomBCM2712Watchdog".ljust(16384, b"\0")))], [(0, [None] * 3), (0, [None, None, one32])])
check("no other form of such a name", [pack("set2.img", set=v)[0] for v in ("123456789", "a/b", "..", "a b", "ä")], [2] * 5)
code = pack("slid.img", slide=True, recovery_kernel=other)[0]; check("other addresses with two files: macos.img alone", (code, [(open(f"{T}/{n}", "rb").read()).count(b"pitaya-slide\0") for n in ("slid.img", "recovery.img")]), (0, [1, 0]))
code = pack("place.img", macos=write("place.dts", tree("macos", change={"other = <7 0 8 0>;": "PitayaPanicLog = <9 0 9 0>; other = <7 0 8 0>;"})))[0]; check("the place of another board's log does not go into the image", (code, its_trees("place.img")[2] == made["macos"] if not code else None), (0, True))
check("nodes for Wi-Fi and Bluetooth: empty room, the rest as it was", [(t["arm-io/cyw43455"]["local-mac-address"], t["arm-io/cyw43455"]["firmware"], t["arm-io/cyw43455"]["other"], t["arm-io/bluetooth"]["local-bd-address"], t["arm-io/bluetooth"]["firmware"]) for t in (adt.read(b)[0] for b in made.values())], [(bytes(6), bytes(48), u32(9), bytes(6), bytes(16))] * 3)
bare = {s: write(f"bare-{s}.dts", re.sub(r"cyw43455 \{ name.*?\}; bluetooth \{ name.*?\}; ", "", tree(s))) for s in trees}; code = pack("bare.img", **bare)[0]; check("trees without these nodes", (code, [[p for p in adt.read(b)[0] if "cyw" in p or "blue" in p] for b in its_trees("bare.img")] if not code else None), (0, [[], [], []]))

# ---- the partition in place of the flash chip: its node, and what partition.c makes of the packed trees of all three stages ----
FIELDS = {"memory": 16, "drive-serial": 40, "disk-uuid": 16, "partition-uuid": 16, "partition-start": 8, "partition-size": 8, "store-id": 16, "layout-version": 4, "state": 4, "reason": 128}; FLASH = 'spi-flash { name = "spi-flash"; compatible = "nor-flash,spi"; allowed-commands = [9f 05 03]; nvram { name = "nvram"; reg = <0x700000 0x100000>; }; };'
WAITS = {k: f'placeholder("loader/pitaya-nor/{k}/{n:#x}")' for k, n in FIELDS.items()}; FILLED = {k: f'"{k[0]}"/{n}' for k, n in FIELDS.items()}      # as it comes with PitayaNOR, and with another board's values
CHOSEN = {'utc-time = <0 0>;': 'utc-time = <0 0>; pitaya-nor-owner = placeholder("loader/pitaya-nor-owner/0x10"); nor-choice = "x"/128;'}; CHIP = {'rp1 { name = "rp1";': 'rp1 { name = "rp1"; before = <1>; spi0 { name = "spi0"; other = <3>; ' + FLASH + ' };'}
def with_store(stage, fields=WAITS, chosen=CHOSEN): return tree(stage, change={"    pram {": '    pitaya-nor { name = "pitaya-nor"; compatible = "xcr,pitaya-nor"; ' + " ".join(f"{k} = {v};" for k, v in fields.items()) + " " + FLASH + " };\n    pram {", **CHIP, **chosen})
def packed(name, **words): code, _, error = pack(f"{name}.img", **{s: write(f"{name}-{s}.dts", with_store(s, **words)) for s in trees}); return (code, error), its_trees(f"{name}.img") if not code else [b""] * 3
said, stored = packed("store"); check("pack.py takes trees with the partition's node", said, (0, "")); said, others = packed("store2", fields=FILLED); check("the same trees, whatever stands in the node", (said, others), ((0, ""), stored))
no_choice = {k: v.replace('nor-choice = "x"/128;', "") for k, v in CHOSEN.items()}; check("nor-choice need not be there", packed("store3", chosen=no_choice)[0], (0, "")); code, _, error = pack("store4.img", **{s: write(f"store4-{s}.dts", tree(s, change={**CHOSEN, **CHIP})) for s in trees}); check("trees without the node, but with the owner", (code, error), (0, "")); lacking = its_trees("store4.img")
judge = build("partition-test", "partition-test.c", *(f"../{s}.c" for s in ("partition", "stage", "settings", "boot", "machine"))); drive = write("drive", bytes(store.drive(marks=(store.mark(3, store.owner()), store.mark(4, store.owner()))))); ours = lambda t: {k: v for k, v in t.items() if k.split("/")[0] == "pitaya-nor"}
def chosen_store(stage, b, how, serial=store.SERIAL):
    """What partition.c says, and the tree, read again"""
    a, out = write(f"{stage}.in", b), f"{T}/{stage}.out"; os.path.exists(out) and os.unlink(out); n = run(judge, "tree", a, out, how, serial, drive); after = open(out, "rb").read() if os.path.exists(out) else None
    if after is None: return n, None
    t, length = adt.read(after); return n if length == len(after) else "another length", t
def text(s): return s.encode().ljust(128, b"\0")
for stage, b, none in zip(trees, stored, lacking):
    t = adt.read(b)[0]; node = t["pitaya-nor"]; check(f"{stage}: the node of the partition is empty, its children are as they were", ({k: node[k] for k in FIELDS}, sorted(ours(t)), t["pitaya-nor/spi-flash/nvram"]["reg"], t["chosen"]["pitaya-nor-owner"], t["chosen"]["nor-choice"]), ({k: bytes(n) for k, n in FIELDS.items()}, ["pitaya-nor", "pitaya-nor/spi-flash", "pitaya-nor/spi-flash/nvram"], u32(0x700000, 0x100000), bytes(16), bytes(128)))
    n, chip = chosen_store(stage, b, "chip"); want = {k: dict(v) for k, v in t.items() if k not in ours(t)}; want["chosen"].update({"pitaya-nor-owner": store.owner(), "nor-choice": text("chip: planck.txt says settings=chip")}); check(f"{stage}, settings=chip: the partition's node is gone, all else is as before", (n, chip), ("0", want))
    n, own = chosen_store(stage, b, "partition"); want = {k: dict(v) for k, v in t.items() if not k.startswith("arm-io/rp1/spi0")}; want["chosen"].update({"pitaya-nor-owner": store.owner(), "nor-choice": text("partition: planck.txt says settings=partition")})
    want["pitaya-nor"].update({"memory": u64(int(n) if n.isdigit() else 0, 1 << 24), "drive-serial": b"MADE UP 0001".ljust(40, b"\0"), "disk-uuid": store.DISK, "partition-uuid": store.OWN, "partition-start": u64(store.FIRST * 512), "partition-size": u64(1 << 24), "store-id": store.STORE, "layout-version": u32(1), "state": u32(0), "reason": bytes(128)}); check(f"{stage}, settings=partition: its node is filled in, the chip's is gone, all else is as before", own, want)
    check(f"{stage}: a tree that has only the owner", (chosen_store(stage, none, "chip")[1]["chosen"]["pitaya-nor-owner"], chosen_store(stage, none, "partition")), (store.owner(), ("- it has no node pitaya-nor, so its macOS cannot use the partition", None)))
    plain = made[stage]; n, after = chosen_store(stage, plain, "chip"); check(f"{stage}: a tree that knows nothing of it stays as it is with a chip, and is refused with the partition", (n, after == adt.read(plain)[0], chosen_store(stage, plain, "partition")[0]), ("0", True, "- no room for pitaya-nor-owner"))
short = lambda k: stored[2].replace(k.encode().ljust(32, b"\0"), b"other".ljust(32, b"\0")); check_all("a node that lacks something is refused", [(k, chosen_store("macos", short(k), "partition")[0], "- no room in its node pitaya-nor") for k in FIELDS]); check("a tree that is cut off", chosen_store("macos", stored[2][:-9], "chip")[0], "- not whole")
check("a board without a serial number of 16 digits, with a chip: zeros", chosen_store("macos", stored[2], "chip", "12345678")[1]["chosen"]["pitaya-nor-owner"], bytes(16))

# ---- trees of several files, with placeholders and four cores ----
code, _, error = pack("parts.img", **parts); check("pack.py takes trees of several files, with placeholders", (code, error), (0, ""))
for stage, b in zip(trees, its_trees("parts.img") if not code else ()):
    left = []; t, _ = adt.read(b, left); want, _ = adt.read(made[stage]); check(f"{stage}: no placeholder is left", left, [])
    check(f"{stage}: the four cores are the tree's own", [t[f"cpus/cpu{n}"].pop("own", None) for n in range(4)], [u32(70 + n) for n in range(4)])
    check(f"{stage}: the chip's stepping waits for its letter; what planckBoot does not know is gone", (t.pop("arm-io/gpio"), t.pop("arm-io/firmware")), ({"name": b"gpio\0", "pin-layout": b"?0\0"}, {"name": b"firmware\0", "other": u32(10)}))
    for own in want.values(): own.update({k: bytes(ASKED[stage][k]) for k in own if k in ASKED[stage] and k not in ("utc-time", "TrustCache", "lpol")})
    for path, own in want.items():
        for k in ("TrustCache", "lpol"):                                       # the places of both are the same in the two images
            if k in own: check(f"{stage}: a place in memory for {k}", any(t[path][k]))
    check(f"{stage}: all else is as in the tree of one file", t, want)

# ---- what has to be refused, without an image ----
def other(name, a, b): return write(name, tree("macos", change={a: b}))
def part(name, a, b, stage="macos"): return write(f"boards/{name}.dts", parted(stage, change={a: b}))
check("a kernel that does not know the counters' interrupt is not told of one", (pack("older.img", kernel=older)[0], [adt.read(t)[0][f"cpus/cpu{n}"].get("interrupts") for t in its_trees("older.img") for n in range(4)]), (0, [None] * 12))
code = pack("lines.img", macos=other("lines", 'cpu0 { name = "cpu0";', 'cpu0 { name = "cpu0"; interrupts = <0 0 0x40 0 77 1 0x60 0>; interrupt-parent = <7>;'))[0]
check("a first core that brings its own interrupts keeps them, and the others do not get them", (code, [look_in("lines.img")[2][-1][f"cpus/cpu{n}"]["interrupts"] for n in range(4)] if not code else None), (0, [u32(0, 0, 0x40, n, 48 + n if n else 77, 1, 0x60, n) for n in range(4)]))
write("parts/slow.dtsi", 'cpus { name = "cpus"; ' + four([24000000, 24000000, 19200000, 24000000]) + "};\n")
wrong = [("no Mach-O", {"kernel": write("k1", collection(magic=0xFEEDFACE)[0])}, "no kernel collection"), ("a kernel, but no collection", {"kernel": write("k2", collection(kind=2)[0])}, "no kernel collection"), ("a loader that is too large", {"loader": write("l1", bytes(0x70001))}, "larger than its place"), ("no build", {"build": ""}, "--build"), ("a build that is no build", {"build": "x" * 16}, "--build"),
    ("too many arguments for a stage", {"add_first": "x" * 256}, "too many"), ("a counter of another speed", {"macos": other("t1", "timebase-frequency = <54000000>", "timebase-frequency = <19200000>")}, "cpus/cpu0/timebase-frequency"), ("the same in the third of four cores", {"macos": write("boards/slow.dts", parted("macos", cores="slow"))}, "cpus/cpu2/timebase-frequency"), ("a tree with a serial number", {"macos": other("t2", 'which = "macos";', 'which = "macos"; serial-number = "0123456789abcdef"/32;')}, "serial number"),
    ("a tree without the interrupt controller's number", {"macos": other("t5", "AAPL,phandle = <7>;", "")}, "arm-io/interrupt-controller/AAPL,phandle has nothing where 4"), ("a tree without the memory map", {"macos": other("t3", 'name = "memory-map";', 'name = "memory-maq";')}, "memory-map"), ("no room for the time", {"macos": other("t4", "utc-time = <0 0>;", "")}, "utc-time"), ("a value of another length", {"recovery": other("t6", "PiDisk = <1 0 2 0>", "PiDisk = <1 0>")}, "PiDisk"), ("no room for the approval in the second stage", {"update": write("t7", tree("update", change={'boot-manifest-hash = "m"/48;': ""}))}, "chosen/boot-manifest-hash has nothing where 48"), ("too few random numbers", {"recovery": write("t8", tree("recovery", change={'"not random"/256': '"not random"/16'}))}, "chosen/random-seed has 16 bytes where 256"),
    ("no room for the policy's values", {"macos": other("t9", 'lp-hrlp = ""/1;', "")}, "chosen/asmb/lp-hrlp"), ("a tree that lacks one of its files", {"macos": part("p1", "radio.dtsi", "none.dtsi")}, "none.dtsi"), ("no room for the files' places", {"update": write("t13", tree("update", change={'firmware = "f"/48': 'firmware = "f"/32'}))}, "firmware"), ("a placeholder that nobody fills in", {"macos": part("p2", "other = <7 0 8 0>", 'other = placeholder("loader/other/0x10")')}, "p2.dts: nothing fills in chosen/memory-map/other"), ("one for what planckBoot only reads", {"macos": part("p3", "dram-base = <0x40000000 0>", 'dram-base = placeholder("loader/dram-base/0x8")')}, "nothing fills in chosen/dram-base"),
    ("one that Recovery's start does not fill in", {"recovery": part("p4", "boot-nonce = <1 2>", 'boot-nonce = placeholder("loader/boot-nonce/0x8")', "recovery")}, "nothing fills in chosen/boot-nonce"), ("a placeholder of another size", {"macos": part("p5", "loader/dram-size/0x8", "loader/dram-size/0x4")}, "chosen/dram-size has 4 bytes where 8"), ("a placeholder without a size", {"macos": part("p6", "loader/dram-size/0x8", "x")}, "chosen/dram-size has nothing where 8"), ("a list that is out of order", {"trust_cache": write("o1", module(hashes[::-1]))}, "no trust cache"), ("one with too many programs", {"trust_cache": write("o2", module(sorted(hashlib.sha256(bytes([i, 1])).digest()[:20] for i in range(170))))}, "no trust cache"), ("an empty one", {"trust_cache": write("o3", module([]))}, "no trust cache"), ("one of another version", {"trust_cache": write("o4", module(hashes, 1))}, "no trust cache"), ("one that is cut off", {"trust_cache": write("o5", module(hashes)[:-1])}, "no trust cache"),
    ("three cores", {"macos": write("boards/c3.dts", parted("macos", "three"))}, "cpus has to have cpu0 alone, or cpu0 to cpu3"), ("a stepping of another length", {"macos": part("p7", "radio.dtsi", "wrong.dtsi")}, "arm-io/gpio/pin-layout"),
    *((f"no {k} in the partition's node", {"macos": write(f"q1-{k}", with_store("macos", {a: v for a, v in WAITS.items() if a != k}))}, f"pitaya-nor/{k} has nothing where {n}") for k, n in FIELDS.items()), *((f"a shorter {k}", {"macos": write(f"q2-{k}", with_store("macos", {**WAITS, k: f'""/{n - 1}'}))}, f"pitaya-nor/{k} has {n - 1} bytes where {n}") for k, n in FIELDS.items()),
    ("no owner beside it", {"macos": write("q3", with_store("macos", chosen={}))}, "chosen/pitaya-nor-owner has nothing where 16"), ("a choice that is too short", {"macos": write("q4", with_store("macos", chosen={'utc-time = <0 0>;': 'utc-time = <0 0>; pitaya-nor-owner = ""/16; nor-choice = "x"/64;'}))}, "chosen/nor-choice has 64 bytes where 128"), *((f"the node only in {s}'s tree", {s: write(f"q5-{s}", with_store(s))}, "in all three trees or in none") for s in trees),
    ("a page for a kernel that does not know it", {"password_page": good}, "has no kernel that takes"), ("a page for a kernel that asks for no sum", {"kernel": f"{T}/page", "password_page": good}, "has no kernel that takes"),
    *((f"a bundle with {n}", {"kernel": summed, "password_page": b}, w) for n, b, w in (("a link", bundle("b1", FILES, lambda f: os.symlink("Info.plist", f + "/Contents/link")), "neither a file nor a folder"), ("a pipe", bundle("b2", FILES, lambda f: os.mkfifo(f + "/Contents/pipe")), "neither a file nor a folder"), ("an empty file", bundle("b3", {**FILES, "Contents/none": b""}), "none is empty"),
        ("an empty folder", bundle("b4", FILES, lambda f: os.mkdir(f + "/Contents/Resources")), "Resources is empty"), ("a space in a name", bundle("b5", {**FILES, "Contents/a b": b"x"}), "a letter that is not allowed"), ("a long path", bundle("b6", {**FILES, "Contents/" + "n" * 155: b"x"}), "more than 175"), ("65 files", bundle("b7", {f"Contents/{i}": b"x" for i in range(65)}), "has 65 files"))),
    ("a page that is no bundle", {"kernel": summed, "password_page": good + "/Contents"}, "is not a bundle"), ("a page that is not there", {"kernel": summed, "password_page": T + "/None.bundle"}, "is not a bundle"),
    ("no tree", {"update": T + "/none"}, "none"), ("no tree for macOS", {"macos": None}, "--macos")]
def refuse(w): out = f"wrong {w[0]}.img"; code, said, error = pack(out, **w[1]); return w[0], (code != 0, w[2] in error, os.path.exists(f"{T}/{out}")), (True, True, False)
check_all("what pack.py has to refuse, with the reason and without an image", all_of(refuse, wrong)); fits = pack("fits.img", loader=write("l2", bytes(0x18) + b"planckB2" + bytes(0x70000 - 0x20)), add_macos="x" * 255, trust_cache=f"{T}/own")[0]; check("a loader and arguments that just fit", fits, 0)

# ---- the bootloader's settings, from the firmware's tree into Apple's ----
program = build("handoff-test", "handoff-test.c"); K = "chosen/bootloader"; FIVE = {"name": b"bootloader\0", "boot-mode": bytes([0, 0, 0, 6]), "partition": bytes([0, 0, 0, 2]), "build-timestamp": struct.pack(">I", 1700000000), "update-timestamp": struct.pack(">I", 1700000001), "version": b"made up\0"}
def fdt(name, *words): subprocess.run([sys.executable, "-B", HERE + "/fdt.py", f"{T}/{name}", *words], check=True); return f"{T}/{name}"
def handed(stage, tree_, **env):
    out = f"{T}/out {stage} {os.path.basename(tree_)} {env}"; n = run(program, tree_, f"{T}/{stage}.adt", out, **env)
    if not re.fullmatch(r"-?\d+", n): return n, {}, False
    b = open(out, "rb").read(); os.unlink(out); after, length = adt.read(b); before = adt.read(made[stage])[0]; before.pop(K); return n, after.pop(K, None), after == before and length == len(b)
for stage in made: write(f"{stage}.adt", made[stage]); check(f"{stage}: what macOS is told of the bootloader, and nothing more", handed(stage, fdt("fdt", "count=7")), ("5", FIVE, True))
REGION = {"config-region": b"0123456789abcdef"}; check("and where the bootloader's settings lie", handed("macos", T + "/fdt", REGION=1), ("6", {**FIVE, **REGION}, True)); check("also beside the longest version, and not if nothing else is handed on", [handed("macos", fdt("fdt-long", "signed=1", "tryboot=1", "version=" + "v" * 127), REGION=1)[0], handed("macos", "-", REGION=1)], ["8", ("0", None, True)])
rows = [("a start from tryboot.txt", ["tryboot=1"], ("6", {**FIVE, "tryboot": bytes([0, 0, 0, 1])}, True)), ("another start, of which the firmware says so", ["tryboot=0"], ("6", {**FIVE, "tryboot": bytes(4)}, True)), ("with a signed one", ["signed=1"], ("6", {**FIVE, "signed": bytes([0, 0, 0, 1])}, True)), ("one is missing", ["without=partition"], ("4", {k: v for k, v in FIVE.items() if k != "partition"}, True)), ("a version of no letters", ["version="], ("5", {**FIVE, "version": b"\0"}, True)), ("the longest version", ["version=" + "v" * 127], ("5", {**FIVE, "version": b"v" * 127 + b"\0"}, True))] + [(w, x, ("0", None, True)) for w, x in (("a longer one", ["version=" + "v" * 128]), ("a version with a tab", ["version=a\tb"]), ("a number of eight bytes", ["long=partition"]), ("two such nodes", ["twice=bootloader"]), ("no such node", ["without=bootloader"]), ("nothing chosen", ["without=chosen"]))]
rows = [(what, handed("macos", fdt(f"fdt{i}", *words)), want) for i, (what, words, want) in enumerate(rows)] + [("no tree", handed("macos", "-"), ("0", None, True)), ("no tree at all, but a file", handed("macos", loader), ("0", None, True))]; check_all("other trees of the firmware: all or nothing", rows)
def harm(seed):
    n, node, rest = handed("macos", T + "/fdt", HARM=seed); return seed, (n if "CRASH" in n else "", rest, node is None or set(node) <= set(FIVE) | {"signed"} and len(node) == int(n) + 1), ("", True, True)
check_all("damaged trees of the firmware: no bad access, Apple's tree stays whole", all_of(harm, range(1, 301)))
def harm_apple(seed): n = run(program, T + "/fdt", T + "/macos.adt", f"{T}/bent{seed}", HARM_APPLE=seed); return seed, n if not re.fullmatch(r"-?\d+", n) else "", ""
check_all("damaged trees of Apple's: no bad access", all_of(harm_apple, range(1, 301)))
def bent_node(name, *children, **props): p = {"name": name.encode() + b"\0", **{k.replace("_", "-"): v for k, v in props.items()}}; return struct.pack("<2I", len(p), len(children)) + b"".join(k.encode().ljust(32, b"\0") + struct.pack("<I", len(v)) + v + bytes(-len(v) % 4) for k, v in p.items()) + b"".join(children)
def scale(what, b, **env): return run(program, "scale", write(f"scale {what}", b), **env)
screen = lambda **p: bent_node("device-tree", bent_node("chosen"), bent_node("arm-io", bent_node("uart0"), bent_node("screen", **p), bent_node("rp1"))); one_, two_ = struct.pack("<I", 1), struct.pack("<I", 2)
rows = [("the driver says so", screen(recovery_scale=one_), "1"), ("beside others", screen(a=b"x", recovery_scale=one_, z=b"yy"), "1"), ("it says nothing", screen(), "2"), ("2", screen(recovery_scale=two_), "2"), ("0", screen(recovery_scale=bytes(4)), "2"), ("another number", screen(recovery_scale=struct.pack("<I", 257)), "2"),
        ("too short", screen(recovery_scale=b"\1"), "2"), ("too long", screen(recovery_scale=one_ + bytes(4)), "2"), ("at another node", bent_node("device-tree", bent_node("arm-io", bent_node("uart0", recovery_scale=one_))), "2"), ("no arm-io", bent_node("device-tree", bent_node("screen", recovery_scale=one_)), "2"), ("cut short", screen(recovery_scale=one_)[:-8], "2"), ("macOS's tree of this test", made["macos"], "2")]
check_all("how large the mark is before Recovery: the display driver's node says it", [(what, scale(what, b), want) for what, b, want in rows]); check("no tree", run(program, "scale", "/dev/null"), "2")
def harm_scale(seed): n = scale(f"bent {seed}", screen(recovery_scale=one_), HARM_APPLE=seed); return seed, n if n not in ("1", "2") else "", ""
check_all("damaged ones: no bad access", all_of(harm_scale, range(1, 121))); end()
