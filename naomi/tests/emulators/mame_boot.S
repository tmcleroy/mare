! SPDX-License-Identifier: GPL-3.0-only
! Copyright (C) 2026 Tommy McLeroy. Part of naomicomp.
! A boot ROM that waits for mame.lua to say the scene is in memory, then starts the player
	.section .start, "ax"
	.globl _start
_start:
	mova	flag, r0
	mov.l	@r0, r1
	mov.l	word, r2
wait:	mov.l	@r1, r0
	cmp/eq	r0, r2
	bf	wait
	mov.l	entry, r0
	jmp	@r0
	nop
	.align	2
flag:	.long	0xAC01FFF0
word:	.long	0x474F474F
entry:	.long	0xAC010000
