; Floating point in Motorola's FFP format, which is what hcc's floats (and doubles) are: a
; 24-bit mantissa in bits 31-8, the sign in bit 7, and a 7-bit exponent biased by 64 in bits 6-0,
; the value being 0.mantissa * 2^(exponent - 64). Zero is all zeros; anything with a mantissa of
; zero is taken as zero. The range is about 5.4e-20 to 9.2e18, with 7 decimal digits.
;
; hcc calls fpadd, fpsub, fpmul and fpdiv with the left operand at 4(sp) and the right at
; 8(sp), fpneg with one, and _fpltof and _fpftol -- C names, so with the underscore -- for the
; conversions to and from long. The result is in d0. fpcmp answers in the condition codes, as a
; signed compare of left with right would, and hcc branches on them straight after.
;
; Every result is the exact one rounded to nearest, ties to even. Past the top of the range,
; or divided by zero, the result is the largest float with the right sign; below the bottom it
; is zero. A float converts to a long by truncation toward zero, to the nearest end of the
; range if it is past one. Only d0-d2 and a0-a1 change, and d3-d5 where saved.

	.text

; fppack: d0 = a mantissa of 24 bits with its top bit set, d2 = the exponent, biased, as a
; signed word, a1 = the sign in bit 7 -> d0, the float. Uses d1.
fppack:
	tst.w	d2
	bmi	fpunder
	cmp.w	#127,d2
	bgt	fpover
	lsl.l	#8,d0
	move.b	d2,d0
	move.l	a1,d1
	and.b	#$80,d1
	or.b	d1,d0
	rts
fpunder:
	moveq	#0,d0
	rts
fpover:
	move.l	#$ffffff7f,d0
	move.l	a1,d1
	and.b	#$80,d1
	or.b	d1,d0
	rts

; fpround: d0 = 32 bits with the mantissa's top bit at bit 31 -> d0, the mantissa of 24 bits
; rounded to nearest, ties to even, and d2 one higher if the rounding carried into a 25th bit.
; Uses d1.
fpround:
	move.l	d0,d1
	lsr.l	#8,d0
	btst	#7,d1
	beq	fprnd2			; below half: as it is
	and.b	#$7f,d1
	bne	fprnd1			; above half: up
	btst	#0,d0
	beq	fprnd2			; exactly half, and already even
fprnd1:
	addq.l	#1,d0
	btst	#24,d0
	beq	fprnd2
	lsr.l	#1,d0
	addq.w	#1,d2
fprnd2:
	rts

	.globl	fpneg
fpneg:
	move.l	4(sp),d0
	move.l	d0,d1
	and.l	#$ffffff00,d1
	beq	fpneg1
	eor.b	#$80,d0
	rts
fpneg1:
	moveq	#0,d0
	rts

	.globl	fpsub
fpsub:
	move.l	4(sp),d0
	move.l	8(sp),d1
	eor.b	#$80,d1
	bra	fpadd1

	.globl	fpadd
fpadd:
	move.l	4(sp),d0
	move.l	8(sp),d1
fpadd1:
	move.l	d1,d2
	and.l	#$ffffff00,d2
	beq	faddb0			; b is zero: the result is a
	move.l	d0,d2
	and.l	#$ffffff00,d2
	beq	fadda0			; a is zero: b
	movem.l	d3-d5,-(sp)
	move.l	d0,d2			; |a| and |b| as exponent:mantissa, to put the larger in d0
	lsr.l	#8,d2
	moveq	#$7f,d3
	and.w	d0,d3
	ror.l	#8,d3
	or.l	d3,d2
	move.l	d1,d4
	lsr.l	#8,d4
	moveq	#$7f,d3
	and.w	d1,d3
	ror.l	#8,d3
	or.l	d3,d4
	cmp.l	d4,d2
	bcc	fadd1
	exg	d0,d1
fadd1:
	move.l	d0,a1			; the result has the larger one's sign
	moveq	#$7f,d2
	and.w	d0,d2			; and, before normalising, its exponent
	moveq	#$7f,d3
	and.w	d1,d3
	neg.w	d3
	add.w	d2,d3			; how far right the smaller must move
	move.l	d0,d4
	eor.l	d1,d4			; bit 7: the signs differ, so subtract
	and.l	#$ffffff00,d0
	lsr.l	#1,d0			; the mantissas at bits 30-7, leaving 7 bits to round on
	and.l	#$ffffff00,d1
	lsr.l	#1,d1
	cmp.w	#31,d3
	bcs	fadd2
	moveq	#1,d1			; all of it below the last bit: only that something is there
	bra	fadd3
fadd2:
	move.l	d1,d5
	lsr.l	d3,d1
	neg.w	d3
	add.w	#32,d3
	lsl.l	d3,d5			; the bits that fell off the end
	beq	fadd3
	or.b	#1,d1			; are remembered in the last bit
fadd3:
	btst	#7,d4
	bne	fadd5
	add.l	d1,d0
	bpl	fadd7
	lsr.l	#1,d0			; a carry into bit 31: one place right, keeping what falls off
	bcc	fadd4
	or.b	#1,d0
fadd4:
	addq.w	#1,d2
	bra	fadd7
fadd5:
	sub.l	d1,d0
	beq	fadd8			; equal and opposite: zero
fadd6:
	btst	#30,d0
	bne	fadd7
	add.l	d0,d0
	subq.w	#1,d2
	bra	fadd6
fadd7:
	add.l	d0,d0			; the top bit to bit 31, for fpround
	bsr	fpround
	bsr	fppack
	movem.l	(sp)+,d3-d5
	rts
fadd8:
	moveq	#0,d0
	movem.l	(sp)+,d3-d5
	rts
faddb0:
	move.l	d0,d2
	and.l	#$ffffff00,d2
	bne	faddb1
	moveq	#0,d0
faddb1:
	rts
fadda0:
	move.l	d1,d0
	rts

	.globl	fpmul
fpmul:
	movem.l	d3-d5,-(sp)
	move.l	16(sp),d0
	move.l	20(sp),d1
	move.l	d0,d2
	eor.l	d1,d2
	move.l	d2,a1			; the sign
	moveq	#$7f,d4
	and.w	d0,d4
	moveq	#$7f,d2
	and.w	d1,d2
	add.w	d2,d4
	sub.w	#64,d4			; the exponent, if the product's top bit is bit 47
	lsr.l	#8,d0			; the mantissas, 24 bits each
	beq	fmul0
	lsr.l	#8,d1
	beq	fmul0
	move.w	d0,d3
	mulu	d1,d3			; low(a) * low(b)
	move.l	d0,d2
	swap	d2
	mulu	d1,d2			; high(a) * low(b)
	swap	d1
	move.w	d1,d5
	mulu	d0,d5			; high(b) * low(a)
	add.l	d5,d2			; the middle terms, under 2^25
	swap	d0
	mulu	d1,d0			; high(a) * high(b)
	move.l	d2,d5			; the 48-bit product into d0:d3
	swap	d5
	clr.w	d5
	add.l	d5,d3
	clr.w	d2
	swap	d2
	addx.l	d2,d0
	btst	#15,d0
	bne	fmul1
	add.l	d3,d3			; the top bit is bit 46: one place left
	addx.l	d0,d0
	subq.w	#1,d4
fmul1:
	swap	d0			; bits 47-16 of the product to d0, for fpround
	swap	d3
	move.w	d3,d0
	clr.w	d3			; bits 15-0, in d3's high word
	tst.l	d3
	beq	fmul2
	or.b	#1,d0			; are something below the rounding bit
fmul2:
	move.w	d4,d2
	bsr	fpround
	bsr	fppack
	movem.l	(sp)+,d3-d5
	rts
fmul0:
	moveq	#0,d0
	movem.l	(sp)+,d3-d5
	rts

	.globl	fpdiv
fpdiv:
	movem.l	d3-d4,-(sp)
	move.l	12(sp),d0
	move.l	16(sp),d1
	move.l	d0,d2
	eor.l	d1,d2
	move.l	d2,a1			; the sign
	moveq	#$7f,d2
	and.w	d0,d2
	moveq	#$7f,d3
	and.w	d1,d3
	sub.w	d3,d2
	add.w	#64,d2			; the exponent, if a's mantissa is the smaller
	lsr.l	#8,d1
	beq	fdivz			; by zero
	lsr.l	#8,d0
	beq	fdiv0
	cmp.l	d1,d0
	bcs	fdiv1
	addq.w	#1,d2
	bra	fdiv2
fdiv1:
	add.l	d0,d0
fdiv2:					; the remainder is now from b's mantissa to twice it
	moveq	#0,d3
	moveq	#31,d4			; 32 bits of quotient, the first of them a one
fdivlp:
	add.l	d3,d3
	cmp.l	d1,d0
	bcs	fdiv3
	sub.l	d1,d0
	addq.l	#1,d3
fdiv3:
	add.l	d0,d0
	dbra	d4,fdivlp
	tst.l	d0
	beq	fdiv4
	or.b	#1,d3			; a remainder: something below
fdiv4:
	move.l	d3,d0
	bsr	fpround
	bsr	fppack
	movem.l	(sp)+,d3-d4
	rts
fdivz:
	move.w	#255,d2			; the largest float, with the sign
	bsr	fppack
	movem.l	(sp)+,d3-d4
	rts
fdiv0:
	moveq	#0,d0
	movem.l	(sp)+,d3-d4
	rts

	.globl	fpcmp
fpcmp:
	move.l	4(sp),d0
	bsr	fpkey
	move.l	d0,a0
	move.l	8(sp),d0
	bsr	fpkey
	move.l	a0,d1
	cmp.l	d0,d1
	rts

; fpkey: d0, a float -> d0, a signed long in the same order. Uses d1 and d2.
fpkey:
	move.l	d0,d1
	lsr.l	#8,d1
	beq	fpkey2
	moveq	#$7f,d2
	and.w	d0,d2
	ror.l	#8,d2
	or.l	d2,d1
	btst	#7,d0
	beq	fpkey1
	neg.l	d1
fpkey1:
	move.l	d1,d0
	rts
fpkey2:
	moveq	#0,d0
	rts

	.globl	_fpltof
_fpltof:
	move.l	4(sp),d0
	beq	ltof4
	move.w	#0,a1
	tst.l	d0
	bpl	ltof1
	neg.l	d0			; -2^31 is its own negative, and right as unsigned
	move.w	#$80,a1
ltof1:
	moveq	#96,d2			; 0.n * 2^32, if bit 31 is set
	cmp.l	#$10000,d0
	bcc	ltof2
	swap	d0
	sub.w	#16,d2
ltof2:
	tst.l	d0
	bmi	ltof3
	add.l	d0,d0
	subq.w	#1,d2
	bra	ltof2
ltof3:
	bsr	fpround
	bsr	fppack
ltof4:
	rts

	.globl	_fpftol
_fpftol:
	move.l	4(sp),d0
	moveq	#$7f,d2
	and.w	d0,d2
	move.l	d0,d1			; for the sign
	lsr.l	#8,d0			; the mantissa: the value is it * 2^(exponent - 88)
	sub.w	#88,d2
	bmi	ftol1
	cmp.w	#7,d2
	bgt	ftol4
	lsl.l	d2,d0
	bra	ftol2
ftol1:
	neg.w	d2
	cmp.w	#24,d2
	bge	ftol3
	lsr.l	d2,d0
ftol2:
	btst	#7,d1
	beq	ftol5
	neg.l	d0
ftol5:
	rts
ftol3:
	moveq	#0,d0
	rts
ftol4:
	move.l	#$7fffffff,d0		; past the range: its nearest end
	btst	#7,d1
	beq	ftol5
	not.l	d0
	rts
