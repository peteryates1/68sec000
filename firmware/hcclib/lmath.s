; Long multiply, divide and remainder. hcc calls these for long operands, because the 68000's
; MULU and DIVU are 16-bit: lmul for a * b, ldiv, lrem and their unsigned forms for / and %.
; Each takes its operands on the stack, the left one at 4(sp), and returns the result in d0. As
; with any function hcc calls, d0-d2 and a0-a2 may change and nothing else may.
;
; Division truncates toward zero, and a remainder takes the sign of the dividend, as DIVS does.
; A zero divisor takes the 68000's divide-by-zero trap, as an int division does.

	.text
	.globl	lmul
	.globl	lmulu
lmul:
lmulu:					; the low 32 bits of a product are the same either way
	move.w	4(sp),d0
	mulu	10(sp),d0		; high(a) * low(b)
	move.w	8(sp),d1
	mulu	6(sp),d1		; high(b) * low(a)
	add.w	d1,d0			; only the low words of these two reach the result
	swap	d0
	clr.w	d0
	move.w	6(sp),d1
	mulu	10(sp),d1		; low(a) * low(b), all 32 bits
	add.l	d1,d0
	rts

	.globl	ldivu
ldivu:
	move.l	4(sp),d0
	move.l	8(sp),d1
	bsr	udiv
	rts

	.globl	lremu
lremu:
	move.l	4(sp),d0
	move.l	8(sp),d1
	bsr	udiv
	move.l	d1,d0
	rts

	.globl	ldiv
ldiv:
	move.l	4(sp),d0
	move.l	8(sp),d1
	bsr	sdiv
	rts

	.globl	lrem
lrem:
	move.l	4(sp),d0
	move.l	8(sp),d1
	bsr	sdiv
	move.l	d1,d0
	rts

; sdiv: d0 / d1, signed. The quotient in d0, the remainder in d1.
sdiv:
	move.l	d0,a1			; the remainder takes the dividend's sign
	move.l	d0,d2
	eor.l	d1,d2
	move.l	d2,a2			; and the quotient is negative if the signs differ
	tst.l	d0
	bpl	sdiv1
	neg.l	d0
sdiv1:
	tst.l	d1
	bpl	sdiv2
	neg.l	d1
sdiv2:
	bsr	udiv
	move.l	a2,d2
	bpl	sdiv3
	neg.l	d0
sdiv3:
	move.l	a1,d2
	bpl	sdiv4
	neg.l	d1
sdiv4:
	rts

; udiv: d0 / d1, unsigned. The quotient in d0, the remainder in d1.
udiv:
	move.l	d1,d2
	swap	d2
	tst.w	d2
	bne	udivbig			; a divisor of more than 16 bits
	move.l	d0,d2			; two DIVUs: the high word, then its remainder and the low word
	clr.w	d2
	swap	d2
	divu	d1,d2			; d2 = remainder : high word of the quotient
	move.l	d2,a0
	move.w	d0,d2			; that remainder is below the divisor, so this cannot overflow
	divu	d1,d2			; d2 = remainder : low word of the quotient
	move.l	a0,d0
	swap	d0
	move.w	d2,d0
	clr.w	d2
	swap	d2
	move.l	d2,d1
	rts
udivbig:				; the quotient fits in 16 bits: shift and subtract 16 times
	move.l	d3,-(sp)
	move.l	d0,d2
	clr.w	d2
	swap	d2			; the remainder so far: the high word of the dividend
	swap	d0
	clr.w	d0			; the low word shifts out of the top, the quotient in at the bottom
	moveq	#15,d3
udivlp:
	add.l	d0,d0
	addx.l	d2,d2
	bcs	udivsub			; past 32 bits, so certainly not below the divisor
	cmp.l	d1,d2
	bcs	udivnx
udivsub:
	sub.l	d1,d2
	addq.w	#1,d0
udivnx:
	dbra	d3,udivlp
	move.l	d2,d1
	move.l	(sp)+,d3
	rts
