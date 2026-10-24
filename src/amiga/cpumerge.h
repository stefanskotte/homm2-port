/* Masked planar images merged in by the CPU (cpumerge.asm): the inner loop of the castle and
 * battle screens' put_img and of the map composites' compose_sprite. */
#ifndef H2_CPUMERGE_H
#define H2_CPUMERGE_H

#include <exec/types.h>
#include <stddef.h>

typedef struct {
    ULONG *dest;          /* plane 0 longword of the first column */
    LONG dstep;           /* bytes from one destination plane to the next */
    const UBYTE *mask;    /* mask row at the first column's byte offset b; NULL: no image */
    const UBYTE *img;     /* image plane 0 row at that byte (planes sstep bytes apart) */
    const UBYTE *shadow;  /* shadow row at that byte (OR-ed into plane 7), NULL: none */
    LONG sstep;
    UWORD n;              /* columns (destination longwords), >= 1 */
    UWORD sh;             /* bits: each column's 32 bits start at bit sh of byte b (+ 4 per column) */
    ULONG emask;          /* AND-ed into the mask's and the shadow's bits (edge clipping) */
    UWORD rows;           /* >= 1 */
    UWORD pad;            /* (the assembler's offsets: LONGs are only word-aligned on m68k) */
    LONG dnext;           /* bytes from one row to the next: destination, */
    LONG mnext;           /* mask and shadow, */
    LONG inext;           /* image */
} MergeRun;

/* For each row and column: m = 32 bits of the mask (& emask); every plane d = (d & ~m) |
 * (bits & m); then plane 7 |= the shadow's bits (& emask). Every row must have 5 readable bytes
 * at each column's byte offset. Moves r's row pointers (and rows) on as it goes. */
void merge_run(MergeRun *r);

/* merge_run over all of a picture's columns in one pass: the first column through r.emask, the
 * last (when r.n > 1) through elast, the ones between whole. */
typedef struct {
    MergeRun r;
    ULONG elast;
} MergeRun3;
void merge_run3(MergeRun3 *r);

/* cpumerge.asm's MR_* offsets */
typedef char merge_run_offsets_ok[offsetof(MergeRun, n) == 24 && offsetof(MergeRun, emask) == 28 &&
                                  offsetof(MergeRun, rows) == 32 && offsetof(MergeRun, dnext) == 36 &&
                                  offsetof(MergeRun, inext) == 44 && offsetof(MergeRun3, elast) == 48 ? 1 : -1];

#endif
