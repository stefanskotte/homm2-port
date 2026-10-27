/* Rectangles of one interleaved chip RAM bitmap copied into another by the blitter while the
 * CPU goes on (the battle and castle screens' second buffer): a list of copies run one after
 * the other from the blitter interrupt through graphics.library's queue (QBlit), the routine
 * and the state in cpumerge.asm. One list at a time: bq_add, bq_add..., bq_start; anything
 * that touches the destinations (or frees them) calls bq_wait first. */
#ifndef H2_BLITQ_H
#define H2_BLITQ_H

#include <exec/types.h>
#include <hardware/blit.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <stddef.h>

#define BQ_MAX 128

typedef struct {
    const UBYTE *src; /* bltapt */
    UBYTE *dst;       /* bltdpt */
    UWORD mod;        /* bltamod = bltdmod */
    UWORD rows;       /* bltsizv */
    UWORD words;      /* bltsizh */
    UWORD pad;
} BqJob;

typedef struct {
    struct bltnode node;  /* QBlit's; its function and cleanup are bq_func, bq_cleanup */
    volatile UWORD next;  /* the next job the routine starts */
    volatile UWORD n;     /* jobs in the list */
    volatile UWORD busy;  /* queued and not finished (the cleanup routine clears it) */
    UWORD pad;
    BqJob job[BQ_MAX];
    volatile UWORD missed;  /* copies whose destination did not match the source when done */
    volatile UWORD missjob; /* the last such job's index */
    volatile UWORD early;   /* calls that came with the blitter still busy (waited for) */
} Bq;

extern Bq bq; /* cpumerge.asm */
int bq_func(void);
int bq_func_sz(void);
extern BOOL bq_classic; /* the jobs started through BLTSIZE, not BLTSIZV/BLTSIZH (battlegfx.c) */
int bq_cleanup(void);

/* cpumerge.asm's BQ_* offsets */
typedef char bq_offsets_ok[offsetof(Bq, next) == 18 && offsetof(Bq, n) == 20 && offsetof(Bq, busy) == 22 &&
                           offsetof(Bq, job) == 26 && sizeof(BqJob) == 16 &&
                           offsetof(Bq, missed) == 26 + BQ_MAX * 16 ? 1 : -1];

static inline BOOL bq_busy(void) { return bq.busy != 0; }

static inline void bq_wait(void)
{
    while (bq.busy)
        ;
}

/* Add a copy of rectangle (x0..x1, y0..y1) (x multiples of 16) of every plane from src to dst:
 * interleaved bitmaps with prow bytes per plane row, 8 planes a line. FALSE if the list is full
 * (the caller copies it some other way). Only while no list runs. */
static inline BOOL bq_add(const UBYTE *src, UBYTE *dst, UWORD prow, WORD x0, WORD y0, WORD x1, WORD y1)
{
    BqJob *j;
    ULONG off = (ULONG)y0 * prow * 8 + (x0 >> 3);
    if (bq.n >= BQ_MAX)
        return FALSE;
    j = &bq.job[bq.n++];
    j->src = src + off;
    j->dst = dst + off;
    j->words = (UWORD)((x1 - x0) >> 4);
    j->mod = (UWORD)(prow - j->words * 2);
    j->rows = (UWORD)((y1 - y0) * 8);
    return TRUE;
}

/* The same for plane p only of rectangle (x0..x1, y0..y1). */
static inline BOOL bq_add_plane(const UBYTE *src, UBYTE *dst, UWORD prow, int p, WORD x0, WORD y0, WORD x1, WORD y1)
{
    BqJob *j;
    ULONG off = (ULONG)y0 * prow * 8 + (ULONG)p * prow + (x0 >> 3);
    if (bq.n >= BQ_MAX)
        return FALSE;
    j = &bq.job[bq.n++];
    j->src = src + off;
    j->dst = dst + off;
    j->words = (UWORD)((x1 - x0) >> 4);
    j->mod = (UWORD)(prow * 8 - j->words * 2);
    j->rows = (UWORD)(y1 - y0);
    return TRUE;
}

/* Run the list added since the last start (nothing if it is empty). */
static inline void bq_start(void)
{
    if (!bq.n)
        return;
    bq.next = 0;
    bq.busy = 1;
    bq.node.n = NULL;
    bq.node.function = bq_classic ? bq_func_sz : bq_func;
    bq.node.stat = CLEANUP;
    bq.node.blitsize = 0;
    bq.node.beamsync = 0;
    bq.node.cleanup = bq_cleanup;
    QBlit(&bq.node);
}

/* The copies not started yet are taken off the list (the caller does them itself); the one
 * running, if any, still has to be waited for (bq_wait). Returns the first job taken: jobs
 * from there to *n (the list's length before) are the caller's. */
static inline int bq_steal(int *n)
{
    int first;
    Disable();
    *n = bq.n;
    first = bq.next;
    bq.n = (UWORD)first;
    Enable();
    return first;
}

/* Wait for the list, then start a new one. */
static inline void bq_reset(void)
{
    bq_wait();
    bq.n = 0;
}

#endif
