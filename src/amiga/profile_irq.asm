; Sampling profiler (profile.c): the parts that must be assembler.
; HoMM2 for Amiga, GPL-2.0-or-later.
;
; prof_stub is put in the autovector of the CIA's interrupt level (2 for CIA-A, 6 for CIA-B). It
; notes the interrupted code's PC and SR (the 68020+ exception frame: SR at 0(sp), PC at 2(sp))
; and goes on to the OS's handler. The CIA's timer interrupt server (profile.c) then counts that
; PC: an interrupt of the same level cannot come in between, so it is the timer's own entry.

	xdef	_prof_stub
	xdef	_prof_get_vbr
	xdef	_prof_pc
	xdef	_prof_sr
	xdef	_prof_oldvec

	section	code,code

_prof_stub:
	move.w	(sp),_prof_sr
	move.l	2(sp),_prof_pc
	move.l	_prof_oldvec,-(sp)
	rts

; Supervisor(prof_get_vbr): the vector base register in d0 (68010+).
_prof_get_vbr:
	movec	vbr,d0
	rte

	section	data,data

_prof_pc:	dc.l	0
_prof_oldvec:	dc.l	0
_prof_sr:	dc.w	0
	even
