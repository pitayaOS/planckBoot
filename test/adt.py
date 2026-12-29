#!/usr/bin/env python3
# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""adt.py -q -I dts -O adt -i <folder> -o <file to write> <tree.dts>: a small stand-in for adtc (github.com/pitayaOS/adtc), for the tests only: it takes what the trees of github.com/pitayaOS/DeviceTrees have in them, with /include/ and placeholder(...). read() takes Apple's binary form of a device tree apart, not with pack.py's own code."""
import os, re, struct, sys
WORD = re.compile(r'\s*(?:/dts-v1/;|/include/\s*"(?P<include>[^"]*)"|"(?P<text>[^"\\]*)"|<(?P<cells>[^>]*)>|\[(?P<bytes>[^\]]*)\]|/(?P<fill>\d+)|placeholder\((?P<placeholder>"[^"\\]*"(?:/\d+)?)\)|(?P<name>[A-Za-z0-9_.,#@+:-]+)|(?P<sign>[{}=;,]))')
MARK = 1 << 31                                           # of a placeholder, in the length of its property
def split(text, beside, folder):
    """The words of a text; for /include/ those of the file, which lies in the including one's folder or in that of -i"""
    text = re.sub(r'("[^"]*")|//[^\n]*|/\*.*?\*/', lambda m: m[1] or " ", text, flags=re.S).rstrip(); words, at = [], 0
    while at < len(text):
        m = WORD.match(text, at)
        if not m: sys.exit(f"not understood: {text[at:at + 60]!r}")
        at = m.end()
        if m.lastgroup == "include":
            path = next((p for p in (os.path.join(d, m["include"]) for d in (beside, folder)) if os.path.isfile(p)), None)
            if not path: sys.exit(f"no file {m['include']}")
            words += split(open(path).read(), os.path.dirname(path), folder)
        elif m.lastgroup: words.append((m.lastgroup, m[m.lastgroup]))
    return words
def binary(text, beside=".", folder="."):
    words = split(text, beside, folder)
    def node(i):
        properties, children = [], []
        while words[i] != ("sign", "}"):
            name = words[i][1]; i += 1
            if words[i] == ("sign", "{"): b, i = node(i + 1); children.append(b); continue
            v = b""; mark = 0; i += words[i] == ("sign", "=")
            while words[i] != ("sign", ";"):
                kind, w = words[i]; i += 1
                if kind == "text": v += w.encode() + b"\0"
                elif kind == "cells": v += b"".join(struct.pack("<I", int(x, 0)) for x in w.split())
                elif kind == "bytes": v += bytes.fromhex(w)
                elif kind == "fill": v = v.ljust(int(w), b"\0")
                elif kind == "placeholder": _, said, size = w.split('"'); v = said.encode() + b"\0"; v = v.ljust(int(size[1:] or 0), b"\0"); mark = MARK
            i += 1; properties.append(name.encode().ljust(32, b"\0") + struct.pack("<I", len(v) | mark) + v + bytes(-len(v) % 4))
        return struct.pack("<2I", len(properties), len(children)) + b"".join(properties + children), i + 2
    return node(2)[0]                                    # behind the root's word and its {
def read(b, left=None):
    """{path: {name: value}}, the root's path is ""; the names of nodes come from their property `name`. left: a list that gets (name, text) of each placeholder"""
    out = {}
    def node(at, above):
        properties, children = struct.unpack_from("<2I", b, at); at += 8; own = {}
        for _ in range(properties):
            name = b[at:at + 32].split(b"\0")[0].decode(); n, = struct.unpack_from("<I", b, at + 32); mark, n = n & MARK, n & ~MARK; assert name not in own, name; own[name] = b[at + 36:at + 36 + n]; at += 36 + (n + 3 & ~3); assert at <= len(b), "goes on past its end"
            if mark and left is not None: left.append((name, own[name]))
        path = above + own["name"].rstrip(b"\0").decode() if above is not None else ""; assert path not in out, path; out[path] = own
        for _ in range(children): at = node(at, path + "/" if path else "")
        return at
    end = node(0, None); return out, end
if __name__ == "__main__":
    if sys.argv[1:7] != ["-q", "-I", "dts", "-O", "adt", "-i"] or sys.argv[8:9] != ["-o"] or len(sys.argv) != 11: sys.exit(__doc__)
    if not os.path.isfile(sys.argv[10]): sys.exit(f"no file {sys.argv[10]}")
    b = binary(open(sys.argv[10]).read(), os.path.dirname(sys.argv[10]), sys.argv[7]); open(sys.argv[9], "wb").write(b)
