/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * pcie.c: the Raspberry Pi 5's PCI Express link to its NVMe drive, for the loader. The C form of BroadcomBCM2712PCIe/Controller.hpp in github.com/pitayaOS/BroadcomBCM2712,
 * setUp() and start(), at generation 2 only; the reasons for every step and value are there. Registers, values and the order of the steps follow EDK2's port to the Raspberry Pi 5
 * (Bcm2712Pcie.h, Bcm2712PciHostBridge.c), BSD-2-Clause-Patent; its copyright lines and licence are in CREDITS.md.
 * Only the controller at 0x1000110000 is touched; the next one has RP1 behind it. */
#include "pcie.h"

#define BASE 0x1000110000ull
#define WINDOW_CPU 0x1800000000ull
enum { CONTROL = 0x4064, RELEASE = 1 << 2, STATUS = 0x4068, UP = 0x30, DEBUG = 0x4304, SERDES_OFF = 1 << 27, MISC = 0x4008, BUSES = 0x18, DATA = 0x8000, INDEX = 0x9000 };
static u64 (*now)(void); u32 pcie_said[3];

static u32 get(u32 r) { const u32 v = *(volatile u32 *)(unsigned long)(BASE + r); __asm__ volatile("dsb sy" ::: "memory"); return v; }
static void put(u32 r, u32 v) { __asm__ volatile("dsb sy" ::: "memory"); *(volatile u32 *)(unsigned long)(BASE + r) = v; __asm__ volatile("dsb sy" ::: "memory"); (void)get(r); }
static int set(u32 r, u32 clear, u32 bits) { const u32 v = (get(r) & ~clear) | bits; put(r, v); if (get(r) == v) return 1; pcie_said[0] = r; return 0; }
static void rest(u64 us) { const u64 t = now(); while (now() - t < us) ; }

static int phy(u32 r, u32 v)
{
    put(0x1100, r); put(0x1104, 0x80000000 | v);
    for (int i = 0; i < 10; i++) { if (!(get(0x1104) >> 31)) return 1; rest(10); }
    return 0;
}

static int link(void)
{
    static const u16 clock[][2] = { { 0x1f, 0x1600 }, { 0x16, 0x50b9 }, { 0x17, 0xbda1 }, { 0x18, 0x0094 }, { 0x19, 0x97b4 }, { 0x1b, 0x5030 }, { 0x1c, 0x5030 }, { 0x1e, 0x0007 } };
    if (!set(CONTROL, RELEASE, 0)) return PCIE_KEEPS;
    rest(100); if (!set(DEBUG, SERDES_OFF, 0)) return PCIE_KEEPS;
    rest(100); for (int i = 0; i < 8; i++) if (!phy(clock[i][0], clock[i][1])) return PCIE_PHY;
    rest(100);
    const u32 first = WINDOW_CPU >> 20, last = (WINDOW_CPU + PCIE_WINDOW_SIZE - 1) >> 20;
    int ok = set(0x184c, 0xff, 18) && set(MISC, 3 << 20, 1 << 20 | 0x3400) && set(0x40a4, 0, 1 << 13 | 1 << 19) && set(0x4170, ~0u, ~0u)
        && set(0x40a8, ~0u, 0x0b2d0000) && set(0x405c, ~0u, 0x0aba0000) && set(0x416c, 0x80, 0) && set(0x40a0, 0x20, 0)
        && set(0x402c, 0x1f, 0) && set(0x403c, 0x1f, 0)
        && set(0x4034, ~0u, 21) && set(0x4038, ~0u, 0) && set(0x40b4, ~0u, 1) && set(0x40b8, ~0u, 0) && set(MISC, 0x1fu << 27, 21u << 27)  /* the drive reaches 64 GiB from 0 at the same addresses */
        && set(0x4070, 0xfff0fff0, (last & 0xfff) << 20 | (first & 0xfff) << 4) && set(0x4080, 0xff, first >> 12) && set(0x4084, 0xff, last >> 12)
        && set(0x400c, ~0u, (u32)PCIE_WINDOW_BUS) && set(0x4010, ~0u, 0);
    if (!ok) return PCIE_KEEPS;
    put(0x4414, ~0u); put(0x4410, ~0u);                                         /* its interrupts off */
    if (!set(0x043c, 0xffffff, 0x060400) || !set(0x0188, 0xc, 0)) return PCIE_KEEPS;
    put(0xdc, (get(0xdc) & ~0xfu) | 2); if ((get(0xdc) & 0xf) != 2) { pcie_said[0] = 0xdc; return PCIE_KEEPS; }
    if ((get(0x04dc) & 0xf) != 2 || (get(0xb8) & 0xf) != 2) (void)set(0x04dc, 0xf, 2);
    if (!set(DEBUG, 1 << 1 | 1 << 21, 1 << 1) || !set(CONTROL, 0, RELEASE)) return PCIE_KEEPS;
    rest(100000);
    for (int i = 0; (get(STATUS) & UP) != UP; i++) { if (i == 40) return PCIE_NO_LINK; rest(5000); }
    rest(100000); return (get(STATUS) & UP) == UP ? PCIE_OK : PCIE_NO_LINK;
}

int pcie_start(u64 (*microseconds)(void), u64 *registers)
{
    int e = PCIE_OK; now = microseconds; pcie_said[0] = 0;
    if (get(0) != 0x271214e4) { pcie_said[0] = get(0); return PCIE_NOT_IT; }    /* in reset, or something else: nothing is written */
    for (u32 i = 1; i <= 3; i++) {                                              /* a link sometimes comes up only the next time; the last try switches the PHY off first */
        pcie_said[2] = i; if (!(e = link())) break;
        if (!pcie_said[0]) pcie_said[0] = get(STATUS);
        pcie_said[1] = get(0xbc); pcie_stop();
        if (i == 2) { (void)set(DEBUG, 0, SERDES_OFF); rest(100000); (void)set(DEBUG, SERDES_OFF, 0); }
        rest(100000);
    }
    if (e) return e;
    if (!set(BUSES, 0xffffff, 0x010100)) return PCIE_KEEPS;                     /* bus 1 below, and only it */
    put(INDEX, 1 << 20);
    for (int i = 0; get(DATA) == 0xffffffff; i++) { if (i == 11) return PCIE_SILENT; rest(100000); }
    if (get(DATA + 8) >> 8 != 0x010802) { pcie_said[0] = get(DATA); return PCIE_NO_DRIVE; }
    /* Both ends pass on accesses to the window, and the drive may reach memory */
    put(0x20, (u32)((PCIE_WINDOW_BUS + PCIE_WINDOW_SIZE - 1) & 0xfff00000) | (u32)(PCIE_WINDOW_BUS >> 16)); put(4, (get(4) & 0xffff) | 6);
    put(DATA + 4, get(DATA + 4) & 0xfff8); put(DATA + 0x10, (u32)PCIE_WINDOW_BUS); put(DATA + 0x14, 0); put(DATA + 4, (get(DATA + 4) & 0xffff) | 6);
    if ((get(DATA + 0x10) & ~15u) != (u32)PCIE_WINDOW_BUS || (get(DATA + 4) & 6) != 6) { pcie_said[0] = get(DATA + 0x10); return PCIE_NO_DRIVE; }
    *registers = WINDOW_CPU; return PCIE_OK;
}

void pcie_stop(void) { (void)set(CONTROL, RELEASE, 0); }
