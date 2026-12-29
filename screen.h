/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * screen.h: text on the screen that the board's firmware has set up. For a person in front of it: without a serial line nothing else says why a start has ended */
#ifndef SCREEN_H
#define SCREEN_H
#include "board.h"
void screen_begin(const struct board_screen *s);                                /* 0: no screen, then all below does nothing */
void screen_clear(void);
void screen_say(const char *text);                                              /* goes on where the last one ended; '\n' begins a line; whole words, broken at the edge */
void screen_line(u32 row);                                                      /* go to a row, which is made empty */
u32 screen_row(void);
#endif
