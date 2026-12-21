# SPDX-License-Identifier: GPL-2.0-or-later
#
# PspRenderer3D::drawPolygon's work for each polygon, in MIPS: the same
# single-float operations in the same order as the C++ it replaces, so the
# same decisions and the same bytes, in fewer instructions.
#
# hw_polygon_test(job): the view planes the bounds did not settle (job's
# mask, a bit a plane, 0 to 4), each against every corner:
#
#     inside = ((px * x + py * y) + pz * z) + pd >= 0
#
# none inside one plane: -1 (dropped; the C++ returned at the first such
# plane, the answer the same). Else the planes the polygon crosses (some
# corners in, some out) as a mask, and the corners' smallest u and v in the
# job (u < smallest ? u : smallest, from the first corner on: std::min's
# ties). Counting without a branch of its own: a branch-likely, its delay
# slot the count, both ways going on to the next corner.
#
#     job:  0  const Vertex3D* vertices  (u, v, color, x, y, z: 24 bytes)
#           4  int             count     (3 or more)
#           8  const Plane*    planes    (x, y, z, d: 16 bytes; 5 of them)
#          12  unsigned        mask
#          16  float           minU      (out)
#          20  float           minV      (out)
#
# hw_copy_shifted(job): the corners copied, u and v less the shifts:
#
#     job:  0  Vertex3D*       out
#           4  const Vertex3D* in
#           8  int             count
#          12  float           shiftU
#          16  float           shiftV
#
# Only the caller-saved registers are used: no stack.

	.set	noreorder
	.set	noat

	.text
	.align	2
	.globl	hw_polygon_test
	.type	hw_polygon_test, @function
	.ent	hw_polygon_test
hw_polygon_test:
	lw	$t0, 0($a0)		# vertices
	lw	$t1, 4($a0)		# count
	lw	$t2, 8($a0)		# planes
	lw	$t3, 12($a0)		# mask
	move	$v0, $zero		# crossing
	mtc1	$zero, $f19		# 0.0
	move	$t4, $zero		# the plane's number
	li	$t9, 5
1:					# each plane
	andi	$t5, $t3, 1
	beqz	$t5, 4f			# settled by the bounds: not tested
	srl	$t3, $t3, 1		# (delay slot: the next plane's bit)
	lwc1	$f12, 0($t2)		# px
	lwc1	$f13, 4($t2)		# py
	lwc1	$f14, 8($t2)		# pz
	lwc1	$f15, 12($t2)		# pd
	move	$t6, $t0
	move	$t7, $t1
	move	$t8, $zero		# corners inside
2:					# each corner
	lwc1	$f0, 12($t6)		# x
	lwc1	$f1, 16($t6)		# y
	lwc1	$f2, 20($t6)		# z
	mul.s	$f0, $f12, $f0
	mul.s	$f1, $f13, $f1
	mul.s	$f2, $f14, $f2
	add.s	$f0, $f0, $f1
	add.s	$f0, $f0, $f2
	add.s	$f0, $f0, $f15
	addiu	$t7, $t7, -1
	c.le.s	$f19, $f0		# 0 <= distance
	addiu	$t6, $t6, 24		# (between the compare and its branch)
	bc1tl	3f
	addiu	$t8, $t8, 1		# (likely: only when inside)
3:
	bgtz	$t7, 2b
	nop
	beqz	$t8, 9f			# none inside: dropped
	nop
	beq	$t8, $t1, 4f		# all inside: not crossed
	li	$t5, 1			# (delay slot)
	sllv	$t5, $t5, $t4
	or	$v0, $v0, $t5
4:
	addiu	$t4, $t4, 1
	bne	$t4, $t9, 1b
	addiu	$t2, $t2, 16		# (delay slot: the next plane)

	# The smallest u and v.
	lwc1	$f3, 0($t0)		# u of the first
	lwc1	$f4, 4($t0)		# v of the first
	addiu	$t6, $t0, 24
	addiu	$t7, $t1, -1
5:
	lwc1	$f0, 0($t6)		# u
	lwc1	$f1, 4($t6)		# v
	addiu	$t7, $t7, -1
	c.lt.s	$f0, $f3		# u < smallest
	addiu	$t6, $t6, 24
	bc1tl	6f
	mov.s	$f3, $f0
6:
	c.lt.s	$f1, $f4		# v < smallest
	nop
	bc1tl	7f
	mov.s	$f4, $f1
7:
	bgtz	$t7, 5b
	nop
	swc1	$f3, 16($a0)
	jr	$ra
	swc1	$f4, 20($a0)		# (delay slot)
9:
	jr	$ra
	li	$v0, -1			# (delay slot)
	.end	hw_polygon_test
	.size	hw_polygon_test, .-hw_polygon_test

	.align	2
	.globl	hw_copy_shifted
	.type	hw_copy_shifted, @function
	.ent	hw_copy_shifted
hw_copy_shifted:
	lw	$t0, 0($a0)		# out
	lw	$t1, 4($a0)		# in
	lw	$t2, 8($a0)		# count
	lwc1	$f12, 12($a0)		# shiftU
	lwc1	$f13, 16($a0)		# shiftV
1:
	lwc1	$f0, 0($t1)		# u
	lwc1	$f1, 4($t1)		# v
	lw	$t3, 8($t1)		# color
	lw	$t4, 12($t1)		# x
	lw	$t5, 16($t1)		# y
	lw	$t6, 20($t1)		# z
	sub.s	$f0, $f0, $f12
	sub.s	$f1, $f1, $f13
	sw	$t3, 8($t0)
	sw	$t4, 12($t0)
	sw	$t5, 16($t0)
	sw	$t6, 20($t0)
	addiu	$t2, $t2, -1
	addiu	$t1, $t1, 24
	swc1	$f0, 0($t0)
	swc1	$f1, 4($t0)
	bgtz	$t2, 1b
	addiu	$t0, $t0, 24		# (delay slot)
	jr	$ra
	nop
	.end	hw_copy_shifted
	.size	hw_copy_shifted, .-hw_copy_shifted
