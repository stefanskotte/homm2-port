/* Proof of concept: renders an adventure map converted by h2conv on a planar 8-plane AGA
 * screen with the blitter, and measures what it costs on the target machine.
 *
 * usage: poc DIR/A,X/N,Y/N,FRAMES/N,WAIT/N,SHOT/K,TRACE/K
 *   DIR     directory with pal.bin, tiles.bin, sprites.bin, scene.bin (from h2conv)
 *   X, Y    top-left map tile of the view (default 0,0)
 *   FRAMES  frames per benchmark configuration (default 16, 0 skips the benchmark)
 *   WAIT    seconds to keep the final frame up (default: until a click or Esc)
 *   SHOT    file to create once the final frame is on screen (for the test rig)
 *   TRACE   file to log progress to, unbuffered (for the test rig)
 * Cursor keys scroll the view while it waits. */
#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/gfx.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include <string.h>

#include "blit.h"

#define TILE 32
#define VIEW_TILES 14
#define VIEW_X 16
#define VIEW_Y 16
#define SCREEN_W 640
#define SCREEN_H 480

enum { L_OBJECT = 0, L_BACKGROUND = 1, L_SHADOW = 2, L_TERRAIN = 3, L_TOP = 4 };
#define NO_DATA 0xFFFFFFFFUL

struct Device *TimerBase;

typedef struct {
    WORD ox, oy;
    UWORD w, h;
    ULONG img, mask, shadow; /* offsets into the fast blob, NO_DATA if absent */
    ULONG start, len;        /* contiguous span holding all three */
    UBYTE *chip;             /* cached copy, valid while gen matches the pool's */
    ULONG gen;
} SpriteRec;

typedef struct {
    UWORD variant, nparts;
    ULONG first;
} SceneTile;

typedef struct {
    UBYTE *mem;
    ULONG size, used, gen;
    ULONG misses, bytes, flushes;
} Pool;

static UBYTE pal[768];
static UWORD ntiles;
static UBYTE *tiles_fast;      /* ntiles * 1024 */
static UBYTE **tile_chip;      /* cached chip copy per tile */
static ULONG *tile_gen;
static UWORD nsprites;
static SpriteRec *sprites;
static UBYTE *sprite_fast;
static UWORD map_w, map_h;
static SceneTile *scene;
static UWORD *parts;
static Pool sprite_pool, tile_pool;

static struct Screen *scr;
static struct Window *win;
static Target target;
static Clip view_clip = { VIEW_X, VIEW_Y, VIEW_X + VIEW_TILES * TILE, VIEW_Y + VIEW_TILES * TILE };

static struct MsgPort *timer_port;
static struct TimeRequest *timer_req;
static ULONG eclock_hz;

/* Unbuffered progress log for the test rig (TRACE=file): survives a hang or crash. */
static BPTR trace_fh;

static void trace(const char *what)
{
    if (trace_fh) {
        FPuts(trace_fh, what);
        FPutC(trace_fh, '\n');
        Flush(trace_fh);
    }
}

/* ---------------------------------------------------------------- loading */

static UBYTE *load(const char *dir, const char *name, ULONG *len, ULONG memflags)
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
        Printf("poc: cannot open %s\n", (ULONG)path);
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
        Printf("poc: cannot load %s (%ld bytes)\n", (ULONG)path, size);
    *len = (ULONG)size;
    return buf;
}

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static BOOL fail(const char *why)
{
    Printf("poc: %s\n", (ULONG)why);
    return FALSE;
}

static BOOL load_assets(const char *dir)
{
    ULONG len, i, blob_len;
    UBYTE *p, *t, *s, *sc;

    if (!(p = load(dir, "pal.bin", &len, MEMF_ANY)) || len != 768)
        return fail("pal.bin missing or not 768 bytes");
    CopyMem(p, pal, 768);
    FreeVec(p);

    if (!(t = load(dir, "tiles.bin", &len, MEMF_ANY)) || memcmp(t, "H2TL", 4))
        return fail("tiles.bin missing or bad");
    ntiles = be16(t + 4);
    tiles_fast = t + 8;
    tile_chip = AllocVec(ntiles * sizeof(UBYTE *), MEMF_CLEAR);
    tile_gen = AllocVec(ntiles * sizeof(ULONG), MEMF_CLEAR);

    if (!(s = load(dir, "sprites.bin", &len, MEMF_ANY)) || memcmp(s, "H2SP", 4))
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
            Printf("poc: sprite %ld lies outside the data (%ld+%ld > %ld)\n", i, r->start, r->len, blob_len);
            return FALSE;
        }
    }

    if (!(sc = load(dir, "scene.bin", &len, MEMF_ANY)) || memcmp(sc, "H2SC", 4))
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
    return TRUE;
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

static SpriteRec *sprite_chip(UWORD id)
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

static const UWORD *tile_in_chip(UWORD id)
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

/* ---------------------------------------------------------------- timing */

static ULONG now(void)
{
    struct EClockVal ev;
    ReadEClock(&ev);
    return ev.ev_lo;
}

static ULONG us_since(ULONG t0)
{
    return (ULONG)((unsigned long long)(now() - t0) * 1000000ULL / eclock_hz);
}

/* ---------------------------------------------------------------- rendering */

enum { P_TERRAIN, P_BACKGROUND, P_SHADOW, P_OBJECT, P_TOP, P_COUNT };
static const char *const pass_names[P_COUNT] = { "terrain", "bg+roads", "shadows", "objects", "top" };

typedef struct {
    ULONG us[P_COUNT];
    ULONG total, blits;
} FrameStats;

static BOOL part_in_pass(UWORD layer, int pass)
{
    switch (pass) {
    case P_BACKGROUND: return layer == L_TERRAIN || layer == L_BACKGROUND;
    case P_SHADOW: return layer == L_SHADOW;
    case P_OBJECT: return layer == L_OBJECT;
    default: return layer == L_TOP;
    }
}

static void draw_part(UWORD id, WORD x, WORD y, FrameStats *st)
{
    SpriteRec *r = sprite_chip(id);
    UBYTE *base = r->chip - r->start;
    if (r->img != NO_DATA) {
        blit_sprite(&target, x + r->ox, y + r->oy, r->w, r->h, (UWORD *)(base + r->img), (UWORD *)(base + r->mask),
                    &view_clip);
        st->blits++;
    }
    if (r->shadow != NO_DATA) {
        blit_shadow(&target, x + r->ox, y + r->oy, r->w, r->h, (UWORD *)(base + r->shadow), &view_clip);
        st->blits++;
    }
}

static void render_view(WORD mx, WORD my, BOOL cpu_tiles, FrameStats *st)
{
    WORD tx, ty;
    int pass;
    ULONG t0 = now(), tp = t0;

    memset(st, 0, sizeof(*st));
    for (ty = 0; ty < VIEW_TILES; ty++)
        for (tx = 0; tx < VIEW_TILES; tx++) {
            const SceneTile *s = &scene[(my + ty) * map_w + mx + tx];
            WORD x = VIEW_X + tx * TILE, y = VIEW_Y + ty * TILE;
            if (cpu_tiles)
                cpu_tile(&target, x, y, (const UWORD *)(tiles_fast + s->variant * 1024UL));
            else
                blit_tile(&target, x, y, tile_in_chip(s->variant));
        }
    blit_wait();
    st->us[P_TERRAIN] = us_since(tp);

    for (pass = P_BACKGROUND; pass < P_COUNT; pass++) {
        tp = now();
        /* One row above the view too: object parts reach up to 18 pixels into the tile below. */
        for (ty = -1; ty < VIEW_TILES; ty++) {
            if (my + ty < 0 || my + ty >= map_h)
                continue;
            for (tx = 0; tx < VIEW_TILES; tx++) {
                const SceneTile *s = &scene[(my + ty) * map_w + mx + tx];
                const UWORD *pp = parts + s->first;
                UWORD n;
                for (n = 0; n < s->nparts; n++)
                    if (part_in_pass(pp[n] >> 13, pass))
                        draw_part(pp[n] & 0x1FFF, VIEW_X + tx * TILE, VIEW_Y + ty * TILE, st);
            }
        }
        blit_wait();
        st->us[pass] = us_since(tp);
    }
    st->total = us_since(t0);
}

/* ---------------------------------------------------------------- display */

static BOOL open_display(void)
{
    static ULONG rgb[2 + 256 * 3];
    struct BitMap *bm;
    int i;

    scr = OpenScreenTags(NULL, SA_DisplayID, PAL_MONITOR_ID | HIRESLACE_KEY, SA_Width, SCREEN_W, SA_Height, SCREEN_H,
                         SA_Depth, NPLANES, SA_Interleaved, TRUE, SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type,
                         CUSTOMSCREEN, SA_Exclusive, TRUE, SA_Draggable, FALSE, TAG_END);
    if (!scr) {
        PutStr("poc: cannot open a 640x480x8 PAL interlaced screen (AGA needed)\n");
        return FALSE;
    }
    bm = scr->RastPort.BitMap;
    target.base = bm->Planes[0];
    target.plane_bytes = (UWORD)(bm->Planes[1] - bm->Planes[0]);
    target.line_bytes = bm->BytesPerRow;
    if (target.plane_bytes * NPLANES != target.line_bytes) {
        Printf("poc: screen bitmap is not interleaved (%ld/%ld)\n", (LONG)target.plane_bytes, (LONG)target.line_bytes);
        return FALSE;
    }

    rgb[0] = 256UL << 16;
    for (i = 0; i < 768; i++)
        rgb[1 + i] = pal[i] * 0x01010101UL;
    rgb[1 + 768] = 0;
    LoadRGB32(&scr->ViewPort, rgb);

    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Backdrop, TRUE, WA_Borderless, TRUE, WA_Activate, TRUE,
                         WA_RMBTrap, TRUE, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE, WA_IDCMP,
                         IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY, TAG_END);
    return win != NULL;
}

static void close_display(void)
{
    if (win)
        CloseWindow(win);
    if (scr)
        CloseScreen(scr);
}

/* ---------------------------------------------------------------- benchmark */

static void bench(const char *name, BOOL cpu_tiles, BOOL hog, WORD x0, WORD y0, int frames)
{
    FrameStats st, sum;
    ULONG worst = 0, best = ~0UL, smiss0 = sprite_pool.misses, sbytes0 = sprite_pool.bytes;
    ULONG tmiss0 = tile_pool.misses, flush0 = sprite_pool.flushes;
    WORD maxx = map_w - VIEW_TILES, maxy = map_h - VIEW_TILES;
    int f, p;

    memset(&sum, 0, sizeof(sum));
    blit_begin(hog);
    for (f = 0; f < frames; f++) {
        /* Pan right one tile per frame, wrapping to the next row band. */
        WORD x = (WORD)((x0 + f) % (maxx + 1)), y = (WORD)((y0 + ((x0 + f) / (maxx + 1)) * 2) % (maxy + 1));
        render_view(x, y, cpu_tiles, &st);
        for (p = 0; p < P_COUNT; p++)
            sum.us[p] += st.us[p];
        sum.total += st.total;
        sum.blits += st.blits;
        if (st.total > worst)
            worst = st.total;
        if (st.total < best)
            best = st.total;
    }
    blit_end();

    Printf("%-22s frame avg %5ld ms  (best %ld, worst %ld)  blits/frame %ld\n", (ULONG)name, sum.total / frames / 1000,
           best / 1000, worst / 1000, sum.blits / frames);
    Printf("  ");
    for (p = 0; p < P_COUNT; p++)
        Printf("%s %ld.%ld  ", (ULONG)pass_names[p], sum.us[p] / frames / 1000, (sum.us[p] / frames / 100) % 10);
    Printf("\n  sprite cache: %ld misses/frame, %ld KB/frame copied, %ld flushes; tile misses/frame %ld\n",
           (sprite_pool.misses - smiss0) / frames, (sprite_pool.bytes - sbytes0) / frames / 1024,
           sprite_pool.flushes - flush0, (tile_pool.misses - tmiss0) / frames);
}

static void bench_scroll(int frames)
{
    ULONG t0, total = 0;
    int f;
    blit_begin(FALSE);
    for (f = 0; f < frames; f++) {
        t0 = now();
        blit_copy(&target, VIEW_X + TILE, VIEW_Y, VIEW_X, VIEW_Y, (VIEW_TILES - 1) * TILE, VIEW_TILES * TILE);
        blit_wait();
        total += us_since(t0);
    }
    blit_end();
    Printf("%-22s %ld.%ld ms per one-tile scroll copy (416x448x8)\n", (ULONG) "blitter scroll", total / frames / 1000,
           (total / frames / 100) % 10);
}

/* ---------------------------------------------------------------- main */

static void touch(const char *path)
{
    BPTR fh = Open(path, MODE_NEWFILE);
    if (fh) {
        FPuts(fh, "3\n");
        Close(fh);
    }
}

int main(void)
{
    static const char tmpl[] = "DIR/A,X/N,Y/N,FRAMES/N,WAIT/N,SHOT/K,TRACE/K";
    LONG args[7] = { 0 };
    struct RDArgs *rda;
    WORD vx = 0, vy = 0;
    int frames = 16, rc = RETURN_FAIL;
    LONG wait_s = -1;
    FrameStats st;

    rda = ReadArgs(tmpl, args, NULL);
    if (!rda) {
        PrintFault(IoErr(), "poc");
        return RETURN_FAIL;
    }
    if (args[1])
        vx = (WORD) * (LONG *)args[1];
    if (args[2])
        vy = (WORD) * (LONG *)args[2];
    if (args[3])
        frames = (int)*(LONG *)args[3];
    if (args[4])
        wait_s = *(LONG *)args[4];
    if (args[6])
        trace_fh = Open((CONST_STRPTR)args[6], MODE_NEWFILE);
    trace("args ok");

    timer_port = CreateMsgPort();
    timer_req = timer_port ? (struct TimeRequest *)CreateIORequest(timer_port, sizeof(struct TimeRequest)) : NULL;
    if (!timer_req || OpenDevice(TIMERNAME, UNIT_ECLOCK, (struct IORequest *)timer_req, 0))
        goto out;
    TimerBase = timer_req->tr_node.io_Device;
    {
        struct EClockVal ev;
        eclock_hz = ReadEClock(&ev);
    }

    trace("timer ok");
    if (!load_assets((const char *)args[0])) {
        PutStr("poc: asset load failed\n");
        goto out;
    }
    if (vx > map_w - VIEW_TILES)
        vx = map_w - VIEW_TILES;
    if (vy > map_h - VIEW_TILES)
        vy = map_h - VIEW_TILES;
    trace("assets ok");
    if (!pool_init(&sprite_pool, 640 * 1024) || !pool_init(&tile_pool, 256 * 1024)) {
        PutStr("poc: not enough chip memory for the caches\n");
        goto out;
    }
    Printf("map %ldx%ld, %ld tile variants, %ld sprites; chip free %ld KB, fast free %ld KB\n", (LONG)map_w,
           (LONG)map_h, (LONG)ntiles, (LONG)nsprites, AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_FAST) / 1024);
    if (!open_display())
        goto out;
    trace("display ok");

    blit_begin(FALSE);
    blit_clear(&target, 0, 0, SCREEN_W, SCREEN_H);
    blit_end();

    if (frames > 0) {
        trace("bench 1");
        bench("blitter tiles", FALSE, FALSE, vx, vy, frames);
        trace("bench 2");
        bench("blitter tiles + hog", FALSE, TRUE, vx, vy, frames);
        trace("bench 3");
        bench("cpu tiles (fast ram)", TRUE, FALSE, vx, vy, frames);
        bench("cpu tiles + hog", TRUE, TRUE, vx, vy, frames);
        trace("scroll");
        bench_scroll(frames);
    }

    blit_begin(FALSE);
    render_view(vx, vy, FALSE, &st);
    blit_end();
    trace("final frame drawn");
    Printf("final frame at %ld,%ld: %ld ms\n", (LONG)vx, (LONG)vy, st.total / 1000);
    if (args[5])
        touch((const char *)args[5]);

    /* Show the result; cursor keys scroll, click or Esc quits. */
    {
        ULONG secs = 0;
        BOOL done = FALSE;
        while (!done && (wait_s < 0 || secs < (ULONG)wait_s * 10)) {
            struct IntuiMessage *m;
            Delay(5);
            secs++;
            while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
                ULONG cls = m->Class;
                UWORD code = m->Code;
                ReplyMsg((struct Message *)m);
                if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN)
                    done = TRUE;
                else if (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX)) {
                    WORD ox = vx, oy = vy;
                    if (code == 0x45)
                        done = TRUE;
                    else if (code == 0x4C && vy > 0)
                        vy--;
                    else if (code == 0x4D && vy < map_h - VIEW_TILES)
                        vy++;
                    else if (code == 0x4F && vx > 0)
                        vx--;
                    else if (code == 0x4E && vx < map_w - VIEW_TILES)
                        vx++;
                    if (ox != vx || oy != vy) {
                        blit_begin(FALSE);
                        render_view(vx, vy, FALSE, &st);
                        blit_end();
                    }
                }
            }
        }
    }
    trace("exit");
    rc = RETURN_OK;

out:
    close_display();
    if (sprite_pool.mem)
        FreeVec(sprite_pool.mem);
    if (tile_pool.mem)
        FreeVec(tile_pool.mem);
    if (TimerBase)
        CloseDevice((struct IORequest *)timer_req);
    if (timer_req)
        DeleteIORequest((struct IORequest *)timer_req);
    if (timer_port)
        DeleteMsgPort(timer_port);
    if (trace_fh)
        Close(trace_fh);
    FreeArgs(rda);
    return rc;
}
