#include "mapcomp.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "assets.h"

#define COMP_LONGS (8 * TILE)

static ULONG *store;      /* map_w * map_h composites */
static UBYTE *have;       /* composed yet? */
static UBYTE *animated;   /* the tile or the one above it has an animated part */
static ULONG *made_tick;  /* the tick an animated tile was composed for */
static ULONG tick;
static ULONG blank[COMP_LONGS];
static ULONG ncomposed;

BOOL comp_init(void)
{
    ULONG n = (ULONG)map_w * map_h;
    ULONG i, k;
    store = AllocVec(n * COMP_LONGS * 4, MEMF_ANY);
    have = AllocVec(n, MEMF_ANY | MEMF_CLEAR);
    animated = AllocVec(n, MEMF_ANY | MEMF_CLEAR);
    made_tick = AllocVec(n * 4, MEMF_ANY | MEMF_CLEAR);
    ncomposed = 0;
    tick = 0;
    if (!store || !have || !animated || !made_tick)
        return FALSE;
    for (i = 0; i < n; i++)
        for (k = 0; k < scene[i].nparts; k++)
            if (anim_of[parts[scene[i].first + k] & 0x1FFF]) {
                animated[i] = 1;
                if (i + map_w < n)
                    animated[i + map_w] = 1; /* its parts may reach into the tile below */
                break;
            }
    return TRUE;
}

void comp_free(void)
{
    FreeVec(store);
    FreeVec(have);
    FreeVec(animated);
    FreeVec(made_tick);
    store = NULL;
    have = NULL;
    animated = NULL;
    made_tick = NULL;
}

ULONG comp_composed(void)
{
    return ncomposed;
}

void comp_set_tick(ULONG t)
{
    tick = t;
}

BOOL comp_animated(LONG tx, LONG ty)
{
    return tx >= 0 && ty >= 0 && tx < map_w && ty < map_h && animated[ty * map_w + tx];
}

static inline ULONG row32(const UBYTE *p, UWORD srow)
{
    return srow >= 4 ? *(const ULONG *)p : (ULONG) * (const UWORD *)p << 16;
}

/* Draw sprite id with its top left at (ox, oy) relative to the composite, clipped to it. */
static void compose_part(ULONG *c, UWORD id, WORD ox, WORD oy)
{
    const SpriteRec *r = &sprites[id];
    const UBYTE *base = sprite_fast_data();
    UWORD srow = (UWORD)(((r->w + 15) >> 4) * 2);
    WORD y0 = oy < 0 ? -oy : 0, y1 = oy + (WORD)r->h > TILE ? TILE - oy : (WORD)r->h, y;
    int p;

    if (r->img != NO_DATA) {
        const UBYTE *img = base + r->img, *mask = base + r->mask;
        for (y = y0; y < y1; y++) {
            ULONG m = row32(mask + (ULONG)y * srow * 8, srow) >> ox;
            const UBYTE *s = img + (ULONG)y * srow * 8;
            ULONG *d = c + oy + y;
            for (p = 0; p < 8; p++, s += srow, d += TILE)
                *d = (*d & ~m) | ((row32(s, srow) >> ox) & m);
        }
    }
    if (r->shadow != NO_DATA) {
        const UBYTE *sh = base + r->shadow;
        for (y = y0; y < y1; y++)
            c[7 * TILE + oy + y] |= row32(sh + (ULONG)y * srow, srow) >> ox;
    }
}

static BOOL in_pass(UWORD layer, int pass)
{
    switch (pass) {
    case 0: return layer == L_TERRAIN || layer == L_BACKGROUND;
    case 1: return layer == L_SHADOW;
    case 2: return layer == L_OBJECT;
    default: return layer == L_TOP;
    }
}

static void compose(ULONG *c, LONG tx, LONG ty)
{
    const SceneTile *t = &scene[ty * map_w + tx];
    const UBYTE *tile = tiles_fast + t->variant * 1024UL;
    int pass, k, p, y;
    UWORD n;

    /* Terrain: interleaved, row y plane p at y * 32 + p * 4. */
    for (y = 0; y < TILE; y++)
        for (p = 0; p < 8; p++)
            c[p * TILE + y] = *(const ULONG *)(tile + y * 32 + p * 4);

    /* Each pass over the tile above (its parts reach down into this one), then this tile. */
    for (pass = 0; pass < 4; pass++)
        for (k = (ty > 0 ? -1 : 0); k <= 0; k++) {
            const SceneTile *s = &scene[(ty + k) * map_w + tx];
            const UWORD *pp = parts + s->first;
            for (n = 0; n < s->nparts; n++)
                if (in_pass(pp[n] >> 13, pass)) {
                    const SpriteRec *r = &sprites[pp[n] & 0x1FFF];
                    WORD oy = (WORD)(r->oy + k * TILE);
                    UWORD a = anim_of[pp[n] & 0x1FFF];
                    if (oy + (WORD)r->h > 0)
                        compose_part(c, pp[n] & 0x1FFF, r->ox, oy);
                    if (a) {
                        /* The frame for this tick goes on top of the base sprite. */
                        UWORD id = anims[a - 1].ids[tick % anims[a - 1].n];
                        const SpriteRec *fr = &sprites[id];
                        WORD fy = (WORD)(fr->oy + k * TILE);
                        if (fy + (WORD)fr->h > 0)
                            compose_part(c, id, fr->ox, fy);
                    }
                }
        }
}

const ULONG *comp_get(LONG tx, LONG ty)
{
    ULONG i;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return blank;
    i = (ULONG)ty * map_w + tx;
    if (!have[i] || (animated[i] && made_tick[i] != tick)) {
        compose(store + i * COMP_LONGS, tx, ty);
        have[i] = 1;
        made_tick[i] = tick;
        ncomposed++;
    }
    return store + i * COMP_LONGS;
}

void ring_put_comp(Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *c)
{
    LONG x = tx * TILE, y = ty * TILE, ya = y, yb = y + TILE, w0 = 0, w1 = 2;
    ULONG a0;
    int p;

    if (ya < c->y0)
        ya = c->y0;
    if (yb > c->y1)
        yb = c->y1;
    if (x < c->x0)
        w0 = (c->x0 - x) >> 4;
    if (x + TILE > c->x1)
        w1 = (c->x1 - x) >> 4;
    if (ya >= yb || w0 >= w1)
        return;
    a0 = ring_addr(x + w0 * 16, ya);
    for (p = 0; p < 8; p++) {
        const ULONG *s = comp + p * TILE + (ya - y);
        UBYTE *pl = r->plane[p];
        ULONG a = a0;
        LONG n;
        if (w1 - w0 == 2) {
            for (n = yb - ya; n > 0; n--, s++) {
                *(ULONG *)(pl + a) = *s;
                if (a < RING_W)
                    *(ULONG *)(pl + a + RING_N) = *s; /* the guard mirrors the start */
                if ((a += RING_W) >= RING_N)
                    a -= RING_N;
            }
        } else {
            UWORD shift = w0 ? 0 : 16;
            for (n = yb - ya; n > 0; n--, s++) {
                UWORD v = (UWORD)(*s >> shift);
                *(UWORD *)(pl + a) = v;
                if (a < RING_W)
                    *(UWORD *)(pl + a + RING_N) = v;
                if ((a += RING_W) >= RING_N)
                    a -= RING_N;
            }
        }
    }
}
