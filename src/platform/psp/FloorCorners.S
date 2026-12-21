# SPDX-License-Identifier: GPL-2.0-or-later
#
# The 3D view's floors and ceilings, corner by corner (render/hw/hw_scene's
# drawPlane, for a textured flat neither turned nor at a fixed light): each
# corner's vertex worked out as the C++ loop works it out, the same
# operations in the same order on the same single floats, so the same 24
# bytes, but in fewer instructions:
#
#   u     = (x + xoffs) * (1/64)          (the same as / 64: a power of two)
#   v     = (yoffs - y) * (1/64)
#   level = startmap - falloff
#   b     = trunc((32 - level) * 255 * (1/32)), between 7 and 255
#   color = 0xff000000 | b << 16 | b << 8 | b
#
# The C++ clamps level to 0..31 first, with two compares and branches, and
# waits after each compare. Here b is clamped instead, with the Allegrex's
# own min and max: the same answer, as b falls as level rises, and is 255 at
# level 0 and 7 at level 31 (a level below 0 gives 255 or more, one above 31
# 7 or less). No piece fields read again at each corner (the C++ does, not
# knowing that the vertices written are not the piece).
#
#   void hw_floor_corners(const FloorCornersJob* job);
#
# The job (FloorCornersJob, hw_scene.cpp: its offsets checked there):
#    0  Vertex3D*   out      (u, v, color, x, y, z: 24 bytes each)
#    4  Point*      points   (x, y: 8 bytes each)
#    8  float*      falloff  (one a corner)
#   12  int         count
#   16  float       xoffs
#   20  float       yoffs
#   24  float       z
#   28  float       startmap
#
# Only the caller-saved registers are used (a0, t0-t7, v0, v1, $f0-$f19):
# no stack.

	.set	noreorder
	.set	noat

	.section .rodata
	.align	2
kConstants:
	.float	0.015625	# 1/64
	.float	32.0		# NUMCOLORMAPS
	.float	255.0
	.float	0.03125		# 1/32

	.text
	.align	2
	.globl	hw_floor_corners
	.type	hw_floor_corners, @function
	.ent	hw_floor_corners
hw_floor_corners:
	lw	$t3, 12($a0)		# count
	lw	$t0, 0($a0)		# out
	blez	$t3, 2f
	lw	$t1, 4($a0)		# points (delay slot)
	lw	$t2, 8($a0)		# falloff
	lwc1	$f12, 16($a0)		# xoffs
	lwc1	$f13, 20($a0)		# yoffs
	lwc1	$f14, 24($a0)		# z
	lwc1	$f15, 28($a0)		# startmap
	lui	$t4, %hi(kConstants)
	addiu	$t4, $t4, %lo(kConstants)
	lwc1	$f16, 0($t4)		# 1/64
	lwc1	$f17, 4($t4)		# 32
	lwc1	$f18, 8($t4)		# 255
	lwc1	$f19, 12($t4)		# 1/32
	li	$t5, 255
	li	$t6, 7
	lui	$t7, 0xff00
1:
	lwc1	$f4, 0($t1)		# x
	lwc1	$f5, 4($t1)		# y
	lwc1	$f6, 0($t2)		# falloff
	add.s	$f0, $f4, $f12		# x + xoffs
	sub.s	$f1, $f13, $f5		# yoffs - y
	sub.s	$f2, $f15, $f6		# level = startmap - falloff
	mul.s	$f0, $f0, $f16		# u
	mul.s	$f1, $f1, $f16		# v
	sub.s	$f2, $f17, $f2		# 32 - level
	swc1	$f4, 12($t0)		# x
	mul.s	$f2, $f2, $f18		# * 255
	swc1	$f5, 16($t0)		# y
	mul.s	$f2, $f2, $f19		# * (1/32)
	swc1	$f14, 20($t0)		# z
	trunc.w.s $f2, $f2
	swc1	$f0, 0($t0)		# u
	swc1	$f1, 4($t0)		# v
	mfc1	$v0, $f2
	addiu	$t1, $t1, 8
	addiu	$t2, $t2, 4
	min	$v0, $v0, $t5		# b: 255 at most
	max	$v0, $v0, $t6		# and 7 at least
	sll	$v1, $v0, 8
	or	$v1, $v1, $v0
	sll	$v0, $v0, 16
	or	$v0, $v0, $v1
	or	$v0, $v0, $t7
	addiu	$t3, $t3, -1
	sw	$v0, 8($t0)		# color
	bgtz	$t3, 1b
	addiu	$t0, $t0, 24		# (delay slot)
2:
	jr	$ra
	nop
	.end	hw_floor_corners
	.size	hw_floor_corners, .-hw_floor_corners
