/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * board-test, for native.sh:
 *   <flattened tree>                       what board.c and settings.c take from a firmware's tree. HARM=<seed>: some bytes of it are other ones. SHOW=1: also a sum of the random numbers
 *   screen <width> <height> <file>         a text on a made-up screen, as a picture (PPM). How the letters look is not tested */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../board.h"
#include "../machine.h"
#include "../screen.h"
#include "../settings.h"
#define EDGE 16u                                                                /* points behind each row that are not the screen's */
static u32 rest(u32 *x) { *x ^= *x << 13; *x ^= *x >> 17; *x ^= *x << 5; return *x; }
static u32 *points, width, height, stride;
static void wrong(const char *what) { printf("WRONG: %s\n", what); exit(1); }
/* How many points are not black, from the row `from` to before `to`; every one has to be black or white, and nothing may be written beside the screen */
static u32 light(u32 from, u32 to)
{
    u32 n = 0;
    for (u32 y = from; y < to; y++) for (u32 x = 0; x < stride / 4; x++) {
        const u32 p = points[y * (stride / 4) + x];
        if (x >= width) { if (p != 0x55555555) wrong("written beside the screen"); } else if (p == 0xffffffff) n++; else if (p != 0xff000000) wrong("neither black nor white");
    }
    return n;
}
static int screen(const char *file)
{
    stride = 4 * (width + EDGE); const size_t n = (size_t)stride * height; const struct board_screen s = { 0, width, height, stride }; struct board_screen here = s;
    points = aligned_alloc(4096, (n + 4095) & ~4095ul); memset(points, 0x55, n); here.at = (u64)points;
    screen_begin(0); screen_clear(); screen_say("no screen"); screen_line(3); for (size_t i = 0; i < n / 4; i++) if (points[i] != 0x55555555) wrong("written without a screen");
    screen_begin(&here); screen_clear(); if (light(0, height)) wrong("not empty at the beginning");
    screen_say("   \n"); if (light(0, height)) wrong("a blank is not empty");
    screen_say("Raspberry Pi 5: this start has ended here.\n"); const u32 one = light(0, height); if (!one) wrong("no text");
    const u32 r = screen_row(); screen_say("Reading: 7 %"); const u32 two = light(0, height); if (two <= one || screen_row() != r) wrong("not on the same line"); screen_line(r); if (light(0, height) != one) wrong("the line is not emptied");
    screen_say("Reading: 7 %"); if (light(0, height) != two) wrong("not the same text again");
    screen_clear(); if (light(0, height) || screen_row()) wrong("not cleared");
    screen_say("A start.\n\nThe quick brown fox jumps over the lazy dog, 0123456789 times. "); screen_say("PACK MY BOX WITH FIVE DOZEN LIQUOR JUGS!\n"); for (int c = 1; c < 256; c++) { const char t[2] = { c, 0 }; screen_say(t); }
    screen_clear(); screen_line(100000); screen_say("far below"); if (!light(0, height)) wrong("a line below the last one is not the last one");
    for (int i = 0; i < 60; i++) screen_say("\n");
    screen_say("the last line, and a word that is much longer than all others: "); for (int i = 0; i < 300; i++) screen_say("x");
    if (!light(0, height)) wrong("no text at the end");
    FILE *f = fopen(file, "wb"); fprintf(f, "P6 %u %u 255\n", width, height); for (u32 y = 0; y < height; y++) for (u32 x = 0; x < width; x++) { const u32 p = points[y * (stride / 4) + x]; const u8 c[3] = { p >> 16, p >> 8, p }; fwrite(c, 1, 3, f); }
    fclose(f); free(points); puts("fine"); return 0;
}
int main(int argc, char **argv)
{
    if (argc == 5 && !strcmp(argv[1], "screen")) { width = atoi(argv[2]); height = atoi(argv[3]); return screen(argv[4]); }
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0; if (!f) return 2;
    fseek(f, 0, SEEK_END); const long size = ftell(f); rewind(f); u8 *t = malloc(size); if (fread(t, 1, size, f) != (size_t)size) return 2;     /* exactly so much, so that a read behind it is seen */
    if (getenv("HARM")) { u32 x = atoi(getenv("HARM")) * 2654435761u + 1; const u32 n = 1 + rest(&x) % 30, near = rest(&x) & 1; for (u32 i = 0; i < n; i++) { const u32 at = near ? rest(&x) % 40 : rest(&x) % size; t[at] = rest(&x); } }
    struct board_screen s = { 0, 0, 0, 0 }; u8 a[256], b[256], serial[33] = { 0 }, address[6] = { 0 }; u32 w[64], x = 1; for (int i = 0; i < 64; i++) w[i] = rest(&x);
    const int there = board_screen(t, size, &s), one = board_seed(w, 0, t, size, 5, a), two = board_seed(w, 64, t, size, 5, b); int same = !memcmp(a, b, 256), again, twice = 0;
    board_seed(w, 64, t, size, 6, a); same |= !memcmp(a, b, 256); board_seed(w, 64, t, size, 5, a); again = !memcmp(a, b, 256); for (int i = 0; i < 8; i++) for (int k = 0; k < i; k++) twice |= !memcmp(b + 32 * i, b + 32 * k, 32);
    u8 r[2][6]; const int radio[2] = { board_radio(t, size, "wifi0", "local-mac-address", r[0]), board_radio(t, size, "bluetooth", "local-bd-address", r[1]) };
    if (getenv("RADIO")) { for (int k = 0; k < 2; k++) { printf(k ? " bluetooth " : "wifi "); if (!radio[k]) printf("none"); else for (int i = 0; i < 6; i++) printf("%02x", r[k][i]); } puts(""); free(t); return 0; }
    const char step = board_stepping(t, size); const int letters = board_serial(t, size, serial), line = board_address(t, size, address);
    printf("memory %lx screen ", board_memory(t, size)); if (there) printf("%lx %u %u %u", s.at, s.width, s.height, s.stride); else printf("none");
    printf(" stepping %c starts %u serial %s address ", step ? step : '-', board_starts(t, size), letters > 0 ? (char *)serial : "none"); if (line) printf("none"); else for (int i = 0; i < 6; i++) printf("%02x", address[i]);
    for (int i = 0; i < 64; i++) w[i] = 7;
    printf(" seed %d %d %d %s", one, two, board_seed(w, 64, t, size, 5, a), same || !again || twice ? "BAD" : "good"); if (getenv("SHOW")) { u8 h[32]; sha256(b, 256, h); printf(" sum %02x%02x%02x%02x", h[0], h[1], h[2], h[3]); }
    puts(""); free(t); return 0;
}
