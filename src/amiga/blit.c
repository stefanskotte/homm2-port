#include "blit.h"

#include <hardware/blit.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <proto/graphics.h>

#define CUSTOM ((volatile struct Custom *)0xdff000)

/* BLTCON0 channel enables. */
#define USE_A 0x0800
#define USE_B 0x0400
#define USE_C 0x0200
#define USE_D 0x0100
/* Minterms. */
#define MT_COOKIE 0xCA /* D = AB + ~AC */
#define MT_A_OR_C 0xFA
#define MT_COPY_A 0xF0
#define MT_ZERO 0x00

static BOOL hogging;

void blit_begin(BOOL hog)
{
    OwnBlitter();
    hogging = hog;
    if (hog)
        CUSTOM->dmacon = DMAF_SETCLR | DMAF_BLITHOG;
}

void blit_end(void)
{
    blit_wait();
    if (hogging)
        CUSTOM->dmacon = DMAF_BLITHOG;
    hogging = FALSE;
    DisownBlitter();
}

void blit_wait(void)
{
    /* The first read works around the early-AGA BBUSY glitch. */
    (void)CUSTOM->dmaconr;
    while (CUSTOM->dmaconr & DMAF_BLTDONE)
        ;
}

static inline void start(UWORD lines, UWORD words)
{
    CUSTOM->bltsizv = lines;
    CUSTOM->bltsizh = words;
}

void blit_tile(const Target *t, WORD x, WORD y, const UWORD *tile)
{
    UBYTE *d = t->base + (LONG)y * t->line_bytes + (x >> 3);
    blit_wait();
    CUSTOM->bltcon0 = USE_A | USE_D | MT_COPY_A;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = 0xFFFF;
    CUSTOM->bltalwm = 0xFFFF;
    CUSTOM->bltapt = (APTR)tile;
    CUSTOM->bltdpt = d;
    CUSTOM->bltamod = 0;
    CUSTOM->bltdmod = t->plane_bytes - 4;
    start(32 * NPLANES, 2);
}

void cpu_tile(const Target *t, WORD x, WORD y, const UWORD *tile)
{
    const ULONG *s = (const ULONG *)tile;
    UBYTE *d = t->base + (LONG)y * t->line_bytes + (x >> 3);
    UWORD step = t->plane_bytes, n;
    for (n = 0; n < 32 * NPLANES; n++) {
        *(ULONG *)d = *s++;
        d += step;
    }
}

/* Work out the source/destination word span of a w-pixel-wide object at x, clipped to c.
 * Returns FALSE if nothing is visible. Channel A masks apply before the shift, and the
 * shifter carries a line's last word into the next line's first, so the last word read is
 * always masked so nothing carries over. */
typedef struct {
    WORD dstart;      /* first destination word */
    WORD k0;          /* first source word */
    WORD words;       /* words per line */
    UWORD fwm, lwm;   /* first / last word masks for channel A */
    UWORD shift;
} Span;

static BOOL span(WORD x, UWORD w, const Clip *c, Span *sp)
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
            /* Read one word early so its low bits shift into the first visible word;
             * the word they leave behind is masked out of the (unchanged) left neighbour. */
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
        /* Past the row: garbage, mask it all. Inside: mask the bits that would carry over. */
        sp->lwm = (last >= ww) ? 0 : (UWORD)(0xFFFF << s);
    return TRUE;
}

void blit_sprite(const Target *t, WORD x, WORD y, UWORD w, UWORD h, const UWORD *img, const UWORD *mask,
                 const Clip *c)
{
    Span sp;
    WORD sy = 0, rows = h;
    UWORD srow = ((w + 15) >> 4) * 2;
    ULONG soff;
    UBYTE *d;

    if (y < c->y0)
        sy = c->y0 - y;
    if (y + rows > c->y1)
        rows = c->y1 - y;
    rows -= sy;
    if (rows <= 0 || !span(x, w, c, &sp))
        return;
    soff = (ULONG)sy * srow * NPLANES + sp.k0 * 2;
    d = t->base + (LONG)(y + sy) * t->line_bytes + sp.dstart * 2;

    blit_wait();
    CUSTOM->bltcon0 = (sp.shift << ASHIFTSHIFT) | USE_A | USE_B | USE_C | USE_D | MT_COOKIE;
    CUSTOM->bltcon1 = sp.shift << BSHIFTSHIFT;
    CUSTOM->bltafwm = sp.fwm;
    CUSTOM->bltalwm = sp.lwm;
    CUSTOM->bltapt = (UBYTE *)mask + soff;
    CUSTOM->bltbpt = (UBYTE *)img + soff;
    CUSTOM->bltcpt = d;
    CUSTOM->bltdpt = d;
    CUSTOM->bltamod = srow - sp.words * 2;
    CUSTOM->bltbmod = srow - sp.words * 2;
    CUSTOM->bltcmod = t->plane_bytes - sp.words * 2;
    CUSTOM->bltdmod = t->plane_bytes - sp.words * 2;
    start(rows * NPLANES, sp.words);
}

void blit_shadow(const Target *t, WORD x, WORD y, UWORD w, UWORD h, const UWORD *mask, const Clip *c)
{
    Span sp;
    WORD sy = 0, rows = h;
    UWORD srow = ((w + 15) >> 4) * 2;
    UBYTE *d;

    if (y < c->y0)
        sy = c->y0 - y;
    if (y + rows > c->y1)
        rows = c->y1 - y;
    rows -= sy;
    if (rows <= 0 || !span(x, w, c, &sp))
        return;
    d = t->base + (LONG)(y + sy) * t->line_bytes + 7 * t->plane_bytes + sp.dstart * 2;

    blit_wait();
    CUSTOM->bltcon0 = (sp.shift << ASHIFTSHIFT) | USE_A | USE_C | USE_D | MT_A_OR_C;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltafwm = sp.fwm;
    CUSTOM->bltalwm = sp.lwm;
    CUSTOM->bltapt = (UBYTE *)mask + (ULONG)sy * srow + sp.k0 * 2;
    CUSTOM->bltcpt = d;
    CUSTOM->bltdpt = d;
    CUSTOM->bltamod = srow - sp.words * 2;
    CUSTOM->bltcmod = t->line_bytes - sp.words * 2;
    CUSTOM->bltdmod = t->line_bytes - sp.words * 2;
    start(rows, sp.words);
}

void blit_clear(const Target *t, WORD x, WORD y, UWORD w, UWORD h)
{
    UWORD words = w >> 4;
    blit_wait();
    CUSTOM->bltcon0 = USE_D | MT_ZERO;
    CUSTOM->bltcon1 = 0;
    CUSTOM->bltdpt = t->base + (LONG)y * t->line_bytes + (x >> 3);
    CUSTOM->bltdmod = t->plane_bytes - words * 2;
    start(h * NPLANES, words);
}

void blit_copy(const Target *t, WORD sx, WORD sy, WORD dx, WORD dy, UWORD w, UWORD h)
{
    UWORD words = w >> 4;
    UBYTE *s = t->base + (LONG)sy * t->line_bytes + (sx >> 3);
    UBYTE *d = t->base + (LONG)dy * t->line_bytes + (dx >> 3);
    BOOL desc = (d > s);
    blit_wait();
    CUSTOM->bltcon0 = USE_A | USE_D | MT_COPY_A;
    CUSTOM->bltcon1 = desc ? BLITREVERSE : 0;
    CUSTOM->bltafwm = 0xFFFF;
    CUSTOM->bltalwm = 0xFFFF;
    if (desc) {
        /* Overlapping move towards higher addresses: run backwards from the last word. */
        LONG last = (LONG)(h * NPLANES - 1) * t->plane_bytes + (words - 1) * 2;
        s += last;
        d += last;
    }
    CUSTOM->bltapt = s;
    CUSTOM->bltdpt = d;
    CUSTOM->bltamod = t->plane_bytes - words * 2;
    CUSTOM->bltdmod = t->plane_bytes - words * 2;
    start(h * NPLANES, words);
}
