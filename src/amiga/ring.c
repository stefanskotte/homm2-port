#include "ring.h"

#include <exec/memory.h>
#include <hardware/blit.h>
#include <hardware/custom.h>
#include <proto/exec.h>

#include "blit.h"

#define CUSTOM ((volatile struct Custom *)0xdff000)

#ifdef H2_RTG
/* ---------------------------------------------------------------- RTG: chunky, in fast RAM */
#include <string.h>

#include "display.h"

BOOL ring_alloc(Ring *r)
{
    memset(r, 0, sizeof *r);
    if (!(r->mem = AllocVec(RING_N, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    r->memsize = RING_N;
    r->plane[0] = r->mem;
    return TRUE;
}

void ring_free(Ring *r)
{
    FreeVec(r->mem);
    r->mem = r->plane[0] = NULL;
}

void ring_dirty(Ring *r, LONG x0, LONG y0, LONG x1, LONG y1)
{
    RClip n;
    int i;
    if (x0 >= x1 || y0 >= y1)
        return;
    n.x0 = (WORD)x0, n.y0 = (WORD)y0, n.x1 = (WORD)x1, n.y1 = (WORD)y1;
    for (;;) { /* joined with any it touches */
        BOOL merged = FALSE;
        for (i = 0; i < r->ndirty; i++) {
            RClip *d = &r->dirty[i];
            if (d->x0 <= n.x1 && n.x0 <= d->x1 && d->y0 <= n.y1 && n.y0 <= d->y1) {
                if (d->x0 < n.x0) n.x0 = d->x0;
                if (d->y0 < n.y0) n.y0 = d->y0;
                if (d->x1 > n.x1) n.x1 = d->x1;
                if (d->y1 > n.y1) n.y1 = d->y1;
                r->dirty[i] = r->dirty[--r->ndirty];
                merged = TRUE;
                break;
            }
        }
        if (!merged)
            break;
    }
    if (r->ndirty == RING_DIRTY_MAX) { /* full: all in one */
        for (i = 1; i < r->ndirty; i++) {
            RClip *d = &r->dirty[i];
            if (d->x0 < r->dirty[0].x0) r->dirty[0].x0 = d->x0;
            if (d->y0 < r->dirty[0].y0) r->dirty[0].y0 = d->y0;
            if (d->x1 > r->dirty[0].x1) r->dirty[0].x1 = d->x1;
            if (d->y1 > r->dirty[0].y1) r->dirty[0].y1 = d->y1;
        }
        r->ndirty = 1;
        if (n.x0 < r->dirty[0].x0) r->dirty[0].x0 = n.x0;
        if (n.y0 < r->dirty[0].y0) r->dirty[0].y0 = n.y0;
        if (n.x1 > r->dirty[0].x1) r->dirty[0].x1 = n.x1;
        if (n.y1 > r->dirty[0].y1) r->dirty[0].y1 = n.y1;
        return;
    }
    r->dirty[r->ndirty++] = n;
}

void ring_to_screen(Ring *r, LONG mx, LONG my, WORD sx, WORD sy, WORD w, WORD h)
{
    while (h > 0) {
        ULONG a = ring_addr(mx, my);
        WORD n;
        if (a + (ULONG)w <= RING_N) {
            /* rows that fit before the end of the ring, in one write */
            n = (WORD)((RING_N - a - (ULONG)w) / RING_PX + 1);
            if (n > h)
                n = h;
            display_write(r->mem + a, RING_PX, sx, sy, w, n);
        } else { /* the row that crosses the end: in two */
            WORD k = (WORD)(RING_N - a);
            display_write(r->mem + a, RING_PX, sx, sy, k, 1);
            display_write(r->mem, RING_PX, (WORD)(sx + k), sy, (WORD)(w - k), 1);
            n = 1;
        }
        my += n, sy = (WORD)(sy + n), h = (WORD)(h - n);
    }
}

void ring_flush(Ring *r, LONG vx, LONG vy, WORD w, WORD h)
{
    int i;
    for (i = 0; i < r->ndirty; i++) {
        const RClip *d = &r->dirty[i];
        LONG x0 = d->x0 > vx ? d->x0 : vx, y0 = d->y0 > vy ? d->y0 : vy;
        LONG x1 = d->x1 < vx + w ? d->x1 : vx + w, y1 = d->y1 < vy + h ? d->y1 : vy + h;
        if (x0 < x1 && y0 < y1)
            ring_to_screen(r, x0, y0, (WORD)(x0 - vx), (WORD)(y0 - vy), (WORD)(x1 - x0), (WORD)(y1 - y0));
    }
    r->ndirty = 0;
}

/* Rows of w pixels between the ring (map pixel (x, y) on) and lin (bpr bytes apart). */
void ring_copy_rect(Ring *r, LONG x, LONG y, UWORD wbytes, UWORD h, UBYTE *const lin[8], UWORD bpr, BOOL to_ring)
{
    UWORD row;
    for (row = 0; row < h; row++) {
        ULONG a = ring_addr(x, y + row), k = wbytes;
        UBYTE *l = lin[0] + (ULONG)row * bpr;
        if (a + k > RING_N)
            k = RING_N - a;
        if (to_ring) {
            CopyMem(l, r->mem + a, k);
            if (k < wbytes)
                CopyMem(l + k, r->mem, wbytes - k);
        } else {
            CopyMem(r->mem + a, l, k);
            if (k < wbytes)
                CopyMem(r->mem, l + k, wbytes - k);
        }
    }
    if (to_ring)
        ring_dirty(r, x, y, x + wbytes, y + h);
}

void ring_clear(Ring *r, const RClip *c)
{
    LONG y;
    for (y = c->y0; y < c->y1; y++) {
        ULONG a = ring_addr(c->x0, y), k = (ULONG)(c->x1 - c->x0);
        if (a + k > RING_N) {
            memset(r->mem + a, 0, RING_N - a);
            memset(r->mem, 0, k - (RING_N - a));
        } else
            memset(r->mem + a, 0, k);
    }
    ring_dirty(r, c->x0, c->y0, c->x1, c->y1);
}

/* (The blitter's strips: not on RTG.) */
void ring_tile(Ring *r, WORD x, WORD y, const UWORD *tile, const RClip *c) { (void)r, (void)x, (void)y, (void)tile, (void)c; }
void ring_sprite(Ring *r, WORD x, WORD y, UWORD w, UWORD h, const UWORD *img, const UWORD *mask, const RClip *c)
{
    (void)r, (void)x, (void)y, (void)w, (void)h, (void)img, (void)mask, (void)c;
}
void ring_shadow(Ring *r, WORD x, WORD y, UWORD w, UWORD h, const UWORD *mask, const RClip *c)
{
    (void)r, (void)x, (void)y, (void)w, (void)h, (void)mask, (void)c;
}

#else

#define USE_A 0x0800
#define USE_B 0x0400
#define USE_C 0x0200
#define USE_D 0x0100
#define MT_COOKIE 0xCA
#define MT_A_OR_C 0xFA
#define MT_COPY_A 0xF0
#define MT_ZERO 0x00

#define ALLOC_SIZE (9UL << 16)

/* ---------------------------------------------------------------- memory */

BOOL ring_alloc(Ring *r)
{
    ULONG base, cur, start[8], end;
    int k;
    UBYTE *m = AllocMem(ALLOC_SIZE, MEMF_CHIP | MEMF_CLEAR);
    if (!m)
        return FALSE;
    /* Lay the planes out so none crosses a 64 KB page, then give the gaps back. */
    base = cur = (ULONG)m;
    for (k = 0; k < 8; k++) {
        ULONG s = (cur + 7) & ~7UL;
        if ((s >> 16) != ((s + RING_PLANE - 1) >> 16))
            s = ((s >> 16) + 1) << 16;
        start[k] = s;
        cur = s + RING_PLANE;
    }
    end = base + ALLOC_SIZE;
    if (start[0] > base)
        FreeMem((APTR)base, start[0] - base);
    for (k = 0; k < 8; k++) {
        ULONG next = k < 7 ? start[k + 1] : end;
        if (next > start[k] + RING_PLANE)
            FreeMem((APTR)(start[k] + RING_PLANE), next - start[k] - RING_PLANE);
        r->plane[k] = (UBYTE *)(start[k] + RING_GUARD);
    }
    r->mem = NULL; /* freed plane by plane */
    r->memsize = 0;
    r->blits = 0;
    r->chip_writes = 0;
    r->mirror = AllocVec(8 * RING_N, MEMF_ANY | MEMF_CLEAR); /* as the planes: clear */
    return TRUE;
}

/* A blit is about to change the ring behind the mirror's back. */
static void no_mirror(Ring *r)
{
    if (r->mirror) {
        FreeVec(r->mirror);
        r->mirror = NULL;
    }
}

void ring_free(Ring *r)
{
    int k;
    no_mirror(r);
    for (k = 0; k < 8; k++)
        if (r->plane[k]) {
            FreeMem(r->plane[k] - RING_GUARD, RING_PLANE);
            r->plane[k] = NULL;
        }
}

/* ---------------------------------------------------------------- placement */

/* Run emit at the blit's ring offset lo (first byte written, any value: it is taken modulo
 * RING_N) and again at +-RING_N where it touches the start of the ring or crosses its end. */
typedef void (*Emit)(Ring *r, LONG off, const void *ctx);

static void place(Ring *r, LONG lo, ULONG span, Emit emit, const void *ctx)
{
    no_mirror(r);
    lo %= (LONG)RING_N;
    if (lo < 0)
        lo += (LONG)RING_N;
    emit(r, lo, ctx);
    if ((ULONG)lo + span > RING_N)
        emit(r, lo - (LONG)RING_N, ctx);
    if (lo < RING_W)
        emit(r, lo + (LONG)RING_N, ctx);
}

/* Word span of a w-pixel object at x, clipped to [c->x0, c->x1), as in blit.c. */
typedef struct {
    WORD dstart, k0, words;
    UWORD fwm, lwm, shift;
} Span;

static BOOL span(WORD x, UWORD w, const RClip *c, Span *sp)
{
    WORD ww = (w + 15) >> 4, xw = x >> 4, s = x & 15;
    WORD dwa = xw, dwb = xw + ww - 1 + (s ? 1 : 0);
    WORD cw0 = c->x0 >> 4, cw1 = (c->x1 >> 4) - 1, dend, last;

    if (dwb < cw0 || dwa > cw1)
        return FALSE;
    sp->shift = s;
    sp->fwm = 0xFFFF;
    sp->lwm = 0xFFFF;
    sp->dstart = dwa;
    sp->k0 = 0;
    if (dwa < cw0) {
        if (s) {
            sp->dstart = cw0 - 1;
            sp->fwm = (1 << s) - 1;
        } else {
            sp->dstart = cw0;
        }
        sp->k0 = sp->dstart - xw;
    }
    dend = dwb > cw1 ? cw1 : dwb;
    sp->words = dend - sp->dstart + 1;
    if (sp->words <= 0)
        return FALSE;
    last = sp->k0 + sp->words - 1;
    if (s)
        sp->lwm = (last >= ww) ? 0 : (UWORD)(0xFFFF << s);
    return TRUE;
}

static BOOL rows(WORD y, UWORD h, const RClip *c, WORD *sy, WORD *n)
{
    WORD a = 0, b = (WORD)h;
    if (y < c->y0)
        a = c->y0 - y;
    if (y + b > c->y1)
        b = c->y1 - y;
    *sy = a;
    *n = b - a;
    return *n > 0;
}

/* ---------------------------------------------------------------- tiles */

typedef struct {
    const UBYTE *src; /* plane 0 of the first word to copy */
    UWORD words, lines;
} TileJob;

static void emit_tile(Ring *r, LONG off, const void *ctx)
{
    const TileJob *j = ctx;
    int p;
    blit_wait();
    CUSTOM->bltcon0 = USE_A | USE_D | MT_COPY_A;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = 0xFFFF;
    CUSTOM->bltalwm = 0xFFFF;
    CUSTOM->bltamod = (WORD)(32 - j->words * 2);
    CUSTOM->bltdmod = (WORD)(RING_W - j->words * 2);
    for (p = 0; p < 8; p++) {
        if (p)
            blit_wait();
        CUSTOM->bltapt = (APTR)(j->src + p * 4);
        CUSTOM->bltdpt = r->plane[p] + off;
        CUSTOM->bltsizv = j->lines;
        CUSTOM->bltsizh = j->words;
    }
    r->blits += 8;
}

void ring_tile(Ring *r, WORD x, WORD y, const UWORD *tile, const RClip *c)
{
    WORD xw = x >> 4, w0 = c->x0 >> 4, w1 = c->x1 >> 4, sy, n;
    TileJob j;
    if (w0 < xw)
        w0 = xw;
    if (w1 > xw + 2)
        w1 = xw + 2;
    if (w1 <= w0 || !rows(y, 32, c, &sy, &n))
        return;
    j.src = (const UBYTE *)tile + sy * 32 + (w0 - xw) * 2;
    j.words = (UWORD)(w1 - w0);
    j.lines = (UWORD)n;
    place(r, (LONG)ring_addr((LONG)w0 << 4, y + sy), (ULONG)(n - 1) * RING_W + j.words * 2, emit_tile, &j);
}

static void emit_clear(Ring *r, LONG off, const void *ctx)
{
    const TileJob *j = ctx;
    int p;
    blit_wait();
    CUSTOM->bltcon0 = USE_D | MT_ZERO;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltdmod = (WORD)(RING_W - j->words * 2);
    for (p = 0; p < 8; p++) {
        if (p)
            blit_wait();
        CUSTOM->bltdpt = r->plane[p] + off;
        CUSTOM->bltsizv = j->lines;
        CUSTOM->bltsizh = j->words;
    }
    r->blits += 8;
}

void ring_clear(Ring *r, const RClip *c)
{
    TileJob j;
    if (c->x1 <= c->x0 || c->y1 <= c->y0)
        return;
    j.src = NULL;
    j.words = (UWORD)((c->x1 - c->x0) >> 4);
    j.lines = (UWORD)(c->y1 - c->y0);
    place(r, (LONG)ring_addr(c->x0, c->y0), (ULONG)(j.lines - 1) * RING_W + j.words * 2, emit_clear, &j);
}

/* ---------------------------------------------------------------- sprites */

typedef struct {
    const UBYTE *img, *mask; /* first source word of plane 0 */
    UWORD srow;              /* bytes per plane row of the source */
    Span sp;
    UWORD lines;
} SpriteJob;

static void emit_sprite(Ring *r, LONG off, const void *ctx)
{
    const SpriteJob *j = ctx;
    WORD smod = (WORD)(j->srow * 8 - j->sp.words * 2), dmod = (WORD)(RING_W - j->sp.words * 2);
    WORD mmod = (WORD)(j->srow - j->sp.words * 2); /* one-plane mask */
    int p;
    blit_wait();
    CUSTOM->bltcon0 = (j->sp.shift << ASHIFTSHIFT) | USE_A | USE_B | USE_C | USE_D | MT_COOKIE;
    CUSTOM->bltcon1 = j->sp.shift << BSHIFTSHIFT;
    CUSTOM->bltafwm = j->sp.fwm;
    CUSTOM->bltalwm = j->sp.lwm;
    CUSTOM->bltamod = mmod;
    CUSTOM->bltbmod = smod;
    CUSTOM->bltcmod = dmod;
    CUSTOM->bltdmod = dmod;
    for (p = 0; p < 8; p++) {
        UBYTE *d = r->plane[p] + off;
        if (p)
            blit_wait();
        CUSTOM->bltapt = (APTR)j->mask;
        CUSTOM->bltbpt = (APTR)(j->img + p * j->srow);
        CUSTOM->bltcpt = d;
        CUSTOM->bltdpt = d;
        CUSTOM->bltsizv = j->lines;
        CUSTOM->bltsizh = (UWORD)j->sp.words;
    }
    r->blits += 8;
}

void ring_sprite(Ring *r, WORD x, WORD y, UWORD w, UWORD h, const UWORD *img, const UWORD *mask, const RClip *c)
{
    SpriteJob j;
    WORD sy, n;
    ULONG soff;
    if (!rows(y, h, c, &sy, &n) || !span(x, w, c, &j.sp))
        return;
    j.srow = (UWORD)(((w + 15) >> 4) * 2);
    soff = (ULONG)sy * j.srow * 8 + j.sp.k0 * 2;
    j.img = (const UBYTE *)img + soff;
    j.mask = (const UBYTE *)mask + (ULONG)sy * j.srow + j.sp.k0 * 2;
    j.lines = (UWORD)n;
    place(r, (LONG)(y + sy) * RING_W + j.sp.dstart * 2, (ULONG)(n - 1) * RING_W + j.sp.words * 2, emit_sprite, &j);
}

static void emit_shadow(Ring *r, LONG off, const void *ctx)
{
    const SpriteJob *j = ctx;
    WORD dmod = (WORD)(RING_W - j->sp.words * 2);
    UBYTE *d = r->plane[7] + off;
    blit_wait();
    CUSTOM->bltcon0 = (j->sp.shift << ASHIFTSHIFT) | USE_A | USE_C | USE_D | MT_A_OR_C;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = j->sp.fwm;
    CUSTOM->bltalwm = j->sp.lwm;
    CUSTOM->bltamod = (WORD)(j->srow - j->sp.words * 2);
    CUSTOM->bltcmod = dmod;
    CUSTOM->bltdmod = dmod;
    CUSTOM->bltapt = (APTR)j->mask;
    CUSTOM->bltcpt = d;
    CUSTOM->bltdpt = d;
    CUSTOM->bltsizv = j->lines;
    CUSTOM->bltsizh = (UWORD)j->sp.words;
    r->blits++;
}

void ring_shadow(Ring *r, WORD x, WORD y, UWORD w, UWORD h, const UWORD *mask, const RClip *c)
{
    SpriteJob j;
    WORD sy, n;
    if (!rows(y, h, c, &sy, &n) || !span(x, w, c, &j.sp))
        return;
    j.srow = (UWORD)(((w + 15) >> 4) * 2);
    j.mask = (const UBYTE *)mask + (ULONG)sy * j.srow + j.sp.k0 * 2;
    j.img = NULL;
    j.lines = (UWORD)n;
    place(r, (LONG)(y + sy) * RING_W + j.sp.dstart * 2, (ULONG)(n - 1) * RING_W + j.sp.words * 2, emit_shadow, &j);
}

/* One plane row of n bytes between the ring (plane pl, mirror mi or NULL) at offset a (no
 * wrap within it) and l: longwords where a allows, only those that differ written through
 * the mirror. */
static void copy_seg(UBYTE *pl, UBYTE *mi, ULONG a, UBYTE *l, ULONG n, BOOL to_ring)
{
    ULONG k = 0;
    if (!to_ring) {
        const UBYTE *src = mi ? mi : pl;
        for (; k < n; k++)
            l[k] = src[a + k];
        return;
    }
    for (; k < n && ((a + k) & 3); k++) /* to a longword boundary */
        if (!mi || mi[a + k] != l[k]) {
            if (mi)
                mi[a + k] = l[k];
            pl[a + k] = l[k];
            if (a + k < RING_W)
                pl[a + k + RING_N] = l[k];
        }
    for (; k + 4 <= n; k += 4) {
        ULONG v = *(const ULONG *)(l + k);
        if (mi) {
            if (*(ULONG *)(mi + a + k) == v)
                continue;
            *(ULONG *)(mi + a + k) = v;
        }
        *(ULONG *)(pl + a + k) = v;
        if (a + k < RING_W) /* the guard mirrors the start (RING_W is a multiple of 4) */
            *(ULONG *)(pl + a + k + RING_N) = v;
    }
    for (; k < n; k++)
        if (!mi || mi[a + k] != l[k]) {
            if (mi)
                mi[a + k] = l[k];
            pl[a + k] = l[k];
            if (a + k < RING_W)
                pl[a + k + RING_N] = l[k];
        }
}

void ring_copy_rect(Ring *r, LONG x, LONG y, UWORD wbytes, UWORD h, UBYTE *const lin[8], UWORD bpr, BOOL to_ring)
{
    UWORD row;
    int p;
    for (row = 0; row < h; row++) {
        ULONG a0 = ring_addr(x, y + row);
        ULONG n0 = a0 + wbytes > RING_N ? RING_N - a0 : wbytes; /* up to the end of the ring, the rest from its start */
        for (p = 0; p < 8; p++) {
            UBYTE *pl = r->plane[p], *l = lin[p] + (ULONG)row * bpr;
            UBYTE *mi = r->mirror ? r->mirror + p * RING_N : NULL;
            copy_seg(pl, mi, a0, l, n0, to_ring);
            if (n0 < wbytes)
                copy_seg(pl, mi, 0, l + n0, wbytes - n0, to_ring);
        }
    }
}
#endif
