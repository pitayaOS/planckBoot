// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0
/* launch.c: the entries of planckBoot, at 0x41000000, and the last step into the kernel. EL2, MMU off
 *   +0x20 enter: x0 = the kernel's entry, x1 = boot_args: the random number generator ready, then EL1h with the MMU off
 *   +0x30 secondary.S, for PSCI: cores 1 to 3 to EL1; stays there while the kernel runs
 *   +0x40 handoff (one.c): x0 = the firmware's device tree, x1 = boot_args, x2 = the kernel's entry; returns x0 = the entry, x1 = the boot_args to start with
 * head.S and pack.py know these places. At +0x18 is the number of this agreement, planckB2, which pack.py looks for. At +0x00 and +0x10 is nothing. */
typedef unsigned int u32; typedef unsigned long u64;
#define R32(a) (*(volatile u32 *)(a))
#define UART 0x1c00030000UL
#define RNG  0x107d208000UL
#define W(r, v) __asm__ volatile("msr " #r ", %0" :: "r"((u64)(v)))
#define RD(r) ({ u64 v; __asm__ volatile("mrs %0, " #r : "=r"(v)); v; })

__asm__(".section .text.head,\"ax\"\n .globl _start\n_start:\n"
        "0: wfe\n b 0b\n nop\n nop\n1: wfe\n b 1b\n .ascii \"planckB2\"\n"
        " ldr x9, =0x41080000\n mov sp, x9\n b enter\n nop\n b secondary\n .ltorg\n .balign 64\n"
        " ldr x9, =0x41080000\n mov sp, x9\n b handoff\n nop\n .ltorg\n");
#include "handoff.c"
int board_config(const u8 *fdt, h32 room, u8 out[16]);                          /* board.c */

static void put(char c) { while (R32(UART + 0x18) & 0x20) ; R32(UART) = c; }
static void puts_(const char *s) { for (; *s; s++) { if (*s == '\n') put('\r'); put(*s); } }
static void hex(const char *n, u64 v) {
    puts_(n); int top = 60; while (top && !(v >> top)) top -= 4;
    for (; top >= 0; top -= 4) put("0123456789abcdef"[(v >> top) & 15]);
}
static void delay_us(u64 us) { u64 t = RD(cntpct_el0) + us * 24; while (RD(cntpct_el0) < t) ; }      /* head.S has set the counter to 24 MHz */

/* The firmware's tree lies below this program and everything that head.S has put down; any other place is not read. */
void handoff(u64 fdt, u64 args) {
    u64 base = *(volatile u64 *)(args + 8), phys = *(volatile u64 *)(args + 16); h32 size = R32(args + 104);
    int ok = fdt >= 0x1000 && fdt < 0x3f000000 && !(fdt & 7);
    const h32 room = 0x3f400000 - fdt < FDT_MAX ? 0x3f400000 - fdt : FDT_MAX; u8 region[16]; const int config = ok && board_config((const u8 *)fdt, room, region);
    int n = hand_off(ok ? (const u8 *)fdt : 0, room, config ? region : 0, (u8 *)(*(volatile u64 *)(args + 96) - base + phys), &size);
    if (n < 0) return;
    R32(args + 104) = size;
    if (n) hex("[macos.img] the bootloader's settings handed on: ", n); else puts_("[macos.img] the firmware's tree has no settings of the bootloader");
    puts_("\n");
}

/* The generator (RNG200): registers and the order of the steps as in NetBSD's rng200.c and rng200reg.h; the bit that switches it on as in OpenBSD's bcm2711_rng.c (CREDITS.md) */
void enter(u64 entry, u64 args) {
    __asm__ volatile("msr daifset, #15");
    hex("\n[launch] EL", (RD(CurrentEL) >> 2) & 3);
    hex(" rng200 was control=", R32(RNG)); hex(" status=", R32(RNG + 0x18));
    R32(RNG) &= ~0x1fffu; R32(RNG + 0x18) = ~0u;
    R32(RNG + 8) |= 1; R32(RNG + 4) |= 1; R32(RNG + 4) &= ~1u; R32(RNG + 8) &= ~1u;
    R32(RNG) = (R32(RNG) & ~0x1fffu) | 1;
    u64 t = 0; while (!(R32(RNG + 0x24) & 0xff) && t < 450000) { delay_us(10); t += 10; }
    hex("\n[launch] rng200 now control=", R32(RNG)); hex(" status=", R32(RNG + 0x18)); hex(" fifo=", R32(RNG + 0x24));
    hex("\n[launch] entry=", entry); hex(" boot_args=", args); hex(" hdr=", R32(args));
    puts_("\n[launch] to EL1\n"); while (R32(UART + 0x18) & 8) ;
    W(cntp_ctl_el0, 0); W(cntv_ctl_el0, 0);
    W(hcr_el2, 1UL << 31); W(cnthctl_el2, 3); W(cntvoff_el2, 0); W(cptr_el2, 0x33ff); W(hstr_el2, 0);
    W(vttbr_el2, 0); W(mdcr_el2, (RD(pmcr_el0) >> 11) & 31); W(vpidr_el2, RD(midr_el1)); W(vmpidr_el2, RD(mpidr_el1));
    W(sctlr_el2, RD(sctlr_el2) & ~0x1000ul);                                    /* as the firmware had it (head.S) */
    W(sctlr_el1, 0x30D00800); W(spsr_el2, 0x3c5); W(elr_el2, entry);
    register u64 x0 __asm__("x0") = args;
    __asm__ volatile("dsb sy\n ic iallu\n tlbi alle1\n dsb sy\n isb\n mov x1, #0\n mov x2, #0\n mov x3, #0\n eret" :: "r"(x0));
    __builtin_unreachable();
}
