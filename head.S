/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0
 * head.S: the beginning of macos.img, which the Raspberry Pi's firmware loads and starts as it does with any 64-bit kernel (config.txt: kernel=macos.img): EL2, MMU and caches off, anywhere in memory below what it fills.
 * It puts every piece where pack.py laid it out, checks each one's CRC-32, clears the gaps, sets the system counter to 24 MHz (counter24.S) and goes on in planckBoot (launch.c at +0x40, one.c), then in the kernel (+0x20).
 * If a piece is damaged, or the counter does not run at 24 MHz, planckBoot says so on the screen, too: it is called with a number in place of the boot arguments. Only if planckBoot itself is damaged, the serial line alone says it.
 * The table behind it: "MACOSIMG", u32 pieces, u32 gaps, u64 entry, u64 boot arguments; pieces {to, from this head, size, crc}, gaps {from, to}, all u64. Sizes are multiples of 32. */
#define UART 0x1c00030000
#define PLANCKBOOT 0x41000000
        .text
        .globl _start
_start:
head:   msr     daifset, #15
        mov     x28, x0                         /* the firmware's device tree, for planckBoot */
        adr     x19, head                       /* local: the file is never linked */
        adr     x20, table
        adr     x0, hello
        bl      say
        ic      iallu                           /* instructions through their cache: everything that goes over the memory is ten times as quick. Data stays without one */
        dsb     sy
        mrs     x0, sctlr_el2
        orr     x0, x0, #0x1000
        msr     sctlr_el2, x0
        isb
        ldp     w21, w22, [x20, #8]             /* pieces, gaps */
        ldp     x23, x24, [x20, #16]            /* entry, boot arguments */
        add     x25, x20, #32                   /* where the table is read */
        mov     x26, #0                         /* damaged pieces */
        mov     x27, #0                         /* this piece's number */
        mov     x18, #0                         /* the first piece, planckBoot, is damaged */

next:   cbz     w21, sums
        ldp     x1, x2, [x25], #16              /* to, from */
        ldp     x3, x4, [x25], #16              /* size, crc */
        add     x2, x2, x19
        add     x6, x2, x3
        mov     w5, #-1
copy:   ldp     x7, x8, [x2], #16
        ldp     x9, x10, [x2], #16
        crc32x  w5, w5, x7
        crc32x  w5, w5, x8
        crc32x  w5, w5, x9
        crc32x  w5, w5, x10
        stp     x7, x8, [x1], #16
        stp     x9, x10, [x1], #16
        cmp     x2, x6
        b.lo    copy
        mvn     w5, w5
        cmp     w5, w4
        b.eq    whole
        add     x26, x26, #1
        cbnz    x27, 1f
        mov     x18, #1
1:      cmp     x26, #64                        /* no more lines than that; the number at the end is whole */
        b.hi    whole
        adr     x0, piece
        bl      say
        mov     x0, x27
        bl      hex
whole:  add     x27, x27, #1
        sub     w21, w21, #1
        b       next

sums:   adr     x0, count
        bl      say
        mov     x0, x26
        bl      hex
        adr     x0, of
        bl      say
        mov     x0, x27
        bl      hex
        adr     x0, line
        bl      say
        cbnz    x26, bad

gap:    cbz     w22, filled
        ldp     x1, x6, [x25], #16
clear:  cmp     x1, x6
        b.hs    2f
        stp     xzr, xzr, [x1], #16
        stp     xzr, xzr, [x1], #16
        b       clear
2:      sub     w22, w22, #1
        b       gap

filled: adr     x0, good
        bl      say
        /* 24 MHz, as on Apple silicon: Apple's Swift runtime counts on it, and pack.py writes it into the trees. The next reset takes it back */
        bl      counter24
        cbz     w0, slow
        adr     x0, timer
        bl      say
        dsb     sy
        ic      iallu
        dsb     sy
        isb
        mov     x0, x28
        mov     x1, x24
        mov     x2, x23
        ldr     x9, =(PLANCKBOOT + 0x40)        /* one.c, handoff(): it answers which kernel starts, by its entry and its boot arguments */
        blr     x9
        dsb     sy
        ldr     x9, =(PLANCKBOOT + 0x20)        /* launch.c, enter() */
        br      x9

slow:   adr     x0, other
        bl      say
        mov     x1, #1
        b       tell
bad:    adr     x0, wrong
        bl      say
        mov     x1, #0
        cbnz    x18, stop
tell:   dsb     sy                              /* one.c, handoff(): 0, the image is damaged; 1, the counter. It does not come back */
        ic      iallu
        dsb     sy
        isb
        mov     x0, x28
        ldr     x9, =(PLANCKBOOT + 0x40)
        blr     x9
stop:   wfe
        b       stop

/* x0 to x4 and the flags are lost in both */
hex:    mov     w3, #28                         /* eight digits of w0 */
        ldr     x1, =UART
3:      lsr     w2, w0, w3
        and     w2, w2, #15
        cmp     w2, #10
        add     w4, w2, #'0'
        add     w2, w2, #('a' - 10)
        csel    w2, w4, w2, lo
4:      ldr     w4, [x1, #0x18]                 /* room in the queue? */
        tbnz    w4, #5, 4b
        str     w2, [x1]
        subs    w3, w3, #4
        b.pl    3b
        ret
say:    ldr     x1, =UART
5:      ldrb    w2, [x0], #1
        cbz     w2, 7f
6:      ldr     w4, [x1, #0x18]
        tbnz    w4, #5, 6b
        str     w2, [x1]
        b       5b
7:      ret

#include "counter24.S"

hello:  .asciz  "\r\n[macos.img] started by the firmware\r\n"
good:   .asciz  "[macos.img] all pieces in place\r\n"
timer:  .asciz  "[macos.img] system counter at 24 MHz\r\n"
other:  .asciz  "[macos.img] the system counter did not go to 24 MHz: stopped\r\n"
piece:  .asciz  "\r\n[macos.img] damaged: piece 0x"
wrong:  .asciz  "[macos.img] a piece is damaged: stopped\r\n"
count:  .asciz  "\r\n[macos.img] damaged pieces: 0x"
of:     .asciz  " of 0x"
line:   .asciz  "\r\n"
        .balign 4
        .ltorg
        .balign 64
table:
