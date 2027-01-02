/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * boot.c: see boot.h. Where the rules come from: CREDITS.md.
 * What is NOT checked: Apple's signature below an approval, and the machine's own below a local policy. Checked is that the parts belong together: a policy names one approval by its SHA-384, and the approval names each file by its own. */
#include "boot.h"
#include "im4p.h"
#include "settings.h"

void upper_hex(const u8 *from, u32 bytes, char *to) { for (u32 i = 0; i < 2 * bytes; i++) to[i] = "0123456789ABCDEF"[from[i / 2] >> (i & 1 ? 0 : 4) & 15]; to[2 * bytes] = 0; }

int boot_group(const char *s, char text[37], u8 bytes[16])
{
    u32 n = 0, colons = 0, at = 0, k = 0; for (; s[n]; n++) if (s[n] == ':') { colons++; at = n + 1; }
    if (colons != 2 || n - at != 36) return -1;
    for (u32 i = 0; i < 36; i++) {
        char c = s[at + i]; if (c >= 'a' && c <= 'f') c -= 32;
        const int dash = i == 8 || i == 13 || i == 18 || i == 23, digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (dash ? c != '-' : digit < 0) return -1;
        if (!dash) { bytes[k / 2] = k & 1 ? bytes[k / 2] | digit : digit << 4; k++; }
        text[i] = c;
    }
    text[36] = 0; return 0;
}

int boot_other(const char *usual, const char *once, u8 group[16])
{
    char text[37]; u8 g[16]; if (boot_group(usual, text, g) || boot_group(once, text, group)) return 0;
    int same = 1; for (int i = 0; i < 16; i++) same &= group[i] == g[i];
    return !same;
}

int boot_policy_slot(const u8 *misc, int size) { return size > 0 && misc[0] == 2 ? 3 : 1; }
int boot_policy_state(const u8 *bank, u8 misc[24])
{
    if (settings_there(bank, "boop-storage-misc")) return settings_bytes(bank, "boop-storage-misc", misc, 24);
    for (int i = 0; i < 24; i++) misc[i] = 0;
    return 24;
}

int img4_manifest(const u8 *b, u32 size, u32 *at, u32 *length)
{
    u64 p = 0, n;
    if (!im4p_item(b, size, &p, 0x30, &n) || n > size - p || !im4p_item(b, size, &p, 0x16, &n) || n != 4 || size - p < 4) return -1;
    if (b[p] != 'I' || b[p + 1] != 'M' || b[p + 2] != 'G' || b[p + 3] != '4') return -1;
    p += 4; if (!im4p_item(b, size, &p, 0x30, &n) || n > size - p) return -1;
    p += n; if (!im4p_item(b, size, &p, 0xa0, &n) || n > size - p) return -1;
    const u64 begin = p; if (!im4p_item(b, size, &p, 0x30, &n) || n > size - p) return -1;
    if (size - p < 6 || b[p] != 0x16 || b[p + 1] != 4 || b[p + 2] != 'I' || b[p + 3] != 'M' || b[p + 4] != '4' || b[p + 5] != 'M') return -1;
    *at = begin; *length = p - begin + n; return 0;
}

int img4_approval(const u8 *b, u32 size, u32 *at, u32 *length)
{
    u64 p = 0, n; if (!img4_manifest(b, size, at, length)) return 1;
    if (!im4p_item(b, size, &p, 0x30, &n) || n > size - p || !im4p_item(b, size, &p, 0x16, &n) || n != 4 || size - p < 4) return -1;
    return b[p] == 'I' && b[p + 1] == 'M' && b[p + 2] == '4' && b[p + 3] == 'P' ? 0 : -1;
}

int manifest_value(const u8 *m, u32 size, const char *tag, u8 *to, u32 width)
{
    int found = 0; u8 v[48]; if (width > sizeof v) return -1;
    for (u32 i = 0; size >= 10 && i <= size - 10; i++) {                        /* SEQUENCE { IA5String <tag>, value }, all lengths of one byte */
        if (m[i] != 0x30 || m[i + 2] != 0x16 || m[i + 3] != 4) continue;
        int same = 1; for (int k = 0; k < 4; k++) same &= m[i + 4 + k] == (u8)tag[k];
        const u32 kind = m[i + 8], n = m[i + 9]; if (!same) continue;
        if (n > 0x7f || m[i + 1] != 8 + n || n > size - i - 10) return -1;
        const u8 *p = m + i + 10;
        if (kind == 4) { if (n != width) return -1; for (u32 k = 0; k < n; k++) v[k] = p[k]; }
        else if (kind == 1 || kind == 2) {
            u64 x = 0; if (!n || n > 9 || (kind == 1 && n != 1) || width > 8) return -1;
            for (u32 k = 0; k < n; k++) x = x << 8 | p[k];
            if (kind == 2 && ((p[0] & 0x80) || (n == 9 && p[0]))) return -1;    /* negative, or more than 64 bits */
            if (kind == 1) x = x != 0;
            if (width < 8 && x >> 8 * width) return -1;
            for (u32 k = 0; k < width; k++) v[k] = x >> 8 * k;
        } else return -1;
        for (u32 k = 0; k < width; k++) { if (found && to[k] != v[k]) return -1; to[k] = v[k]; }
        found = 1;
    }
    return found;
}

/* The properties of one object: the SET behind its name. The first one counts: the certificates at the end of a manifest name the same properties again, as limits (kind 0xa0), which manifest_value() would take for a value of another form */
const u8 *manifest_object(const u8 *m, u32 size, const char *type, u32 *length)
{
    for (u32 i = 0; size >= 8 && i <= size - 8; i++) {
        int same = m[i] == 0x16 && m[i + 1] == 4 && m[i + 6] == 0x31; for (int k = 0; k < 4; k++) same &= m[i + 2 + k] == (u8)type[k];
        u64 s = i + 6, l; if (!same || !im4p_item(m, size, &s, 0x31, &l) || l > size - s) continue;
        *length = l; return m + s;
    }
    return 0;
}

/* Of a local policy: nearly all its properties lie with those of the machine ("MANP"), the fingerprint of what it signs with "lpol". Never in the whole manifest: the certificates of a Mac's own policy also limit lpnh and nsih */
int policy_value(const u8 *m, u32 size, const char *tag, u8 *to, u32 width)
{
    for (int i = 0; i < 2; i++) {
        u32 n; const u8 *const o = manifest_object(m, size, i ? "lpol" : "MANP", &n); const int r = o ? manifest_value(o, n, tag, to, width) : -1;
        if (r) return r;
    }
    return 0;
}

int manifest_text(const u8 *m, u32 size, const char *tag, char *to, u32 room)
{
    u32 n; const u8 *const o = manifest_object(m, size, "MANP", &n); int found = 0; if (!o || !room) return 0;
    for (u32 i = 0; n >= 10 && i <= n - 10; i++) {                              /* as in manifest_value() */
        int same = o[i] == 0x30 && o[i + 2] == 0x16 && o[i + 3] == 4; for (int k = 0; k < 4; k++) same &= o[i + 4 + k] == (u8)tag[k];
        const u32 l = o[i + 9]; if (!same) continue;
        if ((o[i + 8] != 4 && o[i + 8] != 0x16 && o[i + 8] != 0x0c) || !l || l > 0x7f || l >= room || o[i + 1] != 8 + l || l > n - i - 10) return -1;
        for (u32 k = 0; k < l; k++) { const u8 c = o[i + 10 + k]; if (c < 32 || c > 126 || (found && (u8)to[k] != c)) return -1; to[k] = c; }
        if (found && (u32)found != l) return -1;
        to[l] = 0; found = l;
    }
    return found;
}

int boot_build(const char *v, char to[16])
{
    u32 n[4]; for (int i = 0; i < 4; i++) { u32 d = 0; n[i] = 0; for (; *v >= '0' && *v <= '9' && d < 5; v++, d++) n[i] = 10 * n[i] + *v - '0'; if (!d || *v++ != '.') return -1; }
    if (!n[0] || n[0] > 99 || !n[1] || n[1] > 26 || !n[2] || n[3]) return -1;
    char t[8]; int k = 0, l = 0; if (n[0] > 9) to[l++] = '0' + n[0] / 10;
    to[l++] = '0' + n[0] % 10; to[l++] = 'A' + n[1] - 1; for (u32 x = n[2]; x; x /= 10) t[k++] = '0' + x % 10;
    while (k) to[l++] = t[--k];
    to[l] = 0; return 0;
}

u32 boot_policy_path(const char group[37], const u8 number[16], char to[160])
{
    static const char between[] = "/LocalPolicy/", end[] = ".img4"; u8 hash[48]; u32 n = 0; sha384(number, 16, hash);
    to[n++] = '/'; for (u32 i = 0; group[i] && i < 36; i++) to[n++] = group[i];
    for (u32 i = 0; between[i]; i++) to[n++] = between[i];
    upper_hex(hash, 48, to + n); n += 96; for (u32 i = 0; i < sizeof end; i++) to[n + i] = end[i];
    return n + sizeof end - 1;
}

int approved(const u8 *f, u32 size, const char *type, const u8 *t, u32 tsize)
{
    u64 at, n, p = 0, q; u32 l; u8 sum[48], want[48];
    if (!im4p(f, size, size, type, &at, &n)) return -1;
    if (!im4p_item(f, size, &p, 0x30, &q)) return -1;                           /* the IM4P inside, from its head to its end, is what the approval names */
    u64 inner = p; if (im4p_item(f, size, &inner, 0x16, &q) && q == 4 && f[inner + 3] == '4') { p = inner + 4; inner = p; if (!im4p_item(f, size, &inner, 0x30, &q) || q > size - inner) return -1; } else return -1;
    sha384(f + p, inner - p + q, sum);
    const u8 *const o = manifest_object(t, tsize, type, &l); if (!o || manifest_value(o, l, "DGST", want, 48) != 1) return -2;
    for (int k = 0; k < 48; k++) if (want[k] != sum[k]) return -2;
    return 0;
}

int root_hash(const u8 *f, u32 size, const char *type, const u8 *t, u32 tsize, u8 to[ROOT_HASH])
{
    u64 at, n;
    if (!im4p(f, size, size, type, &at, &n) || n != ROOT_HASH || le32(f + at) != 2 || le32(f + at + 8) != 1 || le32(f + at + 12) != 32) return -1;
    const int r = approved(f, size, type, t, tsize); if (r) return r;
    for (u32 k = 0; k < ROOT_HASH; k++) to[k] = f[at + k];
    return 0;
}

u32 trust_module(const u8 *m, u64 size)
{
    if (size < 48 || size > 0x100000 || le32(m) != 2) return 0;
    const u32 n = le32(m + 20); if (!n || size != 24 + 24 * (u64)n) return 0;
    for (u32 i = 1; i < n; i++) {
        const u8 *a = m + 24 * i, *b = a + 24; u32 k = 0; while (k < 20 && a[k] == b[k]) k++;
        if (k == 20 || a[k] > b[k]) return 0;                                   /* twice, or out of order: the kernel would not find what is there */
    }
    return n;
}

u32 boot_job(const char *done) { u32 n = 0, i = 0; for (; i < 5 && done[i] >= '0' + !i && done[i] <= '9'; i++) n = 10 * n + done[i] - '0'; return i && !done[i] ? n : 0; }
u32 boot_protection(u32 now, u32 ours, u32 job, const char *done)
{
    return ours && job && boot_job(done) == job ? now & ~2u : now;          /* CSR_ALLOW_UNRESTRICTED_FS */
}

void boot_named(const char *name, const char *group, char to[22])
{
    u32 n = 0; for (; name[n]; n++) to[n] = name[n];
    for (int i = 0; i < 8; i++) to[n + i] = group[i];
    to[n + 8] = 0;
}

int boot_text(u8 *bank, const char *group, int can)
{
    char name[22], v[2]; boot_named("pitaya-text-", group, name); const int asked = settings_text(bank, name, v, sizeof v) == 1 && v[0] == '1';
    return !settings_drop(bank, name) ? 0 : asked && can ? 1 : -1;
}

int boot_text_words(u8 *line, int add)
{
    static const char words[] = " hid-legacy-shim=1 -v vcmirror=1"; u32 n = 0; while (n < 1024 && line[n]) n++;
    if (n + sizeof words > 1024) return 0;
    for (u32 i = 0; add && i < sizeof words; i++) line[n + i] = words[i];
    return 1;
}

void root_snapshot(const u8 blob[ROOT_HASH], char to[85])
{
    static const char name[] = "com.apple.os.update-"; u32 n = 0; for (; name[n]; n++) to[n] = name[n];
    upper_hex(blob + 16, 32, to + n);
}
