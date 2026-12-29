#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""img4.py <new folder> [what to spoil]: files in the form of Apple's IMG4, as its installer leaves them for the installed macOS: an approval, the fingerprints of the system volumes that it names, two lists of programs, and a local policy. All are made up here, but belong together as real ones do. Nobody has signed them, and planckBoot does not look at signatures.
To spoil: ticket, ticket-end, root, root-form, root-size, base, list, list-form, list-double, list-version, list-long. For boot.py and settings.py, which use the parts below."""
import hashlib, os, struct, sys, uuid
GROUP, ID = "11111111-2222-4333-8444-555555555555", 0x1122334455667788
h384 = lambda b: hashlib.sha384(b).digest()
def der(tag, *parts):
    b = b"".join(parts); n = len(b); w = (n.bit_length() + 7) // 8; return bytes([tag]) + (bytes([n]) if n < 128 else bytes([0x80 | w]) + n.to_bytes(w, "big")) + b
ia5, octets, truth = (lambda s: der(0x16, s.encode())), (lambda b: der(4, b)), (lambda x: der(1, b"\xff" if x else b"\0"))
def number(n): return der(2, n.to_bytes(n.bit_length() // 8 + 1, "big"))
# A manifest: sets of properties, each a name and a value. In a real one the tags around them are longer; nothing in planckBoot looks at them
def prop(tag, value): return der(0xE1, der(0x30, ia5(tag), value))
def entry(tag, *props): return der(0xE1, der(0x30, ia5(tag), der(0x31, *props)))
def manifest(*body, chain=None): return der(0x30, ia5("IM4M"), number(0), der(0x31, entry("MANB", *body)), octets(bytes(512)), chain or der(0x30, octets(bytes(1500))))
# The certificates behind a local policy name the same properties once more, as limits: another form, which must not be taken for the value
LIMITS = der(0x30, *(der(0x30, ia5(x), b"\xa0\x02\x05\0") for x in ("DGST", "ECID", "CHIP", "BORD", "SDOM", "CPRO", "CSEC", "lpnh", "nsih", "rpnh", "vuid", "smb0", "smb1") * 2))
def im4p(kind, b): return der(0x30, ia5("IM4P"), ia5(kind), ia5("0"), octets(b))
def img4(payload, m): return der(0x30, ia5("IMG4"), payload, der(0xA0, m))
def machine(n, *more): return entry("MANP", prop("BORD", number(0x20)), prop("CHIP", number(0xFE00)), prop("ECID", number(n)), *more)
def blob(x): return struct.pack("<4I", 2, 0, 1, 32) + (hashlib.sha256(x).digest() + bytes(32)) + (hashlib.sha256(x + b"8").digest() + bytes(32)) + bytes(64)      # the fingerprint of a volume, 208 bytes
def programs(name, n, spoil=""):
    """A list of n programs: version 2, a uuid, the number, then 24 bytes each, in rising order"""
    e = sorted(hashlib.sha256(f"{name} {i}".encode()).digest()[:20] for i in range(n))
    if spoil == "list-form": e[-2:] = [e[-1], e[-2]]
    if spoil == "list-double": e[5] = e[4]
    return struct.pack("<I", 1 if spoil == "list-version" else 2) + hashlib.md5(name.encode()).digest() + struct.pack("<I", n + (spoil == "list-long")) + b"".join(x + bytes([2, 0, 0, 0]) for x in e)

NUMBERS = b"".join(hashlib.md5(b"number %d" % i).digest() for i in range(7))      # seven of 16 bytes; each names a policy
LISTS = {"trst": programs("trst", 157), "bstc": programs("bstc", 58)}; SYSTEM, BASE = im4p("isys", blob(b"system")), im4p("csys", blob(b"base"))
def approval(lists=LISTS, id=ID): return manifest(machine(id), entry("csys", prop("DGST", octets(h384(BASE)))), entry("isys", prop("DGST", octets(h384(SYSTEM)))), *(entry(k, prop("DGST", octets(h384(im4p(k, v))))) for k, v in lists.items()), entry("krnl", prop("DGST", octets(h384(b"kernel")))))
PAYLOAD = der(0x30, ia5("IM4P"), ia5("lpol"), ia5("1.0"), octets(b"\0"))           # the same in every local policy
VALUES = {"nsih": octets(h384(approval())), "lpnh": octets(h384(NUMBERS[16:32])), "rpnh": octets(h384(NUMBERS[:16])), "spih": octets(h384(b"cryptex")), "stng": number(3), "vuid": octets(uuid.UUID(GROUP).bytes), "hrlp": truth(True)}
def policy(values=VALUES, more=()): return img4(PAYLOAD, manifest(machine(ID, *(prop(k, v) for k, v in [*values.items(), *more])), entry("lpol", prop("DGST", octets(h384(PAYLOAD)))), chain=LIMITS))

TICKET, FIRMWARE = "System/Library/Caches/apticket.der", "usr/standalone/firmware"
def files(spoil=""):
    """{path: contents}"""
    lists = {**LISTS, "bstc": programs("bstc", 58, spoil)}; ticket = approval(lists); system = im4p("isys", {"root": blob(b"another"), "root-form": struct.pack("<I", 3) + blob(b"system")[4:], "root-size": blob(b"system")[:-1]}.get(spoil, blob(b"system")))
    at = ticket.index(h384(SYSTEM)) + 47 * (spoil == "ticket-end"); inside = {**lists, "trst": programs("other", 157)} if spoil == "list" else lists
    return {TICKET: ticket[:at] + bytes([ticket[at] ^ 1]) + ticket[at + 1:] if spoil.startswith("ticket") else ticket, f"{FIRMWARE}/root_hash.img4": img4(system, ticket), f"{FIRMWARE}/base_system_root_hash.img4": img4(SYSTEM if spoil == "base" else BASE, ticket),
        f"{FIRMWARE}/FUD/StaticTrustCache.img4": img4(im4p("trst", inside["trst"]), ticket), f"{FIRMWARE}/FUD/BaseSystemTrustCache.img4": img4(im4p("bstc", inside["bstc"]), ticket)}
def write(folder, spoil=""):
    for path, b in {**files(spoil), "policy.img4": policy()}.items():
        os.makedirs(os.path.dirname(f"{folder}/{path}"), exist_ok=True); open(f"{folder}/{path}", "wb").write(b)
if __name__ == "__main__":
    if len(sys.argv) not in (2, 3): sys.exit(__doc__)
    os.mkdir(sys.argv[1]); write(*sys.argv[1:])
