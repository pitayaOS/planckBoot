/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * nor.c: reads the flash chip with the settings (W25Q128 at RP1's SPI0), for the loader. The C form of RP1SPI/SSI.hpp in github.com/pitayaOS/RP1; the reasons and the
 * sources are there. Only two commands are ever sent: 9f, the chip's identity, and 03, read. */
#include "nor.h"
enum { SPI = 0x50000, PINS = 0xd0000, PADS = 0xf0004, CONTROL = 0, ENABLE = 8, SLAVES = 0x10, DIVIDER = 0x14, RECEIVED = 0x24, STATUS = 0x28, MASK = 0x2c, RAW = 0x34, CLEAR = 0x48, DATA = 0x60 };
enum { SELECT = 8, LOW = 0xe09f, HIGH = 0xf09f, UNDER_WAY = 16 };               /* bytes in the queue at a time: RP1's holds more */
static u64 base; static u64 (*now)(void);

static u32 get(u32 r) { const u32 v = *(volatile u32 *)(base + r); __asm__ volatile("dsb sy" ::: "memory"); return v; }
static void put(u32 r, u32 v) { *(volatile u32 *)(base + r) = v; __asm__ volatile("dsb sy" ::: "memory"); }
static void rest(u64 us) { const u64 t = now(); while (now() - t <= us) ; }
static int chip(u32 v) { put(PINS + 8 * SELECT + 4, v); const int e = (get(PINS + 8 * SELECT + 4) & 0xffff) == v ? NOR_OK : NOR_NO_CONTROLLER; rest(1); return e; }

/* Sends `head`, then takes `bytes` */
static int command(const u8 *head, u32 heads, u8 *to, u32 bytes)
{
    int e; u32 sent = 0, taken = 0; const u32 all = heads + bytes;
    put(SPI + ENABLE, 0); put(SPI + MASK, 0); put(SPI + CONTROL, 7 << 16); put(SPI + DIVIDER, 20); put(SPI + SLAVES, 1); (void)get(SPI + CLEAR); put(SPI + ENABLE, 1);      /* 8 bits, mode 0, 200 MHz / 20 */
    if (get(SPI + DIVIDER) != 20 || (get(SPI + STATUS) & 7) != 6 || get(SPI + RECEIVED)) return NOR_NO_CONTROLLER;
    e = chip(LOW);
    for (u64 t = now(); !e && taken < all;) {
        while (sent < all && sent - taken < UNDER_WAY) { put(SPI + DATA, sent < heads ? head[sent] : 0xff); sent++; }
        const u32 there = get(SPI + RECEIVED);
        if (there > sent - taken) e = NOR_NO_CONTROLLER; else if (there) t = now(); else if (now() - t > 1000) e = NOR_STUCK;
        for (u32 i = 0; !e && i < there; i++, taken++) { const u8 v = get(SPI + DATA); if (taken >= heads) to[taken - heads] = v; }
    }
    if (!e && (get(SPI + RAW) & 8)) e = NOR_STUCK;                              /* bytes lost */
    put(SPI + ENABLE, 0); const int f = chip(HIGH); return e ? e : f;
}

int nor_start(u64 rp1, u64 (*microseconds)(void), u32 *identity)
{
    static const u16 pins[][3] = { { 8, HIGH, 0x73 }, { 9, 0x80, 0xca }, { 10, 0x80, 0x73 }, { 11, 0x80, 0x73 } };     /* pin, control, pad: as in our tree's node spi0 */
    base = rp1; now = microseconds; *identity = 0;
    for (int i = 0; i < 4; i++) { put(PINS + 8 * pins[i][0] + 4, pins[i][1]); put(PADS + 4 * pins[i][0], pins[i][2]); if (get(PADS + 4 * pins[i][0]) != pins[i][2]) return NOR_NO_CONTROLLER; }
    for (int i = 0; i < 3; i++) {                                               /* a loose wire answers now this, now that: three times the same */
        u8 id[3]; const int e = command((const u8 *)"\x9f", 1, id, 3); if (e) return e;
        *identity = (u32)id[0] << 16 | (u32)id[1] << 8 | id[2]; if (*identity != 0xef4018) return NOR_NO_CHIP;
    }
    return NOR_OK;
}

int nor_read(u32 from, u8 *to, u32 bytes) { const u8 head[4] = { 3, from >> 16, from >> 8, from }; return command(head, 4, to, bytes); }
