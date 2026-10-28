#include "mapcomp.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <string.h>

#include "../game/fogtile.h"
#include "../game/pass.h"
#include "assets.h"
#include "chunky.h"
#include "cpumerge.h"
#include "fogdraw.h"

#define COMP_LONGS (8 * TILE)
/* COMP_PARTIAL 0: rows-only composing off (see compose_box), for comparing */
#ifndef COMP_PARTIAL
#define COMP_PARTIAL 1
#endif
#define SLOTS 1024 /* 1 MB of composites: the ring window holds 374 tiles */

/* Composites are cached in a fixed number of slots, reused in turn: an XL map has 20736
 * tiles, far more than fast RAM holds. An evicted tile is just composed again when a
 * strip needs it (the ring keeps its pixels meanwhile). */
static ULONG *store;      /* nslots composites */
static UWORD nslots = SLOTS; /* fewer after a comp_unpark short of memory */
static ULONG **slot_buf;  /* per slot: its composite (in store or prep_mem: a prepared one is swapped in, not copied) */
static UWORD *slot_of;    /* per map tile: slot + 1, 0 if not cached */
static ULONG *slot_tile;  /* per slot: map tile + 1, 0 if free */
static UWORD next_slot;
static UBYTE *animated;   /* the tile or the one above it has an animated part */
static UBYTE *anim_box;   /* per tile 4 bytes: x0, y0, x1, y1 (tile pixels, x1/y1 excluded) its animation frames cover */
static ULONG *made_tick;  /* per slot: the tick an animated tile was composed for */
/* per slot: to be composed again (comp_dirty). A flag of its own: the old marker made_tick =
 * tick + 1 read as fresh once the tick had moved on before the tile was drawn. */
static UBYTE *slot_dirty;  /* 1: compose again; 2: only the rows in slot_rows (the fog changed there) */
static UBYTE slot_rows[SLOTS][2];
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
/* Per sprite id, [0] as it is, [1] mirrored (as mirror() makes each row): its rows with 4 zero
 * bytes on either side (PAD_ROW), made on first use by compose_sprite, which can then take
 * 32 bits from anywhere in a row without bounds checks. */
static UBYTE **padded[2];
#define PAD_ROW(srow) ((ULONG)(srow) + 8)

/* Animated tiles composed ahead for the next tick (comp_prepare), taken by comp_get when the
 * tick comes; any change to a tile (comp_dirty) drops its prepared composite. */
#define NPREP 256
#define PREP_TICK 0xFFFF         /* prep_tag of the next tick's composites */
static ULONG *prep_mem;          /* NPREP composites */
static ULONG *prep_buf[NPREP];   /* per prepared slot: its composite (swapped with slot_buf's) */
static ULONG prep_tile[NPREP];   /* map tile + 1, 0: free */
static ULONG prep_tick[NPREP];   /* the tick it was composed for (PREP_TICK) or at (a step) */
static UWORD prep_tag[NPREP];    /* PREP_TICK, or the mover a step was composed for (comp_prepare_step) */

static UBYTE *prep_n;            /* per map tile: how many prepared composites it has (no search when 0) */
#ifdef RING_VERIFY
/* per slot: its last operations (debugging the rows-only composing) */
#define NHIST 12
typedef struct { char op; UBYTE y0, y1; UBYTE fl; ULONG tick; } HistRec;
static HistRec hist[1024][NHIST];
static ULONG hist_n[1024];
static char prep_how[NPREP]; static UBYTE prep_y0[NPREP], prep_y1[NPREP];
static void hist_add(UWORD s, char op, int y0, int y1, int fl)
{
    HistRec *h;
    if (!s) return;
    s--;
    h = &hist[s][hist_n[s] % NHIST];
    h->op = op, h->y0 = (UBYTE)y0, h->y1 = (UBYTE)y1, h->fl = (UBYTE)fl, h->tick = tick;
    hist_n[s]++;
}
#define HIST(s, op, y0, y1, fl) hist_add((s), (op), (y0), (y1), (fl))
#else
#define HIST(s, op, y0, y1, fl) ((void)0)
#endif

static void prep_set(UWORD k, ULONG i) /* prepared slot k now holds tile i */
{
    if (prep_tile[k] && prep_n)
        prep_n[prep_tile[k] - 1]--;
    prep_tile[k] = i + 1;
    if (prep_n)
        prep_n[i]++;
}

static void prep_clear(UWORD k)
{
    if (prep_tile[k] && prep_n)
        prep_n[prep_tile[k] - 1]--;
    prep_tile[k] = 0;
}

static BOOL prep_none(ULONG i) { return prep_n && !prep_n[i]; }

static void prep_drop(ULONG i)
{
    UWORD k;
    if (prep_none(i))
        return;
    for (k = 0; k < NPREP; k++)
        if (prep_tile[k] == i + 1)
            prep_clear(k);
}

static void prep_drop_all(void)
{
    UWORD k;
    for (k = 0; k < NPREP; k++)
        prep_clear(k);
}

/* The mover-free layers (see compose_layered). */
#define NLAYER 160 /* 3.5 KB each */
#define OV_LONGS (8 * TILE + 2 * TILE + 1) /* image planes, mask, shadow; the rows they touch (y0 << 16 | y1) */
#define OV_ROWS (8 * TILE + 2 * TILE)
#define LAYER_LONGS (COMP_LONGS + 2 * OV_LONGS)
static ULONG *layer_mem;
static ULONG layer_tile[NLAYER]; /* map tile + 1, 0: free */
static UWORD layer_next;

static void layer_drop(ULONG i)
{
    UWORD k;
    for (k = 0; k < NLAYER; k++)
        if (layer_tile[k] == i + 1)
            layer_tile[k] = 0;
}


/* The rectangle of tile i's own animated parts' frames, and of what they reach into the tile
 * below, added to the tiles' anim_box (it only grows). An animation's two rectangles depend on
 * its frames only: made once per animation (anim_rect, 0: not yet). */
#define NANIM_RECT 1024
static UBYTE anim_rect[NANIM_RECT][2][4]; /* x0, y0, x1, y1 in this tile and the one below; x1 0: none */
static UBYTE anim_rect_ok[NANIM_RECT];

static void make_anim_rect(UWORD a)
{
    UWORD f;
    int d;
    for (d = 0; d < 2; d++) {
        UBYTE *b = anim_rect[a][d];
        b[0] = b[1] = TILE, b[2] = b[3] = 0;
        for (f = 0; f < anims[a].n; f++) {
            const SpriteRec *r = &sprites[anims[a].ids[f]];
            LONG x0 = r->ox, y0 = r->oy - d * TILE, x1 = x0 + r->w, y1 = y0 + r->h;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > TILE) x1 = TILE;
            if (y1 > TILE) y1 = TILE;
            if (x0 >= x1 || y0 >= y1)
                continue;
            if (x0 < b[0]) b[0] = (UBYTE)x0;
            if (y0 < b[1]) b[1] = (UBYTE)y0;
            if (x1 > b[2]) b[2] = (UBYTE)x1;
            if (y1 > b[3]) b[3] = (UBYTE)y1;
        }
    }
    anim_rect_ok[a] = 1;
}

static void add_anim_box(ULONG i)
{
    ULONG n = (ULONG)map_w * map_h;
    UWORD k;
    if (!anim_box)
        return;
    for (k = 0; k < scene[i].nparts; k++) {
        UWORD a = anim_of[parts[scene[i].first + k] & 0x1FFF];
        int d;
        if (!a)
            continue;
        a--;
        if (a < NANIM_RECT && !anim_rect_ok[a])
            make_anim_rect(a);
        for (d = 0; d < 2; d++) { /* this tile, the tile below */
            const UBYTE *r;
            UBYTE *b;
            if (d && i + map_w >= n)
                break;
            if (a >= NANIM_RECT) { /* (more animations than kept: as one tile all over) */
                static const UBYTE all[4] = { 0, 0, TILE, TILE };
                r = all;
            } else
                r = anim_rect[a][d];
            if (r[0] >= r[2])
                continue;
            b = anim_box + (i + d * map_w) * 4;
            if (r[0] < b[0]) b[0] = r[0];
            if (r[1] < b[1]) b[1] = r[1];
            if (r[2] > b[2]) b[2] = r[2];
            if (r[3] > b[3]) b[3] = r[3];
        }
    }
}

BOOL comp_anim_box(LONG tx, LONG ty, RClip *box)
{
    const UBYTE *b;
    if (!anim_box || tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return FALSE;
    b = anim_box + ((ULONG)ty * map_w + tx) * 4;
    box->x0 = (WORD)(tx * TILE + b[0]), box->y0 = (WORD)(ty * TILE + b[1]);
    box->x1 = (WORD)(tx * TILE + b[2]), box->y1 = (WORD)(ty * TILE + b[3]);
    return TRUE; /* (an empty box: nothing moves there) */
}

BOOL comp_init(void)
{
    ULONG n = (ULONG)map_w * map_h;
    ULONG i, k;
    nslots = SLOTS;
    store = AllocVec(SLOTS * COMP_LONGS * 4, MEMF_ANY);
    /* (a few blocks: every allocation searches the free memory) */
    slot_of = AllocVec(n * (sizeof(UWORD) + 1), MEMF_ANY | MEMF_CLEAR); /* + prep_n */
    slot_tile = AllocVec(SLOTS * (sizeof(ULONG) + sizeof(ULONG *)), MEMF_ANY | MEMF_CLEAR); /* + slot_buf */
    comp_anim_map = animated = AllocVec(n * 5, MEMF_ANY | MEMF_CLEAR); /* + anim_box (n is a multiple of 4) */
    made_tick = AllocVec(SLOTS * sizeof(ULONG), MEMF_ANY | MEMF_CLEAR);
    slot_dirty = AllocVec(SLOTS, MEMF_ANY | MEMF_CLEAR);
#ifdef H2_RTG /* chunky: the sprites' runs are drawn as they are; no mover-free layers (yet) */
    padded[0] = padded[1] = NULL;
    layer_mem = NULL;
#else
    padded[0] = AllocVec(MAX_SPRITES * sizeof(UBYTE *), MEMF_ANY | MEMF_CLEAR); /* none: the slow way */
    padded[1] = AllocVec(MAX_SPRITES * sizeof(UBYTE *), MEMF_ANY | MEMF_CLEAR);
    layer_mem = AllocVec(NLAYER * (ULONG)LAYER_LONGS * 4, MEMF_ANY); /* none: no layers */
#endif
    prep_mem = AllocVec(NPREP * COMP_LONGS * 4, MEMF_ANY); /* none: nothing is prepared */
    memset(layer_tile, 0, sizeof layer_tile);
    memset(anim_rect_ok, 0, sizeof anim_rect_ok); /* (another map's sprites) */
    memset(prep_tile, 0, sizeof prep_tile); /* (an earlier map's: no counts to keep) */
    prep_n = slot_of ? (UBYTE *)(slot_of + n) : NULL; /* none: always searched */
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
    slot_buf = slot_tile ? (ULONG **)(slot_tile + SLOTS) : NULL;
    if (!store || !slot_of || !slot_tile || !animated || !made_tick || !slot_dirty || !slot_buf)
        return FALSE;
    for (i = 0; i < SLOTS; i++)
        slot_buf[i] = store + i * (ULONG)COMP_LONGS;
    for (k = 0; k < NPREP; k++)
        prep_buf[k] = prep_mem ? prep_mem + k * (ULONG)COMP_LONGS : NULL;
    if ((anim_box = animated + n) != NULL) {
        ULONG *b = (ULONG *)anim_box, e = (ULONG)TILE << 24 | (ULONG)TILE << 16; /* empty: x0 = y0 = 32, x1 = y1 = 0 */
        for (i = 0; i < n; i++)
            b[i] = e;
    }
    for (i = 0; i < n; i++)
        for (k = 0; k < scene[i].nparts; k++)
            if (anim_of[parts[scene[i].first + k] & 0x1FFF]) {
                animated[i] = 1;
                if (i + map_w < n)
                    animated[i + map_w] = 1; /* its parts may reach into the tile below */
                add_anim_box(i);
                break;
            }
    return TRUE;
}

/* The composites' stores (about 1.8 MB) given back while a battle has the screen, and taken
 * again after it: every tile is composed afresh when it is next needed. */
static BOOL parked;

void comp_park(void)
{
    ULONG n = (ULONG)map_w * map_h, i;
    if (parked || !store)
        return;
    for (i = 0; i < SLOTS; i++)
        if (slot_tile[i]) {
            slot_of[slot_tile[i] - 1] = 0;
            slot_tile[i] = 0;
        }
    next_slot = 0;
    memset(prep_tile, 0, sizeof prep_tile);
    if (prep_n)
        memset(prep_n, 0, n);
    memset(layer_tile, 0, sizeof layer_tile);
    FreeVec(store);
    FreeVec(prep_mem);
    FreeVec(layer_mem);
    store = NULL, prep_mem = NULL, layer_mem = NULL;
    for (i = 0; i < SLOTS; i++)
        slot_buf[i] = NULL;
    for (i = 0; i < NPREP; i++)
        prep_buf[i] = NULL;
    parked = TRUE;
}

BOOL comp_unpark(void)
{
    ULONG i;
    if (!parked)
        return TRUE;
    /* all the slots if there is room, else fewer: the ring window holds 374 tiles */
    for (nslots = SLOTS; file_cache_room((ULONG)nslots * COMP_LONGS * 4), !(store = AllocVec((ULONG)nslots * COMP_LONGS * 4, MEMF_ANY)); nslots -= 128)
        if (nslots <= 512)
            return FALSE;
    if (nslots < SLOTS)
        Printf("map: room for %ld of the %ld composites after the screen\n", (LONG)nslots, (LONG)SLOTS);
    prep_mem = AllocVec(NPREP * COMP_LONGS * 4, MEMF_ANY);
#ifndef H2_RTG
    layer_mem = AllocVec(NLAYER * (ULONG)LAYER_LONGS * 4, MEMF_ANY);
#endif
    for (i = 0; i < SLOTS; i++) {
        slot_buf[i] = i < nslots ? store + i * (ULONG)COMP_LONGS : NULL;
        made_tick[i] = 0;
        slot_dirty[i] = 0;
    }
    for (i = 0; i < NPREP; i++)
        prep_buf[i] = prep_mem ? prep_mem + i * (ULONG)COMP_LONGS : NULL;
    parked = FALSE;
    return TRUE;
}

void comp_free(void)
{
    parked = FALSE;
    ULONG i;
    int k;
    FreeVec(store);
    slot_buf = NULL; /* (in slot_tile's block) */
    FreeVec(slot_of);
    FreeVec(slot_tile);
    FreeVec(animated);
    anim_box = NULL; /* (in animated's block) */
    comp_anim_map = NULL;
    FreeVec(made_tick);
    FreeVec(slot_dirty);
    slot_dirty = NULL;
    FreeVec(prep_mem);
    prep_mem = NULL;
    prep_n = NULL; /* (in slot_of's block) */
    memset(prep_tile, 0, sizeof prep_tile);
    FreeVec(layer_mem);
    layer_mem = NULL;
    for (k = 0; k < 2; k++)
        if (padded[k]) {
            for (i = 0; i < MAX_SPRITES; i++)
                FreeVec(padded[k][i]);
            FreeVec(padded[k]);
            padded[k] = NULL;
        }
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

ULONG comp_prep_used(void)
{
    UWORD k, n = 0;
    for (k = 0; k < NPREP; k++)
        n += prep_tile[k] != 0 && prep_tick[k] >= tick;
    return n;
}

ULONG comp_composed(void)
{
    return ncomposed;
}

BOOL comp_fogged(LONG tx, LONG ty)
{
    return fog_dir && tx >= 0 && ty >= 0 && tx < map_w && ty < map_h && fog_dir[(ULONG)ty * map_w + tx] == DIRECTION_ALL;
}

BOOL comp_ready(LONG tx, LONG ty)
{
    ULONG i;
    UWORD s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return TRUE;
    i = (ULONG)ty * map_w + tx;
    if (fog_dir && fog_dir[i] == DIRECTION_ALL)
        return TRUE; /* comp_get has the cloud ready */
    s = slot_of[i];
    return s && !slot_dirty[s - 1] && (made_tick[s - 1] == tick || !animated[i]);
}

void comp_set_tick(ULONG t)
{
    tick = t;
}

UBYTE *comp_anim_map;

/* The rows of the composite being made (compose_rows): the others keep what they hold. */
static WORD clip_y0 = 0, clip_y1 = TILE;

static inline ULONG row32(const UBYTE *p, UWORD srow)
{
    return srow >= 4 ? *(const ULONG *)p : (ULONG) * (const UWORD *)p << 16;
}

#ifdef H2_RTG
/* The composite as a chunky surface (32 rows of 32 bytes), clipped to the rows being made. */
static Chunky comp_chunky(ULONG *c)
{
    Chunky k;
    k.base = (UBYTE *)c, k.pitch = TILE, k.w = TILE, k.h = TILE;
    return k;
}

static void compose_part(ULONG *c, UWORD id, WORD ox, WORD oy)
{
    Chunky k = comp_chunky(c);
    CkClip cl;
    cl.x0 = 0, cl.y0 = clip_y0, cl.x1 = TILE, cl.y1 = clip_y1;
    ck_sprite(&k, &cl, &sprites[id], ox, oy, FALSE);
}
#else
/* Draw sprite id with its top left at (ox, oy) relative to the composite, clipped to it.
 * Rows the mask leaves out are skipped, rows it covers whole are plain stores. */
static void compose_part(ULONG *c, UWORD id, WORD ox, WORD oy)
{
    const SpriteRec *r = &sprites[id];
    const UBYTE *base = r->fast;
    UWORD srow = r->srow;
    WORD y0 = oy < 0 ? -oy : 0, y1 = oy + (WORD)r->h > TILE ? TILE - oy : (WORD)r->h, y;
    int p;

    if (y0 < clip_y0 - oy)
        y0 = (WORD)(clip_y0 - oy);
    if (y1 > clip_y1 - oy)
        y1 = (WORD)(clip_y1 - oy);
    if (r->img != NO_DATA) {
        const UBYTE *img = base + r->img, *mask = base + r->mask;
        for (y = y0; y < y1; y++) {
            ULONG m = row32(mask + (ULONG)y * srow, srow) >> ox;
            const UBYTE *s = img + (ULONG)y * srow * 8;
            ULONG *d = c + oy + y;
            if (!m)
                continue;
            if (m == 0xFFFFFFFFUL) /* only with ox 0 */
                for (p = 0; p < 8; p++, s += srow, d += TILE)
                    *d = row32(s, srow);
            else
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

#endif

/* 32 bits of a bit row of nbytes, starting at bit off (any value; outside reads as 0). */
static AGA_ONLY ULONG window(const UBYTE *row, LONG nbytes, LONG off)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3), k;
    UWORD sh = (UWORD)(off - b * 8);
    ULONG hi = 0, lo;
    if (b >= 0 && b + 4 <= nbytes) { /* inside the row: one longword (misaligned is fine on a 68020+) */
        hi = *(const ULONG *)(row + b);
        if (!sh)
            return hi;
        return (hi << sh) | (b + 4 < nbytes ? row[b + 4] >> (8 - sh) : 0);
    }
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

/* Sprite id's rows padded (PAD_ROW), mirrored if flip: image rows (h x 8), then mask rows,
 * then shadow rows (h each, zero if it has none); NULL without memory. */
static AGA_ONLY const UBYTE *pad_data(UWORD id, BOOL flip)
{
    const SpriteRec *r = &sprites[id];
    UWORD srow = r->srow;
    ULONG pr = PAD_ROW(srow), k, n = (ULONG)r->h * 10;
    UBYTE *f, tmp[64];
    if (!padded[flip])
        return NULL;
    if (padded[flip][id])
        return padded[flip][id];
    if (!srow || srow > sizeof tmp || !(f = AllocVec(n * pr, MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    for (k = 0; k < n; k++) {
        const UBYTE *src;
        if (k < (ULONG)r->h * 8)
            src = r->img != NO_DATA ? r->fast + r->img + k * srow : NULL;
        else if (k < (ULONG)r->h * 9)
            src = r->img != NO_DATA ? r->fast + r->mask + (k - r->h * 8UL) * srow : NULL;
        else
            src = r->shadow != NO_DATA ? r->fast + r->shadow + (k - r->h * 9UL) * srow : NULL;
        if (!src)
            continue;
        if (flip)
            mirror(tmp, src, srow), src = tmp;
        CopyMem((APTR)src, f + k * pr + 4, srow);
    }
    return padded[flip][id] = f;
}

/* 32 bits from a padded row at byte b (-4 <= b < srow), bit sh (0..7). */
#define PWIN(row, b, sh) ((*(const ULONG *)((row) + (b)) << (sh)) | ((ULONG)(row)[(b) + 4] >> (8 - (sh))))

#ifdef H2_RTG
static void compose_sprite(ULONG *c, UWORD id, WORD x, WORD y, BOOL flip, UWORD what)
{
    Chunky k = comp_chunky(c);
    CkClip cl;
    cl.x0 = 0, cl.y0 = clip_y0, cl.x1 = TILE, cl.y1 = clip_y1;
    ck_sprite_part(&k, &cl, &sprites[id], x, y, flip, (UBYTE)((what & CS_IMAGE ? CK_IMAGE : 0) | (what & CS_SHADOW ? CK_XFORM : 0)));
}
#else
static void compose_sprite(ULONG *c, UWORD id, WORD x, WORD y, BOOL flip, UWORD what)
{
    const SpriteRec *r = &sprites[id];
    const UBYTE *base = r->fast, *pd;
    UWORD srow = r->srow;
    WORD y0 = y < 0 ? -y : 0, y1 = y + (WORD)r->h > TILE ? TILE - y : (WORD)r->h, sy;
    LONG off = -x;
    UBYTE tmp[64];
    int p;

    if (y0 < clip_y0 - y)
        y0 = (WORD)(clip_y0 - y);
    if (y1 > clip_y1 - y)
        y1 = (WORD)(clip_y1 - y);

    if (x >= TILE || x + (WORD)r->w <= 0 || y0 >= y1 || srow > sizeof tmp)
        return;
    if (flip)
        off += srow * 8 - r->w; /* the mirrored row starts with the padding */
    if ((pd = pad_data(id, flip)) != NULL) {
        /* off lies in (-32, srow * 8): b in [-4, srow) */
        ULONG pr = PAD_ROW(srow);
        LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3);
        UWORD sh = (UWORD)(off - b * 8);
        const UBYTE *img = pd + 4 + b, *mask = img + (ULONG)r->h * 8 * pr, *shadow = mask + (ULONG)r->h * pr;
        MergeRun mr; /* cpumerge.asm: all rows, one column */
        mr.dest = c + y + y0;
        mr.dstep = TILE * 4;
        mr.mask = r->img != NO_DATA && (what & CS_IMAGE) ? mask + (ULONG)y0 * pr : NULL;
        mr.img = img + (ULONG)y0 * 8 * pr;
        mr.shadow = r->shadow != NO_DATA && (what & CS_SHADOW) ? shadow + (ULONG)y0 * pr : NULL;
        mr.sstep = (LONG)pr;
        mr.n = 1;
        mr.sh = sh;
        mr.emask = 0xFFFFFFFFUL;
        mr.rows = (UWORD)(y1 - y0);
        mr.dnext = 4;
        mr.mnext = (LONG)pr;
        mr.inext = (LONG)pr * 8;
        if (mr.mask || mr.shadow)
            merge_run(&mr);
        return;
    }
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

#endif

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

/* Movers standing within reach of (tx, ty): from 2 tiles left to 2 right, 2 above to 3 below,
 * collected once per compose in the order they are drawn. */
#define NEAR_MAX 64
static UWORD near_n, near_k[NEAR_MAX];
static BOOL near_all; /* more than NEAR_MAX: compose_movers looks them up itself */

static void collect_movers(LONG tx, LONG ty)
{
    LONG x, y;
    near_n = 0;
    near_all = FALSE;
    for (y = ty - 2; y <= ty + 3; y++) {
        if (y < 0 || y >= map_h)
            continue;
        for (x = tx - 2; x <= tx + 2; x++) {
            UWORD k;
            if (x < 0 || x >= map_w)
                continue;
            for (k = mv_head[y * map_w + x]; k; k = mv_next[k - 1])
                if (near_n < NEAR_MAX)
                    near_k[near_n++] = (UWORD)(k - 1);
                else
                    near_all = TRUE;
        }
    }
}

static void compose_movers(ULONG *c, LONG tx, LONG ty, int slot)
{
    UWORD i;
    LONG x, y;
    if (!near_all) {
        for (i = 0; i < near_n; i++)
            compose_mover(c, &movers[near_k[i]], tx, ty, slot);
        return;
    }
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
    prep_drop_all();
}

void comp_set_marks(const UWORD *m)
{
    marks = m;
    prep_drop_all();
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
    prep_drop_all();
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

BOOL comp_mover_same(const Mover *a, const Mover *b)
{
    return a->kind == b->kind && a->tx == b->tx && a->ty == b->ty && a->nx == b->nx && a->ny == b->ny && a->body == b->body &&
           a->flag == b->flag && a->shadow == b->shadow && a->bx == b->bx && a->by == b->by && a->fx == b->fx && a->fy == b->fy &&
           a->sx == b->sx && a->sy == b->sy && a->flip == b->flip && a->in_castle == b->in_castle;
}

BOOL comp_mover_changed_tiles(const Mover *a, const Mover *b, LONG *tx0, LONG *ty0, LONG *tx1, LONG *ty1)
{
    const Mover *m[2];
    int k;
    BOOL body = a->body != b->body || a->bx != b->bx || a->by != b->by;
    BOOL flag = a->flag != b->flag || a->fx != b->fx || a->fy != b->fy;
    BOOL shadow = a->shadow != b->shadow || a->sx != b->sx || a->sy != b->sy;
    if (a->kind != b->kind || a->tx != b->tx || a->ty != b->ty || a->nx != b->nx || a->ny != b->ny || a->flip != b->flip ||
        a->in_castle != b->in_castle) {
        LONG c, d, e, f;
        comp_mover_tiles(a, tx0, ty0, tx1, ty1);
        comp_mover_tiles(b, &c, &d, &e, &f);
        if (c < *tx0) *tx0 = c;
        if (d < *ty0) *ty0 = d;
        if (e > *tx1) *tx1 = e;
        if (f > *ty1) *ty1 = f;
        return TRUE;
    }
    if (!body && !flag && !shadow)
        return FALSE;
    /* an empty range to grow: the pieces' spans, starting from the mover's tile */
    *tx0 = 0x7FFFFFFF, *ty0 = 0x7FFFFFFF, *tx1 = -0x7FFFFFFF, *ty1 = -0x7FFFFFFF;
    m[0] = a, m[1] = b;
    for (k = 0; k < 2; k++) {
        LONG bx = m[k]->tx * TILE, by = m[k]->ty * TILE;
        if (body && m[k]->body != MV_NONE)
            span(tx0, tx1, bx, m[k]->bx, sprites[m[k]->body].w), span(ty0, ty1, by, m[k]->by, sprites[m[k]->body].h);
        if (flag && m[k]->flag != MV_NONE)
            span(tx0, tx1, bx, m[k]->fx, sprites[m[k]->flag].w), span(ty0, ty1, by, m[k]->fy, sprites[m[k]->flag].h);
        if (shadow && m[k]->shadow != MV_NONE)
            span(tx0, tx1, bx, m[k]->sx, sprites[m[k]->shadow].w), span(ty0, ty1, by, m[k]->sy, sprites[m[k]->shadow].h);
    }
    return *tx0 <= *tx1 && *ty0 <= *ty1;
}

static void pix_span(RClip *b, LONG bx, LONG by, WORD at_x, WORD at_y, UWORD w, UWORD h)
{
    LONG x0 = bx + at_x, y0 = by + at_y, x1 = x0 + w, y1 = y0 + h;
    if (!w || !h)
        return;
    if (x0 < b->x0) b->x0 = (WORD)x0;
    if (y0 < b->y0) b->y0 = (WORD)y0;
    if (x1 > b->x1) b->x1 = (WORD)x1;
    if (y1 > b->y1) b->y1 = (WORD)y1;
}

static void mover_box(const Mover *m, BOOL body, BOOL flag, BOOL shadow, RClip *b)
{
    LONG bx = m->tx * TILE, by = m->ty * TILE;
    if (body && m->body != MV_NONE)
        pix_span(b, bx, by, m->bx, m->by, sprites[m->body].w, sprites[m->body].h);
    if (flag && m->flag != MV_NONE)
        pix_span(b, bx, by, m->fx, m->fy, sprites[m->flag].w, sprites[m->flag].h);
    if (shadow && m->shadow != MV_NONE)
        pix_span(b, bx, by, m->sx, m->sy, sprites[m->shadow].w, sprites[m->shadow].h);
}

BOOL comp_mover_changed_box(const Mover *a, const Mover *b, RClip *box)
{
    BOOL all = a->kind != b->kind || a->tx != b->tx || a->ty != b->ty || a->nx != b->nx || a->ny != b->ny || a->flip != b->flip ||
               a->in_castle != b->in_castle;
    BOOL body = all || a->body != b->body || a->bx != b->bx || a->by != b->by;
    BOOL flag = all || a->flag != b->flag || a->fx != b->fx || a->fy != b->fy;
    BOOL shadow = all || a->shadow != b->shadow || a->sx != b->sx || a->sy != b->sy;
    box->x0 = box->y0 = 0x7FFF;
    box->x1 = box->y1 = -0x7FFF;
    mover_box(a, body, flag, shadow, box);
    mover_box(b, body, flag, shadow, box);
    return box->x0 < box->x1 && box->y0 < box->y1;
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
            add_anim_box(i);
            break;
        }
    layer_drop(i);
    if (i + map_w < (ULONG)map_w * map_h)
        layer_drop(i + map_w);
    comp_dirty(tx, ty);
    comp_dirty(tx, ty + 1);
}

void comp_dirty(LONG tx, LONG ty)
{
    UWORD s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    prep_drop((ULONG)ty * map_w + tx);
    s = slot_of[(ULONG)ty * map_w + tx];
    if (s)
        slot_dirty[s - 1] = 1;
    HIST(s, 'D', 0, 0, 0);
}

void comp_fog_changed(LONG tx, LONG ty, UWORD old_dir)
{
    ULONG i;
    UWORD s, nd;
    int fl, a0, a1, b0, b1;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    i = (ULONG)ty * map_w + tx;
    s = slot_of[i];
    nd = fog_dir ? fog_dir[i] : 0;
    if (!COMP_PARTIAL || !s || slot_dirty[s - 1] || (animated[i] && made_tick[s - 1] != tick) || old_dir == DIRECTION_ALL || nd == DIRECTION_ALL) {
        comp_dirty(tx, ty);
        return;
    }
    fogdraw_rows(old_dir ? fog_tile_for(old_dir, (int)tx, (int)ty, &fl) : -1, &a0, &a1);
    fogdraw_rows(nd ? fog_tile_for(nd, (int)tx, (int)ty, &fl) : -1, &b0, &b1);
    if (a0 >= a1)
        a0 = b0, a1 = b1;
    else if (b0 < b1) {
        if (b0 < a0) a0 = b0;
        if (b1 > a1) a1 = b1;
    }
    prep_drop(i);
    if (a0 >= a1) {
        HIST(s, 'g', 0, 0, 0);
        return; /* the same picture */
    }
    slot_dirty[s - 1] = 2; /* the overlays' rows: the rest is as it was */
    HIST(s, 'G', a0, a1, 0);
    slot_rows[s - 1][0] = (UBYTE)a0, slot_rows[s - 1][1] = (UBYTE)a1;
}

void comp_dirty_all(void)
{
    UWORD k;
    for (k = 0; k < SLOTS; k++)
        slot_dirty[k] = 1;
    prep_drop_all();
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

/* The parts of one pass (in_pass) of the tile above (they reach down into this one), then of
 * this tile, with their animation frames for the tick. */
static void draw_pass(ULONG *c, LONG tx, LONG ty, int pass)
{
    int k;
    UWORD n;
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

/* ---------------------------------------------------------------- mover-free layers
 *
 * A tile with movers near it is composed again whenever one of them changes (a hero's every
 * walking frame, a flag at every tick). Its parts do not change meanwhile, so they are kept
 * in layers: the composite after passes 0 and 1 (terrain, background, shadows), and the parts
 * of pass 2 (objects) and pass 3 (tops) each as an overlay: image, mask, and the shadow that
 * falls on pixels no part covers. Building an overlay replays the parts' masked writes and
 * shadow ORs, so (U & ~mask) | image, then plane 7 | shadow, is exactly what drawing the
 * parts over U gives. Not for animated tiles (their parts change with the tick), nor when a
 * monster's piece goes between passes 0 and 1 (MP_BOTTOM_BACK). */
/* compose_part onto an overlay */
static void ov_part(ULONG *ov, UWORD id, WORD ox, WORD oy)
{
    const SpriteRec *r = &sprites[id];
    const UBYTE *base = r->fast;
    UWORD srow = r->srow;
    WORD y0 = oy < 0 ? -oy : 0, y1 = oy + (WORD)r->h > TILE ? TILE - oy : (WORD)r->h, y;
    ULONG *M = ov + 8 * TILE, *S = M + TILE;
    int p;
    if (r->img != NO_DATA) {
        const UBYTE *img = base + r->img, *mask = base + r->mask;
        for (y = y0; y < y1; y++) {
            ULONG m = row32(mask + (ULONG)y * srow, srow) >> ox;
            const UBYTE *s = img + (ULONG)y * srow * 8;
            ULONG *d = ov + oy + y;
            if (!m)
                continue;
            for (p = 0; p < 8; p++, s += srow, d += TILE)
                *d = (*d & ~m) | ((row32(s, srow) >> ox) & m);
            M[oy + y] |= m;
            S[oy + y] &= ~m;
        }
    }
    if (r->shadow != NO_DATA) {
        const UBYTE *sh = base + r->shadow;
        for (y = y0; y < y1; y++) {
            ULONG v = row32(sh + (ULONG)y * srow, srow) >> ox, m = M[oy + y];
            ov[7 * TILE + oy + y] |= v & m;
            S[oy + y] |= v & ~m;
        }
    }
}

static void ov_parts(ULONG *ov, LONG tx, LONG ty, int pass);

static void ov_pass(ULONG *ov, LONG tx, LONG ty, int pass)
{
    memset(ov, 0, OV_LONGS * 4);
    ov_parts(ov, tx, ty, pass);
    {
        const ULONG *M = ov + 8 * TILE, *S = M + TILE;
        int y0 = 0, y1 = TILE;
        while (y0 < TILE && !M[y0] && !S[y0])
            y0++;
        while (y1 > y0 && !M[y1 - 1] && !S[y1 - 1])
            y1--;
        ov[OV_ROWS] = (ULONG)y0 << 16 | (ULONG)y1; /* (y0 == y1: nothing to apply) */
    }
}

static void ov_parts(ULONG *ov, LONG tx, LONG ty, int pass)
{
    int k;
    UWORD n;
    for (k = (ty > 0 ? -1 : 0); k <= 0; k++) {
        const SceneTile *s = &scene[(ty + k) * map_w + tx];
        const UWORD *pp = parts + s->first;
        for (n = 0; n < s->nparts; n++)
            if (in_pass(pp[n] >> 13, pass)) {
                const SpriteRec *r = &sprites[pp[n] & 0x1FFF];
                WORD oy = (WORD)(r->oy + k * TILE);
                if (oy + (WORD)r->h > 0)
                    ov_part(ov, pp[n] & 0x1FFF, r->ox, oy);
            }
    }
}

static void ov_apply(ULONG *c, const ULONG *ov)
{
    const ULONG *M = ov + 8 * TILE, *S = M + TILE;
    int y, p, y0 = (int)(ov[OV_ROWS] >> 16), y1 = (int)(ov[OV_ROWS] & 0xFFFF);
    if (y0 < clip_y0)
        y0 = clip_y0;
    if (y1 > clip_y1)
        y1 = clip_y1;
    for (y = y0; y < y1; y++) { /* the rows the overlay touches (and are being made) */
        ULONG m = M[y];
        if (m) {
            ULONG k = ~m;
            for (p = 0; p < 8; p++)
                c[p * TILE + y] = (c[p * TILE + y] & k) | ov[p * TILE + y];
        }
        c[7 * TILE + y] |= S[y];
    }
}

/* The layers of tile i = (tx, ty), made if needed; NULL without memory. */
static const ULONG *layers(ULONG i, LONG tx, LONG ty)
{
    UWORD k;
    ULONG *l;
    if (!layer_mem)
        return NULL;
    for (k = 0; k < NLAYER; k++)
        if (layer_tile[k] == i + 1)
            return layer_mem + k * (ULONG)LAYER_LONGS;
    k = layer_next;
    layer_next = (UWORD)((layer_next + 1) % NLAYER);
    l = layer_mem + k * (ULONG)LAYER_LONGS;
    {
        WORD y0 = clip_y0, y1 = clip_y1; /* the layers whole, also while a composite is made in part */
        clip_y0 = 0, clip_y1 = TILE;
        ground_tile(scene[i].variant, l);
        draw_pass(l, tx, ty, 0);
        draw_pass(l, tx, ty, 1);
        ov_pass(l + COMP_LONGS, tx, ty, 2);
        ov_pass(l + COMP_LONGS + OV_LONGS, tx, ty, 3);
        clip_y0 = y0, clip_y1 = y1;
    }
    layer_tile[k] = i + 1;
    return l;
}

BOOL comp_layer_build(LONG tx, LONG ty)
{
    ULONG i;
    UWORD k;
    if (!layer_mem || tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return FALSE;
    i = (ULONG)ty * map_w + tx;
    if (animated[i] || (fog_dir && fog_dir[i] == DIRECTION_ALL))
        return FALSE;
    for (k = 0; k < NLAYER; k++)
        if (layer_tile[k] == i + 1)
            return FALSE;
    layers(i, tx, ty);
    return TRUE;
}

/* Tile (tx, ty) with its movers from the layers; FALSE: compose it the long way. */
static BOOL no_layers; /* comp_use_layers(FALSE): the long way (a whole ring at once) */

void comp_use_layers(BOOL on)
{
    no_layers = !on;
}

static BOOL compose_layered(ULONG *c, LONG tx, LONG ty)
{
    ULONG i = (ULONG)ty * map_w + tx;
    const ULONG *l;
    UWORD k;
    if (animated[i] || near_all || no_layers)
        return FALSE;
    for (k = 0; k < near_n; k++)
        if (movers[near_k[k]].kind == MK_STATIC && ty > movers[near_k[k]].ty)
            return FALSE; /* MP_BOTTOM_BACK: between passes 0 and 1 */
    if (!(l = layers(i, tx, ty)))
        return FALSE;
    if (clip_y0 == 0 && clip_y1 == TILE)
        copy_1k(c, l); /* (COMP_LONGS) */
    else
        comp_copy_rows(c, l, clip_y0, clip_y1);
    compose_movers(c, tx, ty, MP_SHADOW);
    compose_movers(c, tx, ty, MP_HERO_BACK);
    compose_movers(c, tx, ty, MP_LOW);
    ov_apply(c, l + COMP_LONGS);
    compose_movers(c, tx, ty, MP_BOTTOM);
    compose_movers(c, tx, ty, MP_HIGH);
    ov_apply(c, l + COMP_LONGS + OV_LONGS);
    compose_movers(c, tx, ty, MP_TOP);
    return TRUE;
}

static void compose(ULONG *c, LONG tx, LONG ty)
{
    const SceneTile *t = &scene[ty * map_w + tx];
    int pass;

    if (fog_dir && fog_dir[ty * map_w + tx] == DIRECTION_ALL) {
        int flip, k = fog_tile_for(DIRECTION_ALL, (int)tx, (int)ty, &flip);
        fogdraw_tile_rows(c, k, flip, clip_y0, clip_y1); /* fully fogged: the cloud covers it all */
        return;
    }
    if (nmovers)
        collect_movers(tx, ty);
    else
        near_n = 0, near_all = FALSE;
    if (!near_n || !compose_layered(c, tx, ty)) {
        if (clip_y0 == 0 && clip_y1 == TILE)
            ground_tile(t->variant, c);
        else {
            static ULONG g[COMP_LONGS];
            ground_tile(t->variant, g);
            comp_copy_rows(c, g, clip_y0, clip_y1);
        }
        for (pass = 0; pass < 4; pass++) {
            draw_pass(c, tx, ty, pass);
            switch (near_n ? pass : -1) {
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
    }
    if (marks)
        compose_marks(c, tx, ty);
    if (fog_dir && fog_dir[ty * map_w + tx]) {
        int flip, k = fog_tile_for(fog_dir[ty * map_w + tx], (int)tx, (int)ty, &flip);
        if (k >= 0)
            fogdraw_tile_rows(c, k, flip, clip_y0, clip_y1);
    }
}

/* Tile (tx, ty) composed into c in the rows box covers (map pixels; NULL: all), the others as c
 * has them: c holds the tile's composite as it was, and only what lies in box changed (every
 * step of composing is row by row). */
/* (The composite that once differed from a full compose in a RING_VERIFY run of the boats test
 * was not this: a mover changed tiles outside the ring window, and scroll.c's redraws skipped
 * them without marking them dirty; it happened with whole composes too.) */
static void compose_box(ULONG *c, LONG tx, LONG ty, const RClip *box)
{
    LONG y0 = box && COMP_PARTIAL ? box->y0 - ty * TILE : 0, y1 = box && COMP_PARTIAL ? box->y1 - ty * TILE : TILE;
    if (y0 < 0)
        y0 = 0;
    if (y1 > TILE)
        y1 = TILE;
    if (y0 >= y1)
        return; /* (nothing changes in this tile) */
    clip_y0 = (WORD)y0, clip_y1 = (WORD)y1;
    compose(c, tx, ty);
    clip_y0 = 0, clip_y1 = TILE;
}

BOOL comp_prepared(LONG tx, LONG ty)
{
    ULONG i;
    UWORD k;
    if (!prep_mem || tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return TRUE;
    i = (ULONG)ty * map_w + tx;
    if (!animated[i] || (fog_dir && fog_dir[i] == DIRECTION_ALL))
        return TRUE;
    for (k = 0; k < NPREP; k++)
        if (prep_tile[k] == i + 1 && prep_tick[k] == tick + 1 && prep_tag[k] == PREP_TICK)
            return TRUE;
    return FALSE;
}

BOOL comp_prepare(LONG tx, LONG ty)
{
    ULONG i, save;
    UWORD k, free_k = NPREP;
    if (!prep_mem || tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return FALSE;
    i = (ULONG)ty * map_w + tx;
    if (!animated[i] || (fog_dir && fog_dir[i] == DIRECTION_ALL))
        return FALSE;
    for (k = 0; k < NPREP && (free_k == NPREP || !prep_none(i)); k++) { /* (none of this tile's: the first free will do) */
        if (prep_tile[k] == i + 1 && prep_tick[k] == tick + 1 && prep_tag[k] == PREP_TICK)
            return FALSE; /* ready */
        if (free_k == NPREP && (!prep_tile[k] || prep_tick[k] < tick || (prep_tag[k] == PREP_TICK && prep_tick[k] != tick + 1)))
            free_k = k; /* free, or left from an earlier tick */
    }
    if (free_k == NPREP)
        return FALSE; /* full of this tick's */
    prep_drop(i);
    save = tick;
    tick = save + 1; /* the parts' animation frames of the next tick (movers: as they are now) */
    compose(prep_buf[free_k], tx, ty);
    tick = save;
    prep_set(free_k, i);
    prep_tick[free_k] = tick + 1;
    prep_tag[free_k] = PREP_TICK;
    ncomposed++;
    return TRUE;
}

/* The slot of map tile i, taken (from the oldest) if it has none, marked dirty (not composed)
 * then. */
static UWORD slot_for(ULONG i)
{
    UWORD s = slot_of[i];
    if (!s) {
        s = (UWORD)(next_slot + 1);
        if (slot_tile[next_slot])
            slot_of[slot_tile[next_slot] - 1] = 0; /* evict the slot's previous tile */
        slot_tile[next_slot] = i + 1;
        slot_of[i] = s;
        next_slot = (UWORD)((next_slot + 1) % nslots);
        slot_dirty[s - 1] = 1; /* not composed yet */
        HIST(s, 'N', 0, 0, 0);
    }
    return s;
}

BOOL comp_prepare_step(LONG tx, LONG ty, UWORD tag, UWORD ahead)
{
    return comp_prepare_step_box(tx, ty, tag, ahead, NULL);
}

BOOL comp_prepare_step_box(LONG tx, LONG ty, UWORD tag, UWORD ahead, const RClip *box)
{
    ULONG i, save = tick, at = tick + ahead;
    UWORD k, free_k = NPREP;
    if (!prep_mem || tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return FALSE;
    i = (ULONG)ty * map_w + tx;
    if (fog_dir && fog_dir[i] == DIRECTION_ALL)
        return FALSE;
    for (k = 0; k < NPREP && (free_k == NPREP || !prep_none(i)); k++) {
        if (prep_tile[k] == i + 1 && prep_tag[k] == tag && prep_tick[k] == at)
            return FALSE; /* ready */
        if (free_k == NPREP && (!prep_tile[k] || prep_tick[k] < tick || (prep_tag[k] == PREP_TICK && prep_tick[k] != tick + 1)))
            free_k = k;
    }
    if (free_k == NPREP)
        return FALSE;
    tick = at; /* the parts' animation frames of that tick */
    if (box && (!ahead || !animated[i]) && comp_ready(tx, ty) && slot_of[i]) {
        /* only box's rows: the rest is the tile's composite now (an animated tile's other
         * rows would change with the tick) */
        copy_1k(prep_buf[free_k], slot_buf[slot_of[i] - 1]);
        compose_box(prep_buf[free_k], tx, ty, box);
#ifdef RING_VERIFY
        prep_how[free_k] = 'b', prep_y0[free_k] = (UBYTE)(box->y0 - ty * TILE < 0 ? 0 : box->y0 - ty * TILE), prep_y1[free_k] = (UBYTE)(box->y1 - ty * TILE > 32 ? 32 : box->y1 - ty * TILE);
        HIST(slot_of[i], 'p', prep_y0[free_k], prep_y1[free_k], 0);
#endif
    } else {
        compose(prep_buf[free_k], tx, ty);
#ifdef RING_VERIFY
        prep_how[free_k] = 'c', prep_y0[free_k] = 0, prep_y1[free_k] = 32;
#endif
    }
    tick = save;
    prep_set(free_k, i);
    prep_tick[free_k] = at;
    prep_tag[free_k] = tag;
    ncomposed++;
    return TRUE;
}

void comp_redo_box(LONG tx, LONG ty, const RClip *box)
{
    ULONG i;
    UWORD s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    i = (ULONG)ty * map_w + tx;
    if (!box || !comp_ready(tx, ty) || !(s = slot_of[i]) || (fog_dir && fog_dir[i] == DIRECTION_ALL)) {
        comp_dirty(tx, ty);
        return;
    }
    prep_drop(i);
    compose_box(slot_buf[s - 1], tx, ty, box);
    HIST(s, 'R', box->y0 - ty * TILE < 0 ? 0 : box->y0 - ty * TILE, box->y1 - ty * TILE > 32 ? 32 : box->y1 - ty * TILE, 0);
    ncomposed++;
    made_tick[s - 1] = tick;
    slot_dirty[s - 1] = 0;
}

BOOL comp_take_step(LONG tx, LONG ty, UWORD tag)
{
    return comp_take_step_box(tx, ty, tag, NULL);
}

BOOL comp_take_step_box(LONG tx, LONG ty, UWORD tag, const RClip *box)
{
    ULONG i;
    UWORD k, s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return FALSE;
    i = (ULONG)ty * map_w + tx;
    k = NPREP;
    if (!prep_none(i))
        for (k = 0; k < NPREP && !(prep_tile[k] == i + 1 && prep_tag[k] == tag && prep_tick[k] == tick); k++)
            ;
    if (k == NPREP || (fog_dir && fog_dir[i] == DIRECTION_ALL)) {
        if (box && k == NPREP && comp_ready(tx, ty) && slot_of[i] && !(fog_dir && fog_dir[i] == DIRECTION_ALL)) {
            /* not made ahead, but the tile is as it was but for box: those rows now, in place */
            s = slot_of[i];
            prep_drop(i);
            compose_box(slot_buf[s - 1], tx, ty, box);
            HIST(s, 'T', box->y0 - ty * TILE < 0 ? 0 : box->y0 - ty * TILE, box->y1 - ty * TILE > 32 ? 32 : box->y1 - ty * TILE, 0);
            ncomposed++;
            made_tick[s - 1] = tick;
            slot_dirty[s - 1] = 0;
            return FALSE;
        }
        comp_dirty(tx, ty);
        return FALSE;
    }
    s = slot_for(i);
    {
        ULONG *t = slot_buf[s - 1]; /* the prepared composite becomes the slot's */
        slot_buf[s - 1] = prep_buf[k];
        prep_buf[k] = t;
#ifdef RING_VERIFY
        HIST(s, 'S', prep_y0[k], prep_y1[k], prep_how[k]);
#endif
    }
    prep_drop(i); /* this one, and any other made before the change */
    made_tick[s - 1] = tick;
    slot_dirty[s - 1] = 0;
    return TRUE;
}

const ULONG *comp_get(LONG tx, LONG ty)
{
    ULONG i;
    UWORD s;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return blank;
    i = (ULONG)ty * map_w + tx;
    s = slot_of[i];
    if (fog_dir && fog_dir[i] == DIRECTION_ALL) {
        /* Fully fogged: the cloud is all there is, made once (fogdraw_full). The tile gives
         * its slot up, so it is composed afresh when the fog leaves it. */
        int flip;
        const ULONG *f = fogdraw_full(fog_tile_for(DIRECTION_ALL, (int)tx, (int)ty, &flip));
        if (f) {
            if (s) {
                HIST(s, 'X', 0, 0, 0);
                slot_tile[s - 1] = 0;
                slot_of[i] = 0;
            }
            return f;
        }
    }
    s = slot_for(i);
    if (slot_dirty[s - 1] || (animated[i] && made_tick[s - 1] != tick)) {
        UWORD k;
        k = NPREP;
        if (!prep_none(i))
            for (k = 0; k < NPREP && !(prep_tile[k] == i + 1 && prep_tick[k] == tick && prep_tag[k] == PREP_TICK); k++)
                ;
        if (k < NPREP) { /* composed ahead (comp_prepare): swapped in */
            ULONG *t = slot_buf[s - 1];
            slot_buf[s - 1] = prep_buf[k];
            prep_buf[k] = t;
            prep_clear(k);
            HIST(s, 'P', 0, 0, 0);
        } else if (slot_dirty[s - 1] == 2 && !(animated[i] && made_tick[s - 1] != tick)) {
            RClip box; /* the fog changed in these rows only */
            box.x0 = (WORD)(tx * TILE), box.x1 = (WORD)(tx * TILE + TILE);
            box.y0 = (WORD)(ty * TILE + slot_rows[s - 1][0]), box.y1 = (WORD)(ty * TILE + slot_rows[s - 1][1]);
            compose_box(slot_buf[s - 1], tx, ty, &box);
            ncomposed++;
            HIST(s, 'f', slot_rows[s - 1][0], slot_rows[s - 1][1], 0);
        } else {
            compose(slot_buf[s - 1], tx, ty);
            ncomposed++;
            HIST(s, 'F', 0, 32, slot_dirty[s - 1]);
        }
    }
    made_tick[s - 1] = tick;
    slot_dirty[s - 1] = 0;
    return slot_buf[s - 1];
}

static BOOL put_all; /* ring_put_all(TRUE): write without comparing (most of it changes) */

void ring_put_all(BOOL on)
{
    put_all = on;
}

/* One plane's column of n longwords (n > 0) from s into the ring at offset a, through the
 * mirror: only the longwords that differ are written to chip RAM (put_all: all of them, and
 * the mirror, without reading it). */
static AGA_ONLY void put_col_long(UBYTE *pl, UBYTE *mi, ULONG a, const ULONG *s, LONG n, ULONG *writes)
{
    ULONG w = 0;
    if (put_all) {
        while (n > 0) {
            LONG k = (LONG)((RING_N - a + RING_W - 1) / RING_W);
            ULONG *m = (ULONG *)(mi + a), *d = (ULONG *)(pl + a);
            if (k > n)
                k = n;
            n -= k;
            w += (ULONG)k;
            if (a < RING_W)
                *(ULONG *)(pl + a + RING_N) = *s; /* the guard mirrors the start */
            do {
                ULONG v = *s++;
                *m = v;
                *d = v;
                m += RING_W / 4;
                d += RING_W / 4;
            } while (--k);
            a = (ULONG)((UBYTE *)d - pl) - RING_N;
        }
        *writes += w;
        return;
    }
    while (n > 0) {
        LONG k = (LONG)((RING_N - a + RING_W - 1) / RING_W); /* rows before the end of the ring */
        ULONG *m = (ULONG *)(mi + a), *d = (ULONG *)(pl + a);
        if (k > n)
            k = n;
        n -= k;
        if (a < RING_W && *s != *m)
            *(ULONG *)(pl + a + RING_N) = *s; /* the guard mirrors the start */
        do {
            ULONG v = *s++;
            if (v != *m) {
                *m = v;
                *d = v;
                w++;
            }
            m += RING_W / 4;
            d += RING_W / 4;
        } while (--k);
        a = (ULONG)((UBYTE *)d - pl) - RING_N;
    }
    *writes += w;
}

/* The same for the high (shift 16) or low (shift 0) words of the column. */
static AGA_ONLY void put_col_word(UBYTE *pl, UBYTE *mi, ULONG a, const ULONG *s, LONG n, UWORD shift, ULONG *writes)
{
    ULONG w = 0;
    while (n > 0) {
        LONG k = (LONG)((RING_N - a + RING_W - 1) / RING_W);
        UWORD *m = (UWORD *)(mi + a), *d = (UWORD *)(pl + a);
        if (k > n)
            k = n;
        n -= k;
        if (a < RING_W && (UWORD)(*s >> shift) != *m)
            *(UWORD *)(pl + a + RING_N) = (UWORD)(*s >> shift);
        do {
            UWORD v = (UWORD)(*s++ >> shift);
            if (v != *m) {
                *m = v;
                *d = v;
                w++;
            }
            m += RING_W / 2;
            d += RING_W / 2;
        } while (--k);
        a = (ULONG)((UBYTE *)d - pl) - RING_N;
    }
    *writes += w;
}

void ring_put_comp_box(Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *win, const RClip *box)
{
    RClip c = *win;
    WORD bx0 = (WORD)(box->x0 & ~15), bx1 = (WORD)((box->x1 + 15) & ~15); /* whole 16-pixel words */
    if (bx0 > c.x0) c.x0 = bx0;
    if (box->y0 > c.y0) c.y0 = box->y0;
    if (bx1 < c.x1) c.x1 = bx1;
    if (box->y1 < c.y1) c.y1 = box->y1;
    if (c.x0 < c.x1 && c.y0 < c.y1)
        ring_put_comp(r, tx, ty, comp, &c);
}

#ifdef RING_VERIFY
/* The tile's composite against a full compose now: the longwords that differ. */
ULONG comp_check_full(LONG tx, LONG ty, const ULONG *c)
{
    static ULONG t[COMP_LONGS];
    ULONG k, bad = 0;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h || (fog_dir && fog_dir[(ULONG)ty * map_w + tx] == DIRECTION_ALL))
        return 0;
    compose(t, tx, ty);
    for (k = 0; k < COMP_LONGS; k++)
        bad += t[k] != c[k];
    if (bad) {
        UWORD s = slot_of[(ULONG)ty * map_w + tx];
        ULONG rows = 0, planes = 0;
        int j;
        for (k = 0; k < COMP_LONGS; k++)
            if (t[k] != c[k])
                rows |= 1UL << (k & 31), planes |= 1UL << (k >> 5);
        Printf("comp check (%ld,%ld) tick %ld slot %ld: rows %08lx planes %02lx; fog %lx anim %ld near movers %ld; history (old first):\n", tx, ty, tick,
               (LONG)s, rows, planes, fog_dir ? (ULONG)fog_dir[(ULONG)ty * map_w + tx] : 0UL, (LONG)animated[(ULONG)ty * map_w + tx], (LONG)near_n);
        if (s)
            for (j = hist_n[s - 1] > NHIST ? hist_n[s - 1] - NHIST : 0; j < hist_n[s - 1]; j++) {
                HistRec *h = &hist[s - 1][j % NHIST];
                Printf("   %lc rows %ld-%ld fl %lc tick %ld\n", (LONG)h->op, (LONG)h->y0, (LONG)h->y1, (LONG)(h->fl ? h->fl : '.'), h->tick);
            }
    }
    return bad;
}
#endif

#ifdef RING_VERIFY
ULONG ring_check_comp(const Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *c)
{
    LONG x = tx * TILE, y = ty * TILE, yy, bad = 0;
    int p, w;
    if (!r->mirror)
        return 0;
    for (p = 0; p < 8; p++)
        for (yy = y; yy < y + TILE; yy++)
            for (w = 0; w < 2; w++) {
                LONG px = x + w * 16;
                if (yy < c->y0 || yy >= c->y1 || px < c->x0 || px + 16 > c->x1)
                    continue;
                if (*(const UWORD *)(r->mirror + p * RING_N + ring_addr(px, yy)) != (UWORD)(comp[p * TILE + yy - y] >> (w ? 0 : 16))) {
                    if (bad < 4)
                        Printf("  plane %ld row %ld word %ld: ring %04lx composite %04lx; animated %ld\n", (LONG)p, yy - y, (LONG)w,
                               (ULONG)*(const UWORD *)(r->mirror + p * RING_N + ring_addr(px, yy)), (ULONG)(UWORD)(comp[p * TILE + yy - y] >> (w ? 0 : 16)),
                               (LONG)animated[ty * map_w + tx]);
                    bad++;
                }
            }
    return (ULONG)bad;
}
#endif

#ifdef H2_RTG
void ring_put_comp(Ring *r, LONG tx, LONG ty, const ULONG *comp, const RClip *c)
{
    LONG x = tx * TILE, y = ty * TILE, xa = x, xb = x + TILE, ya = y, yb = y + TILE, yy;
    const UBYTE *s = (const UBYTE *)comp;
    if (xa < c->x0) xa = c->x0;
    if (xb > c->x1) xb = c->x1;
    if (ya < c->y0) ya = c->y0;
    if (yb > c->y1) yb = c->y1;
    if (xa >= xb || ya >= yb)
        return;
    for (yy = ya; yy < yb; yy++) {
        ULONG a = ring_addr(xa, yy), n = (ULONG)(xb - xa);
        const UBYTE *sr = s + (yy - y) * TILE + (xa - x);
        if (a + n <= RING_N) {
            if (n == TILE) { /* (whole rows: longwords, the ring row is longword aligned here) */
                ULONG *d = (ULONG *)(r->mem + a);
                const ULONG *q = (const ULONG *)sr;
                d[0] = q[0], d[1] = q[1], d[2] = q[2], d[3] = q[3], d[4] = q[4], d[5] = q[5], d[6] = q[6], d[7] = q[7];
            } else
                CopyMem((APTR)sr, r->mem + a, n);
        } else {
            CopyMem((APTR)sr, r->mem + a, RING_N - a);
            CopyMem((APTR)(sr + (RING_N - a)), r->mem, n - (RING_N - a));
        }
    }
    r->chip_writes += (ULONG)(yb - ya);
    ring_dirty(r, xa, ya, xb, yb);
}
#else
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
    if (r->mirror) {
        for (p = 0; p < 8; p++) {
            const ULONG *s = comp + p * TILE + (ya - y);
            if (w1 - w0 == 2)
                put_col_long(r->plane[p], r->mirror + p * RING_N, a0, s, yb - ya, &r->chip_writes);
            else
                put_col_word(r->plane[p], r->mirror + p * RING_N, a0, s, yb - ya, (UWORD)(w0 ? 0 : 16), &r->chip_writes);
        }
        return;
    }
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
        r->chip_writes += (ULONG)(yb - ya);
    }
}

#endif

/* ---------------------------------------------------------------- plain tiles (comp_plain) */

#ifdef H2_RTG
/* compose_part for the rows in rows only (each run of rows clipped on its own) */
static void compose_part_rows(ULONG *c, UWORD id, WORD ox, WORD oy, ULONG rows)
{
    WORD y0 = clip_y0, y1 = clip_y1, y = 0;
    while (y < TILE) {
        WORD e;
        if (!(rows >> y & 1)) {
            y++;
            continue;
        }
        for (e = y; e < TILE && (rows >> e & 1); e++)
            ;
        clip_y0 = y, clip_y1 = e;
        compose_part(c, id, ox, oy);
        y = e;
    }
    clip_y0 = y0, clip_y1 = y1;
}
#else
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

#endif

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
#ifdef H2_RTG
            for (p = 0; p < TILE / 4; p++)
                c[y * (TILE / 4) + p] = g[y * (TILE / 4) + p];
#else
            for (p = 0; p < 8; p++)
                c[p * TILE + y] = g[p * TILE + y];
#endif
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
