/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * im4p.h: where the contents of one of Apple's IM4P files lie: SEQUENCE { "IM4P", type, version, OCTET STRING contents, ... }, in DER;
 * or of an IMG4 file, SEQUENCE { "IMG4", that, ... } */
#ifndef IM4P_H
#define IM4P_H
#include "disk.h"
static inline int im4p_item(const u8 *b, u64 have, u64 *at, u32 tag, u64 *size)
{
    if (*at + 2 > have || b[*at] != tag) return 0;
    u32 l = b[*at + 1]; *at += 2; *size = l;
    if (l & 0x80) { l &= 0x7f; if (!l || l > 4 || *at + l > have) return 0; for (*size = 0; l--;) *size = *size << 8 | b[(*at)++]; }
    return 1;
}
/* `b`: the file's first `have` bytes; `file`: its size. 1: contents of `size` bytes from the byte `at` */
static inline int im4p(const u8 *b, u64 have, u64 file, const char *type, u64 *at, u64 *size)
{
    u64 n; *at = 0;
    if (!im4p_item(b, have, at, 0x30, &n) || n > file - *at) return 0;
    u64 inner = *at, name;                                                      /* an IMG4 around it? */
    if (im4p_item(b, have, &inner, 0x16, &name) && name == 4 && inner + 4 <= have && b[inner] == 'I' && b[inner + 1] == 'M' && b[inner + 2] == 'G' && b[inner + 3] == '4') {
        *at = inner + 4; if (!im4p_item(b, have, at, 0x30, &n) || n > file - *at) return 0;
    }
    for (int i = 0; i < 3; i++) {
        if (!im4p_item(b, have, at, 0x16, &n) || n > have - *at) return 0;
        const char *want = i == 0 ? "IM4P" : type;
        if (i < 2) { if (n != 4) return 0; for (int k = 0; k < 4; k++) if (b[*at + k] != (u8)want[k]) return 0; }
        *at += n;
    }
    return im4p_item(b, have, at, 0x04, size) && *at <= file && *size <= file - *at;
}
#endif
