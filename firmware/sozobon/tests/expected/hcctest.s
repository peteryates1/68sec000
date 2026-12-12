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
	bra	L3
L2:
;var	4	8	_a
	move.w	12(a6),d3
;reg	2	d3	_n
;reg	2	d4	_s
	clr.w	d4
L5:
	move.w	d3,d0
	sub.w	#1,d3
	tst.w	d0
	ble	L6
	move.l	8(a6),d0
	add.l	#2,8(a6)
	move.l	d0,a0
	add.w	(a0),d4
	bra	L5
L6:
	move.w	d4,d0
	bra	L4
L4:
	movem.l	(sp)+,d3-d4
	unlk	a6
	rts
L3:
	link	a6,#-0
	movem.l	d3-d4,-(sp)
	bra	L2
	.globl	_lmath
_lmath:
	bra	L8
L7:
;var	4	8	_a
;var	4	12	_b
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	lmul
	add.w	#8,sp
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	ldiv
	add.w	#8,sp
	add.l	(sp)+,d0
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	lrem
	add.w	#8,sp
	move.l	(sp)+,d1
	sub.l	d0,d1
	move.l	8(a6),d0
	asl.l	#3,d0
	add.l	d0,d1
	move.l	12(a6),d0
	asr.l	#2,d0
	sub.l	d0,d1
	move.l	d1,d0
	bra	L9
L9:
	unlk	a6
	rts
L8:
	link	a6,#-0
	bra	L7
	.globl	_classify
_classify:
	bra	L11
L10:
;var	2	8	_c
	move.w	8(a6),d0
	bra	L14
L15:
	move.w	#1,d0
	bra	L12
L16:
	move.w	#-1,d0
	bra	L12
L17:
	move.w	#2,d0
	bra	L12
L18:
	cmp.w	#48,8(a6)
	blt	L19
	cmp.w	#57,8(a6)
	bgt	L19
	moveq	#1,d0
	bra	L20
L19:	clr	d0
L20:
	tst.w	d0
	beq	L21
	move.b	#3,d0
	bra	L22
L21:
	move.b	#0,d0
L22:
	ext.w	d0
	bra	L12
	bra	L13
L14:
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
	bra	L18
L13:
L12:
	unlk	a6
	rts
L11:
	link	a6,#-0
	bra	L10
	.globl	_fmath
_fmath:
	bra	L24
L23:
;var	4	8	_f
;var	4	12	_g
	move.l	#$a0000042,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	fpcmp
	add.w	#8,sp
	sgt	d1
	and.w	#1,d1
	beq	L26
	move.l	8(a6),d0
	bra	L27
L26:
	move.l	12(a6),d0
L27:
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	fpdiv
	add.w	#8,sp
	move.l	d0,-(sp)
	move.l	12(a6),-(sp)
	move.l	8(a6),-(sp)
	jsr	fpmul
	add.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpadd
	add.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpsub
	add.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpadd
	add.w	#8,sp
	bra	L25
L25:
	unlk	a6
	rts
L24:
	link	a6,#-0
	bra	L23
	.globl	_move
_move:
	bra	L29
L28:
;var	4	8	_p
;var	2	12	_dx
	.bss
L31:	.ds.w	7
	.text
	move.l	8(a6),a0
	lea	L31,a1
	move.w	#6,d0
L32:	move.w	(a0)+,(a1)+
	dbra	d0,L32
	move.l	8(a6),a0
	move.w	12(a6),d0
	add.w	d0,(a0)
	move.l	8(a6),a0
	move.l	8(a6),a1
	move.w	(a1),d0
	muls	(a0),d0
	ext.l	d0
	move.l	8(a6),a0
	sub.l	4(a0),d0
	move.l	8(a6),a0
	move.w	d0,2(a0)
	move.l	8(a6),a0
	move.b	#109,8(a0)
	move.l	#L31,d0
	bra	L30
L30:
	unlk	a6
	rts
L29:
	link	a6,#-0
	bra	L28
	.globl	_main
_main:
	bra	L34
L33:
;var	2	8	_argc
;var	4	10	_argv
;var	14	-14	_p
;var	4	-18	_u
;var	2	-20	_bf
;var	2	-22	_i
;var	2	-24	_j
;var	2	-26	_k
;var	32	-58	_buf
;var	4	-62	_q
	move.w	#3,-14(a6)
	move.w	#4,-12(a6)
	move.l	_lv,-10(a6)
	move.w	#2,-(sp)
	pea	-14(a6)
	jsr	_move
	add.w	#6,sp
	move.l	#305419896,-18(a6)
	move	#5,d0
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
	clr.w	-22(a6)
	move.w	#9,-24(a6)
L36:
	move.w	-22(a6),d0
	cmp.w	-24(a6),d0
	bge	L38
	move.w	-22(a6),d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a0
	move.w	(a0),-26(a6)
	move.w	-24(a6),d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a0
	move.w	-22(a6),d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a1
	move.w	(a0),(a1)
	move.w	-24(a6),d0
	asl.w	#1,d0
	ext.l	d0
	add.l	#L1,d0
	move.l	d0,a0
	move.w	-26(a6),(a0)
L37:
	add.w	#1,-22(a6)
	sub.w	#1,-24(a6)
	bra	L36
L38:
	lea	-58(a6),a0
	move.l	a0,-62(a6)
	clr.w	-22(a6)
L39:
	move.w	-22(a6),d0
	ext.l	d0
	add.l	_msg,d0
	move.l	d0,a0
	tst.b	(a0)
	beq	L41
	lea	-27(a6),a0
	move.l	-62(a6),d0
	cmp.l	a0,d0
	bcc	L41
	move.w	-22(a6),d0
	ext.l	d0
	add.l	_msg,d0
	move.l	d0,a0
	move.b	(a0),d0
	ext.w	d0
	move.w	-22(a6),d1
	and.w	#1,d1
	beq	L42
	move.b	#32,d1
	bra	L43
L42:
	move.b	#0,d1
L43:
	ext.w	d1
	eor.w	d1,d0
	move.l	-62(a6),d1
	add.l	#1,-62(a6)
	move.l	d1,a0
	move.b	d0,(a0)
L40:
	add.w	#1,-22(a6)
	bra	L39
L41:
	move.l	-62(a6),a0
	clr.b	(a0)
	move.l	#_classify,_fp
	cmp.w	#1,8(a6)
	ble	L44
	move.l	10(a6),d0
	add.l	#4,d0
	move.l	d0,a0
	move.l	(a0),a0
	move.b	(a0),d0
	bra	L45
L44:
	move.b	#120,d0
L45:
	ext.w	d0
	move.w	d0,-(sp)
	move.l	_fp,a0
	jsr	(a0)
	add.w	#2,sp
	move.w	d0,-22(a6)
	move.l	_big,-(sp)
	move.l	_ten,-(sp)
	move.l	_tenth,-(sp)
	jsr	_fmath
	add.w	#8,sp
	move.l	d0,-(sp)
	jsr	fpcmp
	add.w	#8,sp
	slt	d1
	and.w	#1,d1
	bne	L47
	move.l	_small,-(sp)
	move.l	_half,-(sp)
	jsr	fpcmp
	add.w	#8,sp
	sgt	d1
	and.w	#1,d1
	beq	L46
L47:
	move.w	#10,-(sp)
	move.l	#L1,-(sp)
	jsr	_sum
	add.w	#6,sp
	move.w	d0,-(sp)
	move.l	#7,-(sp)
	move.l	_lv,-(sp)
	jsr	_lmath
	add.w	#8,sp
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
	add.w	d0,-22(a6)
L46:
L48:
	move.w	-22(a6),d0
	asr.w	#1,d0
	move.w	d0,-22(a6)
L49:
	cmp.w	#100,-22(a6)
	ble	L51
	move.w	-22(a6),d0
	and.w	#64,d0
	beq	L48
L51:
L50:
	cmp.w	#42,-22(a6)
	bne	L52
	pea	-14(a6)
	jsr	_other
	add.w	#4,sp
	bra	L53
L52:
	cmp.w	#3,-26(a6)
	scs	d0
	and.w	#1,d0
L53:
	bra	L35
L35:
	unlk	a6
	rts
L34:
	link	a6,#-62
	bra	L33
	.data
L0:	.dc.b	$68,$65,$6c,$6c,$6f,$2c,$20,$77,$6f,$72,$6c
	.dc.b	$64,$a
	.dc.b	0
