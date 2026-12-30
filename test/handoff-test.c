/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * handoff-test <flattened tree of the firmware, or -> <Apple's tree> <tree to write>, for pack-test.py: the bootloader's settings go from one tree into the other (handoff.c); it says how many. scale <Apple's tree>: how large Recovery's first page is. HARM=<seed>: some bytes of the firmware's tree are other ones; HARM_APPLE=<seed>: of Apple's */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../handoff.c"
static h32 rest(h32 *x) { *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x; }
static u8 *load(const char *name, h32 *size, const char *harm)                  /* exactly as long as the file: a read behind it is seen */
{
    FILE *f = fopen(name, "rb"); if (!f) exit(2);
    fseek(f, 0, SEEK_END); *size = ftell(f); rewind(f); u8 *b = malloc(*size); if (fread(b, 1, *size, f) != *size) exit(2);
    fclose(f); if (getenv(harm)) { h32 x = atoi(getenv(harm)) * 2654435761u + 1; for (h32 i = 1 + rest(&x) % 8; i--;) { const h32 at = rest(&x) % 3 ? rest(&x) % *size : rest(&x) % 64; b[at] = rest(&x) % 2 ? rest(&x) : b[at] ^ 1 << rest(&x) % 8; } }
    return b;
}
int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "scale")) { h32 n; u8 *const t = load(argv[2], &n, "HARM_APPLE"); printf("%u\n", recovery_scale(t, n)); free(t); return 0; }
    if (argc != 4) return 2;
    h32 room = 0, size; u8 *const fdt = strcmp(argv[1], "-") ? load(argv[1], &room, "HARM") : 0, *const tree = load(argv[2], &size, "HARM_APPLE"); const h32 before = size;
    static const u8 region[17] = "0123456789abcdef"; const int n = hand_off(fdt, room, getenv("REGION") ? region : 0, tree, &size); if (size > before) { puts("WRONG: longer than before"); return 1; }
    for (h32 i = size; i < before; i++) if (tree[i]) { puts("WRONG: something is left behind its end"); return 1; }
    FILE *f = fopen(argv[3], "wb"); fwrite(tree, 1, size, f); fclose(f); free(fdt); free(tree); printf("%d\n", n); return 0;
}
