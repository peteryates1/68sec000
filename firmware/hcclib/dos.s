; long dos(fn, d1, a0, d2) int fn; long d1; char *a0; long d2;
;
; The DOS system call (dosabi.h), from C as hcc compiles it: fn is a 16-bit int, so the longs that
; follow it are at 6, 10 and 14. D2 is a scratch register in hcc's convention, so it needs no saving.

	.text
	.globl	_dos
_dos:
	move.w	4(sp),d0
	move.l	6(sp),d1
	move.l	10(sp),a0
	move.l	14(sp),d2
	trap	#1
	rts
