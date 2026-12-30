/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * screen.h: what planckBoot shows on the screen that the board's firmware has set up. At a start: the mark, still, and no word. When a start ends: text, as without a serial line nothing else says why */
#ifndef SCREEN_H
#define SCREEN_H
#include "board.h"
void screen_begin(const struct board_screen *s);                                /* 0: no screen, then all below does nothing */
void screen_mark(u32 scale);                                                    /* black, with the mark in the middle, as high as Apple's logo that follows: 92 of 1080 lines, times `scale`; what screen_say and screen_line are told then is not shown */
/* The bar below the mark, `part` of 65536 of it full: place, size and looks as the kernel's own (xnu's video_console.c), which goes on where this one ends. Only what has changed is drawn. Nothing where there are words */
void screen_bar(u32 scale, u32 part);
void screen_words(void);                                                        /* from now on it is, on an empty screen, if there was the mark */
void screen_clear(void);
void screen_say(const char *text);                                              /* goes on where the last one ended; '\n' begins a line; whole words, broken at the edge */
void screen_line(u32 row);                                                      /* go to a row, which is made empty */
u32 screen_row(void);
#endif
