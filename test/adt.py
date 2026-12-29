#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""adt.py -q -I dts -O adt -o <file to write> <tree.dts>: a small stand-in for adtc (github.com/pitayaOS/adtc), for the tests only: it takes just the text that tree() below writes. read() takes Apple's binary form of a device tree apart, not with pack.py's own code."""
import re, struct, sys
WORD = re.compile(r'\s*(?://[^\n]*|/dts-v1/;|"(?P<text>[^"\\]*)"|<(?P<cells>[^>]*)>|\[(?P<bytes>[^\]]*)\]|/(?P<fill>\d+)|(?P<name>[A-Za-z0-9_.,#@+:-]+)|(?P<sign>[{}=;,]))')
def binary(text):
    words, at = [], 0
    while text[at:].strip():
        m = WORD.match(text, at)
        if not m: sys.exit(f"not understood: {text[at:at + 60]!r}")
        at = m.end()
        if m.lastgroup: words.append((m.lastgroup, m[m.lastgroup]))
    def node(i):
        properties, children = [], []
        while words[i] != ("sign", "}"):
            name = words[i][1]; i += 1
            if words[i] == ("sign", "{"): b, i = node(i + 1); children.append(b); continue
            v = b""; i += words[i] == ("sign", "=")
            while words[i] != ("sign", ";"):
                kind, w = words[i]; i += 1
                if kind == "text": v += w.encode() + b"\0"
                elif kind == "cells": v += b"".join(struct.pack("<I", int(x, 0)) for x in w.split())
                elif kind == "bytes": v += bytes.fromhex(w)
                elif kind == "fill": v = v.ljust(int(w), b"\0")
            i += 1; properties.append(name.encode().ljust(32, b"\0") + struct.pack("<I", len(v)) + v + bytes(-len(v) % 4))
        return struct.pack("<2I", len(properties), len(children)) + b"".join(properties + children), i + 2
    return node(2)[0]                                    # behind the root's word and its {
def read(b):
    """{path: {name: value}}, the root's path is ""; the names of nodes come from their property `name`"""
    out = {}
    def node(at, above):
        properties, children = struct.unpack_from("<2I", b, at); at += 8; own = {}
        for _ in range(properties):
            name = b[at:at + 32].split(b"\0")[0].decode(); n = struct.unpack_from("<I", b, at + 32)[0] & 0x7FFFFFFF; assert name not in own, name; own[name] = b[at + 36:at + 36 + n]; at += 36 + (n + 3 & ~3); assert at <= len(b), "goes on past its end"
        path = above + own["name"].rstrip(b"\0").decode() if above is not None else ""; assert path not in out, path; out[path] = own
        for _ in range(children): at = node(at, path + "/" if path else "")
        return at
    end = node(0, None); return out, end
if __name__ == "__main__":
    if sys.argv[1:6] != ["-q", "-I", "dts", "-O", "adt"] or sys.argv[6] != "-o" or len(sys.argv) != 9: sys.exit(__doc__)
    open(sys.argv[7], "wb").write(binary(open(sys.argv[8]).read()))
