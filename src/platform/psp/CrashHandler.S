# SPDX-License-Identifier: GPL-2.0-or-later
#
# The kernel's handler for a fault no other takes (PspCrash.cpp,
# KernelCall.c's kexceptionwatch): in kernel mode, the registers put in
# g_crashRegisters (r0..r31, then EPC, BadVAddr, Cause, Status), and the
# faulting thread sent on to crashFault, as it was (its mode, its stack).
# As pspsdk's libpspdebug does it. (The kernel comes here with v0 and v1
# kept in the coprocessor's registers 4 and 5.)
#
	.set noreorder
	.set noat

	.section .text
	.global crashExceptionHandler
	.ent crashExceptionHandler
crashExceptionHandler:
	nop
	nop
	lui	$v0, %hi(g_crashRegisters)
	addiu	$v0, $v0, %lo(g_crashRegisters)
	sw	$zero, 0($v0)
	sw	$at, 4($v0)
	cfc0	$at, $4
	sw	$at, 8($v0)
	cfc0	$at, $5
	sw	$at, 12($v0)
	sw	$a0, 16($v0)
	sw	$a1, 20($v0)
	sw	$a2, 24($v0)
	sw	$a3, 28($v0)
	sw	$8, 32($v0)
	sw	$9, 36($v0)
	sw	$10, 40($v0)
	sw	$11, 44($v0)
	sw	$12, 48($v0)
	sw	$13, 52($v0)
	sw	$14, 56($v0)
	sw	$15, 60($v0)
	sw	$16, 64($v0)
	sw	$17, 68($v0)
	sw	$18, 72($v0)
	sw	$19, 76($v0)
	sw	$20, 80($v0)
	sw	$21, 84($v0)
	sw	$22, 88($v0)
	sw	$23, 92($v0)
	sw	$24, 96($v0)
	sw	$25, 100($v0)
	sw	$26, 104($v0)
	sw	$27, 108($v0)
	sw	$28, 112($v0)
	sw	$29, 116($v0)
	sw	$30, 120($v0)
	sw	$31, 124($v0)
	mfc0	$v1, $14
	sw	$v1, 128($v0)
	mfc0	$v1, $8
	sw	$v1, 132($v0)
	mfc0	$v1, $13
	sw	$v1, 136($v0)
	mfc0	$v1, $12
	sw	$v1, 140($v0)
	lui	$v0, %hi(crashFault)
	addiu	$v0, $v0, %lo(crashFault)
	mtc0	$v0, $14
	nop
	nop
	eret
	nop
	.end crashExceptionHandler

	.section .bss
	.balign 64
	.global g_crashRegisters
g_crashRegisters:
	.space 38 * 4
