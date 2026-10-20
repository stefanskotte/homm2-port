#include "pointer.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "display.h"

#define MAX_H 32
#define FIELD_ROWS (MAX_H / 2 + 1)
#define SPR_BYTES (16 + FIELD_ROWS * 16 + 16)

static UBYTE *mem;
static UWORD *spr[2];
static UBYTE *pix;
static UWORD pw, ph;

BOOL pointer_load(const char *dir, UBYTE *pal)
{
    ULONG len;
    UBYTE *f = load_file(dir, "pointer.bin", &len, MEMF_ANY);
    if (!f)
        return FALSE;
    pw = (UWORD)((f[4] << 8) | f[5]);
    ph = (UWORD)((f[6] << 8) | f[7]);
    if (memcmp(f, "H2PT", 4) || pw > 16 || ph > MAX_H) {
        PutStr("pointer.bin: unexpected layout\n");
        FreeVec(f);
        return FALSE;
    }
    CopyMem(f + 8, pal + UI_POINTER_COLOUR * 3, 9);
    pix = AllocVec((ULONG)pw * ph, MEMF_ANY);
    mem = AllocMem(SPR_BYTES * 2, MEMF_CHIP | MEMF_CLEAR); /* 8-byte aligned for the 64-bit fetch */
    if (!pix || !mem) {
        FreeVec(f);
        return FALSE;
    }
    CopyMem(f + 17, pix, (ULONG)pw * ph);
    spr[0] = (UWORD *)mem;
    spr[1] = (UWORD *)(mem + SPR_BYTES);
    FreeVec(f);
    pointer_move(320, 240);
    return TRUE;
}

void pointer_free(void)
{
    if (mem)
        FreeMem(mem, SPR_BYTES * 2);
    FreeVec(pix);
    mem = NULL;
    pix = NULL;
}

void pointer_move(WORD x, WORD y)
{
    ULONG h = 0x80 * 4 + 2 * (LONG)x; /* 35 ns units */
    int f;
    for (f = 0; f < 2; f++) {
        UWORD *s = spr[f];
        /* Field f shows screen lines 2k + f: the first one at or below y. */
        WORD k0 = (WORD)((y - f + 1) >> 1), k, n = 0;
        UWORD vstart = (UWORD)(DISP_FIRST_LINE + k0), vstop;
        memset(s, 0, SPR_BYTES);
        for (k = k0; 2 * k + f < y + (WORD)ph; k++, n++) {
            const UBYTE *row = pix + (ULONG)(2 * k + f - y) * pw;
            UWORD a = 0, b = 0, i;
            for (i = 0; i < 16; i++) {
                UBYTE c = i < pw ? row[i] : 0;
                a = (UWORD)((a << 1) | (c & 1));
                b = (UWORD)((b << 1) | ((c >> 1) & 1));
            }
            s[8 + n * 8] = a;     /* DATA, first word of 64 bits */
            s[8 + n * 8 + 4] = b; /* DATB */
        }
        vstop = (UWORD)(vstart + n);
        s[0] = (UWORD)(((vstart & 0xFF) << 8) | ((h >> 3) & 0xFF));
        s[4] = (UWORD)(((vstop & 0xFF) << 8) | ((vstart & 0x200) ? 0x40 : 0) | ((vstop & 0x200) ? 0x20 : 0) |
                       ((h & 2) ? 0x10 : 0) | ((h & 1) ? 0x08 : 0) | ((vstart & 0x100) ? 4 : 0) |
                       ((vstop & 0x100) ? 2 : 0) | ((h & 4) ? 1 : 0));
    }
}

const UWORD *pointer_sprite(int field)
{
    return spr[field];
}
