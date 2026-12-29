# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""An NVRAM bank as XNU's IONVRAMCHRPHandler reads it (version 2): an Apple header, then the CHRP partitions 2system and
2common, each with `name=value` strings. bank(common, system, size, generation) -> bytes; variables(bank) -> its contents."""
import struct
import zlib


def header(name, size):
    name = name.encode().ljust(12, b"\0")
    total = 0x5A + sum(struct.pack("<H", size // 16)) + sum(name)
    total = (total - 1) % 255 + 1               # all carries added in again
    return struct.pack("<BBH", 0x5A, total, size // 16) + name


def escape(value):
    """NUL and 0xFF cannot stand in a value: runs of them become 0xFF, then the count with 0x80 set for 0xFF."""
    out, i = b"", 0
    while i < len(value):
        if value[i] in (0, 0xFF):
            run = 1
            while run < 0x7F and i + run < len(value) and value[i + run] == value[i]:
                run += 1
            out += bytes((0xFF, (value[i] & 0x80) | run))
            i += run
        else:
            out += value[i:i + 1]
            i += 1
    return out


def partition(name, variables, size):
    body = b"".join(key.encode() + b"=" + escape(value) + b"\0" for key, value in variables.items())
    if len(body) + 1 > size - 16:
        raise ValueError(f"{name}: {len(body)} bytes of variables in a partition of {size}")
    return header(name, size) + body.ljust(size - 16, b"\0")


def bank(common, system=None, size=0x10000, generation=1):
    system_size = size // 4
    rest = partition("2system", system or {}, system_size) + partition("2common", common, size - 32 - system_size)
    tail = struct.pack("<I8x", generation) + rest
    return header("2nvram", 32) + struct.pack("<I", zlib.adler32(tail)) + tail


def intact(data):
    """The generation of a bank whose header and contents are whole, else None."""
    if len(data) < 32 or data[0] != 0x5A or data[4:11] != b"2nvram\0":
        return None
    total = data[0] + sum(data[2:16])
    total = (total - 1) % 255 + 1
    stored, generation = struct.unpack_from("<2I", data, 16)
    return generation if total == data[1] and zlib.adler32(data[20:]) == stored else None


def newest(banks):
    """(index, bytes) of the newest intact bank; (None, None) when there is none."""
    good = [(generation, i) for i, data in enumerate(banks) if (generation := intact(data)) is not None]
    return (max(good)[1], banks[max(good)[1]]) if good else (None, None)


def variables(data):
    """{partition: {name: value}} of a bank."""
    out, at = {}, 32
    while at + 16 <= len(data):
        size = struct.unpack_from("<H", data, at + 2)[0] * 16
        if size < 16 or at + size > len(data):
            break
        name, found = data[at + 4:at + 16].rstrip(b"\0").decode(), {}
        for item in data[at + 16:at + size].split(b"\0"):
            if not item:
                break
            key, _, value = item.partition(b"=")
            plain, i = b"", 0
            while i < len(value):
                if value[i] == 0xFF and i + 1 < len(value):
                    plain += (b"\xff" if value[i + 1] & 0x80 else b"\0") * (value[i + 1] & 0x7F)
                    i += 2
                else:
                    plain += value[i:i + 1]
                    i += 1
            found[key.decode()] = plain
        out[name], at = found, at + size
    return out
