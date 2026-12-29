// Copyright 2026 Alex Garcia
// SPDX-License-Identifier: Apache-2.0
//
// counter24: make the Arm system counter of a Raspberry Pi 5 (BCM2712) run at
// 24 MHz instead of 54 MHz, and prove it against the 1 MHz system timer.
//
//   call     bl counter24, at EL2, MMU and data cache off, on ONE core only
//   returns  w0 = 1  the counter was measured at 24 MHz within 0.5 %
//            w0 = 0  it was not; the prescaler is back at 1:1
//   changes  x0 to x12 and the flags; no stack, no memory of its own
//
// The caller still has to tell the kernel about the 24 MHz: CNTFRQ_EL0 goes on
// saying 54 MHz. It is only a note for software, and only the highest
// exception level (EL3 on this machine) can write it
// (Arm ARM, DDI 0487, D12.1.2.1).
//
// Where the facts come from:
//   [QA7]   Raspberry Pi, "BCM2836 ARM-local peripherals" (QA7), rev 3.4
//   [2711]  Raspberry Pi, "BCM2711 ARM Peripherals", 18 January 2022
//   [TF-A]  Arm Trusted Firmware, plat/rpi/rpi5/include (BSD-3-Clause):
//           rpi_hw.h and platform_def.h
//   [forum] forums.raspberrypi.com, posts by Raspberry Pi's own engineers
//   [Arm]   Arm Architecture Reference Manual, DDI 0487
//
// The prescaler is a binary fraction of the input clock [QA7, 3.1.1]:
//   divider = 2^31 / prescaler, so 0x80000000 is 1:1, and 0 stops the counter.
//   Wanted: 54 MHz / 24 MHz = 2.25, so 2^31 / 2.25 = 954437176.89,
//   rounded to 954437177 = 0x38E38E39: 24000000.0028 Hz.
//   (QA7 4.3 prints the fraction upside down. Its own example in 3.1.1, 19.2
//   gives 0x06AAAAAB, settles it, and the measurement below would notice.)

        .balign 4
counter24:
        // x0 = the prescaler, 0x10_7C28_0008: RPI4_LOCAL_CONTROL_PRESCALER in
        // [TF-A] rpi_hw.h; offset 8 is "Core timer prescaler" in [QA7, 4].
        movz    x0, #0x0010, lsl #32
        movk    x0, #0x7c28, lsl #16
        movk    x0, #0x0008

        // x1 = the low word of the 1 MHz timer, 0x10_7C00_3004. Block at
        // 0x3000 and CLO at offset 4: [2711, chapter 10]. The address as the
        // BCM2712's cores see it: only in [forum, t=395357], where an engineer
        // reads this very address on a BCM2712 and it counts.
        movz    x1, #0x0010, lsl #32
        movk    x1, #0x7c00, lsl #16
        movk    x1, #0x3004

        mov     w11, #20000             // the span: 20 ms in microseconds
        movz    w12, #0x000e, lsl #16   // the most ticks to wait for: 960000,
        movk    w12, #0xa600            // twice the 480000 that 20 ms must give

        // Set the prescaler. The barriers keep accesses to different
        // peripherals in order [2711, 1.3]. With the MMU off these accesses
        // are Device-nGnRnE anyway [Arm, D8.2.12.1].
        movz    w2, #0x38e3, lsl #16
        movk    w2, #0x8e39             // 0x38E38E39, 54 MHz to 24 MHz
        dsb     sy
        str     w2, [x0]
        dsb     sy

        // The start: first the timer, then the counter. DSB and ISB stop the
        // counter from being read before the timer's value has arrived
        // [Arm, D12.2.1]. Every later pair is read in the same way, so the
        // delay between the two readings cancels out.
        ldr     w3, [x1]                // w3 = timer at the start
        dsb     sy
        isb
        mrs     x4, cntpct_el0          // x4 = counter at the start
        mov     x5, x4                  // x5 = counter as last seen
        mov     w6, #0x10000            // w6 = turns left without a tick

.Lcounter24_turn:
        ldr     w7, [x1]
        dsb     sy
        isb
        mrs     x8, cntpct_el0
        sub     w9, w7, w3              // w9 = microseconds gone; right even
                                        // if the 32-bit timer wraps around
        sub     x10, x8, x4             // x10 = ticks gone
        cmp     w9, w11
        b.hs    .Lcounter24_judge       // 20 ms are over

        // First limit, for a timer that stands still: 960000 ticks. That is
        // 40 ms at 24 MHz. A counter that gets there within 20 ms of the timer
        // runs at 48 MHz or more, which is wrong as well.
        cmp     x10, x12
        b.hi    .Lcounter24_wrong

        // Second limit, if the counter stands still too: 65536 turns in a row
        // without a tick. Even if a turn took one single clock of a 2.4 GHz
        // core, that would be 27 us, in which 24 MHz gives 655 ticks.
        cmp     x8, x5
        mov     x5, x8
        b.ne    .Lcounter24_ticked
        subs    w6, w6, #1
        b.ne    .Lcounter24_turn
        b       .Lcounter24_wrong
.Lcounter24_ticked:
        mov     w6, #0x10000
        b       .Lcounter24_turn

        // Right if |ticks - 24 * us| <= 0.5 % of 24 * us, in whole numbers:
        // |ticks - 24 * us| * 25 <= 3 * us. For 20000 us: 480000 +- 2400.
        // It uses the microseconds really gone, so a late last turn does no
        // harm. The timer's step of 1 us is 24 ticks here, 0.005 %.
.Lcounter24_judge:
        mov     w2, #24
        umull   x2, w9, w2              // x2 = the ticks there should be
        subs    x10, x10, x2
        cneg    x10, x10, mi            // x10 = how far off, without its sign
        mov     w2, #25
        mul     x10, x10, x2
        add     x9, x9, x9, lsl #1      // 3 * us (the top half of x9 is 0)
        cmp     x10, x9
        b.hi    .Lcounter24_wrong
        mov     w0, #1
        ret

        // Not proved: back to 1:1, 0x80000000 [QA7, 3.1.1].
.Lcounter24_wrong:
        movz    w2, #0x8000, lsl #16
        dsb     sy
        str     w2, [x0]
        dsb     sy
        isb
        mov     w0, #0
        ret
