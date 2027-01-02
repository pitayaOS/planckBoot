/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * panic.h: the log of the last panic, for macOS. A kernel that panics writes it into memory that outlasts a restart, and the next kernel empties that memory: by XNU's contract the program that starts it takes the log out before (pexpert/arm/pe_init.c).
 * It goes to memory that nobody uses, and /chosen/memory-map says where: PitayaPanicLog, address and size, 64 bits each, as XNU has it for all that a loader leaves for it (IODTGetLoaderInfo()). Zeros, as pack.py puts them there: no log. macOS's driver of that name reads it */
#ifndef PANIC_H
#define PANIC_H
#include "disk.h"
enum { PANIC_NONE, PANIC_KEPT, PANIC_DAMAGED, PANIC_STRANGE = -1, PANIC_ROOM = -2 };    /* no log; kept; kept, but its sum is wrong; one whose head makes no sense; no room, in the tree or in the memory */
struct panic { u32 size, text; };                                               /* bytes of the copy, and of the panic's text in it */
/* The memory for the log is where Apple's tree, from `tree` to `end`, says it to the kernel. The copy goes to `to`, aligned to 8, where there is `room`, and the log is taken away: so only once, right before the kernel. With an answer below 1 nothing is changed */
int panic_log(u8 *tree, u8 *end, u8 *to, u32 room, struct panic *p);
#endif
