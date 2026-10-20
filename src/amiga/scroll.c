/* Scrolling proof of concept: the adventure map in a hardware-scrolled band above a panel.
 *
 * The map lives in a ring buffer (ring.h) that only gets the strips scrolling brings into
 * view; the copper scrolls it, wraps it and switches to the panel bitmap below it.
 *
 * The display is scrolled by the hardware alone: per frame only the copper's bitplane
 * pointers and BPLCON1 fine scroll change; nothing on screen is copied or redrawn.
 *
 * usage: scroll DIR/A,X/N,Y/N,MODE/K,BENCH/S,WAIT/N,TRACE/K,BLITSTRIPS/S,SPRITES/S,STILL/S,ANIMTEST/S,MAP/K/A,LABEL/K,HEROTEST/S,FIGHTTEST/S,CASTLETEST/S
 *   DIR    the installed data (h2conv output): pal.bin ground.bin *.obj panel.bin mini.bin ...
 *   MAP    the original .MP2 map to show
 *   X, Y   starting map tile (top left of the view)
 *   MODE   PANEL (default), MINI or FULL
 *   BENCH  run the scripted pan, report timings and ask the rig for screenshots
 *   WAIT   with BENCH: seconds to stay up afterwards (default 0); otherwise run until Esc
 *   BLITSTRIPS  draw new strips with blitter cookie-cuts instead of copying CPU composites
 *   SPRITES  the original layout instead: the right-hand panel as sprites over a full-width
 *          map (sprpanel.h; needs data converted with h2conv -s)
 *   STILL  no map animation or colour cycling (the picture then matches h2conv's reference)
 *   ANIMTEST  stand still and ask for two screenshots a few animation ticks apart
 *   LABEL  prefix for the screenshot names (several runs in one rig session)
 *   HEROTEST  select the first hero, plan a route, walk it, with screenshots on the way
 *   FIGHTTEST  the same, walking to the nearest monster
 *   CASTLETEST  open the human player's first castle, build and recruit by script, with
 *          screenshots of the town, the build menu, the info and recruit dialogs
 * Keys: cursors scroll, Space switches between the full panel and the mini panel (with
 * SPRITES: between the sprite panel and none), F toggles the panel off and on, Esc quits.
 * Mouse: the arrow button at the panel's top right does what Space does; pushing the
 * pointer against a screen edge scrolls. */
#include <dos/dos.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/ground.h"
#include "../game/objinfo.h"
#include "../game/path.h"
#include "../game/route.h"
#include "../game/world.h"
#include "assets.h"
#include "audio.h"
#include "blit.h"
#include "display.h"
#include "../game/action.h"
#include "../game/ai.h"
#include "../game/fight.h"
#include "../game/fog.h"
#include "battlescreen.h"
#include "castlescreen.h"
#include "dialog.h"
#include "fogdraw.h"
#include "heroview.h"
#include "panelinfo.h"
#include "panellist.h"
#include "text.h"
#include "mapcomp.h"
#include "pointer.h"
#include "ring.h"
#include "sprpanel.h"

/* libnix swaps to a stack this big at startup, whatever the shell gave us. */
unsigned long __stack = 65536;

enum { M_PANEL, M_MINI, M_FULL, M_SPRITE };
static const UWORD band_px[4] = { 320, 452, 480, 480 }; /* screen lines of map per mode */

#define SCREEN_W 640
#define COP_WORDS 1024
#define EARLY_DDFSTRT 0x0028 /* one 64-pixel block before the left edge, for fine scrolling */
#define EARLY_DDFSTOP 0x00C8
#define MAX_EVENTS 8
#define ANIM_FRAMES 12 /* map animation tick: 240 ms at 50 Hz (the original: 250 ms) */

typedef struct {
    UBYTE *plane[8];
    UWORD h;
    ULONG size;
} Panel;

static Ring ring;
static Panel panel, mini;
static UWORD *lists[2][2]; /* [buffer][field] */
static UWORD *null_sprite;
static UBYTE *null_sprite_mem;
static int back;
static UWORD color0_hi, color0_lo;

/* Colour cycling (water, lava): palette entries 1..17 hold the original's four cycling
 * ranges in order (see quant.h); each tick rotates them as the original does. */
static const UBYTE cycle_sets[4][3] = { { 1, 4, 0 }, { 5, 4, 0 }, { 9, 5, 1 }, { 14, 4, 0 } }; /* slot, length, forward */
static UBYTE cycle_rgb[18][3];
static UWORD cycle_hi[18], cycle_lo[18];
static ULONG anim_tick, frame_no;

static void cycle_colours(ULONG step)
{
    int s, id;
    for (s = 0; s < 4; s++) {
        UWORD start = cycle_sets[s][0], len = cycle_sets[s][1], last = (UWORD)(len - 1);
        for (id = 0; id < len; id++) {
            UWORD src = cycle_sets[s][2] ? (UWORD)((id + step) % len) : (UWORD)(last - ((step + last - id) % len));
            const UBYTE *c = cycle_rgb[start + src];
            cycle_hi[start + id] = (UWORD)(((c[0] & 0xF0) << 4) | (c[1] & 0xF0) | (c[2] >> 4));
            cycle_lo[start + id] = (UWORD)(((c[0] & 0x0F) << 8) | ((c[1] & 0x0F) << 4) | (c[2] & 0x0F));
        }
    }
}

/* The window of the map held in the ring: [c0, c0 + RING_PX) x [r0, r0 + RING_ROWS). */
static LONG c0, r0;

typedef struct {
    ULONG strips, blits, us, worst_us, frames, late;
    ULONG ticks, anim_tiles, anim_us, anim_worst_us;
} Stats;
static Stats stats;

/* ---------------------------------------------------------------- map drawing */

enum { P_BACKGROUND, P_SHADOW, P_OBJECT, P_TOP, P_COUNT };

static BOOL part_in_pass(UWORD layer, int pass)
{
    switch (pass) {
    case P_BACKGROUND: return layer == L_TERRAIN || layer == L_BACKGROUND;
    case P_SHADOW: return layer == L_SHADOW;
    case P_OBJECT: return layer == L_OBJECT;
    default: return layer == L_TOP;
    }
}

static LONG floor_div(LONG a, LONG b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/* Draw the map rectangle c (map pixels) into the ring, in the game's layer order. */
static void draw_region(const RClip *c)
{
    LONG tx0 = floor_div(c->x0, TILE), tx1 = floor_div(c->x1 - 1, TILE);
    LONG ty0 = floor_div(c->y0, TILE), ty1 = floor_div(c->y1 - 1, TILE), tx, ty;
    int pass;

    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++) {
            if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h) {
                RClip o = { (WORD)(tx * TILE), (WORD)(ty * TILE), (WORD)(tx * TILE + TILE), (WORD)(ty * TILE + TILE) };
                if (o.x0 < c->x0) o.x0 = c->x0;
                if (o.x1 > c->x1) o.x1 = c->x1;
                if (o.y0 < c->y0) o.y0 = c->y0;
                if (o.y1 > c->y1) o.y1 = c->y1;
                ring_clear(&ring, &o);
                continue;
            }
            ring_tile(&ring, (WORD)(tx * TILE), (WORD)(ty * TILE), tile_in_chip(scene[ty * map_w + tx].variant), c);
        }

    /* Parts reach up to 18 pixels into the tile below, so start one row higher. */
    for (pass = P_BACKGROUND; pass < P_COUNT; pass++)
        for (ty = ty0 - 1; ty <= ty1; ty++) {
            if (ty < 0 || ty >= map_h)
                continue;
            for (tx = tx0; tx <= tx1; tx++) {
                const SceneTile *s;
                const UWORD *pp;
                UWORD n;
                if (tx < 0 || tx >= map_w)
                    continue;
                s = &scene[ty * map_w + tx];
                pp = parts + s->first;
                for (n = 0; n < s->nparts; n++)
                    if (part_in_pass(pp[n] >> 13, pass)) {
                        SpriteRec *r = sprite_chip(pp[n] & 0x1FFF);
                        UBYTE *base = r->chip;
                        WORD x = (WORD)(tx * TILE + r->ox), y = (WORD)(ty * TILE + r->oy);
                        if (r->img != NO_DATA)
                            ring_sprite(&ring, x, y, r->w, r->h, (UWORD *)(base + r->img), (UWORD *)(base + r->mask), c);
                        if (r->shadow != NO_DATA)
                            ring_shadow(&ring, x, y, r->w, r->h, (UWORD *)(base + r->shadow), c);
                    }
            }
        }
}

static BOOL blit_strips, have_pointer, still;

/* Copy the composites of every tile the rectangle touches. */
static void put_region(const RClip *c)
{
    LONG tx0 = floor_div(c->x0, TILE), tx1 = floor_div(c->x1 - 1, TILE);
    LONG ty0 = floor_div(c->y0, TILE), ty1 = floor_div(c->y1 - 1, TILE), tx, ty;
    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++)
            ring_put_comp(&ring, tx, ty, comp_get(tx, ty), c);
}

static void strip(LONG x0, LONG y0, LONG x1, LONG y1)
{
    RClip c = { (WORD)x0, (WORD)y0, (WORD)x1, (WORD)y1 };
    if (blit_strips)
        draw_region(&c);
    else
        put_region(&c);
    stats.strips++;
}

/* Where the ring window should be for a view at (vx, vy): some slack on every side so the
 * strips are drawn before they scroll into sight. */
static LONG want_c0(LONG vx) { return floor_div(vx, 16) * 16 - 32; }
static LONG want_r0(LONG vy) { return floor_div(vy, 16) * 16 - 16; }

/* Bring the ring window to the view, one 16-pixel strip at a time. */
static void follow(LONG vx, LONG vy)
{
    LONG wc = want_c0(vx), wr = want_r0(vy);
    while (c0 < wc) {
        strip(c0 + RING_PX, r0, c0 + RING_PX + 16, r0 + RING_ROWS);
        c0 += 16;
    }
    while (c0 > wc) {
        c0 -= 16;
        strip(c0, r0, c0 + 16, r0 + RING_ROWS);
    }
    while (r0 < wr) {
        strip(c0, r0 + RING_ROWS, c0 + RING_PX, r0 + RING_ROWS + 16);
        r0 += 16;
    }
    while (r0 > wr) {
        r0 -= 16;
        strip(c0, r0, c0 + RING_PX, r0 + 16);
    }
}

static void fill(LONG vx, LONG vy)
{
    c0 = want_c0(vx);
    r0 = want_r0(vy);
    strip(c0, r0, c0 + RING_PX, r0 + RING_ROWS);
}

/* ---------------------------------------------------------------- copper */

static UWORD scroll_bits(UWORD d)
{
    UWORD sh = (UWORD)(d * 2); /* hires pixels -> 35 ns units */
    UWORD v = (UWORD)(((sh >> 2) & 15) | ((sh & 3) << 8) | (((sh >> 6) & 3) << 10));
    return (UWORD)(v | ((v & 15) << 4) | ((sh & 3) << 12) | (((sh >> 6) & 3) << 14));
}

/* Mid-screen copper work, emitted in beam order. */
typedef struct {
    UWORD line, hpos, kind, arg;
} Event;
enum { E_WRAP, E_PANEL, E_BAND };

static void build(UWORD *list, int field, LONG vx, LONG vy, int mode)
{
    BOOL sprites = mode == M_SPRITE;
    /* First fetched pixel, 64-pixel aligned. With fine scrolling the fetch starts one block
     * left of the screen and the delay d brings pixel vx to the left edge; the sprite panel
     * needs the standard fetch, so there vx itself is 64-pixel aligned and d is 0. */
    LONG q = sprites ? vx : floor_div(vx - 1, 64) * 64;
    UWORD d = (UWORD)(sprites ? 0 : q + 64 - vx);
    ULONG a0 = ring_addr(q, vy + field), iw;
    UWORD lines = band_px[mode] / 2, n;
    const Panel *pn = mode == M_PANEL ? &panel : mode == M_MINI ? &mini : NULL;
    Event ev[MAX_EVENTS];
    int nev = 0, i, j, p;
    Cop c;

    cop_init(&c, list, COP_WORDS);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    cop_move(&c, R_BPLCON1, scroll_bits(d));
    cop_move(&c, R_BPLCON2, 0x0224);
    /* Colour 0 (border and the blank line) is reloaded every frame: something in the OS
     * resets it while the display is taken over. */
    cop_move(&c, R_BPLCON3, 0x0C80);
    cop_move(&c, R_COLOR, color0_hi);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_hi[p]);
    cop_move(&c, R_BPLCON3, 0x0E80);
    cop_move(&c, R_COLOR, color0_lo);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_lo[p]);
    cop_move(&c, R_BPLCON3, 0x0C80);
    cop_move(&c, R_BPLCON4, 0x00FF); /* sprite colours from 240: pointer 249..251, sprite panel 241..255 */
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, sprites ? DISP_DDFSTRT : EARLY_DDFSTRT);
    cop_move(&c, R_DDFSTOP, sprites ? DISP_DDFSTOP : EARLY_DDFSTOP);
    cop_move(&c, R_BPL1MOD, RING_W); /* interlace: skip the other field's row */
    cop_move(&c, R_BPL2MOD, RING_W);
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, ring.plane[p] + a0);
    for (n = 0; n < 8; n++)
        cop_ptr(&c, R_SPRPT + 4 * n,
                sprites ? (n < SPR_PANEL_SPRITES ? sprpanel_sprite(n, field) : null_sprite)
                        : (n == UI_POINTER_SPRITE && have_pointer ? pointer_sprite(field) : null_sprite));
    if (sprites)
        sprpanel_band_colours(&c, 0);

    /* The line that crosses the end of the ring reads on into the guard; after it the
     * pointers go back by RING_N. Only the low words change (see ring.h). The write must
     * fall between the line's last fetch and the next line's first. */
    iw = (RING_N - a0 + 2 * RING_W - 1) / (2 * RING_W);
    if (iw < lines) {
        Event e = { (UWORD)(sprites ? iw : iw - 1), (UWORD)(sprites ? 0x06 : 0xDA), E_WRAP, 0 };
        ev[nev++] = e;
    }
    if (pn) {
        Event e = { lines, 0x00, E_PANEL, 0 };
        ev[nev++] = e;
    }
    if (sprites)
        for (i = 1; i < sprpanel_bands() && nev < MAX_EVENTS; i++) {
            /* Just before the band's first line in this field; the copper is done well
             * before the beam reaches the panel at the right. */
            Event e = { (UWORD)((sprpanel_band_line(i) - field + 1) / 2), 0x00, E_BAND, (UWORD)i };
            ev[nev++] = e;
        }
    for (i = 1; i < nev; i++)
        for (j = i; j > 0 && (ev[j - 1].line > ev[j].line ||
                              (ev[j - 1].line == ev[j].line && ev[j - 1].hpos > ev[j].hpos));
             j--) {
            Event t = ev[j];
            ev[j] = ev[j - 1];
            ev[j - 1] = t;
        }

    for (i = 0; i < nev; i++) {
        cop_wait(&c, DISP_FIRST_LINE + ev[i].line, ev[i].hpos);
        switch (ev[i].kind) {
        case E_WRAP:
            for (p = 0; p < 8; p++)
                cop_move(&c, R_BPLPT + 4 * p + 2, (UWORD)(ULONG)(ring.plane[p] + a0 + iw * 2 * RING_W - RING_N));
            break;
        case E_PANEL:
            /* One blank line between map and panel gives the copper time to switch. */
            cop_move(&c, R_BPLCON0, DISP_BPLCON0_OFF);
            cop_move(&c, R_BPLCON1, 0);
            for (p = 0; p < 8; p++)
                cop_ptr(&c, R_BPLPT + 4 * p, pn->plane[p] + (2 + field) * RING_W);
            cop_wait(&c, DISP_FIRST_LINE + lines + 1, 0x00);
            cop_move(&c, R_BPLCON0, DISP_BPLCON0);
            break;
        case E_BAND:
            sprpanel_band_colours(&c, ev[i].arg);
            break;
        }
    }
    cop_end(&c);
}

static void show(LONG vx, LONG vy, int mode)
{
    back ^= 1;
    build(lists[back][0], 0, vx, vy, mode);
    build(lists[back][1], 1, vx, vy, mode);
    display_show(lists[back][0], lists[back][1]);
}

/* ---------------------------------------------------------------- loading */

static BOOL load_panel(const char *dir, const char *name, Panel *pn)
{
    ULONG len, plane_bytes;
    UBYTE *f = load_data(dir, name, &len, MEMF_ANY), *chip;
    int p;
    if (!f)
        return FALSE;
    if (memcmp(f, "H2PN", 4) || ((f[4] << 8) | f[5]) != RING_PX) {
        Printf("%s: not a %ld-pixel panel\n", (ULONG)name, (LONG)RING_PX);
        FreeVec(f);
        return FALSE;
    }
    pn->h = (UWORD)((f[6] << 8) | f[7]);
    plane_bytes = (ULONG)RING_W * pn->h;
    /* AllocMem, not AllocVec: the 64-bit bitplane fetch needs 8-byte aligned pointers. */
    chip = AllocMem(plane_bytes * 8, MEMF_CHIP);
    if (!chip) {
        FreeVec(f);
        return FALSE;
    }
    CopyMem(f + 8, chip, plane_bytes * 8);
    pn->size = plane_bytes * 8;
    for (p = 0; p < 8; p++)
        pn->plane[p] = chip + p * plane_bytes;
    FreeVec(f);
    return TRUE;
}

/* The whole map in the panel's radar box: each tile's ground colour. */
static Fog fog;
static World world;
static LONG view_x, view_y; /* where the view is: dialogs sit on it */
static int view_mode;
static BOOL auto_dialogs;   /* test rig: dialogs answer themselves (Yes / OK) */

enum { RX = 64 + 16, RY = 16, RW = 144, RH = 144 };

/* The radar pixels of map tiles tx0..tx1 x ty0..ty1. */
static void draw_radar_area(Panel *pn, LONG tx0, LONG ty0, LONG tx1, LONG ty1)
{
    int u, v, p, u0, u1, v0, v1;
    if (tx0 < 0) tx0 = 0;
    if (ty0 < 0) ty0 = 0;
    if (tx1 >= map_w) tx1 = map_w - 1;
    if (ty1 >= map_h) ty1 = map_h - 1;
    u0 = (int)(tx0 * RW / map_w);
    u1 = (int)(((tx1 + 1) * RW + map_w - 1) / map_w);
    v0 = (int)(ty0 * RH / map_h);
    v1 = (int)(((ty1 + 1) * RH + map_h - 1) / map_h);
    if (u1 > RW) u1 = RW;
    if (v1 > RH) v1 = RH;
    for (v = v0; v < v1; v++)
        for (u = u0; u < u1; u++) {
            const SceneTile *t = &scene[(v * map_h / RH) * map_w + u * map_w / RW];
            LONG ti = (LONG)(v * map_h / RH) * map_w + u * map_w / RW;
            UBYTE c = fog.bits && fog_radar_hidden(&fog, (int)ti, world.human) ? 0 : ground_colour[t->variant & TILE_INDEX], bit = (UBYTE)(0x80 >> ((RX + u) & 7));
            ULONG o = (ULONG)(RY + v) * RING_W + ((RX + u) >> 3);
            for (p = 0; p < 8; p++)
                pn->plane[p][o] = (UBYTE)((c >> p) & 1 ? pn->plane[p][o] | bit : pn->plane[p][o] & ~bit);
        }
}

static void draw_radar(Panel *pn)
{
    draw_radar_area(pn, 0, 0, map_w - 1, map_h - 1);
}

/* ---------------------------------------------------------------- test rig */

static BOOL exists(const char *path)
{
    BPTR l = Lock(path, ACCESS_READ);
    if (l)
        UnLock(l);
    return l != 0;
}

/* Ask emu/run.sh for a screenshot labelled label and wait until it is taken. */
static void shot(const char *label)
{
    char path[64];
    BPTR fh;
    int t;
    strcpy(path, "HOMM2:out/shot.");
    strcat(path, label);
    if ((fh = Open(path, MODE_NEWFILE))) {
        FPuts(fh, "0.5");
        Close(fh);
    }
    strcpy(path, "HOMM2:out/taken.");
    strcat(path, label);
    for (t = 0; t < 400 && !exists(path); t++)
        display_wait_frame();
}

/* ---------------------------------------------------------------- heroes */

static void clamp(LONG *vx, LONG *vy, int mode);
static void frame(LONG vx, LONG vy, int mode);

#define HERO_FRAMES 2 /* display frames per hero animation frame: a tile in 16 frames */

static Pathfinder pf;
#define HERO_MOVERS MAX_HEROES /* movers 0..: one per hero slot (AI turns hire heroes), then the monsters */
static Mover *movers;  /* the heroes, then the monsters */
static UWORD nmovers;
static ULONG *mon_tile; /* per monster mover: its tile */
static UBYTE *mon_id;   /* per monster mover: MONS32 / MINIMON sprite group (monster id - 1) */
static UWORD *marks;  /* per tile: route mark sprite id + 1 */
static int sel = -1;  /* the selected hero */
static int sel_castle = -1;
static ULONG hero_clock;

/* Put tiles tx0..tx1 x ty0..ty1 again from their composites (those in the ring window). */
static void redraw_tiles(LONG tx0, LONG ty0, LONG tx1, LONG ty1)
{
    RClip win = { (WORD)c0, (WORD)r0, (WORD)(c0 + RING_PX), (WORD)(r0 + RING_ROWS) };
    LONG tx, ty;
    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++) {
            if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
                continue;
            if ((tx + 1) * TILE <= win.x0 || tx * TILE >= win.x1 || (ty + 1) * TILE <= win.y0 || ty * TILE >= win.y1)
                continue;
            comp_dirty(tx, ty);
            ring_put_comp(&ring, tx, ty, comp_get(tx, ty), &win);
        }
}

/* fheroes2 monsterAnimationSequence (monster_anim.cpp): the idle frames of map monsters. */
static const UBYTE monster_seq[15] = { 0, 0, 1, 2, 1, 0, 0, 0, 3, 4, 5, 4, 3, 0, 0 };

/* A monster standing on the map (fheroes2 getMonsterSpritesPerTile): the base MINIMON frame
 * placed at (16, 30) in its tile and an idle frame over it. */
static void monster_mover(UWORD k, ULONG anim, Mover *m)
{
    ULONG t = mon_tile[k];
    UWORD base = (UWORD)(mon_id[k] * 9);
    LONG id;
    memset(m, 0, sizeof *m);
    m->kind = MK_STATIC;
    m->tx = m->nx = (WORD)(t % map_w);
    m->ty = m->ny = (WORD)(t / map_w);
    m->shadow = MV_NONE;
    if (mon_id[k] == 0xFF) {
        m->body = m->flag = MV_NONE; /* gone */
        return;
    }
    id = sprite_id(ICN_MINIMON, base);
    m->body = id < 0 ? MV_NONE : (UWORD)id;
    id = sprite_id(ICN_MINIMON, base + 1 + monster_seq[(anim + (ULONG)m->tx * m->ty) % 15]);
    m->flag = id < 0 ? MV_NONE : (UWORD)id;
    if (m->body != MV_NONE)
        m->bx = (WORD)(sprites[m->body].ox + 16), m->by = (WORD)(sprites[m->body].oy + 30);
    if (m->flag != MV_NONE)
        m->fx = (WORD)(sprites[m->flag].ox + 16), m->fy = (WORD)(sprites[m->flag].oy + 30);
}

/* Tiles uncovered by the fog wait here and are put a few per frame (a step can uncover a
 * few dozen; all at once would not fit into the frame). */
#define FOG_QUEUE 512
#define FOG_PER_FRAME 6
static ULONG fog_queue[FOG_QUEUE];
static UWORD fog_q_head, fog_q_len;

static void queue_tile(LONG tx, LONG ty)
{
    if (fog_q_len < FOG_QUEUE) {
        fog_queue[(fog_q_head + fog_q_len) % FOG_QUEUE] = (ULONG)ty * map_w + tx;
        fog_q_len++;
    } else
        redraw_tiles(tx, ty, tx, ty);
}

static void drain_fog_queue(void)
{
    int n;
    for (n = 0; n < FOG_PER_FRAME && fog_q_len; n++) {
        ULONG t = fog_queue[fog_q_head];
        fog_q_head = (UWORD)((fog_q_head + 1) % FOG_QUEUE);
        fog_q_len--;
        redraw_tiles((LONG)(t % map_w), (LONG)(t / map_w), (LONG)(t % map_w), (LONG)(t / map_w));
    }
}

/* The human player sees around (x, y) now: clear the fog and redraw what it uncovered. */
static void reveal(LONG x, LONG y, unsigned radius, UBYTE colour)
{
    if (colour != world.human || !fog.bits)
        return;
    static UWORD before[24 * 24];
    LONG r = (LONG)radius + 1, n = 2 * r + 1, tx, ty;
    if (n > 24)
        n = 24, r = 11;
    for (ty = 0; ty < n; ty++)
        for (tx = 0; tx < n; tx++) {
            LONG mx = x - r + tx, my = y - r + ty;
            before[ty * n + tx] = mx >= 0 && my >= 0 && mx < map_w && my < map_h ? fog.dir[my * map_w + mx] : 0;
        }
    if (fog_clear_radius(&fog, (int)x, (int)y, (int)radius, colour) > 0) {
        /* Only the tiles whose fog changed. */
        for (ty = 0; ty < n; ty++)
            for (tx = 0; tx < n; tx++) {
                LONG mx = x - r + tx, my = y - r + ty;
                if (mx >= 0 && my >= 0 && mx < map_w && my < map_h && fog.dir[my * map_w + mx] != before[ty * n + tx])
                    queue_tile(mx, my);
            }
        draw_radar_area(&panel, x - (LONG)radius, y - (LONG)radius, x + (LONG)radius, y + (LONG)radius);
    }
}

/* Hero slot i's mover: none for a slot no hero uses yet. */
static void put_hero_mover(UWORD i, ULONG anim)
{
    Mover *m = &movers[i];
    if (i < world.nheroes) {
        hero_mover(&world, &world.heroes[i], anim, m);
        return;
    }
    memset(m, 0, sizeof *m);
    m->body = m->flag = m->shadow = MV_NONE;
}

/* Mover i changed: recompose where it was and where it is now. */
static void update_mover(UWORD i)
{
    LONG a0, b0, a1, b1, c, d, e, f;
    WORD otx = movers[i].tx, oty = movers[i].ty;
    comp_mover_tiles(&movers[i], &a0, &b0, &a1, &b1);
    if (i < HERO_MOVERS)
        put_hero_mover(i, anim_tick);
    else
        monster_mover((UWORD)(i - HERO_MOVERS), anim_tick, &movers[i]);
    if (movers[i].tx != otx || movers[i].ty != oty)
        comp_mover_moved(i, otx, oty);
    comp_mover_tiles(&movers[i], &c, &d, &e, &f);
    redraw_tiles(a0 < c ? a0 : c, b0 < d ? b0 : d, a1 > e ? a1 : e, b1 > f ? b1 : f);
}

static void update_hero(int i)
{
    update_mover((UWORD)i);
}

/* Is mover i's tile within the ring window (give or take its size)? */
static BOOL mover_near_view(UWORD i)
{
    LONG x = movers[i].tx * TILE, y = movers[i].ty * TILE;
    return x + 3 * TILE > c0 && x - 2 * TILE < c0 + RING_PX && y + 3 * TILE > r0 && y - 3 * TILE < r0 + RING_ROWS;
}

static LONG tile_step_x(UBYTE d) { return (d & (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT)) ? -1 : 0; }
static LONG tile_step_y(UBYTE d) { return (d & (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_TOP | D_TOP_RIGHT)) ? -1 : 0; }

/* Show the remaining route of hero i (or none) as marks. */
static ULONG mark_tiles[MAX_PATH]; /* the tiles that have a mark */
static UWORD mark_ids[MAX_PATH], nmarked;

/* Redraw around tile t: its mark reaches into the neighbours. */
static void redraw_mark(ULONG t)
{
    LONG x = (LONG)(t % map_w), y = (LONG)(t / map_w);
    redraw_tiles(x - 1, y - 1, x + 1, y + 1);
}

static void set_marks(int i)
{
    const Hero *h = i >= 0 ? &world.heroes[i] : NULL;
    ULONG old_tiles[MAX_PATH];
    UWORD old_ids[MAX_PATH], nold = nmarked, k;
    memcpy(old_tiles, mark_tiles, nold * sizeof *old_tiles);
    memcpy(old_ids, mark_ids, nold * sizeof *old_ids);
    for (k = 0; k < nold; k++)
        marks[old_tiles[k]] = 0;
    nmarked = 0;
    if (h && h->path.dest >= 0) {
        LONG x = h->x, y = h->y;
        ULONG mp = h->move_points;
        int s, green = 0;
        /* fheroes2 Route::Path::GetAllowedSteps: the steps this turn's points pay for. */
        for (s = h->path.done; s < h->path.len && mp > 0; s++) {
            if (mp >= h->path.steps[s].penalty)
                mp -= h->path.steps[s].penalty, green++;
            else
                mp = 0;
        }
        for (s = h->path.done; s < h->path.len; s++) {
            UBYTE d = h->path.steps[s].dir;
            LONG id, ti;
            unsigned idx = 0;
            x += tile_step_x(d);
            y += tile_step_y(d);
            ti = y * map_w + x;
            if (s + 1 < h->path.len) {
                unsigned cost = tile_has_road(&world.map, (int)ti) ? 75 : ground_tile_penalty(&world.map, (int)ti, 0);
                idx = route_mark_index(d, h->path.steps[s + 1].dir, cost);
            }
            /* Do not mark the step the hero is walking now. */
            if (s == h->path.done && h->moving && (h->sprite % 9))
                continue;
            if ((id = sprite_id(s - h->path.done < green ? BANK_ROUTE : BANK_ROUTERED, idx)) >= 0 && nmarked < MAX_PATH) {
                marks[ti] = (UWORD)(id + 1);
                mark_tiles[nmarked] = (ULONG)ti;
                mark_ids[nmarked++] = (UWORD)(id + 1);
            }
        }
    }
    /* Redraw only where a mark went, came or changed. */
    for (k = 0; k < nold; k++)
        if (marks[old_tiles[k]] != old_ids[k])
            redraw_mark(old_tiles[k]);
    for (k = 0; k < nmarked; k++) {
        UWORD j;
        BOOL same = FALSE;
        for (j = 0; j < nold && !same; j++)
            same = old_tiles[j] == mark_tiles[k] && old_ids[j] == mark_ids[k];
        if (!same)
            redraw_mark(mark_tiles[k]);
    }
}

/* Click on map tile (tx, ty): select a hero, plan a route, or start walking it. */
static void map_click(LONG tx, LONG ty)
{
    LONG ti = ty * map_w + tx;
    Hero *h;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    if (world.hero_at[ti]) {
        int i = world.hero_at[ti] - 1;
        if (i != sel && world.heroes[i].color == world.human) {
            sel = i;
            sel_castle = -1;
            set_marks(sel);
        }
        return;
    }
    if (sel < 0 || (h = &world.heroes[sel])->moving)
        return;
    if (h->path.dest == ti) {
        if (h->path.len > h->path.done)
            h->moving = 1; /* the second click on the destination: go */
        return;
    }
    path_update(&pf, &world, h);
    path_build(&pf, &world, (int32_t)ti, &h->path);
    set_marks(sel);
}

static UBYTE dir_frame0(UBYTE d)
{
    switch (d) {
    case D_TOP: return 0;
    case D_TOP_RIGHT: case D_TOP_LEFT: return 9;
    case D_RIGHT: case D_LEFT: return 18;
    case D_BOTTOM_RIGHT: case D_BOTTOM_LEFT: return 27;
    default: return 36;
    }
}

/* Directions clockwise from the top. */
static const UBYTE clock_dirs[8] = { D_TOP, D_TOP_RIGHT, D_RIGHT, D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT, D_TOP_LEFT };

static int clock_pos(UBYTE d)
{
    int i;
    for (i = 0; i < 8; i++)
        if (clock_dirs[i] == d)
            return i;
    return 0;
}

/* fheroes2 Direction::ShortDistanceClockWise: up to four steps clockwise, except that
 * from the bottom the top is reached the other way round. */
static BOOL clockwise(UBYTE from, UBYTE to)
{
    int n = (clock_pos(to) - clock_pos(from) + 8) % 8;
    return n >= 1 && n <= (from == D_BOTTOM ? 3 : 4);
}

/* One frame of turning towards target (fheroes2 Heroes::_angleStep, one step per frame):
 * the sprite index runs through the turning range 45..53, then the hero faces the next
 * direction round. */
static void turn_step(Hero *h, UBYTE target)
{
    BOOL cw = clockwise(h->dir, target);
    UBYTE d = h->dir, next;
    int sp = h->sprite;
    BOOL end = FALSE;
    if (sp < 45 && sp % 9 == 0) {
        switch (d) {
        case D_TOP: sp = 45; break;
        case D_TOP_RIGHT: sp = cw ? 47 : 46; break;
        case D_TOP_LEFT: sp = cw ? 46 : 47; break;
        case D_RIGHT: sp = cw ? 49 : 48; break;
        case D_LEFT: sp = cw ? 48 : 49; break;
        case D_BOTTOM_RIGHT: sp = cw ? 51 : 50; break;
        case D_BOTTOM_LEFT: sp = cw ? 50 : 51; break;
        default: sp = cw ? 52 : 53; break;
        }
        h->sprite = (UBYTE)sp;
        return;
    }
    switch (d) {
    case D_TOP_RIGHT: case D_RIGHT: case D_BOTTOM_RIGHT: sp += cw ? 1 : -1; break;
    case D_TOP: sp++; break;
    case D_TOP_LEFT: case D_LEFT: case D_BOTTOM_LEFT: sp += cw ? -1 : 1; break;
    default: sp--; break;
    }
    next = clock_dirs[(clock_pos(d) + (cw ? 1 : 7)) % 8];
    switch (next) {
    case D_TOP: end = sp == 44; break;
    case D_TOP_RIGHT: end = sp == (cw ? 47 : 46); break;
    case D_TOP_LEFT: end = sp == (cw ? 46 : 47); break;
    case D_RIGHT: end = sp == (cw ? 49 : 48); break;
    case D_LEFT: end = sp == (cw ? 48 : 49); break;
    case D_BOTTOM_RIGHT: end = sp == (cw ? 51 : 50); break;
    case D_BOTTOM_LEFT: end = sp == (cw ? 50 : 51); break;
    default: end = sp == 53; break;
    }
    if (end) {
        sp = dir_frame0(next);
        h->dir = next;
    }
    h->sprite = (UBYTE)sp;
}

/* ---------------------------------------------------------------- object visits */

static void reveal(LONG x, LONG y, unsigned radius, UBYTE colour);
static void update_mover(UWORD i);
static int run_dialog(const DlgSpec *spec);
static void message(const char *title, const char *body);

/* The icons of what a message gives, as fheroes2's dialogs show them. */
static void reward_icons(const ActMessage *m, DlgSpec *s)
{
    int k;
    for (k = 0; k < m->nrewards && s->nicons < DLG_MAX_ICONS; k++) {
        const ActReward *r = &m->rewards[k];
        DlgIcon *ic = &s->icons[s->nicons];
        LONG v = r->value;
        int n = 0;
        char *c = ic->caption;
        ic->caption[0] = 0;
        switch (r->kind) {
        case AR_RESOURCE: ic->bank = BANK_RESOURCE, ic->index = r->id; break;
        case AR_ARTIFACT: ic->bank = BANK_ARTIFACT, ic->index = r->id; v = 0; break;
        case AR_EXPERIENCE: ic->bank = BANK_EXPMRL, ic->index = 4; break;
        case AR_PRIMARY: ic->bank = BANK_PRIMSKIL, ic->index = (UWORD)(r->id - PS_ATTACK); break;
        case AR_SECONDARY: ic->bank = BANK_SECSKILL, ic->index = r->id; v = 0; break;
        case AR_LUCK: ic->bank = BANK_EXPMRL, ic->index = (UWORD)(r->value > 0 ? 0 : 1); v = 0; break;
        case AR_MORALE: ic->bank = BANK_EXPMRL, ic->index = (UWORD)(r->value > 0 ? 2 : 3); v = 0; break;
        default: continue; /* spells: no icons yet */
        }
        if (v) {
            /* The amount, signed like the original's captions. */
            ULONG a = (ULONG)(v < 0 ? -v : v), d = 1000000000UL;
            if (v < 0)
                c[n++] = '-';
            while (d > a && d > 1)
                d /= 10;
            for (; d; d /= 10)
                c[n++] = (char)('0' + a / d % 10);
            if (r->per_day) {
                memcpy(c + n, " / day", 6);
                n += 6;
            }
            c[n] = 0;
        }
        s->nicons++;
    }
}

static int act_dialog(const ActMessage *m, int buttons)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = m->title[0] ? m->title : NULL;
    s.body = m->text;
    s.buttons = buttons;
    reward_icons(m, &s);
    return run_dialog(&s);
}

/* Bring the map up to date after a visit: rebuilt tiles, monsters gone, routes. */
static void apply_changes(ActionResult *r)
{
    int k;
    UWORD m;
    for (k = 0; k < r->nchanged; k++) {
        LONG t = r->changed[k], x = t % map_w, y = t / map_w;
        scene_update_tile(&world.map, (ULONG)t);
        comp_tile_changed(x, y);
        for (m = HERO_MOVERS; m < nmovers; m++)
            if (mon_tile[m - HERO_MOVERS] == (ULONG)t && world.types[t] != OBJ_MONSTER && mon_id[m - HERO_MOVERS] != 0xFF) {
                mon_id[m - HERO_MOVERS] = 0xFF; /* defeated, joined or fled */
                update_mover(m);
            }
        redraw_tiles(x - 1, y - 1, x + 1, y + 1);
    }
    if (r->nchanged || r->object_gone)
        path_reset(&pf);
    r->nchanged = 0;
}

static const char *data_dir; /* the installed data (DIR) */

/* After a battle: the adventure map's display again. */
static void battle_restore(void *u)
{
    (void)u;
    show(view_x, view_y, view_mode);
    display_palette(pal);
}

/* The outcome of a battle fought without the screen (not enough chip RAM, a test). */
static void battle_message(int i, const BattleResult *br, int won)
{
    static char body[160];
    const Hero *h = &world.heroes[i];
    ULONG lost = 0, killed = 0;
    int k;
    for (k = 0; k < ARMY_SLOTS; k++)
        lost += br->killed[0][k], killed += br->killed[1][k];
    if (won)
        sprintf(body, "%s is victorious! Enemy creatures killed: %lu, your losses: %lu. Experience: %lu.",
                h->name, (unsigned long)killed, (unsigned long)lost, (unsigned long)br->exp[0]);
    else if (br->res[0] & (BR_RETREAT | BR_SURRENDER))
        sprintf(body, "%s has fled the battle.", h->name);
    else
        sprintf(body, "%s is defeated. Your losses: %lu.", h->name, (unsigned long)lost);
    message(won ? "Victory" : "Defeat", body);
}

static void update_panel(void);
static void update_lists(BOOL force);
static CastleScreenCtx castle_ctx;

/* fheroes2 MUS::FromGround, MUS::FromRace (R_* order). */
static int terrain_mus(LONG tile)
{
    switch (ground_of_terrain(world.map.tiles[tile].terrain)) {
    case G_DESERT: return MUS_DESERT;
    case G_SNOW: return MUS_SNOW;
    case G_SWAMP: return MUS_SWAMP;
    case G_WASTELAND: return MUS_WASTELAND;
    case G_BEACH: case G_WATER: return MUS_OCEAN;
    case G_LAVA: return MUS_LAVA;
    case G_DIRT: return MUS_DIRT;
    default: return MUS_GRASS;
    }
}

static const UBYTE castle_mus[6] = { MUS_KNIGHT_CASTLE, MUS_BARBARIAN_CASTLE, MUS_SORCERESS_CASTLE,
                                     MUS_WARLOCK_CASTLE, MUS_WIZARD_CASTLE, MUS_NECROMANCER_CASTLE };

/* The terrain theme under the focus (fheroes2 Interface::Basic::SetFocus). */
static void focus_music(void)
{
    if (sel >= 0 && !world.heroes[sel].gone)
        music_play(terrain_mus(world_index(&world, world.heroes[sel].x, world.heroes[sel].y)));
    else if (sel_castle >= 0)
        music_play(terrain_mus(world_index(&world, world.castles[sel_castle].x, world.castles[sel_castle].y)));
}

/* Hero steps: WSND1x by the ground it walks on (fheroes2 Heroes::Move: PlayWalkSound). */
static void walk_sound(const Hero *h)
{
    static const BYTE snd[9] = { 5, 5, 3, 2, 3, 4, 6, 1, 0 }; /* desert snow swamp wasteland beach lava dirt grass water */
    unsigned g = ground_of_terrain(world.map.tiles[world_index(&world, h->x, h->y)].terrain), k;
    for (k = 0; k < 9 && !(g & (1u << k)); k++)
        ;
    if (h->color == world.human)
        sfx_play(M82_WSND10 + (k < 9 ? snd[k] : 1), SFX_ANY, SFX_PRI_LOW);
}

/* The castle screen for castle c (Castle::OpenDialog), hero the visiting hero or -1. The
 * panel shows what changed afterwards. */
static void open_castle(int c, int hero)
{
    CastleScreenCtx *cc = &castle_ctx;
    BOOL ok;
    CsHookFn hook = cc->hook;
    void *hook_user = cc->hook_user;
    memset(cc, 0, sizeof *cc);
    cc->dir = data_dir;
    cc->palette = pal;
    cc->pointer = have_pointer;
    cc->world = &world;
    cc->castle = c;
    cc->hero = hero;
    cc->restore = battle_restore;
    cc->hook = hook;
    cc->hook_user = hook_user;
    if (world.castles[c].race < 6)
        music_play(castle_mus[world.castles[c].race]); /* Castle::OpenDialog */
    if (!castlescreen_chip_ok())
        music_stop(); /* the castle's own module did not leave room for the screen */
    ok = castlescreen_run(cc) >= 0;
    if (!ok) {
        focus_music();
        message(world.castles[c].name, "There is not enough memory for the castle screen.");
        return;
    }
    Printf("castle %s: open %ld ms, %ld frames (%ld late), drawing avg %ld.%ld ms worst %ld.%ld ms; chip %ld KB "
           "(free before %ld KB), fast %ld KB\n",
           (ULONG)world.castles[c].name, cc->open_us / 1000, cc->frames, cc->late,
           cc->frames ? cc->draw_us / cc->frames / 1000 : 0, cc->frames ? (cc->draw_us / cc->frames / 100) % 10 : 0,
           cc->worst_us / 1000, (cc->worst_us / 100) % 10, cc->chip_used / 1024, cc->chip_free_before / 1024,
           cc->fast_used / 1024);
    if (hero >= 0)
        update_hero(hero);
    focus_music();
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
}

/* Hero i visits tile (fheroes2 Heroes::Action), with all its dialogs. */
static void visit(int i, LONG tile)
{
    static ActionResult r; /* 3.4 KB: not on the stack */
    if (!action_visit(&world, i, (int)tile, &r))
        return;
    for (;;) {
        int k;
        for (k = 0; k < r.nmsg; k++)
            if (r.msg[k].style == AMS_DIALOG)
                act_dialog(&r.msg[k], DLG_OK);
        r.nmsg = 0;
        apply_changes(&r);
        if (r.event == AE_CLEAR_FOG)
            reveal(r.event_arg % map_w, r.event_arg / map_w, 20, world.heroes[i].color);
        if (r.event == AE_OPEN_CASTLE && world.heroes[i].color == world.human && !auto_dialogs)
            open_castle(r.event_arg, i);
        r.event = AE_NONE;
        if (r.q.kind != AQ_NONE) {
            int choice, yes = act_dialog(&r.q.msg, DLG_YES_NO) == DLG_BUTTON_YES;
            switch (r.q.kind) {
            case AQ_RECRUIT: {
                /* TODO: the recruit dialog; for now all that can be paid for. */
                LONG most = (LONG)r.q.max, q = funds_quotient(world.kingdoms[world.heroes[i].color].res, r.q.cost);
                choice = yes ? (int)(q < most ? q : most) : 0;
                break;
            }
            case AQ_SKILL: choice = PS_ATTACK; break; /* TODO: the Arena's choice of skill */
            default: choice = yes; break;
            }
            if (!action_answer(&world, &r, choice))
                break;
            continue;
        }
        if (r.battle.active) {
            static BattleResult br;
            static BattleScreenCtx bsc;
            int won;
            memset(&bsc, 0, sizeof bsc);
            bsc.dir = data_dir;
            bsc.palette = pal;
            bsc.pointer = have_pointer;
            bsc.grid = 1;
            bsc.restore = battle_restore;
            bsc.auto_combat = auto_dialogs; /* the test rig plays both sides */
            bsc.no_result_dialog = auto_dialogs;
            won = fight(&world, i, &r, &br, battlescreen_fight, &bsc);
            if (won < 0) {
                message("Battle", "Sieges are not in this version yet.");
                break;
            }
            if (!bsc.shown || bsc.no_result_dialog)
                battle_message(i, &br, won);
            focus_music(); /* the battle music is left running */
            if (world.heroes[i].gone) {
                if (sel == i)
                    sel = -1;
                update_hero(i);
            }
            if (!action_battle_done(&world, &r, won, &br.army[1]))
                break;
            if (world.heroes[i].gone)
                break;
            continue;
        }
        break;
    }
    apply_changes(&r);
    update_hero(i);
    set_marks(i);
}

static void stop_hero(Hero *h)
{
    h->moving = 0;
    h->sprite = dir_frame0(h->dir);
}

/* One animation frame of a walking hero (fheroes2 Heroes::Move / _moveStep, without the
 * turning animation and the actions at the destination yet). */
static void walk(int i)
{
    Hero *h = &world.heroes[i];
    const Step *st;
    UBYTE frame;
    if (!h->moving)
        return;
    if (h->path.done >= h->path.len) {
        stop_hero(h);
        update_hero(i);
        return;
    }
    st = &h->path.steps[h->path.done];
    if (h->dir != st->dir) {
        turn_step(h, st->dir);
        update_hero(i);
        return;
    }
    if (h->sprite >= 45 || dir_frame0(h->dir) != h->sprite / 9 * 9)
        h->sprite = dir_frame0(h->dir); /* fheroes2 _setValidDirectionSprite */
    frame = h->sprite % 9;
    if (frame == 0) {
        LONG nx = h->x + tile_step_x(st->dir), ny = h->y + tile_step_y(st->dir);
        if (h->move_points < st->penalty) {
            stop_hero(h); /* out of movement points for this turn */
            update_hero(i);
            return;
        }
        if (action_stay_in_front(&world, i, (int)(ny * map_w + nx))) {
            /* An object visited from the tile in front of it. */
            h->move_points -= st->penalty;
            h->path.done = h->path.len;
            h->path.dest = -1;
            stop_hero(h);
            set_marks(i);
            update_hero(i);
            visit(i, ny * map_w + nx);
            return;
        }
        walk_sound(h);
        h->sprite++;
    } else if (frame == 8) {
        LONG from = (LONG)h->y * map_w + h->x;
        LONG nx = h->x + tile_step_x(st->dir), ny = h->y + tile_step_y(st->dir), to = ny * map_w + nx;
        /* Arrive: the hero moves to the next tile. */
        world.types[from] = h->under;
        world.hero_at[from] = 0;
        h->under = world.types[to];
        world.types[to] = OBJ_HERO;
        world.hero_at[to] = (int16_t)(i + 1);
        h->x = (int16_t)nx;
        h->y = (int16_t)ny;
        h->move_points -= st->penalty;
        h->path.done++;
        h->sprite -= 8;
        path_reset(&pf);
        if (i == sel)
            music_play(terrain_mus(to));
        if (h->path.done >= h->path.len) {
            h->path.dest = -1;
            stop_hero(h);
            set_marks(i);
            update_hero(i);
            visit(i, to);
            return;
        } else if (h->path.steps[h->path.done].dir == h->dir && h->move_points >= h->path.steps[h->path.done].penalty) {
            LONG ax = nx + tile_step_x(h->dir), ay = ny + tile_step_y(h->dir);
            if (!action_stay_in_front(&world, i, (int)(ay * map_w + ax))) {
                h->sprite++; /* keep walking the same way: skip the standing frame */
                walk_sound(h);
            }
        }
        set_marks(i);
    } else {
        h->sprite++;
        if (frame == 1) {
            set_marks(i); /* the mark under the hero's feet goes */
            /* fheroes2 Scout as the step starts: the hero sees from where it is going. */
            reveal(h->x + tile_step_x(st->dir), h->y + tile_step_y(st->dir), fog_hero_scout_radius(&h->st), h->color);
        }
    }
    update_hero(i);
}

/* ---------------------------------------------------------------- dialogs */

static const char *dialog_shot; /* the test rig's screenshot label for the next dialog */

/* Show a dialog over the map until a button is clicked (or Return / Esc); returns it. */
static int run_dialog(const DlgSpec *spec)
{
    static Dialog d; /* 1.7 KB: not on the stack */
    struct Window *w = display_window();
    LONG mx, my;
    int result = DLG_NONE;
    if (!dialog_layout(&d, spec, (WORD)band_px[view_mode]))
        return DLG_NONE;
    mx = floor_div(view_x, 8) * 8 + d.x; /* byte aligned in the map */
    my = view_y + d.y;
    ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, FALSE);
    dialog_render(&d);
    ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, TRUE);
    if (dialog_shot) {
        show(view_x, view_y, view_mode);
        display_wait_frame();
        display_wait_frame();
        shot(dialog_shot);
        dialog_shot = NULL;
        result = DLG_BUTTON_OK;
    }
    if (auto_dialogs) {
        int f;
        for (f = 0; f < 25; f++) {
            show(view_x, view_y, view_mode);
            display_wait_frame();
        }
        result = DLG_BUTTON_OK;
    }
    while (result == DLG_NONE) {
        struct IntuiMessage *m;
        show(view_x, view_y, view_mode);
        display_wait_frame();
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            WORD px = (WORD)(m->MouseX + (view_x - floor_div(view_x, 8) * 8)), py = m->MouseY;
            ReplyMsg((struct Message *)m);
            if (have_pointer && (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS))
                pointer_move(m->MouseX, m->MouseY);
            if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN && dialog_hit(&d, px, py) != DLG_NONE) {
                dialog_press(&d, dialog_hit(&d, px, py));
                ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, TRUE);
            } else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTUP && d.pressed != DLG_NONE) {
                if (dialog_hit(&d, px, py) == d.pressed)
                    result = d.pressed;
                else {
                    dialog_press(&d, DLG_NONE);
                    ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, TRUE);
                }
            } else if (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX)) {
                if ((code & 0x7F) == 0x44 || (code & 0x7F) == 0x43)
                    result = DLG_BUTTON_OK; /* Return: OK / Yes */
                else if ((code & 0x7F) == 0x45 && spec->buttons == DLG_YES_NO)
                    result = DLG_BUTTON_NO;
            }
        }
    }
    /* The map comes back from the composites. */
    {
        RClip c = { (WORD)mx, (WORD)my, (WORD)(mx + d.cv.w), (WORD)(my + d.cv.h) };
        c.x0 &= ~15;
        c.x1 = (WORD)((c.x1 + 15) & ~15);
        put_region(&c);
    }
    dialog_free(&d);
    return result;
}

/* A plain message with OK. */
static void message(const char *title, const char *body)
{
    DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = DLG_OK;
    run_dialog(&s);
}

/* ---------------------------------------------------------------- the panel's lists and buttons */

static int hero_list[MAX_HEROES], nhero_list;  /* the human player's heroes */
static int castle_list[72], ncastle_list;
static LONG want_vx = -1, want_vy = -1;         /* the view should move here (a tile centred) */
static ULONG list_key;                          /* what the lists showed, to skip redraws */

static void center_on(LONG tx, LONG ty)
{
    want_vx = tx * TILE + TILE / 2 - SCREEN_W / 2;
    want_vy = ty * TILE + TILE / 2 - band_px[view_mode] / 2;
}

static void update_lists(BOOL force)
{
    ListHero lh[LIST_SLOTS];
    ListCastle lc[LIST_SLOTS];
    int k, sh = -1, sc = -1;
    ULONG key = 0;
    nhero_list = ncastle_list = 0;
    for (k = 0; k < world.nheroes; k++)
        if (world.heroes[k].color == world.human)
            hero_list[nhero_list++] = k;
    for (k = 0; k < world.ncastles; k++)
        if (world.castles[k].color == world.human)
            castle_list[ncastle_list++] = k;
    for (k = 0; k < LIST_SLOTS; k++) {
        lh[k].portrait = -1;
        lc[k].race = -1;
        if (k < nhero_list) {
            const Hero *h = &world.heroes[hero_list[k]];
            lh[k].portrait = (WORD)h->portrait;
            lh[k].move_points = (UWORD)h->move_points;
            lh[k].spell_points = h->st.spell_points;
            if (hero_list[k] == sel)
                sh = k;
            key = key * 31 + h->portrait * 7 + (h->move_points + 50) / 100 + h->st.spell_points * 1000;
        }
        if (k < ncastle_list) {
            const Castle *c = &world.castles[castle_list[k]];
            lc[k].race = c->race;
            lc[k].is_castle = (c->buildings & BUILD_CASTLE) != 0;
            if (castle_list[k] == sel_castle)
                sc = k;
            key = key * 31 + c->race * 2 + lc[k].is_castle;
        }
    }
    key = key * 31 + (ULONG)(sh + 2) * 17 + (ULONG)(sc + 2);
    if (!force && key == list_key)
        return;
    list_key = key;
    panellist_draw(lh, lc, sh, sc);
}

static void select_hero(int i)
{
    sel = i;
    sel_castle = -1;
    set_marks(sel);
    if (i >= 0)
        center_on(world.heroes[i].x, world.heroes[i].y);
    focus_music();
}

/* The next of the player's heroes that can still move (fheroes2 NEXT HERO). */
static void next_hero(void)
{
    int k, start = 0, n = nhero_list;
    for (k = 0; k < n; k++)
        if (hero_list[k] == sel)
            start = k + 1;
    for (k = 0; k < n; k++) {
        int i = hero_list[(start + k) % n];
        if (world.heroes[i].move_points > 0 || k == n - 1) {
            select_hero(i);
            return;
        }
    }
}

static void end_turn(void);

/* The adventure buttons, in ADVBTNS order. */
enum { B_NEXT_HERO, B_MOVE, B_KINGDOM, B_SPELL, B_END_TURN, B_ADVENTURE, B_FILE, B_SYSTEM };

static void button(int b)
{
    switch (b) {
    case B_NEXT_HERO:
        next_hero();
        break;
    case B_MOVE:
        if (sel >= 0 && world.heroes[sel].path.dest >= 0 && world.heroes[sel].path.done < world.heroes[sel].path.len)
            world.heroes[sel].moving = 1;
        break;
    case B_END_TURN:
        end_turn();
        break;
    default:
        message(NULL, "Not in this version yet.");
        break;
    }
}

/* A click on the panel (picture coordinates) or on the mini strip. */
static void panel_click(int mode, WORD x, WORD y)
{
    int k;
    if (mode == M_PANEL) {
        int hit = panellist_hit(x, y);
        if (hit >= 0 && hit < LIST_SLOTS && hit < nhero_list)
            select_hero(hero_list[hit]);
        else if (hit >= LIST_SLOTS && hit - LIST_SLOTS < ncastle_list) {
            int ci = castle_list[hit - LIST_SLOTS];
            const Castle *c = &world.castles[ci];
            if (sel_castle == ci) /* CastleIcons: a click on the selected castle opens it */
                open_castle(ci, world.hero_at[world_index(&world, c->x, c->y)] - 1);
            else {
                sel_castle = ci;
                center_on(c->x, c->y);
                focus_music();
            }
        }
        for (k = 0; k < 8; k++) {
            WORD bx = (WORD)(336 + (k % 4) * 36), by = (WORD)(16 + (k / 4) * 36);
            if (x >= bx && x < bx + 36 && y >= by && y < by + 36)
                button(k);
        }
    } else if (mode == M_MINI) {
        static const UBYTE mini_buttons[6] = { B_NEXT_HERO, B_MOVE, B_KINGDOM, B_SPELL, B_END_TURN, B_SYSTEM };
        for (k = 0; k < 6; k++) {
            WORD bx = (WORD)(UI_TOGGLE_X - 4 - 6 * 26 + k * 26);
            if (x >= bx && x < bx + 25 && y >= 3 && y < 28)
                button(mini_buttons[k]);
        }
    }
}

/* ---------------------------------------------------------------- turns */

static const char *race_names[6] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard", "Necromancer" };

static void update_panel(void)
{
    PanelInfo pi;
    char info[32];
    int r;
    memset(&pi, 0, sizeof pi);
    if (sel >= 0) {
        const Hero *h = &world.heroes[sel];
        pi.hero_name = h->name[0] ? h->name : "Hero";
        int k;
        strcpy(info, h->race < 6 ? race_names[h->race] : "Hero");
        strcat(info, ", level ");
        k = (int)strlen(info);
        if (h->st.level >= 10)
            info[k++] = (char)('0' + h->st.level / 10);
        info[k++] = (char)('0' + h->st.level % 10);
        info[k] = 0;
        pi.hero_info = info;
        pi.move = (UWORD)h->move_points;
        pi.move_max = (UWORD)world_max_move_points(&world, h);
        pi.mana = h->st.spell_points;
        pi.mana_max = (UWORD)herostats_max_spell_points(&h->st);
        for (k = 0; k < 5; k++)
            pi.army += h->st.army.t[k].count;
    }
    pi.month = (UWORD)date_month(world.day);
    pi.week = (UWORD)date_week_of_month(world.day);
    pi.day = (UWORD)date_day_of_week(world.day);
    if (world.human < 6) {
        int nc, nt;
        for (r = 0; r < RES_COUNT; r++)
            pi.res[r] = world.kingdoms[world.human].res[r]; /* both in fheroes2 resource order */
        update_lists(FALSE);
        world_count_castles(&world, world.human, &nc, &nt);
        pi.castles = (UWORD)nc;
        pi.towns = (UWORD)nt;
    }
    panelinfo_draw(&pi);
}

/* The computer players' turns (ai.h). The map is brought up to date as they go; their heroes
 * are not animated yet. TODO: a human defender's battle on the battle screen. */
static void ai_step(World *w, int hero, int from, int to, void *user)
{
    (void)w, (void)from, (void)to, (void)user;
    update_mover((UWORD)hero);
}

static void ai_visit(World *w, int hero, int tile, const ActionResult *r, void *user)
{
    (void)w, (void)hero, (void)tile, (void)user;
    apply_changes((ActionResult *)r);
}

static void ai_hero_changed(World *w, int hero, void *user)
{
    (void)w, (void)user;
    update_mover((UWORD)hero);
}

static void ai_turns(void)
{
    static AiHooks hk;
    int c;
    music_play(MUS_COMPUTER_TURN); /* AI::Planner::KingdomTurn */
    memset(&hk, 0, sizeof hk);
    hk.fog = fog.bits ? &fog : NULL;
    hk.battle = ai_battle_engine;
    hk.hero_step = ai_step;
    hk.visit = ai_visit;
    hk.hero_removed = ai_hero_changed;
    hk.hero_added = ai_hero_changed;
    for (c = 0; c < 6; c++)
        if (c != world.human && world.kingdoms[c].playing) {
            static AiTurnStats st;
            ULONG t0 = now();
            memset(&st, 0, sizeof st);
            hk.stats = &st;
            ai_kingdom_turn(&world, (uint8_t)c, &hk);
            Printf("AI %ld turn: %ld ms, %ld searches, %ld steps, %ld visits, %ld battles, %ld built, %ld recruited\n", (LONG)c,
                   (LONG)(us_since(t0) / 1000), (LONG)st.searches, (LONG)st.steps, (LONG)st.visits, (LONG)st.battles, (LONG)st.built,
                   (LONG)st.recruited);
        }
    path_reset(&pf);
    draw_radar(&panel);
}

/* End of the turn: the computer players move, then the next day, the heroes rested
 * (fheroes2 Heroes::ActionNewDay). */
static void end_turn(void)
{
    ai_turns();
    world_new_day(&world);
    path_reset(&pf);
    music_stop(); /* Game::StartGame: the human's turn starts with the focus's theme */
    focus_music();
    if (date_begin_week(world.day) && date_week_count(world.day) > 1)
        music_play_event(date_begin_month(world.day) ? MUS_NEW_MONTH : MUS_NEW_WEEK);
    if (sel >= 0)
        set_marks(sel);
}

/* Keep the view on the walking hero. */
static void follow_hero(LONG *vx, LONG *vy, int mode)
{
    const Mover *m;
    if (sel < 0 || !world.heroes[sel].moving)
        return;
    m = &movers[sel];
    *vx = m->tx * TILE + m->bx - SCREEN_W / 2;
    *vy = m->ty * TILE + m->by - band_px[mode] / 2;
}

static BOOL heroes_init(void)
{
    ULONG n = (ULONG)map_w * map_h, t;
    UWORD i, nmon = 0;
    if (path_init(&pf, &world) != 0 || !(marks = AllocVec(n * 2, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (t = 0; t < n; t++)
        if (world.types[t] == OBJ_MONSTER)
            nmon++;
    nmovers = (UWORD)(HERO_MOVERS + nmon);
    movers = AllocVec((nmovers + 1) * sizeof(Mover), MEMF_ANY | MEMF_CLEAR);
    mon_tile = AllocVec((nmon + 1) * sizeof(ULONG), MEMF_ANY);
    mon_id = AllocVec(nmon + 1, MEMF_ANY);
    if (!movers || !mon_tile || !mon_id)
        return FALSE;
    nmon = 0;
    for (t = 0; t < n; t++)
        if (world.types[t] == OBJ_MONSTER) {
            const MapTile *mt = &world.map.tiles[t];
            const MapPart *p = mp2_main_part(&world.map, mt);
            int k;
            for (k = 0; k < mt->num_parts; k++)
                if (world.map.parts[mt->first_part + k].icn_type == ICN_MONS32)
                    p = &world.map.parts[mt->first_part + k];
            if (!p || p->icn_type != ICN_MONS32)
                continue;
            mon_tile[nmon] = t;
            mon_id[nmon++] = p->index;
        }
    nmovers = (UWORD)(HERO_MOVERS + nmon);
    for (i = 0; i < HERO_MOVERS; i++)
        put_hero_mover(i, 0);
    for (i = 0; i < nmon; i++)
        monster_mover(i, 0, &movers[HERO_MOVERS + i]);
    Printf("%ld monsters on the map\n", (LONG)nmon);
    if (world.human < 6) {
        if (fog_init(&fog, map_w, map_h, world.human) != 0)
            return FALSE;
        fog_game_start(&fog, &world);
        comp_set_fog(fog.dir);
        draw_radar(&panel);
    }
    comp_set_marks(marks);
    return comp_set_movers(movers, nmovers);
}

/* Scripted test: the first hero walks to a reachable tile some way off. Screenshots of the
 * planned route, of the walk half way and of the arrival. */
static BOOL fight_test; /* HEROTEST walks to a monster instead */

static void hero_test(LONG vx, LONG vy, int mode)
{
    Hero *h;
    LONG best = -1, x, y, f, walked;
    ULONG best_cost = 0;
    int k;
    if (!world.nheroes)
        return;
    h = &world.heroes[0];
    for (k = 0; k < world.nheroes; k++)
        if (world.heroes[k].color == world.human) {
            h = &world.heroes[k];
            break;
        }
    vx = h->x * TILE - SCREEN_W / 2;
    vy = h->y * TILE - band_px[mode] / 2;
    clamp(&vx, &vy, mode);
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    map_click(h->x, h->y);
    path_update(&pf, &world, h);
    /* An object to pick up within reach, if there is one; otherwise the dearest tile within
     * reach of this turn, up to 7 tiles away, where one can stand. */
    /* The nearest monster anywhere (it may take days to get there). */
    for (y = 0; y < map_h && fight_test; y++)
        for (x = 0; x < map_w; x++) {
            LONG t = y * map_w + x;
            ULONG c;
            if (world.types[t] != OBJ_MONSTER)
                continue;
            c = path_cost(&pf, (int32_t)t);
            if (c && (best < 0 || c < best_cost))
                best = t, best_cost = c;
        }
    if (fight_test && best >= 0)
        goto found;
    for (k = 0; k < 2; k++) /* first an object with a dialog, then any */
    for (y = h->y - 7; y <= h->y + 7 && best < 0; y++)
        for (x = h->x - 7; x <= h->x + 7 && best < 0; x++) {
            LONG t = y * map_w + x;
            ULONG c;
            if (x < 0 || y < 0 || x >= map_w || y >= map_h || !obj_is_pickup(world.types[t]) ||
                (fog.bits && fog_is(&fog, (int)t, world.human)) || (k == 0 && world.types[t] == OBJ_RESOURCE))
                continue;
            c = path_cost(&pf, (int32_t)t);
            if (c && c <= h->move_points)
                best = t, best_cost = c;
        }
    for (y = h->y - 7; y <= h->y + 7; y++)
        for (x = h->x - 7; x <= h->x + 7; x++) {
            LONG t = y * map_w + x;
            ULONG c;
            if (x < 0 || y < 0 || x >= map_w || y >= map_h || world.hero_at[t] || obj_need_stay_front(world.types[t]))
                continue;
            c = path_cost(&pf, (int32_t)t);
            if (best_cost && obj_is_pickup(world.types[best]))
                continue;
            if (c && c <= h->move_points && c > best_cost && pf.nodes[t].from >= 0)
                best = t, best_cost = c;
        }
found:
    Printf("hero %s (%ld,%ld) race %ld colour %ld: target (%ld,%ld) cost %ld of %ld points\n", (ULONG)h->name,
           (LONG)h->x, (LONG)h->y, (LONG)h->race, (LONG)h->color, best % map_w, best / map_w, best_cost, h->move_points);
    if (best < 0)
        return;
    map_click(best % map_w, best / map_w);
    Printf("route: %ld steps\n", (LONG)h->path.len);
    for (f = 0; f < 2; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    shot("route");
    auto_dialogs = TRUE;
    dialog_shot = fight_test ? "fight" : "visit";
    Printf("target object type %ld\n", (LONG)world.types[best]);
    map_click(best % map_w, best / map_w); /* go */
    for (f = 0; f < 6000; f++) {
        follow_hero(&vx, &vy, mode);
        clamp(&vx, &vy, mode);
        frame(vx, vy, mode);
        if (f == h->path.len * 8 && !fight_test)
            shot("walk");
        if (!h->moving) {
            /* Out of points on the way: the next day, and on. */
            if (!fight_test || h->gone || h->path.dest < 0 || h->path.done >= h->path.len)
                break;
            end_turn();
            Printf("day %ld: on to the monster\n", (LONG)world.day);
            h->moving = 1;
        }
    }
    walked = f;
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    shot("arrived");
    Printf("funds after: gold %ld wood %ld ore %ld\n", world.kingdoms[world.human].res[RS_GOLD],
           world.kingdoms[world.human].res[RS_WOOD], world.kingdoms[world.human].res[RS_ORE]);
    Printf("arrived at (%ld,%ld) after %ld frames, %ld points left; %ld late frames\n", (LONG)h->x, (LONG)h->y, walked,
           h->move_points, stats.late);
    /* A route longer than the points left: its far part is drawn red. */
    path_update(&pf, &world, h);
    best = -1;
    best_cost = 0;
    for (y = h->y - 6; y <= h->y + 6; y++)
        for (x = h->x - 6; x <= h->x + 6; x++) {
            LONG t = y * map_w + x;
            ULONG c;
            if (x < 0 || y < 0 || x >= map_w || y >= map_h || world.hero_at[t] || obj_need_stay_front(world.types[t]))
                continue;
            c = path_cost(&pf, (int32_t)t);
            if (c > h->move_points + 300 && (!best_cost || c < best_cost))
                best = t, best_cost = c;
        }
    if (best >= 0) {
        map_click(best % map_w, best / map_w);
        Printf("long route to (%ld,%ld): %ld steps, cost %ld\n", best % map_w, best / map_w, (LONG)h->path.len, best_cost);
        for (f = 0; f < 2; f++)
            frame(vx, vy, mode);
        display_wait_frame();
        shot("red");
        end_turn();
        for (f = 0; f < 4; f++)
            frame(vx, vy, mode);
        display_wait_frame();
        shot("nextday");
    }
}

/* Scripted test of the castle screen (CASTLETEST): the human player's first castle, with
 * the first hero as its visitor. The hook clicks through: the castle building (the build
 * menu; a town's tent: the buy dialog), a building that can be built (its info dialog, OK),
 * a dwelling (the recruit dialog, MAX, OK), a troop swap between garrison and hero, EXIT. */
enum { CT_TOWN, CT_ANIM, CT_MENU, CT_INFO, CT_BUILT, CT_RECRUIT, CT_RECRUITED, CT_SWAP, CT_EXIT, CT_DONE };

static struct {
    int step, wait, frames;
    CsInput ev[4];
    int nev, iev;
    int race;
    BOOL swap_only;
} ct;

static void ct_click(WORD x, WORD y)
{
    ct.ev[0].kind = CS_IN_MOVE, ct.ev[0].x = x, ct.ev[0].y = y;
    ct.ev[1].kind = CS_IN_DOWN, ct.ev[1].x = x, ct.ev[1].y = y;
    ct.ev[2].kind = CS_IN_UP, ct.ev[2].x = x, ct.ev[2].y = y;
    ct.nev = 3;
    ct.iev = 0;
}

static void ct_shot(const char *label)
{
    display_wait_frame();
    display_wait_frame();
    shot(label);
}

static int castle_hook(void *u, int phase, CsInput *in)
{
    Castle *c = &world.castles[*(int *)u];
    const Kingdom *k = &world.kingdoms[c->color];
    WORD x, y;
    if (ct.iev < ct.nev) {
        *in = ct.ev[ct.iev++];
        return 1;
    }
    if (++ct.frames > 3000) { /* stuck: leave */
        in->kind = CS_IN_KEY, in->code = 0x45;
        return 1;
    }
    if (ct.wait > 0) {
        ct.wait--;
        return 0;
    }
    switch (ct.step) {
    case CT_TOWN:
        if (phase != CS_PHASE_TOWN)
            break;
        ct_shot("town");
        ct.step = CT_ANIM;
        ct.wait = 7; /* more than one animation tick (200 ms) */
        break;
    case CT_ANIM:
        ct_shot("anim");
        if (castlescreen_building_pos(ct.race, castle_is_castle(c) ? BUILD_CASTLE : BUILD_TENT, &x, &y)) {
            ct_click(x, y);
            Printf("castle test: click the %s at (%ld,%ld)\n", (ULONG)(castle_is_castle(c) ? "castle" : "tent"), (LONG)x, (LONG)y);
        }
        ct.step = castle_is_castle(c) ? CT_MENU : CT_INFO;
        ct.wait = 12;
        break;
    case CT_MENU: {
        static const ULONG want[] = { DWELLING_MONSTER2, DWELLING_MONSTER3, BUILD_WELL, BUILD_STATUE, BUILD_TAVERN,
                                      BUILD_THIEVESGUILD, BUILD_MARKETPLACE, BUILD_MAGEGUILD1, DWELLING_MONSTER4,
                                      BUILD_MOAT, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_WEL2, BUILD_SPEC, BUILD_CAPTAIN };
        unsigned i;
        if (phase != CS_PHASE_MENU)
            break;
        ct_shot("menu");
        for (i = 0; i < sizeof want / sizeof *want; i++)
            if (castle_can_build(c, k, want[i]) == BS_ALLOW_BUILD && castlescreen_menu_pos(want[i], &x, &y)) {
                Printf("castle test: build menu, click building %08lx at (%ld,%ld)\n", want[i], (LONG)x, (LONG)y);
                ct_click(x, y);
                break;
            }
        if (i == sizeof want / sizeof *want) { /* nothing to build: leave the menu */
            PutStr("castle test: nothing can be built today\n");
            castlescreen_exit_pos(&x, &y);
            ct_click(x, y);
            ct.step = CT_BUILT;
        } else
            ct.step = CT_INFO;
        ct.wait = 12;
        break;
    }
    case CT_INFO:
        if (phase != CS_PHASE_INFO)
            break;
        ct_shot("info");
        if (castlescreen_dialog_ok_pos(&x, &y))
            ct_click(x, y);
        ct.step = CT_BUILT;
        ct.wait = 15;
        break;
    case CT_BUILT:
        if (phase != CS_PHASE_TOWN)
            break;
        ct_shot("built");
        if (castlescreen_building_pos(ct.race, DWELLING_MONSTER1, &x, &y))
            ct_click(x, y);
        ct.step = CT_RECRUIT;
        ct.wait = 12;
        break;
    case CT_RECRUIT:
        if (phase != CS_PHASE_RECRUIT)
            break;
        castlescreen_recruit_pos(CS_RB_MAX, &x, &y);
        ct_click(x, y);
        ct.step = CT_RECRUITED;
        ct.wait = 8;
        break;
    case CT_RECRUITED:
        if (phase != CS_PHASE_RECRUIT)
            break;
        ct_shot("recruit");
        castlescreen_recruit_pos(CS_RB_OK, &x, &y);
        ct_click(x, y);
        ct.step = CT_SWAP;
        ct.wait = 15;
        break;
    case CT_SWAP:
        if (phase != CS_PHASE_TOWN)
            break;
        if (!ct.swap_only)
            ct_shot("recruited");
        if (castle_ctx.hero < 0) { /* no visiting hero: no swap */
            castlescreen_exit_pos(&x, &y);
            ct_click(x, y);
            ct.step = CT_DONE;
            break;
        }
        /* the garrison's first troop to the hero's last slot: two clicks */
        ct_click(112 + 41, 262 + 46);
        ct.ev[3].kind = CS_IN_UP, ct.ev[3].x = 112 + 4 * 88 + 41, ct.ev[3].y = 361 + 46;
        ct.ev[2].kind = CS_IN_UP;
        ct.nev = 4;
        ct.step = CT_EXIT;
        ct.wait = 10;
        break;
    case CT_EXIT:
        if (phase != CS_PHASE_TOWN)
            break;
        ct_shot("swap");
        castlescreen_exit_pos(&x, &y);
        ct_click(x, y);
        ct.step = CT_DONE;
        break;
    default:
        break;
    }
    return 0;
}

static void castle_test(LONG vx, LONG vy, int mode)
{
    static int ci;
    int k, hero = -1, f;
    Castle *c;
    ci = -1;
    for (k = 0; k < world.ncastles; k++)
        if (world.castles[k].color == world.human) {
            ci = k;
            break;
        }
    if (ci < 0) {
        PutStr("castle test: the human player has no castle\n");
        return;
    }
    c = &world.castles[ci];
    for (k = 0; k < world.nheroes; k++)
        if (world.heroes[k].color == world.human && !world.heroes[k].gone) {
            hero = k;
            break;
        }
    vx = c->x * TILE - SCREEN_W / 2;
    vy = c->y * TILE - band_px[mode] / 2;
    clamp(&vx, &vy, mode);
    view_x = vx, view_y = vy;
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    Printf("castle test: %s (%ld,%ld) race %ld, %s, buildings %08lx, hero %ld; gold %ld; chip free %ld KB, fast free %ld KB\n",
           (ULONG)c->name, (LONG)c->x, (LONG)c->y, (LONG)c->race, (ULONG)(castle_is_castle(c) ? "castle" : "town"),
           c->buildings, (LONG)hero, world.kingdoms[world.human].res[RS_GOLD], AvailMem(MEMF_CHIP) / 1024,
           AvailMem(MEMF_FAST) / 1024);
    memset(&ct, 0, sizeof ct);
    ct.race = c->race;
    castle_ctx.hook = castle_hook;
    castle_ctx.hook_user = &ci;
    /* As the player does it: select the castle in the panel's list, then click it again. */
    for (k = 0; k < 2 && ct.step == CT_TOWN; k++) {
        panel_click(M_PANEL, 248 + 28, 32 + 16);
        for (f = 0; f < 3; f++)
            frame(vx, vy, mode);
    }
    if (ct.step == CT_TOWN)
        PutStr("castle test: the panel's castle list did not open the castle\n");
    /* Again with the first hero as the visitor: a troop goes from the garrison to the hero. */
    memset(&ct, 0, sizeof ct);
    ct.race = c->race;
    ct.step = CT_SWAP;
    ct.swap_only = TRUE;
    open_castle(ci, hero);
    castle_ctx.hook = NULL;
    Printf("castle test: built %ld, recruited %ld, step %ld; buildings %08lx; gold %ld; garrison", (LONG)castle_ctx.built,
           (LONG)castle_ctx.recruited, (LONG)ct.step, c->buildings, world.kingdoms[world.human].res[RS_GOLD]);
    for (k = 0; k < ARMY_SLOTS; k++)
        Printf(" %ld:%ld", (LONG)c->army.t[k].monster, (LONG)c->army.t[k].count);
    if (hero >= 0) {
        PutStr("; hero");
        for (k = 0; k < ARMY_SLOTS; k++)
            Printf(" %ld:%ld", (LONG)world.heroes[hero].st.army.t[k].monster, (LONG)world.heroes[hero].st.army.t[k].count);
    }
    Printf("\nchip free after %ld KB, fast free after %ld KB\n", AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_FAST) / 1024);
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    shot("map");
}

/* ---------------------------------------------------------------- main */

/* Script panel states, mapped to the layout's modes: on, the alternative, off; or a click
 * of the switch button. */
enum { S_ON, S_ALT, S_OFF, S_CLICK, S_KEEP = -1 };

typedef struct {
    WORD frames, dx, dy, state;
    const char *shot; /* screenshot before the segment, or NULL */
} Segment;

static const Segment script[] = {
    { 1, 0, 0, S_ON, "panel" },
    { 128, 8, 0, S_KEEP, NULL },   /* right */
    { 1, 0, 0, S_KEEP, "right" },
    { 96, 0, 8, S_KEEP, NULL },    /* down */
    { 64, -8, -8, S_KEEP, NULL },  /* up-left */
    { 1, 0, 0, S_CLICK, "mini" },
    { 64, 16, 4, S_KEEP, NULL },   /* fast */
    { 1, 0, 0, S_OFF, "full" },
    { 64, -12, 6, S_KEEP, NULL },  /* full screen */
    { 1, 0, 0, S_ON, NULL },
    { 1, 0, 0, S_CLICK, "click" }, /* full panel -> mini by the button */
    { 1, 0, 0, S_CLICK, "end" },   /* and back */
    { 1, 0, 0, S_KEEP, "tick1" },  /* standing still: animation and colour cycling */
    { 12, 0, 0, S_KEEP, NULL },
    { 1, 0, 0, S_KEEP, "tick2" },
};

static const Segment anim_script[] = {
    { ANIM_FRAMES * 2, 0, 0, S_ON, NULL },
    { ANIM_FRAMES, 0, 0, S_KEEP, "a1" }, /* shot, then exactly one tick */
    { 1, 0, 0, S_KEEP, "a2" },
};

static BOOL sprite_layout;

/* Is (x, y) on the panel's switch button? */
static BOOL on_toggle(int mode, WORD x, WORD y)
{
    WORD top = mode == M_PANEL ? UI_PANEL_Y + UI_TOGGLE_PANEL_Y : mode == M_MINI ? UI_MINI_Y + UI_TOGGLE_MINI_Y : -1;
    return top >= 0 && x >= UI_TOGGLE_X && x < UI_TOGGLE_X + UI_TOGGLE_W && y >= top && y < top + UI_TOGGLE_H;
}

static int toggled(int mode)
{
    return mode == M_PANEL ? M_MINI : mode == M_MINI ? M_PANEL : mode;
}

static int state_mode(int st)
{
    if (st == S_OFF)
        return M_FULL;
    return sprite_layout ? M_SPRITE : st == S_ON ? M_PANEL : M_MINI;
}

static void clamp(LONG *vx, LONG *vy, int mode)
{
    LONG mx = (LONG)map_w * TILE - (mode == M_SPRITE ? SPR_PANEL_X : SCREEN_W), my = (LONG)map_h * TILE - band_px[mode];
    if (*vx > mx) *vx = mx;
    if (*vy > my) *vy = my;
    if (*vx < 0) *vx = 0;
    if (*vy < 0) *vy = 0;
}

/* An animation tick: the next frame for every animated tile on screen, and the colours. */
static void animate(LONG vx, LONG vy, int mode)
{
    RClip win = { (WORD)c0, (WORD)r0, (WORD)(c0 + RING_PX), (WORD)(r0 + RING_ROWS) };
    LONG tx0 = floor_div(vx, TILE), tx1 = floor_div(vx + SCREEN_W - 1, TILE);
    LONG ty0 = floor_div(vy, TILE), ty1 = floor_div(vy + band_px[mode] - 1, TILE), tx, ty;
    ULONG t0 = now(), us;
    anim_tick++;
    comp_set_tick(anim_tick);
    cycle_colours(anim_tick);
    {
        int i;
        for (i = 0; i < world.nheroes; i++)
            if (!world.heroes[i].moving)
                update_hero(i);
        for (i = HERO_MOVERS; i < nmovers; i++)
            if (mover_near_view((UWORD)i))
                update_mover((UWORD)i);
    }
    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++)
            if (comp_animated(tx, ty)) {
                ring_put_comp(&ring, tx, ty, comp_get(tx, ty), &win);
                stats.anim_tiles++;
            }
    us = us_since(t0);
    stats.ticks++;
    stats.anim_us += us;
    if (us > stats.anim_worst_us)
        stats.anim_worst_us = us;
}

static void frame(LONG vx, LONG vy, int mode)
{
    view_x = vx;
    view_y = vy;
    view_mode = mode;
    ULONG t0 = now(), us, before = display_frames();
    audio_poll();
    ULONG b0 = ring.blits;
    if (mode == M_SPRITE)
        vx = floor_div(vx, 64) * 64; /* no fine horizontal scroll under the sprite panel */
    blit_begin(FALSE);
    follow(vx, vy);
    blit_end();
    if (++hero_clock % HERO_FRAMES == 0) {
        int i;
        for (i = 0; i < world.nheroes; i++)
            walk(i);
        update_panel();
    }
    drain_fog_queue();
    if (!still && ++frame_no % ANIM_FRAMES == 0) /* frames run, not frames passed: deterministic */
        animate(vx, vy, mode);
    us = us_since(t0);
    stats.us += us;
    stats.blits += ring.blits - b0;
    if (us > stats.worst_us)
        stats.worst_us = us;
    show(vx, vy, mode);
    if (display_frames() != before)
        stats.late++; /* the work did not fit in the frame it started in */
    stats.frames++;
    display_wait_frame();
}

int main(void)
{
    static const char tmpl[] = "DIR/A,X/N,Y/N,MODE/K,BENCH/S,WAIT/N,TRACE/K,BLITSTRIPS/S,SPRITES/S,STILL/S,ANIMTEST/S,MAP/K/A,LABEL/K,HEROTEST/S,FIGHTTEST/S,CASTLETEST/S";
    LONG args[16] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    LONG vx = 0, vy = 0;
    int mode = M_PANEL, rc = RETURN_FAIL, b, f;

    if (!rda) {
        PrintFault(IoErr(), "scroll");
        return RETURN_FAIL;
    }
    if (args[6])
        trace_open((const char *)args[6]);
    blit_strips = args[7] != 0;
    sprite_layout = args[8] != 0;
    still = args[9] != 0;
    if (args[1])
        vx = *(LONG *)args[1] * TILE;
    if (args[2])
        vy = *(LONG *)args[2] * TILE;
    if (args[3]) {
        const char *m = (const char *)args[3];
        mode = (m[0] | 0x20) == 'm' ? M_MINI : (m[0] | 0x20) == 'f' ? M_FULL : M_PANEL;
    }
    if (sprite_layout && mode != M_FULL)
        mode = M_SPRITE;
    data_dir = (const char *)args[0];
    if (!timer_open() || !load_install((const char *)args[0]))
        goto out;
    audio_open(data_dir); /* no sound if it fails */
    {
        ULONG len;
        UBYTE *data = load_data("", (const char *)args[11], &len, MEMF_ANY);
        const char *mp = (const char *)args[11];
        int ext = strlen(mp) > 2 && (mp[strlen(mp) - 2] | 0x20) == 'x'; /* .MX2: Price of Loyalty */
        int ok = data && world_load(&world, data, len, ext, 0x2F6B1D3u ^ (ULONG)now()) == 0;
        FreeVec(data);
        if (!ok) {
            PutStr("scroll: cannot read the map\n");
            goto out;
        }
        if (!load_scene(&world.map))
            goto out;
        Printf("%ld heroes on the map\n", (LONG)world.nheroes);
    }
    trace("assets");
    if (!load_panel((const char *)args[0], "panel.bin", &panel) || !load_panel((const char *)args[0], "mini.bin", &mini))
        goto out;
    draw_radar(&panel);
    if (!panellist_init(panel.plane, RING_W, panel.h) || !fogdraw_load((const char *)args[0]) || !text_load((const char *)args[0]) || !panelinfo_init(panel.plane, RING_W, mini.plane, RING_W))
        goto out;

    if (sprite_layout && !sprpanel_load((const char *)args[0]))
        goto out;
    have_pointer = !sprite_layout && pointer_load((const char *)args[0], pal);
    if (!comp_init() || !heroes_init()) {
        PutStr("scroll: not enough fast memory for the map composites\n");
        goto out;
    }
    /* The chip pools only feed the blitter strips; the composites need none, and the battle
     * screen needs the chip RAM. */
    if ((blit_strips && !pools_init(512 * 1024, 192 * 1024)) || !ring_alloc(&ring)) {
        PutStr("scroll: not enough chip memory\n");
        goto out;
    }
    for (b = 0; b < 2; b++)
        for (f = 0; f < 2; f++)
            if (!(lists[b][f] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                goto out;
    if (!(null_sprite_mem = AllocVec(64, MEMF_CHIP | MEMF_CLEAR)))
        goto out;
    null_sprite = (UWORD *)(((ULONG)null_sprite_mem + 7) & ~7UL); /* 64-bit sprite fetch: 8-byte aligned */
    Printf("map %ldx%ld; chip free %ld KB after allocation\n", (LONG)map_w, (LONG)map_h, AvailMem(MEMF_CHIP) / 1024);
    clamp(&vx, &vy, mode);
    trace("memory");

    {
        ULONG t0 = now();
        blit_begin(FALSE);
        fill(vx, vy);
        blit_end();
        Printf("initial fill of the %ldx%ld ring (%s): %ld ms, %ld blits, %ld tiles composed\n", (LONG)RING_PX,
               (LONG)RING_ROWS, (ULONG)(blit_strips ? "blitter" : "cpu composites"), us_since(t0) / 1000, ring.blits,
               comp_composed());
    }
    if (!display_open()) {
        PutStr("scroll: cannot take over the display\n");
        goto out;
    }
    trace("display");
    display_palette(pal);
    color0_hi = (UWORD)(((pal[0] & 0xF0) << 4) | (pal[1] & 0xF0) | (pal[2] >> 4));
    color0_lo = (UWORD)(((pal[0] & 0x0F) << 8) | ((pal[1] & 0x0F) << 4) | (pal[2] & 0x0F));
    CopyMem(pal, cycle_rgb, sizeof cycle_rgb);
    cycle_colours(0);
    show(vx, vy, mode);
    display_wait_frame();
    memset(&stats, 0, sizeof stats);

    if (args[15])
        castle_test(vx, vy, mode);
    else if (args[13] || args[14]) {
        fight_test = args[14] != 0;
        hero_test(vx, vy, mode);
    } else if (args[4] || args[10]) {
        const Segment *s, *s0 = args[10] ? anim_script : script;
        const Segment *s1 = args[10] ? anim_script + sizeof anim_script / sizeof *anim_script
                                     : script + sizeof script / sizeof *script;
        for (s = s0; s < s1; s++) {
            if (s->state == S_CLICK) {
                /* Click the switch button as the user would: move the pointer there first. */
                WORD bx = UI_TOGGLE_X + 5, by = (WORD)((mode == M_MINI ? UI_MINI_Y + UI_TOGGLE_MINI_Y
                                                                         : UI_PANEL_Y + UI_TOGGLE_PANEL_Y) + 5);
                if (sprite_layout)
                    mode = state_mode(S_ALT);
                else {
                    if (have_pointer)
                        pointer_move(bx, by);
                    if (on_toggle(mode, bx, by))
                        mode = toggled(mode);
                }
            } else if (s->state != S_KEEP)
                mode = state_mode(s->state);
            if (s->shot) {
                char label[32];
                strcpy(label, args[12] ? (const char *)args[12] : "");
                strcat(label, sprite_layout ? "spr-" : "");
                strcat(label, s->shot);
                clamp(&vx, &vy, mode);
                frame(vx, vy, mode);
                display_wait_frame();
                shot(label);
                trace(label);
            }
            for (f = 0; f < s->frames; f++) {
                vx += s->dx;
                vy += s->dy;
                clamp(&vx, &vy, mode);
                frame(vx, vy, mode);
            }
        }
        Printf("scripted pan: %ld frames, %ld late; strips %ld, blits %ld\n", stats.frames, stats.late, stats.strips,
               stats.blits);
        Printf("  drawing per frame: avg %ld.%ld ms, worst %ld.%ld ms; per strip %ld.%ld ms\n",
               stats.us / stats.frames / 1000, (stats.us / stats.frames / 100) % 10, stats.worst_us / 1000,
               (stats.worst_us / 100) % 10, stats.strips ? stats.us / stats.strips / 1000 : 0,
               stats.strips ? (stats.us / stats.strips / 100) % 10 : 0);
        Printf("  sprite cache: %ld misses, %ld flushes; tiles composed %ld\n", sprite_pool.misses, sprite_pool.flushes,
               comp_composed());
        Printf("  animation: %ld ticks, %ld tiles, avg %ld.%ld ms, worst %ld.%ld ms per tick\n", stats.ticks,
               stats.anim_tiles, stats.ticks ? stats.anim_us / stats.ticks / 1000 : 0,
               stats.ticks ? (stats.anim_us / stats.ticks / 100) % 10 : 0, stats.anim_worst_us / 1000,
               (stats.anim_worst_us / 100) % 10);
        Printf("  frames %ld, of which arrived long %ld\n", display_frames(), display_long_frames_seen());
        for (f = 0; f < (args[5] ? *(LONG *)args[5] : 0) * 50; f++)
            display_wait_frame();
    } else {
        struct Window *w = display_window();
        BOOL done = FALSE;
        BYTE kx = 0, ky = 0, mx = 0, my = 0;
        while (!done) {
            struct IntuiMessage *m;
            while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
                ULONG cls = m->Class;
                UWORD code = m->Code;
                WORD px = m->MouseX, py = m->MouseY;
                ReplyMsg((struct Message *)m);
                if (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS) {
                    if (have_pointer)
                        pointer_move(px, py);
                    /* Edge scrolling, as in the original. */
                    mx = (BYTE)(px <= 2 ? -1 : px >= SCREEN_W - 3 ? 1 : 0);
                    my = (BYTE)(py <= 2 ? -1 : py >= 477 ? 1 : 0);
                    if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                        if (on_toggle(mode, px, py))
                            mode = toggled(mode);
                        else if (py < band_px[mode])
                            map_click(floor_div(vx + px, TILE), floor_div(vy + py, TILE));
                        else if (mode == M_PANEL)
                            panel_click(mode, px, (WORD)(py - UI_PANEL_Y));
                        else if (mode == M_MINI)
                            panel_click(mode, px, (WORD)(py - UI_MINI_Y));
                    }
                } else if (cls == IDCMP_RAWKEY) {
                    BOOL up = (code & IECODE_UP_PREFIX) != 0;
                    switch (code & 0x7F) {
                    case 0x45: done = TRUE; break;
                    case 0x12: /* E: end the turn */
                        if (!up)
                            end_turn();
                        break;
                    case 0x4C: ky = up ? 0 : -1; break;
                    case 0x4D: ky = up ? 0 : 1; break;
                    case 0x4F: kx = up ? 0 : -1; break;
                    case 0x4E: kx = up ? 0 : 1; break;
                    case 0x40:
                        if (!up)
                            mode = sprite_layout ? (mode == M_SPRITE ? M_FULL : M_SPRITE)
                                                 : (mode == M_PANEL ? M_MINI : M_PANEL);
                        break;
                    case 0x23:
                        if (!up)
                            mode = mode == M_FULL ? state_mode(S_ON) : M_FULL;
                        break;
                    }
                }
            }
            vx += (kx ? kx : mx) * 8;
            vy += (ky ? ky : my) * 8;
            follow_hero(&vx, &vy, mode);
            if (want_vx >= 0) {
                vx = want_vx, vy = want_vy;
                want_vx = -1;
            }
            clamp(&vx, &vy, mode);
            frame(vx, vy, mode);
        }
    }
    trace("exit");
    rc = RETURN_OK;

out:
    display_show(NULL, NULL);
    display_close();
    ring_free(&ring);
    for (b = 0; b < 2; b++)
        for (f = 0; f < 2; f++)
            FreeVec(lists[b][f]);
    FreeVec(null_sprite_mem);
    if (panel.plane[0])
        FreeMem(panel.plane[0], panel.size);
    if (mini.plane[0])
        FreeMem(mini.plane[0], mini.size);
    comp_free();
    battlescreen_free();
    castlescreen_free();
    panelinfo_free();
    panellist_free();
    text_free();
    path_free(&pf);
    FreeVec(marks);
    fog_free(&fog);
    fogdraw_free();
    FreeVec(movers);
    FreeVec(mon_tile);
    FreeVec(mon_id);
    world_free(&world);
    sprpanel_free();
    pointer_free();
    assets_free();
    {
        const AudioStats *as = audio_stats();
        Printf("audio: player %ld sfx %ld music %ld; %ld modules loaded (last %ld KB chip, %ld ms), %ld effects loaded, %ld hits, %ld refused\n",
               (LONG)as->player, (LONG)as->sfx, (LONG)as->music, as->mod_loads, as->mod_chip / 1024, as->mod_load_us / 1000, as->loads,
               as->hits, as->refused);
    }
    audio_close();
    timer_close();
    trace_close();
    FreeArgs(rda);
    return rc;
}
