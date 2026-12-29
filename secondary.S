// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0
// Where PSCI CPU_ON starts cores 1 to 3 (psci-entry-addr): at EL2, MMU and caches off, x0 = where the kernel wants them at EL1h.
// The same EL2 state as launch.c gives core 0. No stack, no memory but its own literals, position independent.
        .text
        .globl  secondary
        .balign 16
secondary:
        msr     daifset, #15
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
1:      msr     vmpidr_el2, x9
        ldr     w9, =0x30D00800
        msr     sctlr_el1, x9
        mov     x9, #0x3c5
        msr     spsr_el2, x9
        msr     elr_el2, x0
        dsb     sy
        ic      iallu
        tlbi    alle1
        dsb     sy
        isb
        eret
        .ltorg
