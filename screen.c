/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * screen.c: see screen.h. Letters of 5 by 8 points in cells of 6 by 10, drawn for planckBoot (letters/letters.txt), each point as a square, so large that they can be read from a chair. White and black only: they are the same in every order of the colours */
#include "screen.h"

#include "letters/letters.h"

static u64 at; static u32 width, height, stride, point, columns, rows, column, row, last;

void screen_begin(const struct board_screen *s)
{
    at = s ? s->at : 0; column = row = 0; if (!at) return;
    width = s->width; height = s->height; stride = s->stride; point = width / 480; if (point < 1) point = 1;
    columns = width / (6 * point) - 4; rows = height / (10 * point) - 2;
}

static void box(u32 x, u32 y, u32 w, u32 h, u32 colour) { for (u32 j = y; j < y + h && j < height; j++) for (u32 i = x; i < x + w && i < width; i++) *(volatile u32 *)(at + (u64)j * stride + 4 * i) = colour; }

void screen_clear(void) { if (at) box(0, 0, width, height, 0xff000000); column = row = 0; }
u32 screen_row(void) { return row; }
void screen_line(u32 r) { if (!at) return; row = r < rows ? r : rows - 1; column = 0; box(0, (row + 1) * 10 * point, width, 10 * point, 0xff000000); }

void screen_say(const char *t)
{
    if (!at) return;
    for (; *t; t++) {
        u32 n = 0; while (t[n] > ' ') n++;                                      /* a word that does not fit any more goes onto the next line */
        if (*t == '\n' || column >= columns || (column && n && column + n > columns && n <= columns && last <= ' ')) { column = 0; if (row + 1 < rows) row++; last = 0; if (*t == '\n') continue; }
        const u8 c = *t; last = c; if ((c == ' ' && !column) || c < 32 || c > 126) continue;
        const u32 x = (column + 2) * 6 * point, y = (row + 1) * 10 * point; box(x, y, 6 * point, 10 * point, 0xff000000);
        for (u32 j = 0; j < 8; j++) for (u32 i = 0; i < 5; i++) if (letters[c - 32][j] >> (4 - i) & 1) box(x + i * point, y + j * point, point, point, 0xffffffff);
        column++;
    }
}
