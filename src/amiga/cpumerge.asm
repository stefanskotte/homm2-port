; CPU drawing of masked planar images: the inner loops of castlescreen.c and battlegfx.c's
; put_img and of mapcomp.c's compose_sprite (cpumerge.h). HoMM2 for Amiga, GPL-2.0-or-later.
;
; merge_run(MergeRun *r): for r->rows rows, for each of r->n destination longwords (columns):
; 32 bits of the mask row taken at its byte and bit shift sh (one longword load, misaligned
; is fine on a 68020+, and the following byte), each of the 8 image planes merged in through
; them, then the shadow row's 32 bits OR-ed into plane 7. The rows must have 5 readable bytes
; at every column's byte (the callers keep the row edges for themselves). The row pointers in
; *r are moved on to the next row as it goes (r->dest, r->mask, r->img, r->shadow).
;
; Size rule (68020/030 256-byte instruction cache): the row loop with everything in it (the
; column loop, the plane loops) is under 256 bytes; the merging plane loop is unrolled twice
; only (4 passes for 8 planes). Columns the mask covers wholly are copied without merging.

	xdef	_merge_run

; MergeRun (cpumerge.h)
MR_DEST		equ	0	; ULONG *: plane 0 longword of the first column
MR_DSTEP	equ	4	; LONG: bytes from one destination plane to the next
MR_MASK		equ	8	; UBYTE *: mask row at the first column's byte, NULL: no image
MR_IMG		equ	12	; UBYTE *: image plane 0 row at the first column's byte
MR_SHADOW	equ	16	; UBYTE *: shadow row at the first column's byte, NULL: none
MR_SSTEP	equ	20	; LONG: bytes from one image plane row to the next
MR_N		equ	24	; UWORD: columns, >= 1
MR_SH		equ	26	; UWORD: bit shift 0..7
MR_EMASK	equ	28	; ULONG: AND-ed into mask and shadow (edge clipping), normally ~0
MR_ROWS		equ	32	; UWORD: rows, >= 1
MR_DNEXT	equ	36	; LONG: destination bytes from one row to the next
MR_MNEXT	equ	40	; LONG: mask and shadow bytes from one row to the next
MR_INEXT	equ	44	; LONG: image bytes from one row to the next

	section	code,code

; d0 mask bits / scratch   d1 plane bits   d2 plane counter   d3 destination longword
; d4 image plane step      d5 8 - sh       d6 sh              d7 columns left
; a0 destination column    a1 mask row     a2 image column    a3 shadow row
; a4 destination plane step a5 image plane walker / the MergeRun  a6 destination plane walker
; (sp): the edge mask, 4(sp): the MergeRun
_merge_run:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	12*4(sp),a5		; the MergeRun
	move.l	a5,-(sp)
	move.l	MR_EMASK(a5),-(sp)
	move.l	MR_DSTEP(a5),a4
	move.l	MR_SSTEP(a5),d4
	moveq	#0,d6
	move.w	MR_SH(a5),d6
	moveq	#8,d5
	sub.l	d6,d5

.row:
	move.l	MR_DEST(a5),a0
	move.l	MR_MASK(a5),a1
	move.l	MR_IMG(a5),a2
	move.l	MR_SHADOW(a5),a3
	moveq	#0,d7
	move.w	MR_N(a5),d7
	subq.l	#1,d7

.column:
	move.l	a1,d0
	beq.s	.shadow			; no image
	move.l	(a1)+,d0
	lsl.l	d6,d0
	moveq	#0,d1
	move.b	(a1),d1
	lsr.l	d5,d1
	or.l	d1,d0
	and.l	(sp),d0			; m
	beq.s	.noplanes
	move.l	a2,a5
	move.l	a0,a6
	moveq	#-1,d1
	cmp.l	d1,d0
	beq.s	.opaque			; all 32 pixels: no merging
	moveq	#3,d2
.plane:					; two planes per pass
	move.l	(a5),d1
	lsl.l	d6,d1
	moveq	#0,d3
	move.b	4(a5),d3
	lsr.l	d5,d3
	or.l	d3,d1
	move.l	(a6),d3
	eor.l	d3,d1
	and.l	d0,d1
	eor.l	d3,d1			; (d & ~m) | (v & m)
	move.l	d1,(a6)
	add.l	d4,a5
	add.l	a4,a6
	move.l	(a5),d1
	lsl.l	d6,d1
	moveq	#0,d3
	move.b	4(a5),d3
	lsr.l	d5,d3
	or.l	d3,d1
	move.l	(a6),d3
	eor.l	d3,d1
	and.l	d0,d1
	eor.l	d3,d1
	move.l	d1,(a6)
	add.l	d4,a5
	add.l	a4,a6
	dbf	d2,.plane
	bra.s	.noplanes
.opaque:				; d = the image's bits, plane by plane
	moveq	#7,d2
.oplane:
	move.l	(a5),d1
	lsl.l	d6,d1
	moveq	#0,d3
	move.b	4(a5),d3
	lsr.l	d5,d3
	or.l	d3,d1
	move.l	d1,(a6)
	add.l	d4,a5
	add.l	a4,a6
	dbf	d2,.oplane
.noplanes:
	addq.l	#4,a2

.shadow:
	move.l	a3,d0
	beq.s	.next
	move.l	(a3)+,d0
	lsl.l	d6,d0
	moveq	#0,d1
	move.b	(a3),d1
	lsr.l	d5,d1
	or.l	d1,d0
	and.l	(sp),d0
	beq.s	.next
	move.l	a4,d1			; plane 7: 7 plane steps on
	lsl.l	#3,d1
	sub.l	a4,d1
	or.l	d0,(a0,d1.l)

.next:
	addq.l	#4,a0
	dbf	d7,.column

	move.l	4(sp),a5		; the next row
	move.l	MR_DNEXT(a5),d0
	add.l	d0,MR_DEST(a5)
	move.l	MR_INEXT(a5),d0
	add.l	d0,MR_IMG(a5)
	move.l	MR_MNEXT(a5),d0
	tst.l	MR_MASK(a5)
	beq.s	.nomask
	add.l	d0,MR_MASK(a5)
.nomask:
	tst.l	MR_SHADOW(a5)
	beq.s	.noshadow
	add.l	d0,MR_SHADOW(a5)
.noshadow:
	subq.w	#1,MR_ROWS(a5)
	bne.w	.row

	addq.l	#8,sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; merge_run3(MergeRun3 *r): merge_run over all the columns of a picture in one pass: the first
; column's bits through emask, the last one's through elast (when n > 1), the middle ones whole.
; One call (and one row loop) instead of three for the edges and the middle: narrow pictures
; (the storm's 44-pixel frames, the battle's hexagons) were mostly row overhead.
; Size rule: the row loop with everything in it is under 256 bytes (see merge_run's).

	xdef	_merge_run3
MR_ELAST	equ	48	; ULONG (MergeRun3): AND-ed into the last column's bits

_merge_run3:
	movem.l	d2-d7/a2-a6,-(sp)
	move.l	12*4(sp),a5		; the MergeRun3
	move.l	a5,-(sp)
	move.l	MR_ELAST(a5),-(sp)
	move.l	MR_EMASK(a5),-(sp)
	move.l	MR_DSTEP(a5),a4
	move.l	MR_SSTEP(a5),d4
	moveq	#0,d6
	move.w	MR_SH(a5),d6
	moveq	#8,d5
	sub.l	d6,d5

	cnop	0,16			; 248 bytes: exactly 16 lines of the 68030's instruction cache
.row:
	move.l	MR_EMASK(a5),(sp)	; the first column's edge mask
	move.l	MR_DEST(a5),a0
	move.l	MR_MASK(a5),a1
	move.l	MR_IMG(a5),a2
	move.l	MR_SHADOW(a5),a3
	moveq	#0,d7
	move.w	MR_N(a5),d7
	subq.l	#1,d7

.column:
	move.l	a1,d0
	beq.s	.shadow			; no image
	move.l	(a1)+,d0
	lsl.l	d6,d0
	moveq	#0,d1
	move.b	(a1),d1
	lsr.l	d5,d1
	or.l	d1,d0
	and.l	(sp),d0			; m
	beq.s	.noplanes
	move.l	a2,a5
	move.l	a0,a6
	moveq	#-1,d1
	cmp.l	d1,d0
	beq.s	.opaque			; all 32 pixels: no merging
	moveq	#3,d2
.plane:					; two planes per pass
	move.l	(a5),d1
	lsl.l	d6,d1
	moveq	#0,d3
	move.b	4(a5),d3
	lsr.l	d5,d3
	or.l	d3,d1
	move.l	(a6),d3
	eor.l	d3,d1
	and.l	d0,d1
	eor.l	d3,d1			; (d & ~m) | (v & m)
	move.l	d1,(a6)
	add.l	d4,a5
	add.l	a4,a6
	move.l	(a5),d1
	lsl.l	d6,d1
	moveq	#0,d3
	move.b	4(a5),d3
	lsr.l	d5,d3
	or.l	d3,d1
	move.l	(a6),d3
	eor.l	d3,d1
	and.l	d0,d1
	eor.l	d3,d1
	move.l	d1,(a6)
	add.l	d4,a5
	add.l	a4,a6
	dbf	d2,.plane
	bra.s	.noplanes
.opaque:				; d = the image's bits, plane by plane
	moveq	#7,d2
.oplane:
	move.l	(a5),d1
	lsl.l	d6,d1
	moveq	#0,d3
	move.b	4(a5),d3
	lsr.l	d5,d3
	or.l	d3,d1
	move.l	d1,(a6)
	add.l	d4,a5
	add.l	a4,a6
	dbf	d2,.oplane
.noplanes:
	addq.l	#4,a2

.shadow:
	move.l	a3,d0
	beq.s	.next
	move.l	(a3)+,d0
	lsl.l	d6,d0
	moveq	#0,d1
	move.b	(a3),d1
	lsr.l	d5,d1
	or.l	d1,d0
	and.l	(sp),d0
	beq.s	.next
	move.l	a4,d1			; plane 7: 7 plane steps on
	lsl.l	#3,d1
	sub.l	a4,d1
	or.l	d0,(a0,d1.l)

.next:
	addq.l	#4,a0
	moveq	#-1,d0			; the middle columns: all bits
	cmp.w	#1,d7
	bne.s	.mid
	move.l	4(sp),d0		; the last column's edge mask
.mid:
	move.l	d0,(sp)
	dbf	d7,.column

	move.l	8(sp),a5		; the next row
	move.l	MR_DNEXT(a5),d0
	add.l	d0,MR_DEST(a5)
	move.l	MR_INEXT(a5),d0
	add.l	d0,MR_IMG(a5)
	move.l	MR_MNEXT(a5),d0
	tst.l	MR_MASK(a5)
	beq.s	.nomask
	add.l	d0,MR_MASK(a5)
.nomask:
	tst.l	MR_SHADOW(a5)
	beq.s	.noshadow
	add.l	d0,MR_SHADOW(a5)
.noshadow:
	subq.w	#1,MR_ROWS(a5)
	bne.w	.row

	lea	12(sp),sp
	movem.l	(sp)+,d2-d7/a2-a6
	rts

; ---------------------------------------------------------------- copy_lrows (cpumerge.h)
; Each row through a jump into a run of 22 moves (the widest row, 704 pixels): no loop a row,
; and the whole loop (54 bytes) stays in the instruction cache.

	xdef	_copy_lrows
_copy_lrows:
	movem.l	d2/a2,-(sp)
	movem.l	12(sp),a0-a1		; src, dst
	movem.l	20(sp),d0-d2		; longs, rows, stride
	lsl.l	#2,d0
	sub.l	d0,d2			; stride less the row's bytes
	lsr.l	#1,d0			; the moves' bytes (2 each)
	lea	.end(pc),a2
	suba.l	d0,a2
	subq.l	#1,d1
	bmi.s	.done
.row:	jmp	(a2)
	rept	22
	move.l	(a0)+,(a1)+
	endr
.end:	adda.l	d2,a0
	adda.l	d2,a1
	dbf	d1,.row
.done:	movem.l	(sp)+,d2/a2
	rts

; ---------------------------------------------------------------- mirror_lrows (cpumerge.h)
; Rows with no padding bits (bi 0): each byte through the table, straight into the destination,
; then the padding bytes cleared. Otherwise the reversed bytes go to mr_tmp (with zeros after
; them) and the row is taken out of it bi bits on, a longword at a time (BFEXTU: the shift of
; the C version's two bytes per output byte for nothing).

	xdef	_mirror_lrows
MIRROR_MAX	equ	512		; (cpumerge.h)
_mirror_lrows:
	movem.l	d2-d7/a2-a5,-(sp)
	movem.l	44(sp),a0-a1		; src, dst
	movem.l	52(sp),d5-d7		; srow, w, rows
	move.l	64(sp),a2		; the table
	lea	mr_tmp,a5
	move.l	d5,d4
	lsl.l	#3,d4
	sub.l	d6,d4			; sh = the row's padding bits
	move.l	d4,d3
	lsr.l	#3,d3			; by: whole padding bytes
	and.l	#7,d4			; bi
	move.l	d5,d2
	sub.l	d3,d2			; n: the bytes reversed
	moveq	#0,d1
	tst.l	d7
	beq.s	.out
	tst.w	d4
	bne.s	.shifted
.r0:	lea	(a0,d2.l),a3
	move.l	a1,a4
	move.w	d2,d0
	subq.w	#1,d0
.b0:	move.b	-(a3),d1
	move.b	(a2,d1.w),(a4)+
	dbf	d0,.b0
	move.w	d3,d0
	bra.s	.z0e
.z0:	clr.b	(a4)+
.z0e:	dbf	d0,.z0
	add.l	d5,a0
	add.l	d5,a1
	subq.l	#1,d7
	bne.s	.r0
	bra.s	.out
.shifted:
	clr.l	(a5,d2.l)		; zeros after the reversed bytes
	clr.l	4(a5,d2.l)
	move.l	d5,d6
	lsr.l	#2,d6			; whole longwords a row
.r1:	lea	(a0,d2.l),a3
	move.l	a5,a4
	moveq	#0,d1
	move.w	d2,d0
	subq.w	#1,d0
.b1:	move.b	-(a3),d1
	move.b	(a2,d1.w),(a4)+
	dbf	d0,.b1
	move.l	a1,a4
	move.l	d4,d0			; the bit offset
	move.l	d6,d3
	bra.s	.l1e
.l1:	bfextu	(a5){d0:32},d1
	move.l	d1,(a4)+
	add.l	#32,d0
.l1e:	dbf	d3,.l1
	btst	#1,d5
	beq.s	.n1
	bfextu	(a5){d0:16},d1
	move.w	d1,(a4)
.n1:	add.l	d5,a0
	add.l	d5,a1
	subq.l	#1,d7
	bne.s	.r1
.out:	movem.l	(sp)+,d2-d7/a2-a5
	rts

	section	mrdata,bss
	cnop	0,4
mr_tmp:	ds.b	MIRROR_MAX+8
	section	code,code

; ---------------------------------------------------------------- the blitter copy list (blitq.h)
; bq_func: graphics.library's blitter queue calls it (QBlit) whenever the blitter is free for
; this node, A0 the custom chips, A1 the node (&bq). It starts the next copy of the list and
; returns non-zero (Z clear: call again when that blit is done), or zero when the list is
; done (Z set); then bq_cleanup clears bq.busy. Interrupt code: d0/d1/a0/a1 only, plus a2 saved.

	xdef	_bq_func
	xdef	_bq_cleanup
	xdef	_bq

BQ_NEXT		equ	18
BQ_N		equ	20
BQ_BUSY		equ	22
BQ_JOB		equ	26
BQ_MAX		equ	128
BQ_MISSED	equ	BQ_JOB+BQ_MAX*16
BQ_MISSJOB	equ	BQ_MISSED+2
BQ_EARLY	equ	BQ_MISSJOB+2

; Called with the blitter still busy (the A4000D: copies that went astray, written over by the
; next job's registers), the routine first waits for it; such calls are counted in BQ_EARLY.
bq_idle:
	tst.w	2(a0)			; DMACONR (read once before BBUSY is valid)
	btst	#6,2(a0)		; BBUSY
	beq.s	.idle
	addq.w	#1,BQ_EARLY(a1)
.wait:	btst	#6,2(a0)
	bne.s	.wait
.idle:	rts

; The job the blitter has just finished (job[next - 1]): its destination's first and last words
; compared with the source's. A difference (the copy did not land) is counted in BQ_MISSED, the
; job's index kept in BQ_MISSJOB (the A4000D's damaged chip RAM).
bq_check:
	movem.l	d0-d2/a0/a2-a3,-(sp)
	moveq	#0,d0
	move.w	BQ_NEXT(a1),d0
	beq.s	.ok
	subq.w	#1,d0
	move.w	d0,d2
	lsl.l	#4,d0
	lea	BQ_JOB(a1,d0.l),a2
	move.l	(a2),a3			; src
	move.l	4(a2),a0		; dst
	move.w	(a3),d0
	cmp.w	(a0),d0
	bne.s	.miss
	moveq	#0,d0
	move.w	8(a2),d0		; mod
	moveq	#0,d1
	move.w	12(a2),d1		; words
	add.l	d1,d1
	add.l	d1,d0			; the stride
	subq.l	#2,d1
	add.l	d1,a3			; the first row's last word
	add.l	d1,a0
	move.w	10(a2),d1		; rows
	subq.w	#1,d1
	mulu.w	d0,d1
	add.l	d1,a3			; the last row's
	add.l	d1,a0
	move.w	(a3),d0
	cmp.w	(a0),d0
	beq.s	.ok
.miss:
	addq.w	#1,BQ_MISSED(a1)
	move.w	d2,BQ_MISSJOB(a1)
.ok:
	movem.l	(sp)+,d0-d2/a0/a2-a3
	rts

_bq_func:
	bsr	bq_idle
	bsr	bq_check
	moveq	#0,d0
	move.w	BQ_NEXT(a1),d0
	cmp.w	BQ_N(a1),d0
	bhs.s	.end
	addq.w	#1,BQ_NEXT(a1)
	move.l	a2,-(sp)
	lsl.l	#4,d0
	lea	BQ_JOB(a1,d0.l),a2
	move.w	#$09f0,$40(a0)		; BLTCON0: A -> D
	clr.w	$42(a0)			; BLTCON1
	moveq	#-1,d0
	move.l	d0,$44(a0)		; BLTAFWM, BLTALWM
	move.l	(a2)+,$50(a0)		; BLTAPT
	move.l	(a2)+,$54(a0)		; BLTDPT
	move.w	(a2),$64(a0)		; BLTAMOD
	move.w	(a2)+,$66(a0)		; BLTDMOD
	move.w	(a2)+,$5c(a0)		; BLTSIZV
	move.w	(a2),$5e(a0)		; BLTSIZH: starts it
	move.l	(sp)+,a2
	moveq	#1,d0
	rts
.end:
	moveq	#0,d0
	rts

; The same, started through the classic BLTSIZE register (rows < 1024, words < 64): the
; A4000D test of whether its blits go wrong through the ECS big-blit registers.
	xdef	_bq_func_sz
_bq_func_sz:
	bsr	bq_idle
	bsr	bq_check
	moveq	#0,d0
	move.w	BQ_NEXT(a1),d0
	cmp.w	BQ_N(a1),d0
	bhs.s	.end
	addq.w	#1,BQ_NEXT(a1)
	move.l	a2,-(sp)
	lsl.l	#4,d0
	lea	BQ_JOB(a1,d0.l),a2
	move.w	#$09f0,$40(a0)		; BLTCON0: A -> D
	clr.w	$42(a0)			; BLTCON1
	moveq	#-1,d0
	move.l	d0,$44(a0)		; BLTAFWM, BLTALWM
	move.l	(a2)+,$50(a0)		; BLTAPT
	move.l	(a2)+,$54(a0)		; BLTDPT
	move.w	(a2),$64(a0)		; BLTAMOD
	move.w	(a2)+,$66(a0)		; BLTDMOD
	move.w	(a2)+,d0		; rows
	lsl.w	#6,d0
	or.w	(a2),d0			; | words
	move.w	d0,$58(a0)		; BLTSIZE: starts it
	move.l	(sp)+,a2
	moveq	#1,d0
	rts
.end:
	moveq	#0,d0
	rts

_bq_cleanup:
	clr.w	_bq+BQ_BUSY
	moveq	#0,d0
	rts

	section	bqdata,bss
	cnop	0,4
_bq:	ds.b	BQ_EARLY+2

	section	code,code

; ---------------------------------------------------------------- chip RAM history (memtrace.h)
; exec's AllocMem, FreeMem, AllocVec and FreeVec patched (SetFunction): every block in chip RAM
; (below $200000) given out or taken back is recorded in a ring of MT_N entries
; {address, size | kind << 24, caller's return address, task}, so that damage found in the
; free lists can be traced to the block's earlier owners. Kinds: 1 AllocMem, 2 FreeMem,
; 3 AllocVec, 4 FreeVec. Called with exec's registers: d0/d1/a0/a1 scratch, a6 SysBase.

	xdef	_mt_patch_alloc
	xdef	_mt_patch_free
	xdef	_mt_patch_allocvec
	xdef	_mt_patch_freevec
	xdef	_mt_old_alloc
	xdef	_mt_old_free
	xdef	_mt_old_allocvec
	xdef	_mt_old_freevec
	xdef	_mt_ring
	xdef	_mt_idx

MT_N		equ	1024
CHIP_TOP	equ	$200000

; d0 address, d1 size | kind << 24, a0 caller; a6 SysBase (ThisTask at 276)
mt_rec:
	movem.l	d2/a2,-(sp)
	move.w	_mt_idx,d2
	addq.w	#1,_mt_idx
	and.w	#MT_N-1,d2
	lsl.w	#4,d2
	lea	_mt_ring,a2
	adda.w	d2,a2
	move.l	d0,(a2)+
	move.l	d1,(a2)+
	move.l	a0,(a2)+
	move.l	276(a6),(a2)
	movem.l	(sp)+,d2/a2
	rts

_mt_patch_alloc:
	move.l	d0,-(sp)		; the size; the caller at 4(sp)
	move.l	_mt_old_alloc,a1
	jsr	(a1)
	move.l	(sp)+,d1
	tst.l	d0
	beq.s	.x
	cmp.l	#CHIP_TOP,d0
	bhs.s	.x
	and.l	#$00FFFFFF,d1
	or.l	#$01000000,d1
	move.l	(sp),a0
	bsr	mt_rec
.x:	rts

_mt_patch_allocvec:
	move.l	d0,-(sp)
	move.l	_mt_old_allocvec,a1
	jsr	(a1)
	move.l	(sp)+,d1
	tst.l	d0
	beq.s	.x
	cmp.l	#CHIP_TOP,d0
	bhs.s	.x
	and.l	#$00FFFFFF,d1
	or.l	#$03000000,d1
	move.l	(sp),a0
	bsr	mt_rec
.x:	rts

_mt_patch_free:
	cmp.l	#CHIP_TOP,a1
	bhs.s	.go
	movem.l	d0/d1/a0/a1,-(sp)	; the caller at 16(sp)
	move.l	d0,d1
	and.l	#$00FFFFFF,d1
	or.l	#$02000000,d1
	move.l	a1,d0
	move.l	16(sp),a0
	bsr	mt_rec
	movem.l	(sp)+,d0/d1/a0/a1
.go:	move.l	_mt_old_free,-(sp)
	rts

_mt_patch_freevec:
	cmp.l	#CHIP_TOP,a1
	bhs.s	.go
	move.l	a1,d0
	beq.s	.go
	movem.l	d0/d1/a0/a1,-(sp)
	move.l	-4(a1),d1		; AllocVec's size, kept before the block
	and.l	#$00FFFFFF,d1
	or.l	#$04000000,d1
	move.l	16(sp),a0
	bsr	mt_rec
	movem.l	(sp)+,d0/d1/a0/a1
.go:	move.l	_mt_old_freevec,-(sp)
	rts

	section	mtdata,bss
	cnop	0,4
_mt_old_alloc:		ds.l	1
_mt_old_free:		ds.l	1
_mt_old_allocvec:	ds.l	1
_mt_old_freevec:	ds.l	1
_mt_idx:		ds.w	2
_mt_ring:		ds.b	MT_N*16
