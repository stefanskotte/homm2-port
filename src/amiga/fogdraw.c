#include "fogdraw.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "assets.h"
#include "../game/fogtile.h"

#ifdef H2_RTG
/* RTG: 1024 palette indices (a shadow pixel's: its transform, 2..9), then 1024 PX_* kinds */
#define CELL_LONGS 512
#include "../common/xform.h"
#else
#define CELL_LONGS 320 /* 256 image (interleaved: row y plane p at y * 8 + p), 32 mask, 32 shadow */
#endif

static UBYTE *fog_file;
static const ULONG *cells;  /* FOG_ENTRIES cells as in the file */
static ULONG *flipped;      /* the CLOP cells mirrored */
static ULONG *full;         /* the full fog cells as composites (FOG_CLOP_BASE x 256) */
static UWORD ncells;

static ULONG reverse32(ULONG v)
{
    v = ((v >> 1) & 0x55555555UL) | ((v & 0x55555555UL) << 1);
    v = ((v >> 2) & 0x33333333UL) | ((v & 0x33333333UL) << 2);
    v = ((v >> 4) & 0x0F0F0F0FUL) | ((v & 0x0F0F0F0FUL) << 4);
    v = ((v >> 8) & 0x00FF00FFUL) | ((v & 0x00FF00FFUL) << 8);
    return (v >> 16) | (v << 16);
}

BOOL fogdraw_load(const char *dir)
{
    ULONG len, i, n;
    fogdraw_free();
    if (!(fog_file = load_data(dir, "fog.bin", &len, MEMF_ANY)))
        return FALSE;
    ncells = (UWORD)((fog_file[4] << 8) | fog_file[5]);
    if (memcmp(fog_file, "H2FG", 4) || ncells < FOG_ENTRIES || len < 8 + ncells * (CELL_LONGS * 4UL)) {
        Printf("fog.bin is bad\n");
        fogdraw_free();
        return FALSE;
    }
    cells = (const ULONG *)(fog_file + 8);
    n = (ULONG)FOG_CLOP_COUNT * CELL_LONGS;
    if (!(flipped = AllocVec(n * 4, MEMF_ANY))) {
        Printf("out of memory for the fog\n");
        fogdraw_free();
        return FALSE;
    }
#ifdef H2_RTG
    for (i = 0; i < n * 4; i++) { /* each row of 32 bytes mirrored */
        const UBYTE *src = (const UBYTE *)(cells + FOG_CLOP_BASE * CELL_LONGS);
        ((UBYTE *)flipped)[i] = src[(i & ~31UL) + 31 - (i & 31)];
    }
    (void)reverse32;
#else
    for (i = 0; i < n; i++)
        flipped[i] = reverse32(cells[FOG_CLOP_BASE * CELL_LONGS + i]);
#endif
    if ((full = AllocVec(FOG_CLOP_BASE * 1024UL, MEMF_ANY)))
        for (i = 0; i < FOG_CLOP_BASE; i++)
            fogdraw_tile(full + i * 256, (int)i, 0);
    return TRUE;
}

void fogdraw_free(void)
{
    if (flipped)
        FreeVec(flipped);
    FreeVec(full);
    full = NULL;
    if (fog_file)
        FreeVec(fog_file);
    flipped = NULL;
    fog_file = NULL;
    cells = NULL;
}

const ULONG *fogdraw_full(int index)
{
    return full && index >= 0 && index < FOG_CLOP_BASE ? full + index * 256 : NULL;
}

void fogdraw_rows(int index, int *y0, int *y1)
{
    static UBYTE rows[FOG_ENTRIES][2], known[FOG_ENTRIES];
    if (!cells || index < 0 || index >= FOG_ENTRIES) {
        *y0 = *y1 = 0; /* no fog */
        return;
    }
    if (index < FOG_CLOP_BASE) {
        *y0 = 0, *y1 = TILE;
        return;
    }
    if (!known[index]) { /* the rows with a mask or shadow bit (the same mirrored) */
#ifdef H2_RTG
        const UBYTE *kind = (const UBYTE *)(cells + index * CELL_LONGS) + 1024;
        int a = 0, b = TILE, x;
        for (; a < TILE; a++) {
            for (x = 0; x < TILE && !kind[a * TILE + x]; x++)
                ;
            if (x < TILE)
                break;
        }
        for (; b > a; b--) {
            for (x = 0; x < TILE && !kind[(b - 1) * TILE + x]; x++)
                ;
            if (x < TILE)
                break;
        }
#else
        const ULONG *mask = cells + index * CELL_LONGS + 256, *shadow = mask + 32;
        int a = 0, b = TILE;
        while (a < TILE && !mask[a] && !shadow[a])
            a++;
        while (b > a && !mask[b - 1] && !shadow[b - 1])
            b--;
#endif
        rows[index][0] = (UBYTE)a, rows[index][1] = (UBYTE)b;
        known[index] = 1;
    }
    *y0 = rows[index][0], *y1 = rows[index][1];
}

void fogdraw_tile(ULONG *comp, int index, int flip)
{
    fogdraw_tile_rows(comp, index, flip, 0, TILE);
}

#ifdef H2_RTG
void fogdraw_tile_rows(ULONG *comp, int index, int flip, int y0, int y1)
{
    const UBYTE *pix, *kind;
    UBYTE *d = (UBYTE *)comp + y0 * TILE;
    int y, x;
    if (!cells || index < 0 || index >= FOG_ENTRIES)
        return;
    if (index < FOG_CLOP_BASE) { /* full fog: opaque */
        CopyMem((APTR)((const UBYTE *)(cells + index * CELL_LONGS) + y0 * TILE), d, (ULONG)(y1 - y0) * TILE);
        return;
    }
    pix = (const UBYTE *)(flip ? flipped + (index - FOG_CLOP_BASE) * CELL_LONGS : cells + index * CELL_LONGS);
    kind = pix + 1024;
    pix += y0 * TILE, kind += y0 * TILE;
    for (y = y0; y < y1; y++, d += TILE, pix += TILE, kind += TILE)
        for (x = 0; x < TILE; x++)
            if (kind[x] == 1)
                d[x] = pix[x];
            else if (kind[x]) {
                UBYTE t = pix[x] >= XFORM_FIRST && pix[x] < XFORM_FIRST + XFORM_TABLES ? pix[x] : XFORM_FIRST;
                d[x] = h2_xform[t - XFORM_FIRST][d[x]];
            }
}
#else
void fogdraw_tile_rows(ULONG *comp, int index, int flip, int y0, int y1)
{
    const ULONG *c, *img, *mask, *shadow;
    int y;
    if (!cells || index < 0 || index >= FOG_ENTRIES)
        return;
    if (index < FOG_CLOP_BASE) { /* full fog: opaque */
        c = cells + index * CELL_LONGS + y0 * 8;
        for (y = y0; y < y1; y++, c += 8) {
            ULONG *d = comp + y;
            d[0] = c[0];
            d[32] = c[1];
            d[64] = c[2];
            d[96] = c[3];
            d[128] = c[4];
            d[160] = c[5];
            d[192] = c[6];
            d[224] = c[7];
        }
        return;
    }
    c = flip ? flipped + (index - FOG_CLOP_BASE) * CELL_LONGS : cells + index * CELL_LONGS;
    img = c + y0 * 8;
    mask = c + 256;
    shadow = c + 288;
    for (y = y0; y < y1; y++, img += 8) {
        ULONG m = mask[y], s = shadow[y], *d = comp + y;
        if (m) {
            ULONG k = ~m;
            d[0] = (d[0] & k) | img[0];
            d[32] = (d[32] & k) | img[1];
            d[64] = (d[64] & k) | img[2];
            d[96] = (d[96] & k) | img[3];
            d[128] = (d[128] & k) | img[4];
            d[160] = (d[160] & k) | img[5];
            d[192] = (d[192] & k) | img[6];
            d[224] = (d[224] & k) | img[7];
        }
        d[224] |= s;
    }
}
#endif
