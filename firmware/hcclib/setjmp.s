; setjmp and longjmp. A jmp_buf holds the return address, then the registers hcc expects a
; function to keep -- d3-d7 and a3-a6 -- and the stack pointer: 44 bytes. longjmp(env, 0)
; makes setjmp return 1, as C requires.

	.text
	.globl	_setjmp
_setjmp:
	move.l	4(sp),a0
	move.l	(sp),(a0)
	movem.l	d3-d7/a3-a7,4(a0)
	clr.l	d0
	rts

	.globl	_longjmp
_longjmp:
	move.l	4(sp),a0
	move.w	8(sp),d0		; val, an int
	bne	ljmp1
	moveq	#1,d0
ljmp1:
	movem.l	4(a0),d3-d7/a3-a7	; the stack pointer as setjmp's caller had it, less the return
	move.l	(a0),(sp)		; and its return address back in place
	rts
