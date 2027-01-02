#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""boot.py: what the installed macOS is told at its start (boot.c), from made-up files in the form of Apple's (img4.py) and made-up settings (chip.py); then spoilt files, each of which has to be refused, and damaged ones."""
import hashlib, os, struct, sys
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__))); import chip, img4, nvram
from common import T, all_of, build, check, check_all, end, run
from img4 import h384, number, octets, truth
program = build("boot-test", "boot-test.c", "../boot.c", "../settings.c")
def test(*words, **env): return run(program, *words, **env)
def write(name, b): open(f"{T}/{name}", "wb").write(b); return f"{T}/{name}"

# ---- the files as they should be ----
img4.write(T + "/files"); said = test("files", T + "/files").split("\n"); ticket = img4.approval(); names = lambda x: "snapshot com.apple.os.update-" + hashlib.sha256(x).hexdigest().upper()
want = [f"approval {h384(ticket).hex()}", f"system {img4.blob(b'system').hex()}", names(b"system"), f"manifest {h384(ticket).hex()}", f"base {img4.blob(b'base').hex()}", names(b"base"), f"manifest {h384(ticket).hex()}", *(f"{k} 0 {n} module {h384(img4.LISTS[k]).hex()}" for k, n in (("trst", 157), ("bstc", 58)))]
for what, have, line in zip(("the approval's fingerprint", "the system volume's fingerprint", "the snapshot that macOS starts from", "the approval inside of that file", "the small system's fingerprint", "its snapshot", "the approval inside of that file, too", "the programs of macOS", "the programs of the small system"), said + [""] * 9, want): check(what, have, line)
check("nothing more is said", len(said), len(want))

# ---- each spoilt in one way ----
for spoil, want in (("ticket", "system refused -2"), ("ticket-end", "system refused -2"), ("root", "system refused -2"), ("root-form", "system refused -1"), ("root-size", "system refused -1"), ("base", "base refused -1"), ("list", "trst refused -2 0"), ("list-form", "bstc refused 0 0"), ("list-double", "bstc refused 0 0"), ("list-version", "bstc refused 0 0"), ("list-long", "bstc refused 0 0")):
    img4.write(f"{T}/{spoil}", spoil); check(f"spoilt: {spoil}", [l for l in test("files", f"{T}/{spoil}").split("\n") if "refused" in l], [want])
long = lambda n: img4.programs("long", n); rows = [("one program", long(1), 1), ("as many as fit into 1 MiB", long(43689), 43689), ("one more", long(43690), 0), ("none", long(0), 0), ("a byte too many", long(5) + b"\0", 0), ("a byte too few", long(5)[:-1], 0), ("nothing", b"", 0)]
U1, U2 = "01234567-89AB-CDEF-0123-456789ABCDEF", "FEDCBA98-7654-3210-FEDC-BA9876543210"; X = "EF57347C-0000-11AA-AA11-00306543ECAC:11111111-2222-3333-4444-555555555555:"
check_all("another macOS than the usual one was chosen", [(what, test("other", usual, once), want) for what, usual, once, want in (("another", X + U1, X + U2, "1 " + U2.replace("-", "").lower()), ("the usual one", X + U1, X + U1, "0"), ("the same in small letters", X + U1, X + U1.lower(), "0"), ("the same in another container", X + U1, X.replace("1111", "9999", 1) + U1, "0"),
    ("nothing chosen", X + U1, "", "0"), ("no usual one", "", X + U2, "0"), ("neither", "", "", "0"), ("half a name", X + U1, X + U2[:-1], "0"), ("the usual one is none", X, X + U2, "0"), ("only the last letter is another", X + U1, X + U1[:-1] + "E", "1 " + U1.replace("-", "").lower()[:-1] + "e"), ("the first one", X + U1, X + "1" + U1[1:], "1 1" + U1.replace("-", "").lower()[1:]))])
sip = [("done, with a list of ours", "1f7f", 5, 1, "1", "1f7d"), ("another number of five digits", "1f7f", 5, 99999, "99999", "1f7d"), ("closed already", "1f7d", 5, 1, "1", "1f7d"), ("no list of ours", "1f7f", 0, 1, "1", "1f7f"),
        ("an image without a setup", "1f7f", 5, 0, "0", "1f7f"), ("a new job", "1f7f", 5, 2, "1", "1f7f"), ("an older job", "1f7f", 5, 1, "2", "1f7f"), ("nothing written", "1f7f", 5, 1, "", "1f7f"),
        *((f"written as {w!r}", "1f7f", 5, 1, w, "1f7f") for w in ("01", " 1", "1 ", "1x", "x1", "-1", "11", "100001", "4294967297"))]
check_all("protected folders are closed only once the image's own setup is done", [(what, test("protection", *map(str, row)), then) for what, *row, then in sip])
A = "40E54394-A22A-48A9-8861-08BCCE97729A"; check("each macOS has a setting of its own for it", [test("named", w, A) for w in ("pitaya-setup-", "pitaya-text-")], ["pitaya-setup-40E54394 ##", "pitaya-text-40E54394 ##"])

check_all("lists of other lengths", [(what, test("module", write("module", b)), str(n)) for what, b, n in rows])

# ---- the local policy ----
def policy(b): return dict(l.split(" ", 1) if " " in l else (l, "") for l in test("policy", write("policy", b)).split("\n"))
plain = {"ECID": struct.pack("<Q", img4.ID).hex(), "CHIP": struct.pack("<I", 0xFE00).hex(), "BORD": struct.pack("<I", 0x20).hex(), "DGST": h384(img4.PAYLOAD).hex(), "vuid": img4.GROUP.replace("-", "").lower(), "nsih": h384(ticket).hex(), "spih": h384(b"cryptex").hex(), "lpnh": h384(img4.NUMBERS[16:32]).hex(), "rpnh": h384(img4.NUMBERS[:16]).hex(), "stng": struct.pack("<Q", 3).hex(), "smb0": "-", "hrlp": "01", "whole": "-1"}
check("a local policy, its certificates' limits left aside", policy(img4.policy()), plain); V = img4.VALUES
rows = [("without spih", {k: v for k, v in V.items() if k != "spih"}, (), {"spih": "-"}), ("the same value twice", V, [("spih", V["spih"])], {}), ("two that differ", V, [("spih", octets(h384(b"x")))], {"spih": "refused"}), ("too short by a byte", {**V, "nsih": octets(bytes(47))}, (), {"nsih": "refused"}), ("too long by a byte", {**V, "nsih": octets(bytes(49))}, (), {"nsih": "refused"}),
    ("a number in place of a fingerprint", {**V, "nsih": number(5)}, (), {"nsih": "refused"}), ("the highest number", {**V, "stng": number(2 ** 64 - 1)}, (), {"stng": "ff" * 8}), ("one more", {**V, "stng": number(2 ** 64)}, (), {"stng": "refused"}), ("a number below 0", {**V, "stng": img4.der(2, b"\xff")}, (), {"stng": "refused"}), ("a number of no bytes", {**V, "stng": img4.der(2)}, (), {"stng": "refused"}),
    ("32 bits", {**V, "smb0": number(0xFFFFFFFF)}, (), {"smb0": "ffffffff"}), ("33 bits", {**V, "smb0": number(1 << 32)}, (), {"smb0": "refused"}), ("no", {**V, "hrlp": truth(False)}, (), {"hrlp": "00"}), ("a yes of two bytes", {**V, "hrlp": img4.der(1, b"\1\1")}, (), {"hrlp": "refused"}), ("a text", {**V, "smb0": img4.ia5("abcd")}, (), {"smb0": "refused"})]
check_all("other values in it", [(what, policy(img4.policy(values, more)), {**plain, **new}) for what, values, more, new in rows]); b = img4.policy()
rows = [("cut off", b[:-1]), ("only the policy, no manifest", img4.PAYLOAD), ("the bare manifest", ticket), ("nothing", b""), ("another word at its head", b.replace(b"IMG4", b"IMG3")), ("another kind of manifest", b.replace(b"IM4M", b"IM4X"))]; check_all("no policy at all", [(what, policy(x), {"refused": ""}) for what, x in rows])
no_machine = img4.img4(img4.PAYLOAD, img4.manifest(img4.entry("lpol", img4.prop("DGST", octets(h384(img4.PAYLOAD)))))); check("a policy that names no machine", policy(no_machine), {**{k: "refused" for k in plain}, "whole": "0"})

inside = img4.prop("ECID", number(img4.ID)) + img4.prop("spih", V["spih"]); cut = img4.der(0xE1, img4.der(0x30, img4.ia5("MANP"), img4.der(0x31, inside[:-5]))); have = policy(img4.img4(img4.PAYLOAD, img4.manifest(cut, img4.entry("lpol")))); check("a value that is longer than the set around it", (have["ECID"], have["spih"]), (plain["ECID"], "refused"))

# ---- the approval that hangs on the installer's RAM disk: update() in fetch.c takes that one, and a file beside it only if there is none ----
disk = img4.im4p("rdsk", b"a RAM disk" * 999); hangs = f"hangs {h384(ticket).hex()}"; more = img4.der(0xA1, img4.der(0x30, img4.ia5("IM4R")))
rows = [("there is one", img4.img4(disk, ticket), hangs), ("and something behind it", img4.der(0x30, img4.ia5("IMG4"), disk, img4.der(0xA0, ticket), more), hangs), ("a bare file has none", disk, "none"),
    ("an IMG4 without one", img4.der(0x30, img4.ia5("IMG4"), disk), "refused"), ("something else in its place", img4.der(0x30, img4.ia5("IMG4"), disk, more), "refused"), ("cut off by a byte", img4.img4(disk, ticket)[:-1], "refused"), ("cut off in the RAM disk", img4.img4(disk, ticket)[:5000], "refused"),
    ("a bare file, cut off", disk[:-1], "refused"), ("the approval alone", ticket, "refused"), ("nothing of that kind", b"0" * 64, "refused"), ("nothing", b"", "refused"), ("a byte", b"0", "refused")]
check_all("the approval that hangs on a file", [(what, test("approval", write("stitched", b)), want) for what, b, want in rows]); write("stitched", img4.img4(disk, ticket)); bare = write("bare", disk)
def harm(seed): return seed, [x for x in (test("approval", T + "/stitched", HARM=seed), test("approval", bare, HARM=seed)) if "CRASH" in x], []
check_all("the same, damaged: no bad access", all_of(harm, range(1, 301)))

# ---- a login in text in place of the desktop ----
W, rest = "pitaya-text-40E54394", {"a": b"pitaya-text-40E54394=2", "pitaya-text-40E5439": b"2", "pitaya-text-40E54395": b"2", "pitaya-text": b"1", "z": b"9"}
def text(value, can=1, where="common"):
    """Its answer, and what the setting is afterwards; all others have to be as they were"""
    parts = {"common": dict(rest), "system": {"y": b"8"}}; parts[where].update({W: value} if value is not None else {}); have = test("text", write("text", nvram.bank(parts["common"], parts["system"], generation=7)), A, str(can), T + "/after")
    left = nvram.variables(open(T + "/after", "rb").read()); now = {**left["2system"], **left["2common"]}; mine = now.pop(W, None); return have, mine, now == {**rest, "y": b"8"}
asks = [("nobody asks", None, 1, "0"), ("1", b"1", 1, "1"), *((f"nothing that counts: {v!r}", v, 1, "-1") for v in (b"", b"0", b"2", b"11", b"1 ", b"x", b"1" * 300, b"1\0", b"1\xff")), ("1, and this start cannot give it", b"1", 0, "-1"), ("cannot, and nobody asks", None, 0, "0")]
WORDS = " hid-legacy-shim=1 -v vcmirror=1"; check_all("its arguments: whole or not at all", [(n, test("words", str(n)), f"1 1 1{WORDS}|{n + 32}" if fits else f"0 1 0|{n}") for n, fits in ((0, 1), (8, 1), (990, 1), (991, 1), (992, 0), (1000, 0), (1023, 0))])
check_all("a login in text: who gets it, and the setting is gone afterwards", [((what, where), text(v, can, where), (want, None, True)) for what, v, can, want in asks for where in ("common", "system")])

# ---- which macOS, and which policy, by the settings ----
G = "ABCDEF01-2345-6789-ABCD-EF0123456789"; good = f"{G} bytes {G.replace('-', '').lower()}"
rows = [(f"a:b:{G}", good), (f"a:b:{G.lower()}", good), (f"::{G}", good), (f"a:{G}", "refused"), (f"a:b:c:{G}", "refused"), (G, "refused"), (f"a:b:{G}0", "refused"), (f"a:b:{G[:-1]}", "refused"), (f"a:b:{G[:-1]}G", "refused"), (f"a:b:{G.replace('-', '0')}", "refused"), (f"a:b:-{G[1:]}", "refused"), ("a:b:", "refused"), ("", "refused")]
check_all("the volume group in boot-volume", [(t, test("group", t), want) for t, want in rows])
for name, slot, dropped in (("macos", 1, 0), ("installation-done", 3, 1), ("macos-with-only-the-other-volume", 1, 0), ("erased", 1, 0)):
    c = chip.make(name); out = T + "/bank"; have = test("settings", write("chip", c.data), out).split("\n"); parts = nvram.variables(c.bank())
    check(f"settings, {name.replace('-', ' ')}", have, [f"group {chip.GROUP}", f"numbers 112 24 slot {slot}", f"policy {h384(chip.NUMBERS[16 * slot:16 * slot + 16]).hex().upper()}", f"dropped {dropped}"])
    left = open(out, "rb").read(); check("and what the kernel gets of them", left == nvram.bank({k: v for k, v in parts["2common"].items() if k != "one-time-boot-command"}, parts["2system"], generation=c.generation))

# ---- damaged files ----
# ---- the version of a macOS, in its approval ----
def love(name, *props, room=32): return test("love", write(name, img4.manifest(img4.machine(img4.ID, *props), img4.entry("isys", img4.prop("DGST", octets(h384(b"x"))), img4.prop("love", octets(b"9.9.9.0.0,0"))))), room)
V = b"26.3.91.0.0,0"; rows = [("as in Apple's", [octets(V)], f"13 {V.decode()}"), ("as another kind of text", [img4.ia5(V.decode())], f"13 {V.decode()}"), ("twice, the same", [octets(V)] * 2, f"13 {V.decode()}"), ("two that differ", [octets(V), octets(b"26.3.92.0.0,0")], "-1 "), ("the second one shorter", [octets(V), octets(V[:-1])], "-1 "), ("the second one longer", [octets(V[:-1]), octets(V)], "-1 "), ("none", [], "0 "), ("a number", [number(26)], "-1 "), ("empty", [octets(b"")], "-1 "), ("a byte that is no letter", [octets(b"26.3\n")], "-1 ")]
check_all("the version in an approval", [(what, love("love", *(img4.prop("love", v) for v in values)), want) for what, values, want in rows]); check("just enough room for it, and one letter less", (love("love", img4.prop("love", octets(V)), room=14), love("love", img4.prop("love", octets(V)), room=13)), (f"13 {V.decode()}", "-1 "))
check_all("the build of a version", [(v, test("build", v), want) for v, want in (("26.3.91.0.0,0", "26C91"), ("25.7.450.0.0,0", "25G450"), ("25.1.5.0.0,0", "25A5"), ("9.26.99999.0.0,0", "9Z99999"), ("26.3.91.1.0,0", "refused"), ("26.0.91.0.0,0", "refused"), ("26.27.1.0.0,0", "refused"), ("26.3.0.0.0,0", "refused"), ("26.3.91", "refused"), ("26.3.91.0", "refused"), ("", "refused"), ("26C91", "refused"), ("26.3.123456.0.0,0", "refused"), ("126.3.91.0.0,0", "refused"))])
check("where a local policy lies", test("place", chip.GROUP), f"{1 + 36 + 13 + 96 + 5} /{chip.GROUP}/LocalPolicy/{h384(b'0123456789abcdef').hex().upper()}.img4")
def harm(seed):
    out = test("files", T + "/files", HARM=seed); more = test("policy", T + "/files/policy.img4", HARM=seed)
    if "CRASH" in out + more or "differ" in out: return seed, out + more, ""
    return seed, [l for l in out.split("\n") if l.startswith(("system 0", "base 0", "trst 0", "bstc 0")) and l not in said], []      # one that is taken is the right one
check_all("damaged files: no bad access, no other fingerprint or list is taken", all_of(harm, range(1, 501))); end()
