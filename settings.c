/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * settings.c: reads and changes the NVRAM banks in the form that the kernel uses (IONVRAMCHRPHandler.cpp, version 2): whether a bank's header and contents are whole, and its variables. Which bank is in force, stage.c chooses. The board's serial number from the firmware's tree. And SHA-384, for the name of Apple's approval (FIPS 180-4) */
#include "settings.h"

static int head_right(const u8 *b)
{
    static const char name[8] = "2nvram"; u32 sum = b[0];
    for (int i = 0; i < 7; i++) if (b[4 + i] != (u8)name[i]) return 0;
    for (int i = 2; i < 16; i++) sum += b[i];
    sum = (sum - 1) % 255 + 1;                                                  /* all carries added in again; sum is never 0 here */
    return b[0] == 0x5a && sum == b[1];
}
static u32 adler(const u8 *p, u32 n) { u32 a = 1, b = 0; while (n--) { a += *p++; if (a >= 65521) a -= 65521; b += a; if (b >= 65521) b -= 65521; } return b << 16 | a; }

int settings_text(const u8 *bank, const char *name, char *to, u32 room)
{
    int found = -1;                                                             /* both parts, 2system and 2common; the later one counts */
    for (u32 at = 32; at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(bank + at + 2) * 16; if (size < 16 || size > SETTINGS_BANK - at) return -1;
        for (u32 p = at + 16, e = at + size; p < e && bank[p];) {
            u32 k = 0; while (name[k] && p + k < e && bank[p + k] == (u8)name[k]) k++;
            if (!name[k] && p + k < e && bank[p + k] == '=') { u32 n = 0; for (p += k + 1; p < e && bank[p]; p++) { if (bank[p] < 32 || bank[p] > 126 || n + 1 >= room) return -1; to[n++] = bank[p]; } to[n] = 0; found = n; }
            while (p < e && bank[p]) p++;
            p++;
        }
        at += size;
    }
    return found;
}

int settings_bytes(const u8 *bank, const char *name, u8 *to, u32 room)
{
    int found = -1;
    for (u32 at = 32; at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(bank + at + 2) * 16, e = at + size; if (size < 16 || size > SETTINGS_BANK - at) return -1;
        for (u32 p = at + 16; p < e && bank[p]; p++) {
            u32 k = 0, n = 0; while (name[k] && p + k < e && bank[p + k] == (u8)name[k]) k++;
            if (!name[k] && p + k < e && bank[p + k] == '=') {
                for (p += k + 1; p < e && bank[p]; p++) {                       /* ff, then how many zeros, or with 80 in it how many ff */
                    u8 v = bank[p]; u32 many = 1; if (v == 0xff) { if (++p >= e || !(bank[p] & 0x7f)) return -1; many = bank[p] & 0x7f; v = bank[p] & 0x80 ? 0xff : 0; }
                    if (many > room - n) return -1;
                    while (many--) to[n++] = v;
                }
                found = n;
            }
            while (p < e && bank[p]) p++;
        }
        at = e;
    }
    return found;
}

int settings_there(const u8 *bank, const char *name)
{
    for (u32 at = 32; at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(bank + at + 2) * 16, e = at + size; if (size < 16 || size > SETTINGS_BANK - at) break;
        for (u32 p = at + 16; p < e && bank[p]; p++) {
            u32 k = 0; while (name[k] && p + k < e && bank[p + k] == (u8)name[k]) k++;
            if (!name[k] && p + k < e && bank[p + k] == '=') return 1;
            while (p < e && bank[p]) p++;
        }
        at = e;
    }
    return 0;
}

int settings_drop(u8 *bank, const char *name)
{
    int found = 0;
    for (u32 at = 32; at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(bank + at + 2) * 16, e = at + size; if (size < 16 || size > SETTINGS_BANK - at) break;
        for (u32 p = at + 16; p < e && bank[p];) {
            u32 k = 0, q = p; while (name[k] && p + k < e && bank[p + k] == (u8)name[k]) k++;
            while (q < e && bank[q]) q++;
            if (q < e) q++;
            if (name[k] || p + k >= e || bank[p + k] != '=') { p = q; continue; }
            u32 to = p; for (; q < e; q++) bank[to++] = bank[q];                /* the rest moves up */
            for (; to < e; to++) bank[to] = 0;
            found++;
        }
        at = e;
    }
    if (found) { const u32 sum = adler(bank + 20, SETTINGS_BANK - 20); for (int i = 0; i < 4; i++) bank[16 + i] = sum >> 8 * i; }
    return found;
}

int settings_bank(int (*read)(u32, u8 *, u32), u32 i, u8 *bank, u32 *generation)
{
    for (int again = 0; again < 3; again++) {                                   /* damaged in the chip, or only on the way? */
        if (read(SETTINGS_FIRST + i * SETTINGS_BANK, bank, SETTINGS_BANK)) return -2;
        if (head_right(bank) && le32(bank + 16) == adler(bank + 20, SETTINGS_BANK - 20)) { *generation = le32(bank + 20); return 1; }
    }
    return 0;
}

static void head(u8 *b, const char *name, u32 size)
{
    u32 sum = 0x5a; for (int i = 0; i < 16; i++) b[i] = 0;
    b[0] = 0x5a; b[2] = size / 16; b[3] = size / 16 >> 8; for (int i = 0; name[i]; i++) b[4 + i] = name[i];
    for (int i = 2; i < 16; i++) sum += b[i];
    b[1] = (sum - 1) % 255 + 1;
}
static void seal(u8 *bank) { const u32 sum = adler(bank + 20, SETTINGS_BANK - 20); for (int i = 0; i < 4; i++) bank[16 + i] = sum >> 8 * i; }

void settings_fresh(u8 *bank)
{
    for (u32 i = 0; i < SETTINGS_BANK; i++) bank[i] = 0;
    head(bank, "2nvram", 32); head(bank + 32, "2system", SETTINGS_BANK / 4); head(bank + 32 + SETTINGS_BANK / 4, "2common", SETTINGS_BANK - 32 - SETTINGS_BANK / 4); seal(bank);
}

int settings_take(u8 *bank, const u8 *from, const char *name)
{
    u32 part = 0, first = 0, bytes = 0;                                         /* in `from`: the head of the part, the variable, and its length without the zero behind it */
    for (u32 at = 32; !bytes && at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(from + at + 2) * 16, e = at + size; if (size < 16 || size > SETTINGS_BANK - at) return -1;
        for (u32 p = at + 16; !bytes && p < e && from[p]; p++) {
            u32 k = 0, q = p; while (name[k] && p + k < e && from[p + k] == (u8)name[k]) k++;
            while (q < e && from[q]) q++;
            if (!name[k] && p + k < e && from[p + k] == '=') { part = at; first = p; bytes = q - p; }
            p = q;
        }
        at = e;
    }
    if (!bytes) return -1;
    settings_drop(bank, name);
    for (u32 at = 32; at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(bank + at + 2) * 16, e = at + size; u32 p = at + 16; if (size < 16 || size > SETTINGS_BANK - at) return -1;
        int same = 1; for (int i = 4; i < 16; i++) same &= bank[at + i] == from[part + i];
        if (!same) { at = e; continue; }
        while (p < e && bank[p]) { while (p < e && bank[p]) p++; p++; }         /* behind the last one */
        if (p > e || bytes + 2 > e - p) return -1;
        for (u32 i = 0; i < bytes; i++) bank[p++] = from[first + i];
        bank[p] = 0; seal(bank); return 0;
    }
    return -1;
}
int settings_put(u8 *bank, const char *name, const char *value)
{
    settings_drop(bank, name);
    for (u32 at = 32; at + 16 <= SETTINGS_BANK;) {
        const u32 size = le16(bank + at + 2) * 16, e = at + size; u32 p = at + 16, n = 0, v = 0; if (size < 16 || size > SETTINGS_BANK - at) return -1;
        static const char part[] = "2common"; int same = 1; for (int i = 0; i < 8; i++) same &= bank[at + 4 + i] == (u8)part[i];
        if (!same) { at = e; continue; }
        while (p < e && bank[p]) { while (p < e && bank[p]) p++; p++; }         /* behind the last one */
        while (name[n]) n++;
        while (value[v]) v++;
        if (p > e || n + v + 3 > e - p) return -1;
        for (u32 i = 0; i < n; i++) bank[p++] = name[i];
        bank[p++] = '='; for (u32 i = 0; i < v; i++) bank[p++] = value[i];
        bank[p] = 0; seal(bank); return 0;
    }
    return -1;
}

/* The head of a DER item at `at` of the chip: its tag has to be `tag`. `at` goes to its contents. 0: right; -1, -2 as above */
static int item(int (*read)(u32, u8 *, u32), u32 *at, u32 tag, u32 end, u32 *size)
{
    u8 h[6]; if (*at > end || end - *at < 6) return -1;
    if (read(*at, h, 6)) return -2;
    u32 n = h[1], k = 2; if (h[0] != tag) return -1;
    if (n & 0x80) { u32 l = n & 0x7f; if (!l || l > 4) return -1; for (n = 0; l--;) n = n << 8 | h[k++]; }
    *at += k; *size = n; return n <= end - *at ? 0 : -1;
}

int iboot_approval(int (*read)(u32, u8 *, u32), u8 *block, u8 hash[48], u32 *generation)
{
    int e; *generation = 0;
    for (u32 i = 0; i < 2; i++) {                                               /* "HUFA", 1, number, where the copy begins; the rest of it is not looked at */
        u8 h[16]; if (read(i * 0x1000, h, 16)) return -2;
        const u32 number = le32(h + 8), first = le32(h + 12), end = first + 0x330000; u32 at = first, n;
        if (le32(h) != 0x41465548 || le32(h + 4) != 1 || number <= *generation || number == ~0u || (first != 0x20000 && first != 0x350000)) continue;
        /* IMG4 { "IMG4", IM4P, [0] { IM4M } }: the approval is the last, with its own head */
        if ((e = item(read, &at, 0x30, end, &n)) || (e = item(read, &at, 0x16, end, &n)) || (at += n, e = item(read, &at, 0x30, end, &n)) || (at += n, e = item(read, &at, 0xa0, end, &n))) { if (e == -2) return e; continue; }
        const u32 begin = at; if ((e = item(read, &at, 0x30, end, &n))) { if (e == -2) return e; continue; }
        const u32 size = at - begin + n; if (size > SETTINGS_BANK) continue;
        if (read(begin, block, size)) return -2;
        if (block[at - begin] != 0x16 || block[at - begin + 2] != 'I' || block[at - begin + 3] != 'M' || block[at - begin + 4] != '4' || block[at - begin + 5] != 'M') continue;
        sha384(block, size, hash); *generation = number;
    }
    return *generation ? 0 : -1;
}

static u32 be32(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* The first property `want` of `most` bytes or fewer in a node whose name begins with `in` ("" is the root), or 0. Every offset is checked before it is used. */
const u8 *fdt_value(const u8 *t, u32 room, const char *in, const char *want, u32 most, u32 *length)
{
    if (room < 40 || be32(t) != 0xd00dfeed) return 0;
    const u32 total = be32(t + 4), nodes = be32(t + 8), names = be32(t + 12), names_size = be32(t + 32), nodes_size = be32(t + 36);
    if (total > room || nodes % 4 || nodes > total || nodes_size > total - nodes || names > total || names_size > total - names) return 0;
    int depth = 0, here = 0;                                                    /* here: the depth of the node that is meant, while in it */
    for (u32 at = nodes, end = nodes + nodes_size; end - at >= 4;) {
        const u32 what = be32(t + at); at += 4;
        if (what == 4) continue;
        if (what == 1) {
            u32 n = 0, k = 0; while (n < end - at && t[at + n]) n++;
            if (n == end - at || ((n + 4) & ~3u) > end - at) return 0;
            depth++; while (in[k] && k < n && t[at + k] == (u8)in[k]) k++;
            if (!here && (in[0] ? !in[k] : depth == 1)) here = depth;
            at += (n + 4) & ~3u;
        } else if (what == 2) { if (!depth) return 0; if (here == depth) here = 0; depth--; }
        else if (what == 3) {
            if (!depth || end - at < 8) return 0;
            const u32 size = be32(t + at), name = be32(t + at + 4); at += 8; u32 k = 0;
            if (size > end - at || ((size + 3) & ~3u) > end - at || name >= names_size) return 0;
            while (name + k < names_size && want[k] && t[names + name + k] == (u8)want[k]) k++;
            if (here && here == depth && !want[k] && name + k < names_size && !t[names + name + k] && size <= most) { *length = size; return t + at; }
            at += (size + 3) & ~3u;
        } else return 0;
    }
    return 0;
}

int board_serial(const u8 *fdt, u32 room, u8 out[32])
{
    u32 size = 0, n = 0; const u8 *v = fdt_value(fdt, room, "", "serial-number", 32, &size); if (!v) return -1;
    for (; n < size && v[n]; n++) { const u8 low = v[n] | 32; if (n == 20 || !((v[n] >= '0' && v[n] <= '9') || (low >= 'a' && low <= 'z'))) return -1; }
    if (n < 8) return -1;
    for (u32 i = 0; i < 32; i++) out[i] = i < n ? v[i] : 0;
    return n;
}

int board_address(const u8 *fdt, u32 room, u8 out[6])
{
    u32 size = 0, any = 0; const u8 *v = fdt_value(fdt, room, "ethernet@", "local-mac-address", 6, &size); if (!v || size != 6 || (v[0] & 1)) return -1;
    for (int i = 0; i < 6; i++) any |= out[i] = v[i];
    return any ? 0 : -1;
}

#define ROR(x, n) ((x) >> (n) | (x) << (64 - (n)))
void sha384(const u8 *data, u64 size, u8 out[48])
{
    static const u64 k[80] = {
        0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118,
        0xd807aa98a3030242, 0x12835b0145706fbe, 0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694,
        0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65, 0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5,
        0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725, 0x06ca6351e003826f, 0x142929670a0e6e70,
        0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
        0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8,
        0x19a4c116b8d2d0c8, 0x1e376c085141ab53, 0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3,
        0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec, 0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b,
        0xca273eceea26619c, 0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6, 0x113f9804bef90dae, 0x1b710b35131c471b,
        0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817 };
    u64 h[8] = { 0xcbbb9d5dc1059ed8, 0x629a292a367cd507, 0x9159015a3070dd17, 0x152fecd8f70e5939, 0x67332667ffc00b31, 0x8eb44a8768581511, 0xdb0c2e0d64f98fa7, 0x47b5481dbefa4fa4 }, w[80];
    for (u64 at = 0; at < (size + 17 + 127) / 128 * 128; at += 128) {
        for (int i = 0; i < 16; i++) {
            u64 v = 0; for (u64 j = at + 8 * i; j < at + 8 * i + 8; j++) v = v << 8 | (j < size ? data[j] : j == size ? 0x80 : 0);
            w[i] = v;
        }
        if (at + 128 >= size + 17) w[15] = size * 8;
        for (int i = 16; i < 80; i++) w[i] = (ROR(w[i - 2], 19) ^ ROR(w[i - 2], 61) ^ w[i - 2] >> 6) + w[i - 7] + (ROR(w[i - 15], 1) ^ ROR(w[i - 15], 8) ^ w[i - 15] >> 7) + w[i - 16];
        u64 s[8]; for (int i = 0; i < 8; i++) s[i] = h[i];
        for (int i = 0; i < 80; i++) {
            const u64 x = s[7] + (ROR(s[4], 14) ^ ROR(s[4], 18) ^ ROR(s[4], 41)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i], y = (ROR(s[0], 28) ^ ROR(s[0], 34) ^ ROR(s[0], 39)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
            for (int j = 7; j; j--) s[j] = s[j - 1];
            s[4] += x; s[0] = x + y;
        }
        for (int i = 0; i < 8; i++) h[i] += s[i];
    }
    for (int i = 0; i < 48; i++) out[i] = h[i / 8] >> (56 - 8 * (i % 8));
}
