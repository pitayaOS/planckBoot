/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * boot-test, for boot.py; what boot.c makes of
 *   files <folder of a macOS's boot files>     policy <IMG4 file>     module <list of programs>     group <text of boot-volume>
 *   approval <file that is to be started>      what hangs on it
 *   settings <image of a chip> <file for the settings without one-time-boot-command>
 * HARM=<seed>: every file comes with a few wrong bytes; nothing may then be read or written where it does not belong */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../boot.h"
#include "../im4p.h"
#include "../settings.h"
#include "newest.h"
static int fd; static int from_file(u32 at, u8 *to, u32 n) { return pread(fd, to, n, at) != (ssize_t)n; }
static u8 *load(const char *folder, const char *name, u32 *size)                /* exactly as long as the file: a read behind it is seen */
{
    char p[4096]; snprintf(p, sizeof p, "%s%s", folder, name); const int f = open(p, O_RDONLY); if (f < 0) { printf("no %s\n", name); exit(3); }
    const off_t n = lseek(f, 0, SEEK_END); u8 *b = malloc(n); if (pread(f, b, n, 0) != n) exit(3);
    close(f); *size = n;
    if (getenv("HARM") && n) for (int i = 1 + rand() % 6; i--;) b[rand() % 3 ? rand() % (n < 400 ? n : 400) : rand() % n] = rand() % 4 ? rand() : 0xff;
    return b;
}
static u32 second(const u8 *m, u64 size)                                        /* trust_module() once more, in other words */
{
    unsigned version, n; if (size < 48 || size > 0x100000) return 0;
    memcpy(&version, m, 4); memcpy(&n, m + 20, 4); if (version != 2 || (size - 24) % 24 || (size - 24) / 24 != n) return 0;
    for (u64 at = 48; at < size; at += 24) if (memcmp(m + at - 24, m + at, 20) >= 0) return 0;
    return n;
}
static void show(const char *what, const u8 *b, u32 n) { printf("%s ", what); for (u32 i = 0; i < n; i++) printf("%02x", b[i]); puts(""); }
static void files(const char *folder)
{
    static const char *const roots[][3] = { { "/usr/standalone/firmware/root_hash.img4", "isys", "system" }, { "/usr/standalone/firmware/base_system_root_hash.img4", "csys", "base" } };
    static const char *const lists[][2] = { { "/usr/standalone/firmware/FUD/StaticTrustCache.img4", "trst" }, { "/usr/standalone/firmware/FUD/BaseSystemTrustCache.img4", "bstc" } };
    u32 n, m; u8 h[48], blob[ROOT_HASH]; char name[85]; u8 *t = load(folder, "/System/Library/Caches/apticket.der", &n); sha384(t, n, h); show("approval", h, 48);
    for (int i = 0; i < 2; i++) {
        u8 *r = load(folder, roots[i][0], &m); u32 at, l; const int e = root_hash(r, m, roots[i][1], t, n, blob);
        if (e) printf("%s refused %d\n", roots[i][2], e); else { show(roots[i][2], blob, ROOT_HASH); root_snapshot(blob, name); printf("snapshot %s\n", name); }
        if (!img4_manifest(r, m, &at, &l)) { sha384(r + at, l, h); show("manifest", h, 48); } else puts("no manifest");
        free(r);
    }
    for (int i = 0; i < 2; i++) {
        u8 *r = load(folder, lists[i][0], &m); u64 at = 0, l = 0; const int e = approved(r, m, lists[i][1], t, n); u32 k = 0;
        if (!e && im4p(r, m, m, lists[i][1], &at, &l)) k = trust_module(r + at, l);
        if (e || !k) printf("%s refused %d %u\n", lists[i][1], e, k); else { sha384(r + at, l, h); printf("%s 0 %u ", lists[i][1], k); show("module", h, 48); }
        if (im4p(r, m, m, lists[i][1], &at, &l) && l <= m - at) {               /* also when the approval says no: no access where it does not belong */
            u8 *c = malloc(l); memcpy(c, r + at, l);
            for (int again = 0; again < (getenv("HARM") ? 40 : 1); again++) {
                if (trust_module(c, l) != second(c, l)) { puts("trust_module() and the second reckoning differ"); exit(1); }
                if (l <= 100) continue;
                const u64 a = 24 + 24 * (rand() % (l / 24 - 2)); u8 x[24];
                switch (rand() % 5) {
                case 0: c[rand() % 24] ^= 1 << rand() % 8; break;
                case 1: memcpy(x, c + a, 24); memcpy(c + a, c + a + 24, 24); memcpy(c + a + 24, x, 24); break;
                case 2: memcpy(c + a + 24, c + a, 20); break;
                default: memcpy(c, r + at, l);
                }
            }
            free(c);
        }
        free(r);
    }
    free(t);
}
static void policy(const char *file)
{
    static const struct { const char *tag; u32 width; } v[] = { { "ECID", 8 }, { "CHIP", 4 }, { "BORD", 4 }, { "DGST", 48 }, { "vuid", 16 }, { "nsih", 48 }, { "spih", 48 }, { "lpnh", 48 }, { "rpnh", 48 }, { "stng", 8 }, { "smb0", 4 }, { "hrlp", 1 } };
    u32 n, at, l; u8 to[48], *b = load("", file, &n); if (img4_manifest(b, n, &at, &l)) { puts("refused"); free(b); return; }
    u8 *m = malloc(l); memcpy(m, b + at, l); free(b);
    for (u32 i = 0; i < sizeof v / sizeof *v; i++) { const int e = policy_value(m, l, v[i].tag, to, v[i].width); if (e == 1) show(v[i].tag, to, v[i].width); else printf("%s %s\n", v[i].tag, e ? "refused" : "-"); }
    printf("whole %d\n", manifest_value(m, l, "nsih", to, 48)); free(m);         /* as if it were no policy: the certificates have it in another form */
}
int main(int argc, char **argv)
{
    if (argc < 3) return 2;
    if (getenv("HARM")) srand(atoi(getenv("HARM")));
    if (!strcmp(argv[1], "files")) { files(argv[2]); return 0; }
    if (!strcmp(argv[1], "policy")) { policy(argv[2]); return 0; }
    if (!strcmp(argv[1], "approval")) { u32 n, at = 0, l = 0; u8 h[48], *b = load("", argv[2], &n); const int r = img4_approval(b, n, &at, &l); if (r == 1) { sha384(b + at, l, h); show("hangs", h, 48); } else puts(r ? "refused" : "none"); free(b); return 0; }
    if (!strcmp(argv[1], "module")) { u32 n; u8 *m = load("", argv[2], &n); printf("%u\n", trust_module(m, n)); free(m); return 0; }
    if (!strcmp(argv[1], "other") && argc == 4) { u8 o[16] = { 0 }; const int r = boot_other(argv[2], argv[3], o); printf("%d", r); if (r) for (int i = 0; i < 16; i++) printf("%s%02x", i ? "" : " ", o[i]); puts(""); return 0; }
    if (!strcmp(argv[1], "named") && argc == 4) { char to[24]; memset(to, '#', sizeof to); boot_named(argv[2], argv[3], to); printf("%s %c%c\n", to, to[22], to[23]); return 0; }
    if (!strcmp(argv[1], "protection") && argc == 6) { printf("%x\n", boot_protection(strtoul(argv[2], 0, 16), atoi(argv[3]), atoi(argv[4]), argv[5])); return 0; }
    if (!strcmp(argv[1], "words") && argc == 3) {                               /* <letters that are there already>: room, and the line behind them; not a byte beyond its 1024 */
        const u32 have = atoi(argv[2]); u8 *l = malloc(1024); memset(l, 0, 1024); memset(l, 'x', have); const int look = boot_text_words(l, 0), same = strnlen((char *)l, 1024) == have; printf("%d %d %d", look, same, boot_text_words(l, 1));
        printf("%.*s|%u\n", (int)(1024 - have), l + have, (u32)strnlen((char *)l, 1024)); free(l); return 0;
    }
    if (!strcmp(argv[1], "text") && argc == 6) {                                /* <bank> <group> <can> <file for the bank afterwards> */
        static u8 b[SETTINGS_BANK]; FILE *f = fopen(argv[2], "rb"); if (!f || fread(b, 1, sizeof b, f) != sizeof b) return 2;
        fclose(f); const int r = boot_text(b, argv[3], atoi(argv[4])); f = fopen(argv[5], "wb"); fwrite(b, 1, sizeof b, f); fclose(f); printf("%d\n", r); return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "love")) {                                 /* <approval> <room> */
        const int fd_ = open(argv[2], O_RDONLY); const long m = lseek(fd_, 0, SEEK_END); u8 *const b = malloc(m ? m : 1); if (pread(fd_, b, m, 0) != m) return 2;
        char *const to = malloc(atoi(argv[3])); const int r = manifest_text(b, m, "love", to, atoi(argv[3])); printf("%d %s\n", r, r > 0 ? to : ""); free(to); free(b); return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "build")) { char to[16]; puts(boot_build(argv[2], to) ? "refused" : to); return 0; }
    if (argc > 2 && !strcmp(argv[1], "place")) { char to[160]; const u32 m = boot_policy_path(argv[2], (const u8 *)"0123456789abcdef", to); printf("%u %s\n", m, to); return 0; }
    char uuid[37]; u8 g[16];
    if (!strcmp(argv[1], "group")) { if (boot_group(argv[2], uuid, g)) puts("refused"); else { printf("%s ", uuid); show("bytes", g, 16); } return 0; }
    static u8 bank[SETTINGS_BANK], nonces[112], misc[24], h[48]; u32 index, generation; char text[1024], hex[97];
    if (argc < 4 || (fd = open(argv[2], O_RDONLY)) < 0 || newest(from_file, bank, &index, &generation)) return 1;
    if (settings_text(bank, "boot-volume", text, sizeof text) < 0 && settings_text(bank, "alt-boot-volume", text, sizeof text) < 0) return 1;
    if (boot_group(text, uuid, g)) return 1;
    const int n = settings_bytes(bank, "boop-storage-nonces", nonces, 112), k = (memset(misc, 2, 24), boot_policy_state(bank, misc)), slot = boot_policy_slot(misc, k); printf("group %s\nnumbers %d %d slot %d\n", uuid, n, k, slot);
    if (n == 112) { sha384(nonces + 16 * slot, 16, h); upper_hex(h, 48, hex); printf("policy %s\n", hex); }
    printf("dropped %d\n", settings_drop(bank, "one-time-boot-command")); FILE *o = fopen(argv[3], "wb"); fwrite(bank, 1, sizeof bank, o); fclose(o); return 0;
}
