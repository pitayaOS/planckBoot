#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""fdt.py <file> [name=value]... [without=<node or property>]...: a made-up flattened device tree with what planckBoot asks a Raspberry Pi 5's firmware for: serial number, network address, memory, a screen, the controller of the pins, random numbers, the bootloader's own settings. No number in it is a real board's.
  end=<end of the memory>, hole=<a hole of 256 MiB that begins there>, count=<starts since the power came on>, version=, signed=, stepping=c0|d0, seed=<a word>, serial=, address=, wifi=, bluetooth= (the radio chip's addresses), wifi-path=, bluetooth-path= (where their aliases lead), config-at=, config-size=, config-status=, config-path=, config-cells= (the bootloader's settings), format=, width=, height=, stride=, at=<of the screen>, cells=2 (its place in 64 bits)
  tryboot=<1: a start from tryboot.txt; without it the firmware does not say>, link=<generation of PCI Express>, link-node=<the name of its node>
  long=<property, four bytes too long>, twice=<node>
  without=all: as such a tree is shipped, before a firmware fills it in"""
import hashlib, struct, sys
given = [w.split("=", 1) for w in sys.argv[2:]]; more = {k: v for k, v in given if k != "without"}; without = {v for k, v in given if k == "without"}; FILLED = {"serial-number", "local-mac-address", "local-bd-address", "framebuffer", "count", "rng-seed", "kaslr-seed"}
if "all" in without: without |= FILLED
number = lambda k, usual: int(more.get(k, str(usual)), 0); names = b""
def prop(n, *v):
    global names
    if n in without: return b""
    at = (b"\0" + names).find(b"\0" + n.encode() + b"\0"); v = b"".join(v) + bytes(4 * (n == more.get("long")))
    if at < 0: at = len(names); names += n.encode() + b"\0"
    return struct.pack(">3I", 3, len(v), at) + v + bytes(-len(v) % 4)
def node(n, *inner): return b"" if n.split("@")[0] in without else (struct.pack(">I", 1) + n.encode() + bytes(4 - len(n) % 4) + b"".join(inner) + struct.pack(">I", 2)) * (1 + (n == more.get("twice")))
u32, u64, text = (lambda *v: struct.pack(f">{len(v)}I", *v)), (lambda *v: struct.pack(f">{len(v)}Q", *v)), (lambda s: s.encode() + b"\0")
LOW, GB = 0x3F400000, 1 << 30; end, hole = number("end", 4 * GB), number("hole", 0); first = hole or end; pieces = [(0, LOW), (GB, min(first, 4 * GB) - GB)] + [(4 * GB, first - 4 * GB)] * (first > 4 * GB) + [(hole + (GB >> 2), end - hole - (GB >> 2))] * bool(hole)
at, width, height = number("at", 0xE9000000), number("width", 1280), number("height", 720); stride = number("stride", 4 * width); seed = hashlib.sha512(more.get("seed", "seed").encode()).digest(); place = u64(at, stride * height) if more.get("cells") == "2" else u32(at, stride * height)
nodes = node("", prop("#address-cells", u32(2)), prop("#size-cells", u32(2)), prop("compatible", text("raspberrypi,5-model-b")), prop("serial-number", text(more.get("serial", "0123456789abcdef"))),
    node("aliases", prop("uart10", text("/soc@107c000000/serial@7d001000")), prop("blconfig", text(more.get("config-path", "/reserved-memory/nvram@0"))), prop("wifi0", text(more.get("wifi-path", "/axi/mmc@1100000/wifi@1"))), prop("bluetooth", text(more.get("bluetooth-path", "/soc@107c000000/serial@7d50c000/bluetooth")))),
    node("wifi@1", prop("local-mac-address", bytes(range(0x50, 0x56)))), node("mmc@1100000", node("wifi@1", prop("local-mac-address", bytes(range(0x60, 0x66))))),        # of the same names, but not where the aliases lead
    node("pcie@1000110000", prop("max-link-speed", u32(3))),                      # of the same name, but not on that path
    node("axi", node("pcie@1000100000", prop("max-link-speed", u32(1))), node(more.get("link-node", "pcie@1000110000"), prop("status", text("okay")), prop("max-link-speed", u32(number("link", 2)))), node("pcie@1000120000", prop("max-link-speed", u32(1))), node("mmc@1000000", node("wifi@1", prop("local-mac-address", bytes(range(0x70, 0x76))))), node("mmc@1100000", prop("status", text("okay")), node("wifi@1", prop("compatible", text("made,up")), prop("local-mac-address", bytes.fromhex(more.get("wifi", "020304050608")))))),
    node("reserved-memory", prop("#address-cells", u32(number("config-cells", 2))), prop("#size-cells", u32(2)), node("atf@0", prop("reg", u64(0, 0x80000))), node("nvram@1", prop("reg", u64(0x3FD00000, 9)), prop("status", text("okay"))),
        node("nvram@0", prop("compatible", text("raspberrypi,bootloader-config")), prop("reg", u64(number("config-at", 0x3FD237C0), number("config-size", 69))), prop("status", text(more.get("config-status", "okay"))))),
    node("memory@0", prop("device_type", text("memory")), prop("reg", *(u64(*p) for p in pieces))),
    node("chosen", prop("rng-seed", seed), prop("kaslr-seed", seed[:8]),
        node("framebuffer@e9000000", prop("status", text("okay")), prop("compatible", text("simple-framebuffer")), prop("format", text(more.get("format", "a8r8g8b8"))), prop("stride", u32(stride)), prop("height", u32(height)), prop("width", u32(width)), prop("reg", place)),
        node("bootloader", prop("boot-mode", u32(number("boot-mode", 6))), prop("partition", u32(2)), prop("tryboot", u32(number("tryboot", 0))) if "tryboot" in more else b"", prop("build-timestamp", u32(1700000000)), prop("update-timestamp", u32(1700000001)), prop("version", text(more.get("version", "made up"))), prop("signed", u32(number("signed", 0))) if "signed" in more else b"", prop("count", u32(number("count", 1))), node("usb", prop("serial", text("nobody's"))))),
    node("soc@107c000000", node("serial@7d001000"), node("serial@7d50c000", node("bluetooth", prop("local-bd-address", bytes.fromhex(more.get("bluetooth", "090504030201"))))), node("pinctrl@7d504100", prop("compatible", text(f"brcm,bcm2712{more.get('stepping', 'd0')}-pinctrl")))),
    node("rp1", node("ethernet@100000", prop("compatible", text("made,up")), prop("local-mac-address", bytes.fromhex(more.get("address", "020304050607")))))) + u32(9)
at = 40 + 16; open(sys.argv[1], "wb").write(struct.pack(">10I", 0xD00DFEED, at + len(nodes) + len(names), at, at + len(nodes), 40, 17, 16, 0, len(names), len(nodes)) + bytes(16) + nodes + names)
