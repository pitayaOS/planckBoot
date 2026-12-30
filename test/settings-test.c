/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * settings-test, for settings.py; what settings.c and machine.c make of
 *   newest <image of a chip> [name of a variable]...     the bank in force, then each variable as text and as bytes; HARM=<seed>: some bytes of the bank are other ones
 *   drop <image of a chip> <name> <file to write>        the bank without that variable
 *   room <image of a chip> <name>                        the smallest room that is enough for it, as text and as bytes
 *   approval <image of a chip>                           the approval of the iBoot in force on the chip; FAIL=<n>: the n-th read fails
 *   ticket <approval> <number, 48 bytes in hex>          the machine that it names, and whether it is for that one-time number
 *   sum <file>                                           its SHA-384 and SHA-256 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../machine.h"
#include "../settings.h"
#include "newest.h"
#include "store.h"
static int fd; static long fails = -1;
#ifdef PARTITION
static int from_file(u32 at, u8 *to, u32 n) { return !--fails || partition_read(at, to, n); }
#else
static int from_file(u32 at, u8 *to, u32 n) { return !--fails || pread(fd, to, n, at) != (ssize_t)n; }
#endif
static void show(const char *what, const u8 *b, u32 n) { printf("%s", what); for (u32 i = 0; i < n; i++) printf("%02x", b[i]); puts(""); }
static u32 rest(u32 *x) { *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x; }
int main(int argc, char **argv)
{
    u8 *const bank = malloc(SETTINGS_BANK); u32 index = 99, generation = 0; if (argc < 3 || (fd = open(argv[2], O_RDONLY)) < 0) return 2;
#ifdef PARTITION
    if (lseek(fd, 0, SEEK_END) == PARTITION_SIZE) { const u32 n = PARTITION_SIZE - 2 * BLOCK; u8 *const b = malloc(n); if (pread(fd, b, n, 0) != (ssize_t)n) return 2; store_lay(0, b, n); free(b); }
#endif
    if (getenv("FAIL")) fails = atol(getenv("FAIL"));
    if (!strcmp(argv[1], "approval")) { u8 h[48]; const int r = iboot_approval(from_file, bank, h, &generation); if (r) printf("none %d\n", r); else { printf("copy %u ", generation); show("approval ", h, 48); } free(bank); return 0; }
    if (!strcmp(argv[1], "sum") || !strcmp(argv[1], "ticket")) {
        const size_t n = lseek(fd, 0, SEEK_END); u8 *t = malloc(n ? n : 1), h[48]; u64 id = 0; if (pread(fd, t, n, 0) != (ssize_t)n) return 2;
        if (argv[1][0] == 's') { sha384(t, n, h); show("", h, 48); sha256(t, n, h); show("", h, 32); }
        else { for (int i = 0; i < 48; i++) { unsigned v; if (sscanf(argv[3] + 2 * i, "%2x", &v) != 1) return 2; h[i] = v; } const int r = ticket_id(t, n, &id), k = ticket_nonce(t, n, h); printf("%d %lx %d\n", r, r ? 0 : id, k); }
        free(t); free(bank); return 0;
    }
    const int r = newest(from_file, bank, &index, &generation); if (r) { printf("none %d\n", r); free(bank); return 0; }
    u8 *const v = malloc(256); char *const text = malloc(256);
    if (!strcmp(argv[1], "newest")) {
        printf("bank %u generation %u\n", index, generation);
        if (getenv("HARM")) { u32 x = atoi(getenv("HARM")) * 2654435761u + 1; for (u32 i = 1 + rest(&x) % 40; i--;) bank[rest(&x) % 3 ? 32 + rest(&x) % 300 : 32 + rest(&x) % (SETTINGS_BANK - 32)] = rest(&x); }
        for (int i = 3; i < argc; i++) { const int a = settings_text(bank, argv[i], text, 256), b = settings_bytes(bank, argv[i], v, 256); printf("%s %d %s %d ", argv[i], a, a < 0 ? "" : text, b); show("", v, b < 0 ? 0 : b); }
        if (getenv("HARM")) { for (int i = 3; i < argc; i++) settings_drop(bank, argv[i]); settings_put(bank, "one", "more"); }
    } else if (!strcmp(argv[1], "once") && argc > 4) { printf("%d\n", settings_once(bank, argv[3])); FILE *f = fopen(argv[4], "wb"); fwrite(bank, 1, SETTINGS_BANK, f); fclose(f);
    } else if (!strcmp(argv[1], "drop") && argc > 4) { printf("%d\n", settings_drop(bank, argv[3])); FILE *f = fopen(argv[4], "wb"); fwrite(bank, 1, SETTINGS_BANK, f); fclose(f); }
    else if (!strcmp(argv[1], "room") && argc > 3) { u32 a = 1, b = 0; while (a < 256 && settings_text(bank, argv[3], text, a) < 0) a++; while (b < 256 && settings_bytes(bank, argv[3], v, b) < 0) b++; printf("%u %u\n", a, b); }
    else return 2;
    free(v); free(text); free(bank); return 0;
}
