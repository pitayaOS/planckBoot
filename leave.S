// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0
// leave: the last step into the kernel, the same for every core. Called at EL2, MMU off: x0 = where the kernel wants the core, x1 = what it gets in x0.
// leave_at: the same, with the level in x2: 0, EL1h; else EL2h. For a kernel that goes on from its image on the drive (hibernate.c), whose entry has the same mark.
// The kernel is entered at EL2h if it has the mark for it, "XNUatEL2" in the page of its entry (x0 & ~0xfff, + 8), and kernel_level is 2; otherwise at EL1h.
// kernel_level (launch.c) is set before the first core leaves, so all cores go to the same level. No stack, and no other memory.
        .text
        .globl  leave
        .globl  leave_at
        .balign 16
leave:
        ldr     x9, =kernel_level
        ldr     w9, [x9]
        bic     x10, x0, #0xfff
        ldr     x10, [x10, #8]
        ldr     x11, mark
        cmp     w9, #2
        ccmp    x10, x11, #0, eq
        cset    x2, eq
leave_at:
        msr     daifset, #15
        mov     x12, x2
        mov     x9, #(1 << 31)          // EL1 is AArch64; nothing trapped
        msr     hcr_el2, x9
        mov     x9, #3                  // EL1 may use the physical timer and counter
        msr     cnthctl_el2, x9
        msr     cntvoff_el2, xzr
        mov     x9, #0x33ff
        msr     cptr_el2, x9
        msr     hstr_el2, xzr
        msr     vttbr_el2, xzr
        msr     cntp_ctl_el0, xzr
        msr     cntv_ctl_el0, xzr
        mrs     x9, pmcr_el0
        ubfx    x9, x9, #11, #5
        msr     mdcr_el2, x9
        mrs     x9, midr_el1
        msr     vpidr_el2, x9
        mrs     x9, mpidr_el1
        tst     x9, #0xff               // QEMU counts cores in the lowest byte, the Pi and this kernel in the next
        b.eq    1f
        ubfiz   x10, x9, #8, #8
        bic     x9, x9, #0xffff
        orr     x9, x9, x10
1:      msr     vmpidr_el2, x9          // at EL2 the kernel reads this register itself
        ldr     w9, =0x30D00800
        msr     sctlr_el1, x9
        dsb     sy
        ic      iallu
        tlbi    alle1
        tlbi    alle2
        dsb     sy
        isb
        mov     x11, x0
        mov     x0, x1
        mov     x1, #0
        mov     x2, #0
        mov     x3, #0
        cbz     x12, 2f
        msr     spsel, #1
        br      x11
2:      mov     x9, #0x3c5              // EL1h, all exceptions masked
        msr     spsr_el2, x9
        msr     elr_el2, x11
        isb
        eret
        .balign 8
mark:   .ascii  "XNUatEL2"              // whoever puts a kernel and planckBoot together can look for these eight bytes in both
        .ltorg
