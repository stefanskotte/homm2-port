/* The adventure map's own screens (see advscreen.h). Ported from fheroes2 (GPL-2.0-or-later);
 * the coordinates are the original 640 x 480 interface's: the game area at (16, 16), 448 x 448,
 * the radar at (480, 16), 144 x 144, the panels under it from (480, 176). Everything is drawn by
 * the CPU into the fscreen composite. */
#include "advscreen.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/advmap.h"
#include "../game/advspell.h"
#include "../game/objinfo.h"
#include "../game/tilestate.h"
#include "assets.h"
#include "mapcomp.h"
#include "text.h"

#define AREA_X 16 /* the game area */
#define AREA_Y 16
#define AREA 448
#define RADAR_X 480
#define RADAR_Y 16
#define RADAR 144
#define PANEL_Y 176 /* the view world's panel, 144 x 288 */

static AdvScreenCtx *ctx;
static World *W;
static FsSurf *C, *B;
static ULONG fast_low;

static void note_fast(void)
{
    ULONG a = AvailMem(MEMF_FAST);
    if (a < fast_low)
        fast_low = a;
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static WORD spr_w(const char *bank, unsigned i)
{
    const SpriteRec *r = fs_sprite(bank, i);
    return r ? (WORD)r->w : 0;
}

static WORD spr_h(const char *bank, unsigned i)
{
    const SpriteRec *r = fs_sprite(bank, i);
    return r ? (WORD)r->h : 0;
}

static void message(const char *title, const char *body, int buttons)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = buttons;
    fs_dialog(&s, AS_PHASE_DIALOG);
}

/* Chunky pixels to and from the surface, x a multiple of 8, n pixels (a multiple of 8). */
#ifdef H2_RTG
static void c2p_row(const FsSurf *s, WORD x, WORD y, WORD n, const UBYTE *px)
{
    CopyMem((APTR)px, fs_at(s, x, y), (ULONG)n);
}

static void p2c_row(const FsSurf *s, WORD x, WORD y, WORD n, UBYTE *px)
{
    CopyMem(fs_at(s, x, y), px, (ULONG)n);
}

/* The pixel (x, y) of a composite (mapcomp.h layout: chunky on RTG). */
static UBYTE comp_pixel(const ULONG *c, int x, int y)
{
    return ((const UBYTE *)c)[y * TILE + x];
}
#else
static void c2p_row(const FsSurf *s, WORD x, WORD y, WORD n, const UBYTE *px)
{
    UBYTE *row = s->base + (ULONG)y * s->prow * 8 + (x >> 3);
    WORD b;
    int k, p;
    for (b = 0; b < n / 8; b++, px += 8) {
        UBYTE pb[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        for (k = 0; k < 8; k++) {
            UBYTE v = px[k], m = (UBYTE)(0x80 >> k);
            for (p = 0; v; p++, v >>= 1)
                if (v & 1)
                    pb[p] |= m;
        }
        for (p = 0; p < 8; p++)
            row[p * s->prow + b] = pb[p];
    }
}

static void p2c_row(const FsSurf *s, WORD x, WORD y, WORD n, UBYTE *px)
{
    const UBYTE *row = s->base + (ULONG)y * s->prow * 8 + (x >> 3);
    WORD b;
    int k, p;
    for (b = 0; b < n / 8; b++) {
        UBYTE pb[8];
        for (p = 0; p < 8; p++)
            pb[p] = row[p * s->prow + b];
        for (k = 0; k < 8; k++) {
            UBYTE v = 0, m = (UBYTE)(0x80 >> k);
            for (p = 0; p < 8; p++)
                if (pb[p] & m)
                    v |= (UBYTE)(1 << p);
            *px++ = v;
        }
    }
}

/* The pixel (x, y) of a composite (mapcomp.h layout). */
static UBYTE comp_pixel(const ULONG *c, int x, int y)
{
    ULONG bit = 0x80000000UL >> x;
    UBYTE v = 0;
    int p;
    for (p = 0; p < 8; p++)
        if (c[p * TILE + y] & bit)
            v |= (UBYTE)(1 << p);
    return v;
}
#endif

static UBYTE brightest(void) /* the palette's white, for frames */
{
    int i, best = 0, bv = -1;
#ifdef H2_RTG
    for (i = 0; i < 256; i++) {
#else
    for (i = 18; i < 128; i++) {
#endif
        int v = pal[i * 3] + pal[i * 3 + 1] + pal[i * 3 + 2];
        if (v > bv)
            bv = v, best = i;
    }
    return (UBYTE)best;
}

/* The adventure screen behind the screens: the border (ADVBORD), black inside. */
static void border_back(void)
{
    fs_fill(B, 0, 0, FS_W, FS_H, 0);
    fs_draw(B, "ADVBORD", 0, 0, 0, FALSE);
}

static void buttons_down(const char *bank, unsigned released, WORD x, WORD y, BOOL down)
{
    fs_draw(C, bank, released + (down ? 1u : 0u), x, y, FALSE);
    fs_mark(x, y, spr_w(bank, released), spr_h(bank, released));
}

/* ---------------------------------------------------------------- the view world */

static int vw_mode, vw_scale, vw_zoom;
static LONG vw_ox, vw_oy; /* the top left tile shown */
static UBYTE *vw_town;    /* VW_TOWNS: tiles of the towns, shown in the fog too */

static int vw_size(void) { return vw_zoom ? vw_scale * 2 : vw_scale; }

static void vw_clamp(void)
{
    int s = vw_size(), vis_w = AREA / s, vis_h = AREA / s;
    if (vw_ox > map_w - vis_w)
        vw_ox = map_w - vis_w;
    if (vw_oy > map_h - vis_h)
        vw_oy = map_h - vis_h;
    if (vw_ox < 0)
        vw_ox = 0;
    if (vw_oy < 0)
        vw_oy = 0;
}

/* Where the small map starts on the screen: centred when it is smaller than the area. */
static WORD vw_x0(void)
{
    int w = map_w * vw_size();
    return (WORD)(AREA_X + (w < AREA ? ((AREA - w) / 2) & ~7 : 0));
}

static WORD vw_y0(void)
{
    int h = map_h * vw_size();
    return (WORD)(AREA_Y + (h < AREA ? (AREA - h) / 2 : 0));
}

static BOOL vw_fogged(LONG t)
{
    return vw_mode != VW_ALL && ctx->fog && ctx->fog->bits && fog_is(ctx->fog, (int)t, ctx->colour);
}

/* DrawWorld: the map's tiles sampled at s pixels each (CacheForMapWithResources). */
static void vw_map(void)
{
    static UBYTE lines[24][AREA];
    static ULONG comp[8 * TILE];
    int s = vw_size(), sx[24], sy[24], u, v, cols, rows_n;
    ULONG rows = 0, t0 = now();
    WORD x0 = vw_x0(), y0 = vw_y0(), width;
    LONG tx, ty;
    for (u = 0; u < s; u++) {
        sx[u] = ((2 * u + 1) * TILE) / (2 * s);
        sy[u] = sx[u];
        rows |= 1UL << sy[u];
    }
    cols = (AREA - (x0 - AREA_X)) / s + 1;
    if (cols > map_w - vw_ox)
        cols = map_w - vw_ox;
    rows_n = (AREA - (y0 - AREA_Y)) / s + 1;
    if (rows_n > map_h - vw_oy)
        rows_n = map_h - vw_oy;
    width = (WORD)(cols * s > AREA - (x0 - AREA_X) ? AREA - (x0 - AREA_X) : cols * s);
    width = (WORD)((width + 7) & ~7);
    fs_fill(C, AREA_X, AREA_Y, AREA, AREA, 0);
    for (ty = vw_oy; ty < vw_oy + rows_n; ty++) {
        memset(lines, 0, sizeof lines);
        for (tx = vw_ox; tx < vw_ox + cols; tx++) {
            LONG t = ty * map_w + tx;
            int px = (int)(tx - vw_ox) * s;
            BOOL fog = vw_mode != VW_ALL && !(vw_town && vw_town[t]);
            comp_plain(comp, tx, ty, rows, fog ? CP_FOG : 0, NULL);
            for (v = 0; v < s; v++)
                for (u = 0; u < s && px + u < AREA; u++)
                    lines[v][px + u] = comp_pixel(comp, sx[u], sy[v]);
        }
        for (v = 0; v < s; v++) {
            WORD y = (WORD)(y0 + (ty - vw_oy) * s + v);
            if (y < AREA_Y + AREA)
                c2p_row(C, x0, y, width, lines[v]);
        }
    }
    ctx->render_us = us_since(t0);
}

/* colorToOffsetICN / resourceToOffsetICN */
static int colour_offset(UBYTE c) { return c < 6 ? c : 6; }

/* DrawObjectsIcons' renderIcon / renderResourceIcon / renderCastleFlags at the tile's place. */
static void vw_icon(const char *bank, unsigned index, LONG tx, LONG ty, int letter)
{
    static const char *const letters[3] = { "LETTER4", "LETTER6", "LETTER12" };
    int s = vw_size(), k = s < 6 ? 0 : s < 12 ? 1 : 2;
    WORD cx = (WORD)(vw_x0() + (tx - vw_ox) * s + s / 2), cy = (WORD)(vw_y0() + (ty - vw_oy) * s + s / 2);
    const SpriteRec *r = fs_sprite(bank, index);
    if (!r || cx < AREA_X + (WORD)r->w / 2 || cy < AREA_Y + (WORD)r->h / 2 || cx + (WORD)r->w / 2 >= AREA_X + AREA ||
        cy + (WORD)r->h / 2 >= AREA_Y + AREA)
        return;
    fs_put(C, r, (WORD)(cx - (WORD)r->w / 2), (WORD)(cy - (WORD)r->h / 2), FALSE);
    if (letter >= 0 && (r = fs_sprite(letters[k], (unsigned)letter)))
        fs_put(C, r, (WORD)(cx - (WORD)r->w / 2), (WORD)(cy - (WORD)r->h / 2), FALSE);
}

static void vw_flags(int colour, LONG tx, LONG ty)
{
    static const char *const flags[3] = { "VWFLAG4", "VWFLAG6", "VWFLAG12" };
    static SpriteRec left;
    static UBYTE *mem;
    int s = vw_size(), k = s < 6 ? 0 : s < 12 ? 1 : 2;
    const SpriteRec *r = fs_sprite(flags[k], (unsigned)colour);
    WORD x, y;
    if (!r)
        return;
    x = (WORD)(vw_x0() + (tx - vw_ox) * s + (s - (WORD)r->w) / 2);
    y = (WORD)(vw_y0() + (ty - vw_oy) * s + (s - (WORD)r->h) / 2 + 1);
    if (x - s < AREA_X || x + s + (WORD)r->w > AREA_X + AREA || y < AREA_Y || y + (WORD)r->h > AREA_Y + AREA)
        return;
    fs_put(C, r, (WORD)(x + s), y, FALSE);
    FreeVec(mem);
    mem = NULL;
    if (fs_mirror(r, &left, &mem)) /* the second flag flipped */
        fs_put(C, &left, (WORD)(x - s), y, FALSE);
    FreeVec(mem);
    mem = NULL;
}

static void vw_markers(void)
{
    static const char *const misc[3] = { "MISC4", "MISC6", "MISC12" };
    int s = vw_size(), k = s < 6 ? 0 : s < 12 ? 1 : 2, i;
    BOOL all = vw_mode == VW_ALL;
    LONG tx, ty, vis = AREA / s + 1;
    for (ty = vw_oy; ty < vw_oy + vis && ty < map_h; ty++)
        for (tx = vw_ox; tx < vw_ox + vis && tx < map_w; tx++) {
            LONG t = ty * map_w + tx;
            unsigned types[2];
            int n = 1, j;
            BOOL fog = ctx->fog && ctx->fog->bits && fog_is(ctx->fog, (int)t, ctx->colour);
            types[0] = W->types[t];
            if (W->hero_at[t]) /* a hero and what it stands on */
                types[0] = W->heroes[W->hero_at[t] - 1].under, types[1] = OBJ_HERO, n = 2;
            for (j = 0; j < n; j++) {
                const TileMeta *m;
                switch (types[j]) {
                case OBJ_HERO:
                    if (all || vw_mode == VW_HEROES || !fog)
                        vw_icon(misc[k], 7u + (unsigned)colour_offset(W->heroes[W->hero_at[t] - 1].color), tx, ty, -1);
                    break;
                case OBJ_CASTLE:
                    if (all || vw_mode == VW_TOWNS || !fog)
                        for (i = 0; i < W->ncastles; i++)
                            if (W->castles[i].x == tx && W->castles[i].y == ty)
                                vw_flags(colour_offset(W->castles[i].color), tx, ty);
                    break;
                case OBJ_ALCHEMIST_LAB:
                case OBJ_MINE:
                case OBJ_SAWMILL:
                    if ((all || vw_mode == VW_MINES || !fog) && (m = tilestate_get(W, (int)t)) && m->m0 >= 1 && m->m0 <= RS_COUNT)
                        vw_icon(misc[k], (unsigned)colour_offset(action_owner(W, (int)t)), tx, ty, (int)m->m0 - 1);
                    break;
                case OBJ_ARTIFACT:
                    if (all || vw_mode == VW_ARTIFACTS || !fog)
                        vw_icon(misc[k], 14, tx, ty, -1);
                    break;
                case OBJ_RESOURCE:
                    if ((all || vw_mode == VW_RESOURCES || !fog) && (m = tilestate_get(W, (int)t)) && m->m0 >= 1 && m->m0 <= RS_COUNT)
                        vw_icon(misc[k], 13, tx, ty, (int)m->m0 - 1);
                    break;
                default:
                    break;
                }
            }
        }
}

/* Radar::RedrawForViewWorld: the whole map in the radar, the zoomed view's frame. */
static void vw_radar(void)
{
    static UBYTE line[RADAR];
    int u, v;
    for (v = 0; v < RADAR; v++) {
        for (u = 0; u < RADAR; u++) {
            LONG t = (LONG)(v * map_h / RADAR) * map_w + u * map_w / RADAR;
            line[u] = vw_fogged(t) && !(vw_town && vw_town[t]) ? 0 : ground_colour[scene[t].variant & TILE_INDEX];
        }
        c2p_row(C, RADAR_X, (WORD)(RADAR_Y + v), RADAR, line);
    }
    if (vw_zoom) {
        int s = vw_size();
        WORD x = (WORD)(RADAR_X + vw_ox * RADAR / map_w), y = (WORD)(RADAR_Y + vw_oy * RADAR / map_h);
        WORD w = (WORD)((AREA / s) * RADAR / map_w), h = (WORD)((AREA / s) * RADAR / map_h);
        UBYTE c = brightest();
        fs_fill(C, x, y, w, 1, c);
        fs_fill(C, x, (WORD)(y + h - 1), w, 1, c);
        fs_fill(C, x, y, 1, h, c);
        fs_fill(C, (WORD)(x + w - 1), y, 1, h, c);
    }
    fs_mark(RADAR_X, RADAR_Y, RADAR, RADAR);
}

static void vw_draw(void)
{
    vw_map();
    vw_markers();
    vw_radar();
    note_fast();
    fs_mark(AREA_X, AREA_Y, AREA, AREA);
    Printf("view world: %ld x %ld tiles at %ld pixels, drawn in %ld ms\n", (LONG)map_w, (LONG)map_h, (LONG)vw_size(),
           ctx->render_us / 1000);
}

/* The buttons of the panel (fheroes2: the radar's x + 32, the panel's y + 128 / + 236). */
#define VW_ZOOM_X (RADAR_X + 32)
#define VW_ZOOM_Y (PANEL_Y + 128)
#define VW_EXIT_X (RADAR_X + 32)
#define VW_EXIT_Y (PANEL_Y + 236)

void viewworld_run(AdvScreenCtx *c, int mode)
{
    static const char *const panels[7] = { "VIEWWRLD", "VIEWRTFX", "VIEWMINE", "VIEWRSRC", "VIEWHROS", "VIEWTWNS", "VIEW_ALL" };
    FsInput in;
    BOOL done = FALSE;
    int pressed = 0, i; /* 1 zoom, 2 exit */
    ULONG fast0 = AvailMem(MEMF_FAST);
    ctx = c;
    W = c->world;
    C = fs_comp();
    B = fs_back();
    fast_low = fast0;
    vw_mode = mode >= VW_ONLY_VISIBLE && mode <= VW_ALL ? mode : VW_ONLY_VISIBLE;
    vw_scale = AREA / (map_w > map_h ? map_w : map_h);
    if (vw_scale > 12)
        vw_scale = 12;
    if (vw_scale < 1)
        vw_scale = 1;
    vw_zoom = 0;
    vw_ox = vw_oy = 0;
    vw_town = NULL;
    if (vw_mode == VW_TOWNS && (vw_town = AllocVec((ULONG)map_w * map_h, MEMF_ANY | MEMF_CLEAR))) {
        /* LEVEL_TOWNS: the towns drawn in the fog too (their sprite: 5 wide, up to 3 above the entrance) */
        for (i = 0; i < W->ncastles; i++) {
            int dx, dy;
            for (dy = -3; dy <= 1; dy++)
                for (dx = -2; dx <= 2; dx++) {
                    LONG x = W->castles[i].x + dx, y = W->castles[i].y + dy;
                    if (x >= 0 && y >= 0 && x < map_w && y < map_h)
                        vw_town[y * map_w + x] = 1;
                }
        }
    }
    border_back();
    {
        /* drawViewWorldSprite: the panel under the radar */
        const SpriteRec *p = fs_sprite(panels[vw_mode], 0);
        if (p)
            fs_put(B, p, RADAR_X, PANEL_Y, FALSE);
    }
    fs_copy(C, B, 0, 0, FS_W, FS_H);
    vw_draw();
    fs_mark_all();
    fs_set_phase(AS_PHASE_WORLD);
    fs_flush_input();
    while (!done) {
        fs_frame();
        while (!done && fs_pop(&in)) {
            WORD x = in.x, y = in.y;
            BOOL on_zoom = in_box(x, y, VW_ZOOM_X, VW_ZOOM_Y, spr_w("LGNDXTRA", 0), spr_h("LGNDXTRA", 0));
            BOOL on_exit = in_box(x, y, VW_EXIT_X, VW_EXIT_Y, spr_w("LGNDXTRA", 2), spr_h("LGNDXTRA", 2));
            if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_ESC || k == FS_K_RETURN || k == FS_K_ENTER)
                    done = TRUE;
            } else if (in.kind == FS_IN_DOWN) {
                if (on_zoom)
                    pressed = 1, buttons_down("LGNDXTRA", 0, VW_ZOOM_X, VW_ZOOM_Y, TRUE);
                else if (on_exit)
                    pressed = 2, buttons_down("LGNDXTRA", 2, VW_EXIT_X, VW_EXIT_Y, TRUE);
                else if (vw_zoom && in_box(x, y, AREA_X, AREA_Y, AREA, AREA)) {
                    /* the view moves to the point clicked (fheroes2 drags it) */
                    int s = vw_size();
                    vw_ox += (x - AREA_X) / s - AREA / s / 2;
                    vw_oy += (y - AREA_Y) / s - AREA / s / 2;
                    vw_clamp();
                    vw_draw();
                } else if (vw_zoom && in_box(x, y, RADAR_X, RADAR_Y, RADAR, RADAR)) {
                    int s = vw_size();
                    vw_ox = (x - RADAR_X) * map_w / RADAR - AREA / s / 2;
                    vw_oy = (y - RADAR_Y) * map_h / RADAR - AREA / s / 2;
                    vw_clamp();
                    vw_draw();
                }
            } else if (in.kind == FS_IN_UP && pressed) {
                if (pressed == 1) {
                    buttons_down("LGNDXTRA", 0, VW_ZOOM_X, VW_ZOOM_Y, FALSE);
                    if (on_zoom) { /* zoomOut( cycle ): the other level, about the same centre */
                        int s = vw_size();
                        LONG cx = vw_ox + AREA / s / 2, cy = vw_oy + AREA / s / 2;
                        if (map_w * s <= AREA)
                            cx = map_w / 2, cy = map_h / 2;
                        vw_zoom = !vw_zoom;
                        s = vw_size();
                        vw_ox = cx - AREA / s / 2;
                        vw_oy = cy - AREA / s / 2;
                        vw_clamp();
                        vw_draw();
                    }
                } else {
                    buttons_down("LGNDXTRA", 2, VW_EXIT_X, VW_EXIT_Y, FALSE);
                    if (on_exit)
                        done = TRUE;
                }
                pressed = 0;
            } else if (in.kind == FS_IN_RIGHT) {
                if (on_exit)
                    message("Exit", "Exit this menu.", DLG_NO_BUTTONS);
                else if (on_zoom)
                    message("Zoom", "Click this button to adjust the level of zoom.", DLG_NO_BUTTONS);
            }
        }
    }
    FreeVec(vw_town);
    vw_town = NULL;
    note_fast();
    c->fast_used = fast0 - fast_low;
    Printf("view world: fast RAM used %ld KB (the banks), no chip RAM of its own\n", c->fast_used / 1024);
    fs_bank_drop("ADVBORD");
    fs_bank_drop(panels[vw_mode]);
}

/* ---------------------------------------------------------------- the puzzle */

static UBYTE tan[256];

/* MP2::isHiddenForPuzzle for a part of tile (tx, ty) */
static BOOL puzzle_skip(UWORD id, LONG tx, LONG ty)
{
    UWORD src = sprite_source(id);
    return (BOOL)advmap_hidden_for_puzzle(W->map.tiles[ty * map_w + tx].terrain, src >> 8, src & 0xFF);
}

#define PZ_EXIT_X (RADAR_X + 32)
#define PZ_EXIT_Y (RADAR_Y + RADAR - 37)

void puzzle_run(AdvScreenCtx *c)
{
    static ULONG comp[8 * TILE];
    static UBYTE line[AREA];
    const AdvState *a;
    FsInput in;
    BOOL done = FALSE, pressed = FALSE;
    ULONG t0 = now(), len, fast0 = AvailMem(MEMF_FAST);
    UBYTE *tb;
    int i, k;
    LONG cx, cy, ux = -1, uy = -1;
    ctx = c;
    W = c->world;
    C = fs_comp();
    B = fs_back();
    fast_low = fast0;
    a = advmap_of(W);
    for (i = 0; i < 256; i++)
        tan[i] = (UBYTE)i;
    if ((tb = load_data(c->dir, "tan.bin", &len, MEMF_ANY))) {
        if (len == 256)
            CopyMem(tb, tan, 256);
        FreeVec(tb);
    }
    border_back();
    for (k = 0; k < 4; k++) /* the stone under the radar */
        fs_draw(B, "STONBACK", 0, RADAR_X, (WORD)(PANEL_Y + k * 72), FALSE);
    fs_draw(B, "VIEWPUZL", 0, RADAR_X, RADAR_Y, FALSE);
    fs_copy(C, B, 0, 0, FS_W, FS_H);
    /* GenerateUltimateArtifactAreaSurface: 448 x 448 of the map centred on the artifact's tile
     * plus the offset, without the heroes, boats, monsters and pickups; the marker on the tile;
     * all in the TAN palette */
    if (a && a->ultimate_tile >= 0) {
        ux = a->ultimate_tile % map_w, uy = a->ultimate_tile / map_w;
        cx = ux + a->ultimate_dx, cy = uy + a->ultimate_dy;
        for (k = -7; k <= 7; k++)
            for (i = -7; i <= 7; i++) {
                WORD x = (WORD)(224 + i * TILE), y = (WORD)(224 + k * TILE), p, row;
                comp_plain(comp, cx + i, cy + k, 0xFFFFFFFFUL, 0, puzzle_skip);
                for (row = 0; row < TILE; row++) {
                    WORD yy = (WORD)(y + row), w0 = 0, w1 = 2;
                    if (yy < AREA_Y || yy >= AREA_Y + AREA)
                        continue;
                    if (x < AREA_X)
                        w0 = 1; /* the left half is outside */
                    if (x + TILE > AREA_X + AREA)
                        w1 = 1;
#ifdef H2_RTG /* chunky: the row's halves inside the area */
                    p = 0;
                    CopyMem((UBYTE *)comp + row * TILE + w0 * 16, fs_at(C, (WORD)(x + w0 * 16), yy), (ULONG)(w1 - w0) * 16);
                    for (; p < 0; p++) {
#else
                    for (p = 0; p < 8; p++) {
#endif
                        UWORD *d = (UWORD *)(C->base + (ULONG)yy * C->prow * 8 + p * C->prow + (x >> 3));
                        ULONG v = comp[p * TILE + row];
                        if (w0 == 0 && w1 == 2)
                            *(ULONG *)d = v;
                        else if (w0 == 1)
                            d[1] = (UWORD)v;
                        else
                            d[0] = (UWORD)(v >> 16);
                    }
                }
            }
        /* the marker: ROUTE 0 at the tile, 8 lower */
        fs_put(C, fs_sprite("ROUTE", 0), (WORD)(224 + (ux - cx) * TILE), (WORD)(224 + (uy - cy) * TILE + 8), FALSE);
        for (k = AREA_Y; k < AREA_Y + AREA; k++) { /* ApplyPalette( TAN ) */
            p2c_row(C, AREA_X, (WORD)k, AREA, line);
            for (i = 0; i < AREA; i++)
                line[i] = tan[line[i]];
            c2p_row(C, AREA_X, (WORD)k, AREA, line);
        }
    }
    /* drawPuzzle: the pieces not uncovered yet. SIMPLIFIED: revealPuzzle's fade of the
     * uncovered ones is left out. */
    for (i = 0; i < PUZZLE_PIECES; i++)
        if (!advmap_puzzle_piece(W, c->colour, i))
            fs_draw(C, "PUZZLE", (unsigned)i, 0, 0, TRUE);
    buttons_down("LGNDXTRA", 4, PZ_EXIT_X, PZ_EXIT_Y, FALSE);
    note_fast();
    c->render_us = us_since(t0);
    Printf("puzzle: %ld pieces open, artifact at (%ld,%ld), drawn in %ld ms\n", (LONG)advmap_puzzle_open(W, c->colour), ux, uy,
           c->render_us / 1000);
    fs_mark_all();
    fs_set_phase(AS_PHASE_PUZZLE);
    fs_flush_input();
    while (!done) {
        fs_frame();
        while (!done && fs_pop(&in)) {
            BOOL on_exit = in_box(in.x, in.y, PZ_EXIT_X, PZ_EXIT_Y, spr_w("LGNDXTRA", 4), 25);
            if (in.kind == FS_IN_KEY) {
                UWORD k2 = in.code & 0x7F;
                if (k2 == FS_K_ESC || k2 == FS_K_RETURN || k2 == FS_K_ENTER)
                    done = TRUE;
            } else if (in.kind == FS_IN_DOWN && on_exit) {
                pressed = TRUE;
                buttons_down("LGNDXTRA", 4, PZ_EXIT_X, PZ_EXIT_Y, TRUE);
            } else if (in.kind == FS_IN_UP && pressed) {
                pressed = FALSE;
                buttons_down("LGNDXTRA", 4, PZ_EXIT_X, PZ_EXIT_Y, FALSE);
                done = on_exit;
            } else if (in.kind == FS_IN_RIGHT && on_exit)
                message("Exit", "Exit this menu.", DLG_NO_BUTTONS);
        }
    }
    note_fast();
    c->fast_used = fast0 - fast_low;
    Printf("puzzle: fast RAM used %ld KB (the banks)\n", c->fast_used / 1024);
    fs_bank_drop("ADVBORD");
    fs_bank_drop("PUZZLE");
}

/* ---------------------------------------------------------------- the adventure options */

static WORD ao_x, ao_y;
static const WORD ao_bx[5] = { 128, 62, 195, 62, 195 }, ao_by[5] = { 184, 31, 31, 107, 107 }; /* by AO_*: cancel first */

static WORD ao_w(int b) { return spr_w("APANEL", b == AO_CANCEL ? 8 : (unsigned)(b - 1) * 2); }
static WORD ao_h(int b) { return spr_h("APANEL", b == AO_CANCEL ? 8 : (unsigned)(b - 1) * 2); }

static void ao_button(int b, BOOL down, BOOL dig)
{
    unsigned i = b == AO_CANCEL ? 8 : (unsigned)(b - 1) * 2;
    WORD x = (WORD)(ao_x + ao_bx[b]), y = (WORD)(ao_y + ao_by[b]);
    fs_draw(C, "APANEL", i + (down ? 1u : 0u), x, y, FALSE);
    if (b == AO_DIG && !dig)
        fs_darken(C, x, y, ao_w(b), ao_h(b)); /* the dig is disabled without a hero */
    fs_mark(x, y, ao_w(b), ao_h(b));
}

int advopts_run(AdvScreenCtx *c, BOOL dig)
{
    static const char *const tips[5][2] = { { "Cancel", "Exit this menu without doing anything." }, { "View World", "View the entire world." },
                                            { "Puzzle", "View the obelisk puzzle." },
                                            { "Scenario Information", "View information on the scenario you are currently playing." },
                                            { "Digging", "Dig for the Ultimate Artifact." } };
    FsInput in;
    int result = -1, pressed = -1, b, was = fs_phase();
    ctx = c;
    W = c->world;
    C = fs_comp();
    B = fs_back();
    ao_x = (WORD)((FS_W - spr_w("APANBKG", 0)) / 2 & ~7);
    ao_y = (WORD)((FS_H - spr_h("APANBKG", 0)) / 2);
    fs_draw(C, "APANBKG", 0, ao_x, ao_y, FALSE);
    for (b = 0; b < 5; b++)
        ao_button(b, FALSE, dig);
    fs_mark(ao_x, ao_y, spr_w("APANBKG", 0), spr_h("APANBKG", 0));
    fs_set_phase(AS_PHASE_OPTIONS);
    fs_flush_input();
    while (result < 0) {
        fs_frame();
        while (result < 0 && fs_pop(&in)) {
            int on = -1;
            for (b = 0; b < 5; b++)
                if (in_box(in.x, in.y, (WORD)(ao_x + ao_bx[b]), (WORD)(ao_y + ao_by[b]), ao_w(b), ao_h(b)))
                    on = b;
            if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_ESC)
                    result = AO_CANCEL;
            } else if (in.kind == FS_IN_DOWN && on >= 0 && (on != AO_DIG || dig)) {
                pressed = on;
                ao_button(on, TRUE, dig);
            } else if (in.kind == FS_IN_UP && pressed >= 0) {
                ao_button(pressed, FALSE, dig);
                if (on == pressed)
                    result = pressed;
                pressed = -1;
            } else if (in.kind == FS_IN_RIGHT && on >= 0)
                message(tips[on][0], tips[on][1], DLG_NO_BUTTONS);
        }
    }
    fs_copy(C, B, ao_x, ao_y, spr_w("APANBKG", 0), spr_h("APANBKG", 0));
    fs_mark(ao_x, ao_y, spr_w("APANBKG", 0), spr_h("APANBKG", 0));
    fs_bank_drop("APANBKG");
    fs_bank_drop("APANEL");
    fs_set_phase(was);
    return result;
}

/* ---------------------------------------------------------------- the town portal's list */

#define TP_ROWS 10
#define TP_ROW_H 24
#define TP_HEAD 40 /* the title and the description above the list */

static int tp_castles[72], tp_n, tp_sel, tp_top;

/* the list in the dialog's picture room: the castle's icon, its name (yellow when chosen) */
static void tp_picture(Dialog *d, void *user)
{
    int i;
    (void)user;
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, d->top_y, d->area_w, 17, "Town Portal", UI_FONT_NORMAL, UI_TEXT_YELLOW, UI_ALIGN_CENTRE);
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(d->top_y + 18), d->area_w, 17, "Select town to port to.", UI_FONT_NORMAL,
                  UI_TEXT_WHITE, UI_ALIGN_CENTRE);
    for (i = 0; i < TP_ROWS && tp_top + i < tp_n; i++) {
        const Castle *cs = &W->castles[tp_castles[tp_top + i]];
        WORD y = (WORD)(d->top_y + TP_HEAD + i * TP_ROW_H);
        canvas_sprite(&d->cv, BANK_LOCATORS, (UWORD)((cs->race < 6 ? cs->race : 0) + (castle_is_castle(cs) ? 9 : 15)), (WORD)(d->area_x + 8),
                      y, FALSE);
        text_draw_box(d->cv.plane, d->cv.bpr, (WORD)(d->area_x + 60), (WORD)(y + 4), (WORD)(d->area_w - 64), 17, cs->name, UI_FONT_NORMAL,
                      tp_top + i == tp_sel ? UI_TEXT_YELLOW : UI_TEXT_WHITE, UI_ALIGN_LEFT);
    }
}

static int tp_input(Dialog *d, const FsInput *in, void *user)
{
    (void)user;
    if (in->kind == FS_IN_DOWN) {
        WORD ry = (WORD)(in->y - d->y - d->top_y - TP_HEAD), rx = (WORD)(in->x - d->x - d->area_x);
        if (ry >= 0 && rx >= 0 && rx < d->area_w && ry < TP_ROWS * TP_ROW_H && tp_top + ry / TP_ROW_H < tp_n) {
            tp_sel = tp_top + ry / TP_ROW_H;
            return FS_DLG_REDRAW;
        }
    } else if (in->kind == FS_IN_KEY) {
        UWORD k = in->code & 0x7F;
        if (k == FS_K_UP && tp_sel > 0)
            tp_sel--;
        else if (k == FS_K_DOWN && tp_sel + 1 < tp_n)
            tp_sel++;
        else
            return FS_DLG_PASS;
        if (tp_sel < tp_top)
            tp_top = tp_sel;
        if (tp_sel >= tp_top + TP_ROWS)
            tp_top = tp_sel - TP_ROWS + 1;
        return FS_DLG_REDRAW;
    }
    return FS_DLG_PASS;
}

int townportal_run(AdvScreenCtx *c, int hero)
{
    static DlgSpec s;
    int i, r;
    ctx = c;
    W = c->world;
    C = fs_comp();
    B = fs_back();
    tp_n = tp_sel = tp_top = 0;
    for (i = 0; i < W->ncastles; i++) /* the kingdom's castles not occupied by a hero */
        if (advspell_portal_ok(W, hero, i))
            tp_castles[tp_n++] = i;
    if (!tp_n) {
        message("Warning", "There are no castles to select from.", DLG_OK);
        return -1;
    }
    memset(&s, 0, sizeof s);
    s.top_h = (WORD)(TP_HEAD + (tp_n < TP_ROWS ? (tp_n < 5 ? 5 : tp_n) : TP_ROWS) * TP_ROW_H);
    s.buttons = DLG_OK_CANCEL;
    r = fs_dialog_ex(&s, AS_PHASE_PORTAL, tp_picture, tp_input, NULL);
    return r == DLG_BUTTON_OK ? tp_castles[tp_sel] : -1;
}

/* ---------------------------------------------------------------- test positions */

BOOL advscreen_pos(int what, int arg, WORD *x, WORD *y)
{
    const Dialog *d;
    switch (what) {
    case AP_WORLD_EXIT: *x = VW_EXIT_X + 40, *y = VW_EXIT_Y + 17; return TRUE;
    case AP_WORLD_ZOOM: *x = VW_ZOOM_X + 40, *y = VW_ZOOM_Y + 17; return TRUE;
    case AP_WORLD_MAP:
        *x = (WORD)(AREA_X + AREA / 2 + (arg == 1 || arg == 3 ? -AREA / 4 : arg ? AREA / 4 : 0));
        *y = (WORD)(AREA_Y + AREA / 2 + (arg == 1 || arg == 2 ? -AREA / 4 : arg ? AREA / 4 : 0));
        return TRUE;
    case AP_PUZZLE_EXIT: *x = PZ_EXIT_X + 40, *y = PZ_EXIT_Y + 12; return TRUE;
    case AP_OPTION:
        if (arg < 0 || arg > 4)
            return FALSE;
        *x = (WORD)(ao_x + ao_bx[arg] + 48), *y = (WORD)(ao_y + ao_by[arg] + 12);
        return TRUE;
    case AP_PORTAL_ROW:
        if (!(d = fs_dialog_open()))
            return FALSE;
        *x = (WORD)(d->x + d->area_x + 80), *y = (WORD)(d->y + d->top_y + TP_HEAD + arg * TP_ROW_H + 10);
        return TRUE;
    case AP_PORTAL_OK:
        return fs_dialog_button_pos(DLG_BUTTON_OK, x, y);
    case AP_PORTAL_CANCEL:
        return fs_dialog_button_pos(DLG_BUTTON_CANCEL, x, y);
    }
    return FALSE;
}
