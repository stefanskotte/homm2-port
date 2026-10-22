#include "mapcomp.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../game/fogtile.h"
#include "../game/pass.h"
#include "assets.h"
#include "fogdraw.h"

#define COMP_LONGS (8 * TILE)
#define SLOTS 1024 /* 1 MB of composites: the ring window holds 374 tiles */

/* Composites are cached in a fixed number of slots, reused in turn: an XL map has 20736
 * tiles, far more than fast RAM holds. An evicted tile is just composed again when a
 * strip needs it (the ring keeps its pixels meanwhile). */
static ULONG *store;      /* SLOTS composites */
static UWORD *slot_of;    /* per map tile: slot + 1, 0 if not cached */
static ULONG *slot_tile;  /* per slot: map tile + 1, 0 if free */
static UWORD next_slot;
static UBYTE *animated;   /* the tile or the one above it has an animated part */
static ULONG *made_tick;  /* per slot: the tick an animated tile was composed for */
static ULONG tick;
static ULONG blank[COMP_LONGS];
static ULONG ncomposed;
static const Mover *movers;
static UWORD nmovers;
static UWORD *mv_head; /* per map tile: first mover standing there + 1 */
static UWORD *mv_next; /* per mover: the next one on the same tile + 1 */
static const UWORD *marks;
static const UWORD *fog_dir;
static UBYTE rev8[256]; /* bit-reversed bytes, for mirrored sprites */

BOOL comp_init(void)
{
    ULONG n = (ULONG)map_w * map_h;
    ULONG i, k;
    store = AllocVec(SLOTS * COMP_LONGS * 4, MEMF_ANY);
    slot_of = AllocVec(n * sizeof(UWORD), MEMF_ANY | MEMF_CLEAR);
    slot_tile = AllocVec(SLOTS * sizeof(ULONG), MEMF_ANY | MEMF_CLEAR);
    animated = AllocVec(n, MEMF_ANY | MEMF_CLEAR);
    made_tick = AllocVec(SLOTS * sizeof(ULONG), MEMF_ANY | MEMF_CLEAR);
    ncomposed = 0;
    next_slot = 0;
    for (i = 0; i < 256; i++) {
        UBYTE v = 0;
        for (k = 0; k < 8; k++)
            if (i & (1 << k))
                v |= (UBYTE)(0x80 >> k);
        rev8[i] = v;
    }
    tick = 0;
    if (!store || !slot_of || !slot_tile || !animated || !made_tick)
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
    FreeVec(slot_of);
    FreeVec(slot_tile);
    FreeVec(animated);
    FreeVec(made_tick);
    FreeVec(mv_head);
    FreeVec(mv_next);
    mv_head = mv_next = NULL;
    nmovers = 0;
    store = NULL;
    slot_of = NULL;
    slot_tile = NULL;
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
    const UBYTE *base = r->fast;
    UWORD srow = r->srow;
    WORD y0 = oy < 0 ? -oy : 0, y1 = oy + (WORD)r->h > TILE ? TILE - oy : (WORD)r->h, y;
    int p;

    if (r->img != NO_DATA) {
        const UBYTE *img = base + r->img, *mask = base + r->mask;
        for (y = y0; y < y1; y++) {
            ULONG m = row32(mask + (ULONG)y * srow, srow) >> ox;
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

/* 32 bits of a bit row of nbytes, starting at bit off (any value; outside reads as 0). */
static ULONG window(const UBYTE *row, LONG nbytes, LONG off)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3), k;
    UWORD sh = (UWORD)(off - b * 8);
    ULONG hi = 0, lo;
    for (k = 0; k < 4; k++, b++)
        hi = (hi << 8) | (b >= 0 && b < nbytes ? row[b] : 0);
    if (!sh)
        return hi;
    lo = b >= 0 && b < nbytes ? row[b] : 0;
    return (hi << sh) | (lo >> (8 - sh));
}

/* Row src of n bytes mirrored into dst. */
static void mirror(UBYTE *dst, const UBYTE *src, UWORD n)
{
    UWORD i;
    for (i = 0; i < n; i++)
        dst[i] = rev8[src[n - 1 - i]];
}

/* Draw sprite id with its top left at (x, y) relative to the composite, any size and
 * position, clipped, optionally mirrored. */
#define CS_IMAGE 1
#define CS_SHADOW 2
#define CS_ALL 3

static void compose_sprite(ULONG *c, UWORD id, WORD x, WORD y, BOOL flip, UWORD what)
{
    const SpriteRec *r = &sprites[id];
    const UBYTE *base = r->fast;
    UWORD srow = r->srow;
    WORD y0 = y < 0 ? -y : 0, y1 = y + (WORD)r->h > TILE ? TILE - y : (WORD)r->h, sy;
    LONG off = -x;
    UBYTE tmp[64];
    int p;

    if (x >= TILE || x + (WORD)r->w <= 0 || y0 >= y1 || srow > sizeof tmp)
        return;
    if (flip)
        off += srow * 8 - r->w; /* the mirrored row starts with the padding */
    for (sy = y0; sy < y1; sy++) {
        ULONG *d = c + y + sy;
        if (r->img != NO_DATA && (what & CS_IMAGE)) {
            const UBYTE *mrow = base + r->mask + (ULONG)sy * srow, *s = base + r->img + (ULONG)sy * srow * 8;
            ULONG m;
            if (flip)
                mirror(tmp, mrow, srow), mrow = tmp;
            m = window(mrow, srow, off);
            if (m)
                for (p = 0; p < 8; p++, s += srow) {
                    const UBYTE *row = s;
                    if (flip)
                        mirror(tmp, s, srow), row = tmp;
                    d[p * TILE] = (d[p * TILE] & ~m) | (window(row, srow, off) & m);
                }
        }
        if (r->shadow != NO_DATA && (what & CS_SHADOW)) {
            const UBYTE *row = base + r->shadow + (ULONG)sy * srow;
            if (flip)
                mirror(tmp, row, srow), row = tmp;
            d[7 * TILE] |= window(row, srow, off);
        }
    }
}

/* Where the pieces of a mover go among the passes (fheroes2 populateHeroObjectInfo). */
enum { MP_BOTTOM_BACK, MP_SHADOW, MP_HERO_BACK, MP_LOW, MP_BOTTOM, MP_HIGH, MP_TOP, MP_SKIP };

static int mover_slot(const Mover *m, LONG dx, LONG dy)
{
    if (m->kind == MK_STATIC) /* fheroes2 populateStaticTileUnfitObjectInfo */
        return dy > 0 ? MP_BOTTOM_BACK : dy == 0 ? MP_BOTTOM : MP_TOP;
    {
    BOOL moving = m->nx != m->tx || m->ny != m->ty;
    BOOL south = m->ny > m->ty, north = m->ny < m->ty, east = m->nx > m->tx, west = m->nx < m->tx;
    if (moving && dy == 0) {
        if ((south && east && dx > 0) || (south && west && dx < 0))
            return MP_HIGH;
        if ((north && west && dx < 0) || (north && east && dx > 0))
            return MP_LOW;
    }
    if (moving && dy == 1 && ((south && east && dx > 0) || (south && west && dx < 0)))
        return MP_BOTTOM;
    if (moving && dy == -1 && ((north && west && dx < 0) || (north && east && dx > 0)))
        return MP_BOTTOM;
    if (dy > 0 && !m->in_castle)
        return m->ty + dy >= map_h ? MP_SKIP : MP_HERO_BACK;
    if (dy == 0 || (m->in_castle && dy > 0))
        return MP_BOTTOM;
    return MP_TOP;
    }
}

static void compose_mover(ULONG *c, const Mover *m, LONG tx, LONG ty, int slot)
{
    LONG dx = tx - m->tx, dy = ty - m->ty;
    WORD ox = (WORD)(-dx * TILE), oy = (WORD)(-dy * TILE);
    UWORD what = m->kind == MK_STATIC ? CS_IMAGE : CS_ALL;
    if (slot == MP_SHADOW) {
        if (m->kind == MK_STATIC) {
            if (m->body != MV_NONE)
                compose_sprite(c, m->body, m->bx + ox, m->by + oy, m->flip, CS_SHADOW);
            if (m->flag != MV_NONE)
                compose_sprite(c, m->flag, m->fx + ox, m->fy + oy, m->flip, CS_SHADOW);
        } else if (m->shadow != MV_NONE)
            compose_sprite(c, m->shadow, m->sx + ox, m->sy + oy, FALSE, CS_ALL);
        return;
    }
    if (mover_slot(m, dx, dy) != slot)
        return;
    /* Pieces left of the mover's tile are queued in front: there the flag goes first. */
    if (dx < 0 && m->flag != MV_NONE)
        compose_sprite(c, m->flag, m->fx + ox, m->fy + oy, m->flip, what);
    if (m->body != MV_NONE)
        compose_sprite(c, m->body, m->bx + ox, m->by + oy, m->flip, what);
    if (dx >= 0 && m->flag != MV_NONE)
        compose_sprite(c, m->flag, m->fx + ox, m->fy + oy, m->flip, what);
}

/* Movers standing within reach of (tx, ty): from 2 tiles left to 2 right, 2 above to 3 below. */
static void compose_movers(ULONG *c, LONG tx, LONG ty, int slot)
{
    LONG x, y;
    for (y = ty - 2; y <= ty + 3; y++) {
        if (y < 0 || y >= map_h)
            continue;
        for (x = tx - 2; x <= tx + 2; x++) {
            UWORD k;
            if (x < 0 || x >= map_w)
                continue;
            for (k = mv_head[y * map_w + x]; k; k = mv_next[k - 1])
                compose_mover(c, &movers[k - 1], tx, ty, slot);
        }
    }
}

void comp_set_fog(const UWORD *f)
{
    fog_dir = f;
}

void comp_set_marks(const UWORD *m)
{
    marks = m;
}

/* Route marks of this tile and its neighbours (they reach a little outside their tile),
 * placed as fheroes2 does: sprite offset - 12, + 2. */
static void compose_marks(ULONG *c, LONG tx, LONG ty)
{
    LONG dx, dy;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            LONG x = tx + dx, y = ty + dy;
            UWORD id;
            if (x < 0 || y < 0 || x >= map_w || y >= map_h || !(id = marks[y * map_w + x]))
                continue;
            id--;
            compose_sprite(c, id, (WORD)(sprites[id].ox - 12 + dx * TILE), (WORD)(sprites[id].oy + 2 + dy * TILE), FALSE, CS_ALL);
        }
}

static void link_mover(UWORD i)
{
    ULONG t = (ULONG)movers[i].ty * map_w + movers[i].tx;
    mv_next[i] = mv_head[t];
    mv_head[t] = (UWORD)(i + 1);
}

BOOL comp_set_movers(const Mover *m, UWORD n)
{
    UWORD i;
    FreeVec(mv_next);
    mv_next = AllocVec((n + 1) * sizeof(UWORD), MEMF_ANY | MEMF_CLEAR);
    if (!mv_head)
        mv_head = AllocVec((ULONG)map_w * map_h * sizeof(UWORD), MEMF_ANY | MEMF_CLEAR);
    if (!mv_next || !mv_head)
        return FALSE;
    memset(mv_head, 0, (ULONG)map_w * map_h * sizeof(UWORD));
    movers = m;
    nmovers = n;
    for (i = 0; i < n; i++)
        link_mover(i);
    return TRUE;
}

void comp_mover_moved(UWORD i, LONG otx, LONG oty)
{
    UWORD *p = &mv_head[oty * map_w + otx];
    while (*p && *p != i + 1)
        p = &mv_next[*p - 1];
    if (*p)
        *p = mv_next[i];
    link_mover(i);
}

static void span(LONG *a, LONG *b, LONG base, WORD at, UWORD len)
{
    LONG lo = base + at, hi = base + at + (LONG)len - 1;
    if (!len)
        return;
    lo = lo >= 0 ? lo / TILE : -((-lo + TILE - 1) / TILE);
    hi = hi >= 0 ? hi / TILE : -((-hi + TILE - 1) / TILE);
    if (lo < *a)
        *a = lo;
    if (hi > *b)
        *b = hi;
}

void comp_mover_tiles(const Mover *m, LONG *tx0, LONG *ty0, LONG *tx1, LONG *ty1)
{
    LONG bx = m->tx * TILE, by = m->ty * TILE;
    *tx0 = *tx1 = m->tx;
    *ty0 = *ty1 = m->ty;
    if (m->body != MV_NONE)
        span(tx0, tx1, bx, m->bx, sprites[m->body].w), span(ty0, ty1, by, m->by, sprites[m->body].h);
    if (m->flag != MV_NONE)
        span(tx0, tx1, bx, m->fx, sprites[m->flag].w), span(ty0, ty1, by, m->fy, sprites[m->flag].h);
    if (m->shadow != MV_NONE)
        span(tx0, tx1, bx, m->sx, sprites[m->shadow].w), span(ty0, ty1, by, m->sy, sprites[m->shadow].h);
}

void comp_tile_changed(LONG tx, LONG ty)
{
    ULONG i = (ULONG)ty * map_w + tx;
    UWORD k;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    for (k = 0; k < scene[i].nparts; k++)
        if (anim_of[parts[scene[i].first + k] & 0x1FFF]) {
            animated[i] = 1;
            if (i + map_w < (ULONG)map_w * map_h)
                animated[i + map_w] = 1;
            break;
        }
    comp_dirty(tx, ty);
    comp_dirty(tx, ty + 1);
}

void comp_dirty(LONG tx, LONG ty)
{
    UWORD s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    s = slot_of[(ULONG)ty * map_w + tx];
    if (s)
        made_tick[s - 1] = tick + 1;
}

void comp_dirty_all(void)
{
    UWORD k;
    for (k = 0; k < SLOTS; k++)
        made_tick[k] = tick + 1;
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
    int pass, k;
    UWORD n;

    if (fog_dir && fog_dir[ty * map_w + tx] == DIRECTION_ALL) {
        int flip, k = fog_tile_for(DIRECTION_ALL, (int)tx, (int)ty, &flip);
        fogdraw_tile(c, k, flip); /* fully fogged: the cloud covers it all */
        return;
    }
    ground_tile(t->variant, c);

    /* Each pass over the tile above (its parts reach down into this one), then this tile. */
    for (pass = 0; pass < 4; pass++) {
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
        switch (nmovers ? pass : -1) {
        case 0:
            compose_movers(c, tx, ty, MP_BOTTOM_BACK);
            break;
        case 1:
            compose_movers(c, tx, ty, MP_SHADOW);
            compose_movers(c, tx, ty, MP_HERO_BACK);
            compose_movers(c, tx, ty, MP_LOW);
            break;
        case 2:
            compose_movers(c, tx, ty, MP_BOTTOM);
            compose_movers(c, tx, ty, MP_HIGH);
            break;
        case 3:
            compose_movers(c, tx, ty, MP_TOP);
            break;
        }
    }
    if (marks)
        compose_marks(c, tx, ty);
    if (fog_dir && fog_dir[ty * map_w + tx]) {
        int flip, k = fog_tile_for(fog_dir[ty * map_w + tx], (int)tx, (int)ty, &flip);
        if (k >= 0)
            fogdraw_tile(c, k, flip);
    }
}

const ULONG *comp_get(LONG tx, LONG ty)
{
    ULONG i;
    UWORD s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return blank;
    i = (ULONG)ty * map_w + tx;
    s = slot_of[i];
    if (!s) {
        s = (UWORD)(next_slot + 1);
        if (slot_tile[next_slot])
            slot_of[slot_tile[next_slot] - 1] = 0; /* evict the slot's previous tile */
        slot_tile[next_slot] = i + 1;
        slot_of[i] = s;
        next_slot = (UWORD)((next_slot + 1) % SLOTS);
        made_tick[s - 1] = tick + 1; /* not composed yet */
    }
    if (made_tick[s - 1] != tick && (animated[i] || made_tick[s - 1] == tick + 1)) {
        compose(store + (s - 1) * (ULONG)COMP_LONGS, tx, ty);
        ncomposed++;
    }
    made_tick[s - 1] = tick;
    return store + (s - 1) * (ULONG)COMP_LONGS;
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

/* ---------------------------------------------------------------- plain tiles (comp_plain) */

/* compose_part for the rows in rows only */
static void compose_part_rows(ULONG *c, UWORD id, WORD ox, WORD oy, ULONG rows)
{
    const SpriteRec *r = &sprites[id];
    const UBYTE *base = r->fast;
    UWORD srow = r->srow;
    WORD y0 = oy < 0 ? -oy : 0, y1 = oy + (WORD)r->h > TILE ? TILE - oy : (WORD)r->h, y;
    int p;

    if (r->img != NO_DATA) {
        const UBYTE *img = base + r->img, *mask = base + r->mask;
        for (y = y0; y < y1; y++) {
            ULONG m;
            const UBYTE *s;
            ULONG *d;
            if (!(rows >> (oy + y) & 1))
                continue;
            m = row32(mask + (ULONG)y * srow, srow) >> ox;
            s = img + (ULONG)y * srow * 8;
            d = c + oy + y;
            for (p = 0; p < 8; p++, s += srow, d += TILE)
                *d = (*d & ~m) | ((row32(s, srow) >> ox) & m);
        }
    }
    if (r->shadow != NO_DATA) {
        const UBYTE *sh = base + r->shadow;
        for (y = y0; y < y1; y++)
            if (rows >> (oy + y) & 1)
                c[7 * TILE + oy + y] |= row32(sh + (ULONG)y * srow, srow) >> ox;
    }
}

void comp_plain(ULONG *c, LONG tx, LONG ty, ULONG rows, UWORD flags, BOOL (*skip)(UWORD id, LONG tx, LONG ty))
{
    const SceneTile *t;
    ULONG g[COMP_LONGS];
    int pass, k, y, p;
    UWORD n;

    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h) {
        memset(c, 0, COMP_LONGS * 4);
        return;
    }
    t = &scene[ty * map_w + tx];
    if ((flags & CP_FOG) && fog_dir && fog_dir[ty * map_w + tx] == DIRECTION_ALL) {
        memset(c, 0, COMP_LONGS * 4); /* fully fogged: black (the clouds would be all but black at this size) */
        return;
    }
    ground_tile(t->variant, g);
    for (y = 0; y < TILE; y++)
        if (rows >> y & 1)
            for (p = 0; p < 8; p++)
                c[p * TILE + y] = g[p * TILE + y];
    for (pass = 0; pass < 4; pass++)
        for (k = (ty > 0 ? -1 : 0); k <= 0; k++) {
            const SceneTile *s = &scene[(ty + k) * map_w + tx];
            const UWORD *pp = parts + s->first;
            for (n = 0; n < s->nparts; n++)
                if (in_pass(pp[n] >> 13, pass)) {
                    UWORD id = pp[n] & 0x1FFF;
                    const SpriteRec *r = &sprites[id];
                    WORD oy = (WORD)(r->oy + k * TILE);
                    if (skip && skip(id, tx, ty + k))
                        continue;
                    if (oy + (WORD)r->h > 0)
                        compose_part_rows(c, id, r->ox, oy, rows);
                }
        }
    if ((flags & CP_FOG) && fog_dir && fog_dir[ty * map_w + tx]) {
        int flip, f = fog_tile_for(fog_dir[ty * map_w + tx], (int)tx, (int)ty, &flip);
        if (f >= 0)
            fogdraw_tile(c, f, flip);
    }
}
