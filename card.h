/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * card.h: the SD card in the board's slot, as a drive to read from. Nothing here writes to a card: card.cpp lets no command through that could.
 * How a card is found and read is in SDHost.hpp and SDTypes.hpp, from macOS's driver for it (CREDITS.md). 3.3 V and 50 MHz at most, as the firmware uses it, too */
#ifndef CARD_H
#define CARD_H
#include "disk.h"
#define CARD_MEMORY 0x81000u                    /* 512 KiB for data that cannot go straight to their place, and 4 KiB for the controller's table */
enum { CARD_NONE = -1, CARD_FAILED = -2, CARD_FORM = -3 };      /* no card that can be used; not read; not whole blocks, or behind the card's end */
#ifdef __cplusplus
extern "C" {
#endif
/* Looks for the card and makes it ready; after a failure also anew. `memory`: CARD_MEMORY bytes, aligned to 4096, below 2^40. An empty slot is known after a second, a bad card after some */
int card_start(u8 *memory, u64 (*microseconds)(void));
int card_read(u64 byte, void *to, u64 bytes);   /* whole blocks of 512 bytes; `to` aligned to 64 */
int card_stop(void);                            /* 1: controller and card are as after the power came on, for macOS's driver; 0: they are at rest, but not so */
u64 card_bytes(void);
void card_serial(u8 to[40]);                    /* the card's own number as macOS's driver names it: 30 hexadecimal digits, then zeros. Never printed */
extern u32 card_said[3];                        /* for a line of text: why no card was found (SD::Found), the last try's end (SD::Status), what the card said then */
#ifdef __cplusplus
}
#endif
#endif
