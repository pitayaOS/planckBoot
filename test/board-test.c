/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * board-test, for native.sh:
 *   <flattened tree>                       what board.c and settings.c take from a firmware's tree. HARM=<seed>: some bytes of it are other ones. SHOW=1: also a sum of the random numbers
 *   screen <width> <height> <file>         a text on a made-up screen, as a picture (PPM). How the letters look is not tested
 *   mark <width> <height> <file>           the same with the mark of a start */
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
static void picture(const char *file)
{
    FILE *f = fopen(file, "wb"); fprintf(f, "P6 %u %u 255\n", width, height); for (u32 y = 0; y < height; y++) for (u32 x = 0; x < width; x++) { const u32 p = points[y * (stride / 4) + x]; const u8 c[3] = { p >> 16, p >> 8, p }; fwrite(c, 1, 3, f); }
    fclose(f);
}
/* The mark: grey only, in the middle, a sixth of the screen high; no word beside it; and it is gone when there is something to say */
static int start(const char *file)
{
    const u32 scale = getenv("SCALE") ? atoi(getenv("SCALE")) : 1;
    stride = 4 * (width + EDGE); const size_t n = (size_t)stride * height; points = aligned_alloc(4096, (n + 4095) & ~4095ul); memset(points, 0x55, n); const struct board_screen s = { (u64)points, width, height, stride };
    screen_begin(0); screen_mark(scale); screen_words(); for (size_t i = 0; i < n / 4; i++) if (points[i] != 0x55555555) wrong("written without a screen");
    screen_begin(&s); screen_say("firmware"); screen_mark(1); screen_mark(scale); u32 *const before = malloc(n); memcpy(before, points, n); screen_say("no word\n"); screen_line(2); screen_say("Reading: 7 %"); if (memcmp(before, points, n)) wrong("a word beside the mark");
    u32 top = height, end = 0, left = width, right = 0, some = 0;
    for (u32 y = 0; y < height; y++) for (u32 x = 0; x < stride / 4; x++) {
        const u32 p = points[y * (stride / 4) + x]; if (x >= width) { if (p != 0x55555555) wrong("written beside the screen"); continue; }
        if (p != (0xff000000 | (p & 255) * 0x010101)) wrong("a colour"); if (p == 0xff000000) continue;
        some++; if (y < top) top = y; if (y + 1 > end) end = y + 1; if (x < left) left = x; if (x + 1 > right) right = x + 1;
    }
    /* The bar: 6 of the 18 points that the kernel's has, in the same place; it only grows, and nothing else changes */
    if (width >= 234 * scale && height >= 200 * scale) {
        const u32 wide = 234 * scale, x0 = (width - wide) / 2, y0 = 94 * height / 100 - 34 * scale - 9 * scale + 6 * scale; u32 last = 0; u32 *const one = malloc(n);
        for (u32 part = 0; part <= 65536; part += part < 4096 ? 97 : 4099) {
            screen_bar(scale, part); u32 full = 0;
            for (u32 y = 0; y < height; y++) for (u32 x = 0; x < stride / 4; x++) {
                const u32 p = points[y * (stride / 4) + x]; if (x < x0 || x >= x0 + wide || y < y0 || y >= y0 + 6 * scale) { if (p != before[y * (stride / 4) + x]) { wrong("the bar is written beside its place"); return 0; } continue; }
                if (p != (0xff000000 | (p & 255) * 0x010101)) wrong("a colour in the bar"); if (y == y0 + 3 * scale && (p & 255) > 150) full++;
            }
            const u32 want = wide * ((part < 65536 ? part : 65535) * 1024 / 65535) / 1024; if (full > want || full + 2 < want || full < last) { printf("part %u: %u points, not %u\n", part, full, want); wrong("the bar is not as full as it should be"); return 0; } last = full;
        }
        screen_bar(scale, 65536); memcpy(one, points, n); screen_bar(scale, 100); screen_bar(scale, 65535); if (memcmp(one, points, n)) wrong("the bar goes back"); free(one);
        screen_words(); screen_bar(scale, 30000); if (light(0, height)) wrong("a bar where there are words"); screen_mark(scale);
    }
    picture(file); if (!right) { puts("black"); return 0; }
    const u32 high = height * 92 * scale / 1080;                                /* 92 lines of 1080, or twice that */
    const int across = (int)(left + right) - (int)width, down = (int)(top + end) - (int)height; if (across < -2 || across > 2 || down < -2 || down > 2) wrong("not in the middle");
    if (end - top > high || end - top + 2 < high || some * 4 < (end - top) * (right - left)) wrong("not of its size");
    screen_words(); if (light(0, height)) wrong("it stays when there is something to say"); screen_say("text"); const u32 one = light(0, height); if (!one) wrong("no text after it"); screen_words(); if (light(0, height) != one) wrong("a text goes away");
    free(before); free(points); puts("fine"); return 0;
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
    picture(file); free(points); puts("fine"); return 0;
}
/* A text on a screen with 16 bits for a point: black and white alone, and nothing beside it */
static int narrow_one(void)
{
    width = 1920; height = 1080; const u32 wide = width + 32; u16 *const p = aligned_alloc(4096, (2ul * wide * height + 4095) & ~4095ul); for (size_t i = 0; i < (size_t)wide * height; i++) p[i] = 0x5555;
    const struct board_screen s = { (u64)p, width, height, 2 * wide, 1 }; screen_begin(&s); screen_mark(1); screen_words(); screen_clear(); screen_say("Add the line framebuffer_depth=32"); u32 light = 0;
    for (u32 y = 0; y < height; y++) for (u32 x = 0; x < wide; x++) { const u16 v = p[y * wide + x]; if (x >= width ? v != 0x5555 : v && v != 0xffff) { puts("WRONG: a colour, or beside the screen"); return 1; } light += v == 0xffff; }
    puts(light > 5000 ? "fine" : "WRONG: no text"); free(p); return 0;
}
/* The slide: never the same twice in a row by more than chance, all over its range */
static int slide(void)
{
    static u8 line[1024]; u8 seed[256]; u32 x = 7, wrong = 0; static u32 often[SLIDES]; static const struct { const char *line; int slides; } lines[] = { { "", 1 }, { "kaslr=0", 0 }, { "-v kaslr=0", 0 }, { "kaslr=0 -v", 0 }, { "a kaslr=0 b", 0 }, { "kaslr=01", 1 }, { "xkaslr=0", 1 }, { "kaslr=", 1 }, { "kaslr=1", 1 }, { "kaslr", 1 } };
    for (int i = 0; i < 256; i++) seed[i] = rest(&x);
    while (!board_slide(seed, line)) seed[0]++;
    const u64 one = board_slide(seed, line); if (one != board_slide(seed, line)) { puts("WRONG: not the same from the same seed"); wrong++; }
    for (u32 i = 0; i < sizeof lines / sizeof *lines; i++) { memset(line, 0, sizeof line); strcpy((char *)line, lines[i].line); if (!!board_slide(seed, line) != lines[i].slides) { printf("WRONG: with \"%s\"\n", lines[i].line); wrong++; } }
    memset(line, 'x', sizeof line); memcpy(line + 1016, " kaslr=0", 8); if (board_slide(seed, line)) { puts("WRONG: the word at the line's very end"); wrong++; }
    memcpy(line + 1016, "xx kaslr", 8); if (!board_slide(seed, line)) { puts("WRONG: a line without an end"); wrong++; } memset(line, 0, sizeof line);
    for (u32 i = 0; i < SLIDES * 64; i++) { seed[i & 255] = rest(&x); const u64 s = board_slide(seed, line); if (s % SLIDE_STEP || s / SLIDE_STEP >= SLIDES) { puts("WRONG: outside of its range"); return 1; } often[s / SLIDE_STEP]++; }
    for (u32 i = 0; i < SLIDES; i++) wrong += often[i] < 24 || often[i] > 120;
    puts(wrong ? "WRONG" : "fine"); return wrong != 0;
}
int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "slide")) return slide();
    if (argc == 2 && !strcmp(argv[1], "narrow")) return narrow_one();
    if (argc == 5 && !strcmp(argv[1], "screen")) { width = atoi(argv[2]); height = atoi(argv[3]); return screen(argv[4]); }
    if (argc == 5 && !strcmp(argv[1], "mark")) { width = atoi(argv[2]); height = atoi(argv[3]); return start(argv[4]); }
    FILE *f = argc > 1 ? fopen(argv[1], "rb") : 0; if (!f) return 2;
    fseek(f, 0, SEEK_END); const long size = ftell(f); rewind(f); u8 *t = malloc(size); if (fread(t, 1, size, f) != (size_t)size) return 2;     /* exactly so much, so that a read behind it is seen */
    if (getenv("HARM")) { u32 x = atoi(getenv("HARM")) * 2654435761u + 1; const u32 n = 1 + rest(&x) % 30, near = rest(&x) & 1; for (u32 i = 0; i < n; i++) { const u32 at = near ? rest(&x) % 40 : rest(&x) % size; t[at] = rest(&x); } }
    struct board_screen s = { 0, 0, 0, 0, 0 }; u8 a[256], b[256], serial[33] = { 0 }, address[6] = { 0 }; u32 w[64], x = 1; for (int i = 0; i < 64; i++) w[i] = rest(&x);
    const int there = board_screen(t, size, &s) == 1, one = board_seed(w, 0, t, size, 5, a), two = board_seed(w, 64, t, size, 5, b); int same = !memcmp(a, b, 256), again, twice = 0;
    board_seed(w, 64, t, size, 6, a); same |= !memcmp(a, b, 256); board_seed(w, 64, t, size, 5, a); again = !memcmp(a, b, 256); for (int i = 0; i < 8; i++) for (int k = 0; k < i; k++) twice |= !memcmp(b + 32 * i, b + 32 * k, 32);
    u8 r[2][6]; const int radio[2] = { board_radio(t, size, "wifi0", "local-mac-address", r[0]), board_radio(t, size, "bluetooth", "local-bd-address", r[1]) };
    if (getenv("RADIO")) { for (int k = 0; k < 2; k++) { printf(k ? " bluetooth " : "wifi "); if (!radio[k]) printf("none"); else for (int i = 0; i < 6; i++) printf("%02x", r[k][i]); } puts(""); free(t); return 0; }
    if (getenv("NARROW")) { printf("%d\n", board_screen(t, size, &s)); free(t); return 0; }
    const int speed = board_link(t, size); if (speed < 0 || speed > 3) { puts("BAD: a generation that does not exist"); return 1; }
    if (getenv("TRIAL")) { printf("%d\n", board_trial(t, size)); free(t); return 0; }
    if (getenv("LINK")) { printf("%d\n", speed); free(t); return 0; }
    if (getenv("CONFIG")) { u8 c[16]; if (!board_config(t, size, c)) puts("none"); else { for (int i = 0; i < 16; i++) printf("%02x", c[i]); puts(""); } free(t); return 0; }
    if (getenv("CARD")) { printf("%d\n", board_from_card(t, size)); free(t); return 0; }
    const char step = board_stepping(t, size); const int letters = board_serial(t, size, serial), line = board_address(t, size, address);
    printf("memory %lx screen ", board_memory(t, size)); if (there) printf("%lx %u %u %u", s.at, s.width, s.height, s.stride); else printf("none");
    printf(" stepping %c starts %u serial %s address ", step ? step : '-', board_starts(t, size), letters > 0 ? (char *)serial : "none"); if (line) printf("none"); else for (int i = 0; i < 6; i++) printf("%02x", address[i]);
    for (int i = 0; i < 64; i++) w[i] = 7;
    printf(" seed %d %d %d %s", one, two, board_seed(w, 64, t, size, 5, a), same || !again || twice ? "BAD" : "good"); if (getenv("SHOW")) { u8 h[32]; sha256(b, 256, h); printf(" sum %02x%02x%02x%02x", h[0], h[1], h[2], h[3]); }
    puts(""); free(t); return 0;
}
