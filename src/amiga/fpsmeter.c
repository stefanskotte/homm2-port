/* The FPS counter (see fpsmeter.h). */
#include "fpsmeter.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "display.h"
#include "text.h"

#define FPS_X 4   /* screen pixels of the box's top left */
#define FPS_Y 4
#define FPS_W 64  /* one 64-bit sprite row */
#define FPS_H 24  /* two small-font lines and a pixel around them */
#define FIELD_ROWS (FPS_H / 2)
#define SPR_BYTES (16 + FIELD_ROWS * 16 + 16)
#define BPR (FPS_W / 8)

static UBYTE *mem;            /* chip: the two fields' sprites */
static UWORD *spr[2];
static UBYTE lum[256];        /* the palette's brightness */
static UBYTE bank, dark, bright; /* OSPRM bank; the sprite colours (1..3) of the box and the text */
static BOOL on;
static ULONG win_start, drawn, late_n, t_render;
static UWORD value, late_value;

/* The bank of sprite 1's colours (bank * 16 + 1..3): the darkest and brightest pair; not the
 * banks with the colour cycling entries (1..17). */
static void pick_colours(const UBYTE *pal)
{
    int b, i, best = -1;
    for (i = 0; i < 256; i++)
        lum[i] = (UBYTE)((pal[i * 3] * 3 + pal[i * 3 + 1] * 6 + pal[i * 3 + 2]) / 10);
    for (b = 2; b < 16; b++) {
        int lo = 1, hi = 1, k;
        for (k = 2; k <= 3; k++) {
            if (lum[b * 16 + k] < lum[b * 16 + lo])
                lo = k;
            if (lum[b * 16 + k] > lum[b * 16 + hi])
                hi = k;
        }
        /* a dark enough box first, then the contrast */
        k = (lum[b * 16 + lo] < 70 ? 256 : 0) + lum[b * 16 + hi] - lum[b * 16 + lo];
        if (k > best)
            best = k, bank = (UBYTE)b, dark = (UBYTE)lo, bright = (UBYTE)hi;
    }
}

BOOL fps_init(const UBYTE *pal)
{
    if (!mem && !(mem = AllocMem(SPR_BYTES * 2, MEMF_CHIP | MEMF_CLEAR))) /* 8-byte aligned */
        return FALSE;
    spr[0] = (UWORD *)mem;
    spr[1] = (UWORD *)(mem + SPR_BYTES);
    pick_colours(pal);
    fps_reset();
    return TRUE;
}

void fps_free(void)
{
    if (mem)
        FreeMem(mem, SPR_BYTES * 2);
    mem = NULL;
    on = FALSE;
}

/* The text into the two fields' sprite data. */
static void render(void)
{
    static UBYTE buf[8][BPR * FPS_H];
    UBYTE *pl[8];
    char l1[16], l2[16];
    ULONG t0 = now();
    ULONG h = 0x80 * 4 + 2 * FPS_X; /* 35 ns units, as the pointer */
    int p, f, y;
    for (p = 0; p < 8; p++) {
        pl[p] = buf[p];
        memset(buf[p], 0, sizeof buf[p]);
    }
    snprintf(l1, sizeof l1, "%u fps", (unsigned)value);
    snprintf(l2, sizeof l2, "%u late", (unsigned)late_value);
    text_draw(pl, BPR, 3, 1, l1, UI_FONT_SMALL, UI_TEXT_WHITE);
    text_draw(pl, BPR, 3, 12, l2, UI_FONT_SMALL, late_value ? UI_TEXT_YELLOW : UI_TEXT_WHITE);
    for (f = 0; f < 2; f++) {
        /* field f shows the screen lines 2k + f: the first one at or below FPS_Y */
        int k0 = (FPS_Y - f + 1) >> 1, n = 0;
        UWORD *s = spr[f], vstart = (UWORD)(DISP_FIRST_LINE + k0), vstop = (UWORD)(vstart + FIELD_ROWS);
        memset(s, 0, SPR_BYTES);
        for (y = 2 * k0 + f - FPS_Y; y < FPS_H && n < FIELD_ROWS; y += 2, n++) {
            int w;
            for (w = 0; w < 4; w++) {
                UWORD a = 0, b = 0;
                int i;
                for (i = 0; i < 16; i++) {
                    int x = w * 16 + i, c = 0, k;
                    UBYTE v;
                    for (k = 0; k < 8; k++)
                        c |= ((buf[k][y * BPR + (x >> 3)] >> (7 - (x & 7))) & 1) << k;
                    v = c && lum[c] > 110 ? bright : dark; /* the box, the light pixels of the text */
                    a = (UWORD)((a << 1) | (v & 1));
                    b = (UWORD)((b << 1) | ((v >> 1) & 1));
                }
                s[8 + n * 8 + w] = a;     /* DATA: 64 bits */
                s[8 + n * 8 + 4 + w] = b; /* DATB */
            }
        }
        s[0] = (UWORD)(((vstart & 0xFF) << 8) | ((h >> 3) & 0xFF));
        s[4] = (UWORD)(((vstop & 0xFF) << 8) | ((vstart & 0x200) ? 0x40 : 0) | ((vstop & 0x200) ? 0x20 : 0) |
                       ((h & 2) ? 0x10 : 0) | ((h & 1) ? 0x08 : 0) | ((vstart & 0x100) ? 4 : 0) |
                       ((vstop & 0x100) ? 2 : 0) | ((h & 4) ? 1 : 0));
    }
    t_render = us_since(t0);
}

void fps_enable(BOOL want)
{
    if (want && !on && mem) {
        on = TRUE;
        fps_reset();
        render();
    } else if (!want)
        on = FALSE;
}

BOOL fps_enabled(void) { return on; }

void fps_reset(void)
{
    win_start = display_frames();
    drawn = late_n = 0;
}

void fps_tick(BOOL late)
{
    ULONG d;
    if (!on)
        return;
    drawn++;
    if (late)
        late_n++;
    d = display_frames() - win_start;
    if (d >= 50) { /* a second at 50 Hz */
        value = (UWORD)((drawn * 50 + d / 2) / d);
        late_value = (UWORD)late_n;
        render();
        fps_reset();
    }
}

const UWORD *fps_sprite(int field) { return on ? spr[field & 1] : NULL; }

UWORD fps_bplcon4(void) { return (UWORD)(on ? 0x00F0 | bank : 0x00FF); }

UWORD fps_value(void) { return value; }
UWORD fps_late(void) { return late_value; }
ULONG fps_render_us(void) { return t_render; }
