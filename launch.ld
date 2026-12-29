/* Copyright 2026 Alex Garcia
 * SPDX-License-Identifier: Apache-2.0 */
ENTRY(_start)
SECTIONS { . = 0x41000000; .text : { *(.text.head) *(.text*) *(.rodata*) } .data : { *(.data*) *(.bss*) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
