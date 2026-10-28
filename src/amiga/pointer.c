#include "pointer.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "display.h"

#ifdef H2_RTG
/* The RTG build: the game's own pointers (ADVMCO.ICN: 0 the arrow, 1 the hourglass) in their
 * colours, drawn by rtgdisplay.c. */
#include "chunky.h"

#define PTR_SIDE 64

static UBYTE *bank_file;
static UBYTE pix[2][PTR_SIDE * PTR_SIDE], opq[2][PTR_SIDE * PTR_SIDE];
static UWORD pw[2], ph[2];
static BOOL loaded, busy;

static UWORD be16p(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }

/* Image i of the bank into pix[k], opq[k]: drawn over 0, and its silhouette over 0. */
static BOOL take(int k, unsigned i)
{
    SpriteRec r;
    Chunky c;
    UWORD n = be16p(bank_file + 4);
    if (i >= n)
        return FALSE;
    memset(&r, 0, sizeof r);
    sprite_rec(&r, bank_file + 8 + i * 24UL, bank_file + 8 + n * 24UL + 4);
    if (r.img == NO_DATA)
        return FALSE;
    pw[k] = r.w > PTR_SIDE ? PTR_SIDE : r.w;
    ph[k] = r.h > PTR_SIDE ? PTR_SIDE : r.h;
    c.pitch = pw[k], c.w = (WORD)pw[k], c.h = (WORD)ph[k];
    c.base = pix[k];
    memset(pix[k], 0, sizeof pix[k]);
    ck_sprite(&c, NULL, &r, 0, 0, FALSE);
    c.base = opq[k];
    memset(opq[k], 0, sizeof opq[k]);
    ck_sprite_colour(&c, NULL, &r, 0, 0, FALSE, 1);
    return TRUE;
}

static void show(int k) { display_pointer_set(pix[k], opq[k], pw[k], ph[k], 0, 0); }

BOOL pointer_load(const char *dir, UBYTE *pal)
{
    ULONG len;
    (void)pal; /* (the pointer is in the palette's own colours) */
    if (!(bank_file = load_data(dir, "ADVMCO.obj", &len, MEMF_ANY)))
        return FALSE;
    if (len < 12 || memcmp(bank_file, "H2OB", 4) || !take(0, 0)) {
        PutStr("ADVMCO.obj: not an RTG bank with the pointer\n");
        FreeVec(bank_file);
        bank_file = NULL;
        return FALSE;
    }
    if (!take(1, 1))
        pw[1] = 0;
    FreeVec(bank_file); /* (drawn into pix[] and opq[]: the bank is not needed any more) */
    bank_file = NULL;
    loaded = TRUE;
    busy = FALSE;
    show(0);
    pointer_move(320, 240);
    return TRUE;
}

void pointer_free(void)
{
    if (loaded)
        display_pointer_set(NULL, NULL, 0, 0, 0, 0);
    loaded = FALSE;
}

void pointer_move(WORD x, WORD y) { display_pointer_move(x, y); }

void pointer_busy(BOOL on)
{
    if (!loaded || on == busy || (on && !pw[1]))
        return;
    busy = on;
    show(on ? 1 : 0);
    display_pointer_update(); /* at once: a load holds the frames up */
}

void pointer_idle(void) { pointer_busy(FALSE); }

const UWORD *pointer_sprite(int n, int field)
{
    (void)n, (void)field;
    return NULL;
}

#else
#define MAX_H 32
#define FIELD_ROWS MAX_H /* interlaced: MAX_H / 2 + 1 */
#define SPR_BYTES (16 + FIELD_ROWS * 16 + 16)

static UBYTE *mem;
static UWORD *spr[2], *spr_odd; /* the fields' data; DblPAL: the attached sprite's */
static UBYTE *pix, *arrow, *wait_pix; /* pix: the one shown (the arrow or the hourglass) */
static UWORD pw, ph, aw, ah, ww, wh;
static WORD px, py;
static BOOL busy;

BOOL pointer_load(const char *dir, UBYTE *pal)
{
    ULONG len;
    UBYTE *f = load_data(dir, "pointer.bin", &len, MEMF_ANY);
    if (!f)
        return FALSE;
    pw = (UWORD)((f[4] << 8) | f[5]);
    ph = (UWORD)((f[6] << 8) | f[7]);
    if (memcmp(f, "H2PT", 4) || pw > 64 || ph > MAX_H || len < 17UL + pw * ph) {
        PutStr("pointer.bin: unexpected layout\n");
        FreeVec(f);
        return FALSE;
    }
    CopyMem(f + 8, pal + UI_POINTER_COLOUR * 3, 9);
    pix = AllocVec((ULONG)pw * ph, MEMF_ANY);
    mem = AllocMem(SPR_BYTES * 3, MEMF_CHIP | MEMF_CLEAR); /* 8-byte aligned for the 64-bit fetch */
    if (!pix || !mem) {
        FreeVec(f);
        return FALSE;
    }
    CopyMem(f + 17, pix, (ULONG)pw * ph);
    arrow = pix, aw = pw, ah = ph;
    {
        /* the wait cursor (h2conv since 0.2; without it the arrow stays while loading) */
        const UBYTE *w = f + 17 + (ULONG)pw * ph;
        if (len >= 17UL + pw * ph + 8 && !memcmp(w, "H2WT", 4)) {
            ww = (UWORD)((w[4] << 8) | w[5]);
            wh = (UWORD)((w[6] << 8) | w[7]);
            if (ww <= 64 && wh <= MAX_H && len >= 17UL + pw * ph + 8 + (ULONG)ww * wh &&
                (wait_pix = AllocVec((ULONG)ww * wh, MEMF_ANY)))
                CopyMem((APTR)(w + 8), wait_pix, (ULONG)ww * wh);
        }
    }
    spr[0] = (UWORD *)mem;
    spr[1] = (UWORD *)(mem + SPR_BYTES);
    spr_odd = (UWORD *)(mem + 2 * SPR_BYTES);
    FreeVec(f);
    pointer_move(320, 240);
    return TRUE;
}

void pointer_free(void)
{
    if (mem)
        FreeMem(mem, SPR_BYTES * 3);
    FreeVec(arrow);
    FreeVec(wait_pix);
    mem = NULL;
    pix = arrow = wait_pix = NULL;
    busy = FALSE;
}

void pointer_idle(void) { pointer_busy(FALSE); }

void pointer_busy(BOOL on)
{
    if (!mem || on == busy || (on && !wait_pix))
        return;
    busy = on;
    if (on)
        pix = wait_pix, pw = ww, ph = wh;
    else
        pix = arrow, pw = aw, ph = ah;
    pointer_move(px, py);
}

void pointer_move(WORD x, WORD y)
{
    ULONG h = disp.spr_h0 + disp.px35 * (LONG)x; /* 35 ns units */
    UWORD nw = (UWORD)((pw + 15) >> 4); /* 16-pixel words of the 64-bit sprite row */
    px = x, py = y;
    int f, rows = DISP_ROWS;
    BOOL attach = disp.mode == DISP_MODE_DBLPAL;
    for (f = 0; f < rows; f++) {
        UWORD *s = spr[f], *o = spr_odd;
        /* Field f shows screen lines 2k + f (DblPAL: every line k): the first one at or below y. */
        WORD k0 = (WORD)DISP_LINE_AT(y, f), k, n = 0;
        UWORD vstart = (UWORD)(DISP_FIRST_LINE + k0), vstop, ctl;
        memset(s, 0, SPR_BYTES);
        if (attach)
            memset(o, 0, SPR_BYTES);
        for (k = k0; rows * k + DISP_ROW0(f) < y + (WORD)ph; k++, n++) {
            const UBYTE *row = pix + (ULONG)(rows * k + DISP_ROW0(f) - y) * pw;
            UWORD wd;
            for (wd = 0; wd < nw; wd++) {
                UWORD a = 0, b = 0, m = 0, i;
                for (i = 0; i < 16; i++) {
                    UWORD x = (UWORD)(wd * 16 + i);
                    UBYTE c = x < pw ? row[x] : 0;
                    a = (UWORD)((a << 1) | (c & 1));
                    b = (UWORD)((b << 1) | ((c >> 1) & 1));
                    m = (UWORD)((m << 1) | (c != 0));
                }
                s[8 + n * 8 + wd] = a;     /* DATA: 64 bits */
                s[8 + n * 8 + 4 + wd] = b; /* DATB */
                if (attach)
                    o[8 + n * 8 + 4 + wd] = m; /* colour bit 3: 8 + c */
            }
        }
        vstop = (UWORD)(vstart + n);
        s[0] = (UWORD)(((vstart & 0xFF) << 8) | ((h >> 3) & 0xFF));
        ctl = (UWORD)(((vstop & 0xFF) << 8) | ((vstart & 0x200) ? 0x40 : 0) | ((vstop & 0x200) ? 0x20 : 0) | ((h & 2) ? 0x10 : 0) |
                      ((h & 1) ? 0x08 : 0) | ((vstart & 0x100) ? 4 : 0) | ((vstop & 0x100) ? 2 : 0) | ((h & 4) ? 1 : 0));
        s[4] = ctl;
        if (attach) {
            o[0] = s[0];
            o[4] = (UWORD)(ctl | 0x80); /* ATT */
        }
    }
}

const UWORD *pointer_sprite(int n, int field)
{
    if (n == DISP_POINTER_SPRITE)
        return spr[disp.lace ? field : 0];
    if (n == DISP_POINTER_SPRITE + 1 && disp.mode == DISP_MODE_DBLPAL)
        return spr_odd;
    return NULL;
}
#endif
