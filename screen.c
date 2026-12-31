/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * screen.c: see screen.h. Letters of 5 by 8 points in cells of 6 by 10, drawn for planckBoot (letters/letters.txt), each point as a square, so large that they can be read from a chair. White and black only: they are the same in every order of the colours. */
#include "screen.h"

#include "letters/letters.h"
#if __has_include("mark/mark.h")
#include "mark/mark.h"
#endif

static u64 at; static u32 width, height, stride, point, columns, rows, column, row, last, still /* the scale of the mark that is there, or 0 */, narrow;
static u32 bar, bar_scale;                                                      /* the bar below the mark: how far it is full, in points of the screen, and 1 more; 0: there is none */

void screen_begin(const struct board_screen *s)
{
    at = s ? s->at : 0; column = row = still = bar = 0; if (!at) return;
    narrow = s->narrow; width = s->width; height = s->height; stride = s->stride; point = width / 480; if (point < 1) point = 1;
    columns = width / (6 * point) - 4; rows = height / (10 * point) - 2;
}

static void box(u32 x, u32 y, u32 w, u32 h, u32 colour) { for (u32 j = y; j < y + h && j < height; j++) for (u32 i = x; i < x + w && i < width; i++) if (narrow) *(volatile u16 *)(at + (u64)j * stride + 2 * i) = colour; else *(volatile u32 *)(at + (u64)j * stride + 4 * i) = colour; }      /* black and white are the same with 16 bits */

void screen_clear(void) { if (at) box(0, 0, width, height, 0xff000000); column = row = bar = 0; }
u32 screen_row(void) { return row; }
void screen_words(void) { if (still) screen_clear(); still = 0; }

void screen_mark(u32 scale)
{
    if (still == scale) return;
    screen_clear(); still = scale;
#ifdef MARK_ROWS
    const u32 high = height * 92 * scale / 1080, wide = (MARK_WIDE * high + MARK_ROWS - 1) / MARK_ROWS, x = (width - wide) / 2, y = (height - high) / 2; if (!at || narrow || !high || high > MARK_ROWS || wide > width) return;
    const u16 *line = mark; int step[MARK_WIDE + 2];                            /* how much more light each point of a line has than the one before it. Few steps: the memory is slow here */
    for (u32 j = 0; j < high; j++) {
        const u32 lines = (j + 1) * MARK_ROWS / high - j * MARK_ROWS / high; for (u32 i = 0; i < wide + 2; i++) step[i] = 0;        /* the table's lines that this line of the screen covers */
        for (u32 r = 0; r < lines; r++) {
            const u32 n = *line++;
            for (u32 k = 0; k < 2 * n; k++) {                                   /* light from here on, or no longer; the point with the edge has its share of it */
                const u32 edge = *line++ * high, i = edge / MARK_ROWS; const int part = edge - i * MARK_ROWS, all = MARK_ROWS;
                if (k & 1) { step[i] -= all - part; step[i + 1] -= part; } else { step[i] += all - part; step[i + 1] += part; }
            }
        }
        volatile u32 *to = (volatile u32 *)(at + (u64)(y + j) * stride + 4 * x); int light = 0;
        for (u32 i = 0; i < wide; i++) if ((light += step[i])) to[i] = 0xff000000 | (u32)light * 255 / (lines * MARK_ROWS) * 0x010101;       /* grey at the edges */
    }
#endif
}
/* 234 x 18 points, times the scale. What is to be seen of it is 6 points high and round at its ends, with an edge of one point; the full part is brighter, and round as well */
enum { BAR = 234, FRAME = 18, HIGH = 6, ROUND = 3, EDGE = 61, INSIDE = 38, FULL = 204, FINE = 16 };
static u32 share(u32 i, u32 j, u32 scale, u32 radius)                           /* how much of the point i, j lies within that radius around the middle of the round end: of FINE * FINE */
{
    const int r = 2 * FINE * radius, middle = 2 * FINE * ROUND * scale; u32 n = 0;
    for (int v = 1; v < 2 * FINE; v += 2) for (int u = 1; u < 2 * FINE; u += 2) { const int x = middle - (int)(2 * FINE * i) - u, y = middle - (int)(2 * FINE * j) - v; n += x * x + y * y <= r * r; }
    return n;
}
static u32 bar_at(u32 x, u32 j, u32 wide, int full, u32 scale)                  /* the light of a point in a bar that is `wide`; j: from its upper edge */
{
    const u32 end = ROUND * scale, i = x < end ? x : x >= wide - end ? wide - 1 - x : end;
    if (i == end) return full ? FULL : j < scale || j >= (HIGH - 1) * scale ? EDGE : INSIDE;
    const u32 all = share(i, j, scale, ROUND * scale), inner = full ? 0 : share(i, j, scale, (ROUND - 1) * scale); return ((full ? FULL : EDGE) * (all - inner) + INSIDE * inner) / (FINE * FINE);
}
void screen_bar(u32 scale, u32 part)
{
    const u32 wide = BAR * scale, x = (width - wide) / 2, y = 94 * height / 100 - (34 + FRAME / 2 - (FRAME - HIGH) / 2) * scale; if (!at || narrow || !still || !scale || width < wide || height < 200 * scale) return;
    const u32 full = wide * ((part < 65536 ? part : 65535) * 1024 / 65535) / 1024; const int anew = !bar || bar_scale != scale; if (!anew && full < bar) return;
    const u32 from = anew ? 0 : bar - 1, to = anew ? wide : full;               /* what is full ends straight, as the kernel's does without its argument `meter` */
    for (u32 j = 0; j < HIGH * scale; j++) { volatile u32 *const line = (volatile u32 *)(at + (u64)(y + j) * stride + 4 * x); for (u32 i = from; i < to; i++) line[i] = 0xff000000 | bar_at(i, j, wide, i < full, scale) * 0x010101; }
    bar = full + 1; bar_scale = scale;
}
void screen_line(u32 r) { if (!at || still) return; row = r < rows ? r : rows - 1; column = 0; box(0, (row + 1) * 10 * point, width, 10 * point, 0xff000000); }

void screen_say(const char *t)
{
    if (!at || still) return;
    for (; *t; t++) {
        u32 n = 0; while (t[n] > ' ') n++;                                      /* a word that does not fit any more goes onto the next line */
        if (*t == '\n' || column >= columns || (column && n && column + n > columns && n <= columns && last <= ' ')) { column = 0; if (row + 1 < rows) row++; last = 0; if (*t == '\n') continue; }
        const u8 c = *t; last = c; if ((c == ' ' && !column) || c < 32 || c > 126) continue;
        const u32 x = (column + 2) * 6 * point, y = (row + 1) * 10 * point; box(x, y, 6 * point, 10 * point, 0xff000000);
        for (u32 j = 0; j < 8; j++) for (u32 i = 0; i < 5; i++) if (letters[c - 32][j] >> (4 - i) & 1) box(x + i * point, y + j * point, point, point, 0xffffffff);
        column++;
    }
}
