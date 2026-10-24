#include "sprpanel.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "assets.h"

#define LINES 240 /* field lines: the sprite panel is for the PAL interlaced display only */
#define SPR_BYTES (16 + LINES * 16 + 16) /* control, 64-bit DATA + DATB per line, end */
#define MAX_BANDS 8

static UBYTE *mem;
static UWORD *spr[SPR_PANEL_SPRITES][2];
static UWORD nbands, band_line[MAX_BANDS], band_hi[MAX_BANDS][15], band_lo[MAX_BANDS][15];

static UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }

/* Control words for a 64-pixel sprite at hires screen x, field lines vstart..vstop. */
static void control(UWORD *s, UWORD x, UWORD vstart, UWORD vstop, BOOL attach)
{
    ULONG h = 0x80 * 4 + 2 * x; /* 35 ns units */
    s[0] = (UWORD)(((vstart & 0xFF) << 8) | ((h >> 3) & 0xFF));
    s[4] = (UWORD)(((vstop & 0xFF) << 8) | (attach ? 0x80 : 0) | ((vstart & 0x200) ? 0x40 : 0) |
                   ((vstop & 0x200) ? 0x20 : 0) | ((h & 2) ? 0x10 : 0) | ((h & 1) ? 0x08 : 0) |
                   ((vstart & 0x100) ? 4 : 0) | ((vstop & 0x100) ? 2 : 0) | ((h & 4) ? 1 : 0));
}

BOOL sprpanel_load(const char *dir)
{
    ULONG len;
    UBYTE *f = load_data(dir, "sprpanel.bin", &len, MEMF_ANY), *p, *pix;
    UWORD sx, sw, sh;
    int b, n, fld, i, k, y;

    if (!f)
        return FALSE;
    if (memcmp(f, "H2SR", 4) || be16(f + 4) != SPR_PANEL_X || be16(f + 6) != 64 * SPR_PANEL_SPRITES / 2 ||
        be16(f + 8) != 2 * LINES || be16(f + 10) > MAX_BANDS) {
        PutStr("sprpanel.bin: unexpected layout\n");
        FreeVec(f);
        return FALSE;
    }
    sx = be16(f + 4);
    sw = be16(f + 6);
    sh = be16(f + 8);
    nbands = be16(f + 10);
    p = f + 12;
    for (b = 0; b < nbands; b++, p += 2 + 45) {
        band_line[b] = be16(p);
        for (i = 0; i < 15; i++) {
            const UBYTE *c = p + 2 + i * 3;
            band_hi[b][i] = (UWORD)(((c[0] & 0xF0) << 4) | (c[1] & 0xF0) | (c[2] >> 4));
            band_lo[b][i] = (UWORD)(((c[0] & 0x0F) << 8) | ((c[1] & 0x0F) << 4) | (c[2] & 0x0F));
        }
    }
    pix = p;

    /* 64-bit sprite data must be 8-byte aligned: AllocMem is. */
    mem = AllocMem((ULONG)SPR_BYTES * SPR_PANEL_SPRITES * 2, MEMF_CHIP | MEMF_CLEAR);
    if (!mem) {
        FreeVec(f);
        return FALSE;
    }
    for (n = 0; n < SPR_PANEL_SPRITES; n++)
        for (fld = 0; fld < 2; fld++) {
            UWORD *s = (UWORD *)(mem + (n * 2 + fld) * (ULONG)SPR_BYTES);
            int pair = n / 2, odd = n & 1;
            spr[n][fld] = s;
            control(s, (UWORD)(sx + pair * 64), DISP_FIRST_LINE, DISP_FIRST_LINE + LINES, odd);
            /* Attached pair: the even sprite gives colour bits 0-1, the odd one bits 2-3. */
            for (y = 0; y < LINES; y++) {
                const UBYTE *row = pix + (ULONG)(2 * y + fld) * sw + pair * 64;
                UWORD *d = s + 8 + y * 8;
                for (k = 0; k < 4; k++) {
                    UWORD a = 0, bb = 0;
                    for (i = 0; i < 16; i++) {
                        UBYTE c = row[k * 16 + i] >> (odd ? 2 : 0);
                        a = (UWORD)((a << 1) | (c & 1));
                        bb = (UWORD)((bb << 1) | ((c >> 1) & 1));
                    }
                    d[k] = a;
                    d[4 + k] = bb;
                }
            }
        }
    (void)sh;
    FreeVec(f);
    return TRUE;
}

void sprpanel_free(void)
{
    if (mem)
        FreeMem(mem, (ULONG)SPR_BYTES * SPR_PANEL_SPRITES * 2);
    mem = NULL;
}

const UWORD *sprpanel_sprite(int n, int field)
{
    return spr[n][field];
}

UWORD sprpanel_bands(void)
{
    return nbands;
}

UWORD sprpanel_band_line(int band)
{
    return band_line[band];
}

void sprpanel_band_colours(Cop *c, int band)
{
    int i;
    /* Entries 241..255 are registers 17..31 of colour bank 7. */
    cop_move(c, R_BPLCON3, 0xEC80);
    for (i = 0; i < 15; i++)
        cop_move(c, R_COLOR + 2 * (17 + i), band_hi[band][i]);
    cop_move(c, R_BPLCON3, 0xEE80);
    for (i = 0; i < 15; i++)
        cop_move(c, R_COLOR + 2 * (17 + i), band_lo[band][i]);
    cop_move(c, R_BPLCON3, 0x0C80);
}
