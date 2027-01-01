! SPDX-License-Identifier: GPL-3.0-only
! Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
	.section .start, "ax"
	.globl _start
_start:
	mov.l	status, r0
	ldc	r0, sr
	mov.l	stack, r15
	mov.l	mode, r0
	lds	r0, fpscr
	mov.l	entry, r0
	jmp	@r0
	nop
	.align	2
status:	.long	0x400000F0
stack:	.long	0x8C01E000
mode:	.long	0x00040001
entry:	.long	Main
