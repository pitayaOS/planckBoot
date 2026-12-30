/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * board.h: what the board's own firmware says of it in its (flattened) device tree, beside the serial number and the network address (settings.h). `room`: how far the tree may be read */
#ifndef BOARD_H
#define BOARD_H
#include "disk.h"
/* The end of the memory that goes on without a hole from 1 GiB; 0: not said, or not as on a Pi 5. The part below 1 GiB has the firmware's own in it */
u64 board_memory(const u8 *fdt, u32 room);
/* The screen that the firmware has set up. 1: there is one with 32 bits for a point; 2: with 16, as without framebuffer_depth=32 in config.txt: only good to say so; 0: none, or of another form */
struct board_screen { u64 at; u32 width, height, stride, narrow; };
int board_screen(const u8 *fdt, u32 room, struct board_screen *s);
char board_stepping(const u8 *fdt, u32 room);                                   /* of the chip, for the places of its pins: 'c' (C0, also C1), 'd' (D0), 0: not said */
u32 board_starts(const u8 *fdt, u32 room);                                      /* starts since the power came on, counted by the firmware (1 to 255); 0: it does not say (older than 2025-02-11) */
int board_from_card(const u8 *fdt, u32 room);                                   /* 1: the firmware has started this from the SD card, so the drive is that card */
/* Where the firmware has laid the bootloader's own settings, a text: address and length as in its tree, 64 bits each, the highest byte first. 1: they are there, in the firmware's memory. The text itself is not read here, and never handed on: in macOS every program can read the tree */
int board_config(const u8 *fdt, u32 room, u8 out[16]);
/* 256 bytes that nobody can foretell, for the kernel's random numbers: from the chip's own generator (`words`, so many as it gave), what the firmware hands on for this purpose, and the time. Each 32 of them are a SHA-256 over all of that.
 * Answers how many of the two sources there were: 0, nothing may be started with them. Never printed */
int board_seed(const u32 *words, u32 count, const u8 *fdt, u32 room, u64 time, u8 out[256]);
/* The address of the board's radio chip, 6 bytes: the property `name` of the node to which `alias` leads ("wifi0", "bluetooth"). 1: it is there; 0: it is not, or it is no device's. Never printed */
int board_radio(const u8 *fdt, u32 room, const char *alias, const char *name, u8 out[6]);
#endif
