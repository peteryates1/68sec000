	.data
	.globl	_tenth
_tenth:
	.dc.l	$cccccd3d
	.globl	_ten
_ten:
	.dc.l	$a0000044
	.globl	_big
_big:
	.dc.l	$9502f962
	.globl	_small
_small:
	.dc.l	$dbe6ff1f
	.globl	_half
_half:
	.dc.l	$80000040
	.globl	_msg
_msg:
	.dc.l	L0
L1:
	.dc.w	1
	.dc.w	2
	.dc.w	3
	.dc.w	5
	.dc.w	8
	.dc.w	13
	.dc.w	21
	.dc.w	34
	.dc.w	55
	.dc.w	89
	.globl	_lv
_lv:
	.dc.l	100000
	.globl	_uc
_uc:
	.dc.b	200
	.bss
	.globl	_fp
	.comm	_fp,4
	.text
_sum:
	link	a6,#0
	movem.l	d3/d4/d5,-(sp)
	move.l	8(a6),d5
	move.w	12(a6),d3
	clr.w	d4
L5:
	move.w	d3,d0
	subq.w	#1,d3
	tst.w	d0
	ble	L6
	move.l	d5,d0
	addq.l	#2,d5
	move.l	d0,a0
	add.w	(a0),d4
	bra	L5
L6:
	move.w	d4,d0
	movem.l	(sp)+,d3/d4/d5
	unlk	a6
	rts
	.text
	.globl	_lmath
_lmath:
	link	a6,#0
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	lmul
	addq.w	#8,sp
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	ldiv
	addq.w	#8,sp
	add.l	(sp)+,d0
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	lrem
	addq.w	#8,sp
	move.l	(sp)+,d1
	sub.l	d0,d1
	move.l	8(a6),d0
	asl.l	#3,d0
	add.l	d0,d1
	move.l	12(a6),d0
	asr.l	#2,d0
	sub.l	d0,d1
	move.l	d1,d0
	unlk	a6
	rts
	.text
	.globl	_classify
_classify:
	link	a6,#0
	move.w	8(a6),d0
	cmp.w	#-1,d0
	beq	L16
	cmp.w	#97,d0
	beq	L15
	cmp.w	#101,d0
	beq	L15
	cmp.w	#105,d0
	beq	L15
	cmp.w	#111,d0
	beq	L15
	cmp.w	#117,d0
	beq	L15
	cmp.w	#1000,d0
	beq	L17
	cmp.w	#48,8(a6)
	blt	L19
	cmp.w	#57,8(a6)
	bgt	L19
	moveq	#1,d0
L20:
	tst.w	d0
	beq	L21
	moveq.l	#3,d0
L22:
	ext.w	d0
L12:
	unlk	a6
	rts
L21:
	moveq.l	#0,d0
	bra	L22
L19:
	clr	d0
	bra	L20
L17:
	moveq.l	#2,d0
	bra	L12
L15:
	moveq.l	#1,d0
	bra	L12
L16:
	moveq.l	#-1,d0
	bra	L12
	.text
	.globl	_fmath
_fmath:
	link	a6,#0
	move.l	#$a0000042,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	fpcmp
	addq.w	#8,sp
	sgt	d1
	and.w	#1,d1
	beq	L26
	move.l	8(a6),d0
L27:
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	fpdiv
	addq.w	#8,sp
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	fpmul
	addq.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpadd
	addq.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpsub
	addq.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpadd
	unlk	a6
	rts
L26:
	move.l	12(a6),d0
	bra	L27
	.bss
L31:	.ds.w	7
	.text
	.globl	_move
_move:
	link	a6,#0
	move.l	d3,-(sp)
	move.l	8(a6),d3
	move.l	d3,a0
	lea	L31,a1
	moveq.l	#6,d0
L32:
	move.w	(a0)+,(a1)+
	dbra	d0,L32
	move.l	d3,a0
	move.w	12(a6),d0
	add.w	d0,(a0)
	move.l	d3,a0
	move.l	d3,a1
	move.w	(a1),d0
	muls	(a0),d0
	ext.l	d0
	move.l	d3,a0
	sub.l	4(a0),d0
	move.l	d3,a0
	move.w	d0,2(a0)
	move.l	d3,a0
	move.b	#109,8(a0)
	move.l	#L31,d0
	move.l	(sp)+,d3
	unlk	a6
	rts
	.data
L0:	.dc.b	$68,$65,$6c,$6c,$6f,$2c,$20,$77,$6f,$72,$6c
	.dc.b	$64,$a
	.dc.b	0
	.text
	.globl	_main
_main:
	link	a6,#-62
	movem.l	d3/d4/d5/d6,-(sp)
	move.w	#3,-14(a6)
	move.w	#4,-12(a6)
	move.l	_lv,-10(a6)
	move.w	#2,-(sp)
	pea	-14(a6)
	jsr	_move
	addq.w	#6,sp
	move.l	#305419896,-18(a6)
	moveq.l	#5,d0
	and	#$7,d0
	move	-20(a6),d1
	and	#$fff8,d1
	or	d0,d1
	move	d1,-20(a6)
	move.w	-16(a6),d0
	and.w	#31,d0
	and	#$1f,d0
	lsl	#3,d0
	move	-20(a6),d1
	and	#$ff07,d1
	or	d0,d1
	move	d1,-20(a6)
	clr.w	d0
	move.b	_uc,d0
	lsl	#8,d0
	move	-20(a6),d1
	and	#$ff,d1
	or	d0,d1
	move	d1,-20(a6)
	clr.w	d3
	moveq.l	#9,d4
L36:
	move.w	d3,d0
	cmp.w	d4,d0
	bge	L38
	move.w	d3,d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a0
	move.w	(a0),d6
	move.w	d4,d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a0
	move.w	d3,d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a1
	move.w	(a0),(a1)
	move.w	d4,d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a0
	move.w	d6,(a0)
	addq.w	#1,d3
	subq.w	#1,d4
	bra	L36
L38:
	lea	-58(a6),a0
	move.l	a0,d5
	clr.w	d3
L39:
	move.w	d3,d0
	ext.l	d0
	add.l	_msg,d0
	move.l	d0,a0
	tst.b	(a0)
	beq	L41
	lea	-27(a6),a0
	move.l	d5,d0
	cmp.l	a0,d0
	bcc	L41
	move.w	d3,d0
	ext.l	d0
	add.l	_msg,d0
	move.l	d0,a0
	move.b	(a0),d0
	ext.w	d0
	move.w	d3,d1
	and.w	#1,d1
	beq	L42
	moveq.l	#32,d1
L43:
	ext.w	d1
	eor.w	d1,d0
	move.l	d5,d1
	addq.l	#1,d5
	move.l	d1,a0
	move.b	d0,(a0)
	addq.w	#1,d3
	bra	L39
L42:
	moveq.l	#0,d1
	bra	L43
L41:
	move.l	d5,a0
	clr.b	(a0)
	move.l	#_classify,_fp
	cmp.w	#1,8(a6)
	ble	L44
	move.l	10(a6),a0
	move.l	4(a0),a0
	move.b	(a0),d0
L45:
	ext.w	d0
	move.w	d0,-(sp)
	move.l	_fp,a0
	jsr	(a0)
	addq.w	#2,sp
	move.w	d0,d3
	move.l	_big,-(sp)
	move.l	_ten,-(sp)
	move.l	_tenth,-(sp)
	jsr	_fmath
	addq.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpcmp
	addq.w	#8,sp
	slt	d1
	and.w	#1,d1
	bne	L47
	move.l	_small,-(sp)
	move.l	_half,-(sp)
	jsr	fpcmp
	addq.w	#8,sp
	sgt	d1
	and.w	#1,d1
	beq	L48
L47:
	move.w	#10,-(sp)
	move.l	#L1,-(sp)
	jsr	_sum
	addq.w	#6,sp
	move.w	d0,-(sp)
	move.l	#7,-(sp)
	move.l	_lv,-(sp)
	jsr	_lmath
	addq.w	#8,sp
	add.w	(sp)+,d0
	move	-20(a6),d1
	and	#$7,d1
	add.w	d1,d0
	move	-20(a6),d1
	lsr	#8,d1
	and	#$ff,d1
	add.w	d1,d0
	move.b	-15(a6),d1
	ext.w	d1
	add.w	d1,d0
	add.w	d0,d3
L48:
	move.w	d3,d0
	asr.w	#1,d0
	move.w	d0,d3
	cmp.w	#100,d3
	ble	L50
	move.w	d3,d0
	and.w	#64,d0
	beq	L48
L50:
	cmp.w	#42,d3
	bne	L52
	pea	-14(a6)
	jsr	_other
	addq.w	#4,sp
L35:
	movem.l	(sp)+,d3/d4/d5/d6
	unlk	a6
	rts
L52:
	cmp.w	#3,d6
	scs	d0
	and.w	#1,d0
	bra	L35
L44:
	moveq.l	#120,d0
	bra	L45
