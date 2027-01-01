/* SPDX-License-Identifier: GPL-3.0-only */
SECTIONS { . = 0x8C020000; .text : { *(.start) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) } /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) } }
