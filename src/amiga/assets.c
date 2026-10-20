#include "assets.h"

#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include <string.h>

#include "blit.h"

struct Device *TimerBase;

UBYTE pal[768];
UWORD ntiles;
UBYTE *tiles_fast;
static UBYTE **tile_chip; /* cached chip copy per tile */
static ULONG *tile_gen;
UWORD nsprites;
SpriteRec *sprites;
static UBYTE *sprite_fast;
UWORD map_w, map_h;
UWORD *anim_of;
AnimRec *anims;
static UBYTE *anims_file;
SceneTile *scene;
UWORD *parts;
Pool sprite_pool, tile_pool;
static UBYTE *tiles_file, *sprites_file, *scene_file;

static struct MsgPort *timer_port;
static struct TimeRequest *timer_req;
static ULONG eclock_hz;
static BPTR trace_fh;

/* ---------------------------------------------------------------- loading */

UBYTE *load_file(const char *dir, const char *name, ULONG *len, ULONG memflags)
{
    char path[256];
    BPTR fh;
    LONG size;
    UBYTE *buf;

    strncpy(path, dir, sizeof path - 32);
    path[sizeof path - 32] = 0;
    AddPart(path, name, sizeof path);
    fh = Open(path, MODE_OLDFILE);
    if (!fh) {
        Printf("cannot open %s\n", (ULONG)path);
        return NULL;
    }
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    buf = AllocVec(size + 4, memflags);
    if (buf && Read(fh, buf, size) != size) {
        FreeVec(buf);
        buf = NULL;
    }
    Close(fh);
    if (!buf)
        Printf("cannot load %s (%ld bytes)\n", (ULONG)path, size);
    *len = (ULONG)size;
    return buf;
}

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static BOOL fail(const char *why)
{
    Printf("%s\n", (ULONG)why);
    return FALSE;
}

BOOL load_assets(const char *dir)
{
    ULONG len, i, blob_len;
    UBYTE *p, *t, *s, *sc;

    if (!(p = load_file(dir, "pal.bin", &len, MEMF_ANY)) || len != 768)
        return fail("pal.bin missing or not 768 bytes");
    CopyMem(p, pal, 768);
    FreeVec(p);

    if (!(t = tiles_file = load_file(dir, "tiles.bin", &len, MEMF_ANY)) || memcmp(t, "H2TL", 4))
        return fail("tiles.bin missing or bad");
    ntiles = be16(t + 4);
    tiles_fast = t + 8;
    tile_chip = AllocVec(ntiles * sizeof(UBYTE *), MEMF_CLEAR);
    tile_gen = AllocVec(ntiles * sizeof(ULONG), MEMF_CLEAR);

    if (!(s = sprites_file = load_file(dir, "sprites.bin", &len, MEMF_ANY)) || memcmp(s, "H2SP", 4))
        return fail("sprites.bin missing or bad");
    nsprites = be16(s + 4);
    sprites = AllocVec(nsprites * sizeof(SpriteRec), MEMF_CLEAR);
    if (!tile_chip || !tile_gen || !sprites)
        return fail("out of memory for asset tables");
    p = s + 8;
    blob_len = be32(p + nsprites * 20UL);
    sprite_fast = p + nsprites * 20UL + 4;
    for (i = 0; i < nsprites; i++, p += 20) {
        SpriteRec *r = &sprites[i];
        ULONG plane_row = ((be16(p + 4) + 15) >> 4) * 2, h = be16(p + 6);
        r->ox = (WORD)be16(p);
        r->oy = (WORD)be16(p + 2);
        r->w = be16(p + 4);
        r->h = h;
        r->img = be32(p + 8);
        r->mask = be32(p + 12);
        r->shadow = be32(p + 16);
        /* Image, mask and shadow are stored back to back in that order. */
        /* A sprite can be empty (fully transparent, or only lightening, which is dropped). */
        r->start = r->img != NO_DATA ? r->img : r->shadow != NO_DATA ? r->shadow : 0;
        r->len = (r->img != NO_DATA ? 2 * plane_row * NPLANES * h : 0) + (r->shadow != NO_DATA ? plane_row * h : 0);
        if (r->start + r->len > blob_len) {
            Printf("sprite %ld lies outside the data (%ld+%ld > %ld)\n", i, r->start, r->len, blob_len);
            return FALSE;
        }
    }

    if (!(sc = scene_file = load_file(dir, "scene.bin", &len, MEMF_ANY)) || memcmp(sc, "H2SC", 4))
        return fail("scene.bin missing or bad");
    map_w = be16(sc + 4);
    map_h = be16(sc + 6);
    scene = AllocVec((ULONG)map_w * map_h * sizeof(SceneTile), MEMF_ANY);
    if (!scene)
        return fail("out of memory for the scene");
    p = sc + 8;
    for (i = 0; i < (ULONG)map_w * map_h; i++, p += 8) {
        scene[i].variant = be16(p);
        scene[i].nparts = be16(p + 2);
        scene[i].first = be32(p + 4);
    }
    parts = (UWORD *)(p + 4); /* big-endian u16s, native on the 68k */

    /* Animated sprites (optional: maps converted before animations existed have none). */
    anim_of = AllocVec(nsprites * sizeof(UWORD), MEMF_CLEAR);
    if (!anim_of)
        return fail("out of memory for the animation table");
    if ((anims_file = load_file(dir, "anims.bin", &len, MEMF_ANY)) && !memcmp(anims_file, "H2AN", 4)) {
        UWORD n = be16(anims_file + 4);
        const UWORD *q = (const UWORD *)(anims_file + 6);
        anims = AllocVec(n * sizeof(AnimRec) + 4, MEMF_CLEAR);
        if (!anims)
            return fail("out of memory for the animation table");
        for (i = 0; i < n; i++) {
            UWORD base = q[0];
            anims[i].n = q[1];
            anims[i].ids = q + 2;
            if (base < nsprites)
                anim_of[base] = (UWORD)(i + 1);
            q += 2 + anims[i].n;
        }
    }
    return TRUE;
}

UBYTE *sprite_fast_data(void)
{
    return sprite_fast;
}

void assets_free(void)
{
    FreeVec(tiles_file);
    FreeVec(sprites_file);
    FreeVec(scene_file);
    FreeVec(anims_file);
    FreeVec(anims);
    FreeVec(anim_of);
    anims_file = NULL;
    anims = NULL;
    anim_of = NULL;
    FreeVec(tile_chip);
    FreeVec(tile_gen);
    FreeVec(sprites);
    FreeVec(scene);
    if (sprite_pool.mem)
        FreeVec(sprite_pool.mem);
    if (tile_pool.mem)
        FreeVec(tile_pool.mem);
    tiles_file = sprites_file = scene_file = NULL;
    tile_chip = NULL;
    tile_gen = NULL;
    sprites = NULL;
    scene = NULL;
    sprite_pool.mem = tile_pool.mem = NULL;
}

/* ---------------------------------------------------------------- chip caches */

static BOOL pool_init(Pool *pl, ULONG size)
{
    memset(pl, 0, sizeof(*pl));
    pl->mem = AllocVec(size, MEMF_CHIP);
    pl->size = size;
    pl->gen = 1;
    return pl->mem != NULL;
}

static UBYTE *pool_alloc(Pool *pl, ULONG len)
{
    UBYTE *m;
    len = (len + 4 + 7) & ~7UL; /* the blitter may read one word past the end */
    if (pl->used + len > pl->size) {
        blit_wait(); /* nothing may still be reading the old contents */
        pl->gen++;
        pl->used = 0;
        pl->flushes++;
    }
    m = pl->mem + pl->used;
    pl->used += len;
    return m;
}

SpriteRec *sprite_chip(UWORD id)
{
    SpriteRec *r = &sprites[id];
    if (r->gen != sprite_pool.gen) {
        r->chip = pool_alloc(&sprite_pool, r->len);
        CopyMem(sprite_fast + r->start, r->chip, r->len);
        r->gen = sprite_pool.gen;
        sprite_pool.misses++;
        sprite_pool.bytes += r->len;
    }
    return r;
}

const UWORD *tile_in_chip(UWORD id)
{
    if (tile_gen[id] != tile_pool.gen) {
        tile_chip[id] = pool_alloc(&tile_pool, 1024);
        CopyMemQuick(tiles_fast + id * 1024UL, tile_chip[id], 1024);
        tile_gen[id] = tile_pool.gen;
        tile_pool.misses++;
        tile_pool.bytes += 1024;
    }
    return (const UWORD *)tile_chip[id];
}

BOOL pools_init(ULONG sprite_bytes, ULONG tile_bytes)
{
    return pool_init(&sprite_pool, sprite_bytes) && pool_init(&tile_pool, tile_bytes);
}

/* ---------------------------------------------------------------- timing */

BOOL timer_open(void)
{
    struct EClockVal ev;
    timer_port = CreateMsgPort();
    timer_req = timer_port ? (struct TimeRequest *)CreateIORequest(timer_port, sizeof(struct TimeRequest)) : NULL;
    if (!timer_req || OpenDevice(TIMERNAME, UNIT_ECLOCK, (struct IORequest *)timer_req, 0))
        return FALSE;
    TimerBase = timer_req->tr_node.io_Device;
    eclock_hz = ReadEClock(&ev);
    return TRUE;
}

void timer_close(void)
{
    if (TimerBase)
        CloseDevice((struct IORequest *)timer_req);
    if (timer_req)
        DeleteIORequest((struct IORequest *)timer_req);
    if (timer_port)
        DeleteMsgPort(timer_port);
    TimerBase = NULL;
    timer_req = NULL;
    timer_port = NULL;
}

ULONG now(void)
{
    struct EClockVal ev;
    ReadEClock(&ev);
    return ev.ev_lo;
}

ULONG us_since(ULONG t0)
{
    return (ULONG)((unsigned long long)(now() - t0) * 1000000ULL / eclock_hz);
}

/* ---------------------------------------------------------------- trace */

void trace_open(const char *path)
{
    trace_fh = Open(path, MODE_NEWFILE);
}

void trace(const char *what)
{
    if (trace_fh) {
        FPuts(trace_fh, what);
        FPutC(trace_fh, '\n');
        Flush(trace_fh);
    }
}

void trace_close(void)
{
    if (trace_fh)
        Close(trace_fh);
    trace_fh = 0;
}
