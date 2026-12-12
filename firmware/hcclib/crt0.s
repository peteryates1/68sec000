; Startup for the programs hcc compiles on the board: relocatable programs (see dosabi.h), so ld
; must be given this first, to put __start at the first byte of the text, where the DOS calls.
;
; The DOS calls with the basepage at 4(sp), having cleared the bss. The program's memory runs from
; the end of its bss to p_hitpa: the top 16KB becomes its stack and the rest its heap, between
; __brk and __brklim, for malloc. Then __main, in the library, splits the arguments and calls
; main(argc, argv); exit() leaves through DOS_EXIT, which unwinds to the DOS from any depth.
;
; In C the names here lose their first underscore: _base, _brk and _brklim.

	.text
	.globl	__start
__start:
	move.l	4(sp),a0
	move.l	a0,__base
	move.l	$18(a0),d0		; p_bbase
	add.l	$1c(a0),d0		; + p_blen
	addq.l	#1,d0
	and.w	#$fffe,d0
	move.l	d0,__brk		; the heap starts at the end of the bss
	move.l	4(a0),d1		; p_hitpa
	and.w	#$fffe,d1
	move.l	d1,sp			; the stack is the top of memory
	sub.l	#16384,d1
	move.l	d1,__brklim
	jsr	__main
	rts				; not reached: __main ends in exit()

	.bss
	.globl	__base
	.globl	__brk
	.globl	__brklim
	.comm	__base,4
	.comm	__brk,4
	.comm	__brklim,4
