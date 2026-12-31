// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0
// Where PSCI CPU_ON starts cores 1 to 3 (psci-entry-addr): at EL2, MMU and caches off, x0 = where the kernel wants them, and it stays in x0.
        .text
        .globl  secondary
        .balign 16
secondary:
        mov     x1, x0
        b       leave
