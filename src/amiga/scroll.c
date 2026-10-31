/* The game: the front end (menuscreen.h) and the adventure map in a hardware-scrolled band
 * above a panel.
 *
 * The map lives in a ring buffer (ring.h) that only gets the strips scrolling brings into
 * view; the copper scrolls it, wraps it and switches to the panel bitmap below it.
 *
 * The display is scrolled by the hardware alone: per frame only the copper's bitplane
 * pointers and BPLCON1 fine scroll change; nothing on screen is copied or redrawn.
 *
 * Without MAP the game starts in the main menu (fheroes2 Game::runMainGameLoop): New Game ->
 * Standard -> the game setup and the scenario list of the maps drawer, or Load Game -> the
 * saves drawer; in the game the panel's file button opens File Options (New Game, Load, Save,
 * Quit). Each game builds its per-map state (game_open) and frees all of it (game_close).
 *
 * usage: scroll DIR,X/N,Y/N,MODE/K,BENCH/S,WAIT/N,TRACE/K,BLITSTRIPS/S,SPRITES/S,STILL/S,ANIMTEST/S,MAP/K,LABEL/K,HEROTEST/S,FIGHTTEST/S,CASTLETEST/S,MENUTEST/S,MAPS/K,SAVES/K,STARTTEST/S,LOADINGPIC/S,AITEST/K,AISPEED/N,
 *               SETTINGS/K,HISCORES/K,GAMEOVERTEST/K,KINGDOMTEST/S,OPTIONSTEST/S,HEROSCREENTEST/S,HOTSEAT/N,HOTSEATTEST/S,
 *               ADVTEST/K,CAMPAIGNTEST/S,CREDITSTEST/K
 *   DIR    the installed data (h2conv output): pal.bin ground.bin *.obj panel.bin mini.bin ...
 *          (default PROGDIR:data; the RTG build PROGDIR:data-rtg (PROGDIR:data when that is
 *          an RTG-only install of before, data/RTG), its sound and music from
 *          PROGDIR:data when data-rtg has none: both versions in one drawer share them)
 *   MAP    the original .MP2 map to play at once, without the front end
 *   MAPS, SAVES  the maps drawer and the saves drawer (default PROGDIR:maps, PROGDIR:saves)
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
 *          screenshots of the town, the build menu, the info and recruit dialogs; then a tour
 *          of its other buildings (castlescreen_tour: guild, tavern, marketplace, well,
 *          shipyard, thieves' guild, a hero hired) and the map with what changed
 *   MENUTEST  the front end and the file menu driven by a script (no mouse): new game, a
 *          turn, save, new game, load, the loaded state checked, memory before and after
 *   STARTTEST  start up to the main menu (startup timings, a screenshot), then quit
 *   LOADINGPIC  only write data/loading.bin (the loading picture; an installer step)
 *   AITEST  the computer players' turns by script with MAP (HERO: one attacks the human's hero,
 *          CASTLE: the human's castle, TURN: three turns as they come; see ai_test), screenshots
 *   AISPEED  how the computer players' heroes walk where the player sees them: 0 not shown,
 *          1..9 slow..fast, 10 jumping (fheroes2's AI speed; default: the settings' enemy_speed)
 *   SETTINGS  the settings file (settings.h; default PROGDIR:settings.txt), read at the start,
 *          written by System Options
 *   HISCORES  the high scores file (hiscore.h; default PROGDIR:highscores.txt)
 *   GAMEOVERTEST  the end of the game by script with MAP (WIN: the map's victory condition met,
 *          LOSE: a computer player and then the human player lose everything, BANISH: the human
 *          player's towns lost, eight days without one), screenshots of the dialogs, then the
 *          high scores (a name typed in) or the main menu, and quit
 *   KINGDOMTEST  the kingdom overview by script with MAP (heroes, towns, scrolling, a castle
 *          opened from it), screenshots
 *   OPTIONSTEST  System Options by script with MAP: every option clicked once, screenshots, the
 *          settings file written
 *   HEROSCREENTEST  the hero screens by script with MAP (hero_screen_test): the hero screen from
 *          the panel and its dialogs, the meeting, a level-up, the Arena, a dwelling's recruit
 *          dialog, the castle screen's hero portrait; screenshots
 *   HOTSEAT  with MAP: a hot seat game, the map's first n human colours play (2..6)
 *   HOTSEATTEST  the front end to a hot seat game on BROKENA by script (Multi-Player, Hot Seat,
 *          2 Players, two players swapped in the setup), the turn passed to the second player,
 *          a save, the computer players and the next day, the save loaded; every dialog and
 *          step a screenshot (hs_adventure)
 *   ADVTEST  with MAP (adv_test): SPELLS the adventure spells from the panel's book (View All
 *          zoomed, Dimension Door, View Mines, Visions, Identify Hero, Town Portal, Town Gate,
 *          Summon Boat), the adventure options, the puzzle, digging; BOATS the nearest boat
 *          boarded, a voyage, ashore, Summon Boat, a shipyard's boat; WORLD View All (zoomed);
 *          QINFO the right-click information (qi_test); screenshots
 *   CAMPAIGNTEST  a campaign by script (camp_test_init): New Game, Campaign Game, the original
 *          campaign, the choice (Roland: the time-limited video), the first scenario's screen
 *          (a bonus, the difficulty dialog), the scenario won by script (the computer players
 *          taken off the map), the second scenario's screen, Cancel, the won scenario's save
 *          loaded from Load Game / Campaign, the second scenario started; screenshots
 *   CREDITSTEST  the credits from the main menu by script (cr_hook): ALL every page held (a
 *          screenshot each, one of the first fade), then a key; CLICK the first page, then a
 *          click; the main menu again (a screenshot), quit
 * Videos (video.h, data/video/<NAME>.cdxl): the logos and the intro before the main menu (the Amiga
 * setting intro; not with the test switches), WIN.SMK / LOSE.SMK at the end of a game. The
 * shell variable HOMM2VIDEOTEST=<ms> limits each video to ms with screenshots (and plays the
 * intro with STARTTEST), HOMM2VIDEODIR=<drawer> reads them from <drawer>/video instead.
 * Started by the launcher (launch.c, the installed Heroes2) it signals the launcher once its
 * display shows the loading picture, so the launcher's screen with the same picture closes.
 * Hot seat (several human players): see hot_seat_turn. The FPS counter (the Amiga settings):
 * fpsmeter.h, a sprite in the copper lists.
 * Keys: cursors scroll, Space switches between the full panel and the mini panel (with
 * SPRITES: between the sprite panel and none), F toggles the panel off and on, E ends the
 * turn, C casts a spell, A the adventure options, P the puzzle, D digs, V the view world, Esc
 * quits (after asking).
 * Mouse: the arrow button at the panel's top right does what Space does; pushing the
 * pointer against a screen edge scrolls; the right button held shows the information of what
 * is under it (right_click). */
#include <devices/inputevent.h>
#include <dos/dos.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c2p.h"
#include "profile.h"
#include "../common/layout.h"
#include "../common/xform.h"
#include "../game/ground.h"
#include "../game/objinfo.h"
#include "../game/path.h"
#include "../game/route.h"
#include "../game/world.h"
#include "advscreen.h"
#include "assets.h"
#include "audio.h"
#include "cdmusic.h"
#include "blit.h"
#include "display.h"
#include "video.h"
#include "../game/action.h"
#include "../game/advmap.h"
#include "../game/advspell.h"
#include "../game/campaign.h"
#include "../game/ai.h"
#include "../game/fight.h"
#include "../game/fog.h"
#include "../game/townrules.h"
#include "../game/gameover.h"
#include "../game/heroinfo.h"
#include "../game/mageguild.h"
#include "../game/mapinfo.h"
#include "../game/save.h"
#include "../game/qinfo.h"
#include "battlegfx.h"
#include "battlescreen.h"
#include "castlescreen.h"
#include "credits.h"
#include "dialog.h"
#include "fogdraw.h"
#include "fpsmeter.h"
#include "fscreen.h"
#include "gamefiles.h"
#include "heroscreen.h"
#include "heroview.h"
#include "campaignscreen.h"
#include "hiscore.h"
#include "kingdomscreen.h"
#include "menuscreen.h"
#include "optionscreen.h"
#include "panelinfo.h"
#include "panellist.h"
#include "text.h"
#include "mapcomp.h"
#include "pointer.h"
#include "quickinfo.h"
#include "recruitdlg.h"
#include "ring.h"
#include "settings.h"
#include "sprpanel.h"
#include "../common/version.h"

H2_VERSTAG("Heroes2.game");

unsigned monster_mons32_index(unsigned id); /* monster.h, whose RES_* clash with panelinfo.h's */

/* libnix swaps to a stack this big at startup, whatever the shell gave us. */
unsigned long __stack = 65536;

enum { M_PANEL, M_MINI, M_FULL, M_SPRITE };
static const UWORD band_px[4] = { 320, 452, 480, 480 }; /* screen lines of map per mode */

#define SCREEN_W 640
#define SCREEN_H 480
#define COP_WORDS 1024
#define EARLY_DDFSTRT (disp.early_ddfstrt) /* one 64-pixel block before the left edge, for fine scrolling */
#define EARLY_DDFSTOP (disp.early_ddfstop)
#define MAX_EVENTS 8
#define ANIM_FRAMES 12 /* map animation tick: 240 ms at 50 Hz (the original: 250 ms) */
/* The tick's period in frames by the Amiga settings' animation (settings.h ANIMD_*): ANIM_FRAMES,
 * twice that, 0 none (the colours cycle every ANIM_FRAMES all the same). */
static UWORD anim_frames = ANIM_FRAMES;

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
static AGA_ONLY int back;
static UWORD color0_hi, color0_lo;

/* Colour cycling (water, lava): palette entries 1..17 hold the original's four cycling
 * ranges in order (see quant.h); each tick rotates them as the original does. */
static const UBYTE cycle_sets[4][3] = { { 1, 4, 0 }, { 5, 4, 0 }, { 9, 5, 1 }, { 14, 4, 0 } }; /* slot, length, forward */
static UBYTE cycle_rgb[18][3];
static UWORD cycle_hi[18], cycle_lo[18];
static ULONG anim_tick, frame_no, cycle_step;
static BOOL anim_pending; /* the animation tick is due (it waits for a frame with room) */
static UWORD anim_waited;  /* frames it waited */
#define ANIM_WAIT_MAX 3
#define ANIM_ROOM_US 5000   /* of the frame used before it: it takes about 12 ms when nothing was made ahead */
#define PANEL_FIELDS_PER_FRAME 1
#define PANEL_ROOM_US 8000

#ifdef H2_RTG
/* RTG: the original palette's cycling ranges rotated in the card's palette (the same order and
 * directions as the AGA slots: q_cycle_sets in src/conv/quant.c). */
static const UBYTE rtg_cycle[4][3] = { { 214, 4, 0 }, { 218, 4, 0 }, { 231, 5, 1 }, { 238, 4, 0 } };
static void cycle_colours(ULONG step)
{
    static UBYTE cp[768];
    int s, id;
    CopyMem((APTR)(pal + 214 * 3), cp + 214 * 3, (241 - 214 + 1) * 3); /* (the entries between the ranges as they are) */
    for (s = 0; s < 4; s++) {
        UWORD start = rtg_cycle[s][0], len = rtg_cycle[s][1], last = (UWORD)(len - 1);
        for (id = 0; id < len; id++) {
            UWORD src = rtg_cycle[s][2] ? (UWORD)((id + step) % len) : (UWORD)(last - ((step + last - id) % len));
            cp[(start + id) * 3] = pal[(start + src) * 3];
            cp[(start + id) * 3 + 1] = pal[(start + src) * 3 + 1];
            cp[(start + id) * 3 + 2] = pal[(start + src) * 3 + 2];
        }
    }
    (void)cycle_sets, (void)cycle_rgb, (void)cycle_hi, (void)cycle_lo;
    display_palette_range(cp, 214, 241 - 214 + 1);
}
#else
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
#endif

/* The window of the map held in the ring: [c0, c0 + RING_PX) x [r0, r0 + RING_ROWS). */
static LONG c0, r0;

typedef struct {
    ULONG strips, blits, us, worst_us, frames, late;
    ULONG ticks, anim_tiles, anim_us, anim_worst_us;
    ULONG prefetched, prefetch_us; /* composed ahead in the frames' spare time */
    ULONG prepared;                /* animated tiles composed ahead for the next tick */
    ULONG steps_ahead;             /* walking heroes' frames whose tiles were composed ahead */
    ULONG modal_late;              /* late frames that showed a dialog (waiting for the player): not in late */
} Stats;
static Stats stats;
/* The time dialogs waited for the player (run_dialog), and how many: frame() leaves it out of
 * its work time. */
static ULONG modal_us, modal_n;
static BOOL panel_pending; /* update_panel is due (put off by a frame with a hero's step) */
static void update_panel(void);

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
 * strips are drawn before they scroll into sight. Columns are tile-aligned 32 pixels wide:
 * whole longwords, half the chip RAM accesses of 16-pixel (word) columns; the window's 64
 * pixels more than the view leave 1..32 of them on the right, 32..63 on the left. */
#define COL_STEP 32
#define PREFETCH_UNTIL_US 12000 /* of the frame's 20 ms: a compose (prefetch, fill_step) that starts then still fits */
/* A walking hero's next frame: one tile at a time (a few ms at most), the most useful spare time
 * work (without it the step's frame composes them itself, and is late). */
#define PREFETCH_STEP_UNTIL_US 14000
static LONG want_c0(LONG vx) { return floor_div(vx, COL_STEP) * COL_STEP - 32; }
/* The rows: half the slack above the view, half below (a band shorter than the ring leaves
 * many: the strips there have time to be drawn in pieces, see follow), at least 16. Without
 * spare time work (STILL) or with blitted strips 16, as the strips are drawn at once anyway. */
static LONG want_r0(LONG vy, int mode)
{
    LONG m = still || blit_strips ? 16 : ((RING_ROWS - (LONG)band_px[mode]) / 2) & ~15L;
    return floor_div(vy, 16) * 16 - (m > 16 ? m : 16);
}

static LONG pend_y0, pend_y1, pend_x, pend_xe;
static LONG tpend_y0, tpend_y1, tpend_x, tpend_xe;

/* Bring the ring window to the view, one strip at a time. A row strip the view does not show
 * yet (the window has rows to spare above and below the view) joins the pending rows (fill)
 * instead: drawn in spare time (fill_step), or as soon as the view comes to it (fill_ensure). */
static void follow(LONG vx, LONG vy, int mode)
{
    LONG wc = want_c0(vx), wr = want_r0(vy, mode);
    while (c0 < wc) {
        strip(c0 + RING_PX, r0, c0 + RING_PX + COL_STEP, r0 + RING_ROWS);
        c0 += COL_STEP;
    }
    while (c0 > wc) {
        c0 -= COL_STEP;
        strip(c0, r0, c0 + COL_STEP, r0 + RING_ROWS);
    }
    while (r0 < wr) {
        LONG y = r0 + RING_ROWS;
        if (blit_strips || still || (pend_y0 < pend_y1 && pend_y1 != y)) /* (still: no spare time work) */
            strip(c0, y, c0 + RING_PX, y + 16);
        else if (pend_y0 < pend_y1)
            pend_y1 = y + 16; /* (below the pending rows) */
        else
            pend_y0 = y, pend_y1 = y + 16, pend_x = c0, pend_xe = c0 + RING_PX;
        r0 += 16;
    }
    while (r0 > wr) {
        r0 -= 16;
        if (blit_strips || still || (tpend_y0 < tpend_y1 && tpend_y0 != r0 + 16))
            strip(c0, r0, c0 + RING_PX, r0 + 16);
        else if (tpend_y0 < tpend_y1)
            tpend_y0 = r0; /* (above the pending rows) */
        else
            tpend_y0 = r0, tpend_y1 = r0 + 16, tpend_x = c0, tpend_xe = c0 + RING_PX;
    }
}

/* Filling the ring: what the view shows (and a 16-row strip more) at once, the rows below
 * it in spare time (fill_step), or as soon as the view needs them (fill_ensure). pend_y0..
 * pend_y1: the rows not drawn yet below the view, over the window's columns; pend_x: how far
 * the 16-row band at pend_y0 is drawn, pend_xe its end. tpend_*: the same above the view (and
 * follow's strips when it moves up), drawn from their bottom band up. */

static void fill(LONG vx, LONG vy, int mode)
{
    LONG split;
    c0 = want_c0(vx);
    r0 = want_r0(vy, mode);
    LONG top = blit_strips ? r0 : floor_div(vy, 16) * 16; /* (the rows above the view: later too) */
    split = blit_strips ? r0 + RING_ROWS : (floor_div(vy + band_px[mode] - 1, 16) + 1) * 16;
    if (split > r0 + RING_ROWS)
        split = r0 + RING_ROWS;
    comp_use_layers(FALSE); /* (prefetch makes them later, where movers are) */
    ring_put_all(!blit_strips);
    strip(c0, top, c0 + RING_PX, split);
    ring_put_all(FALSE);
    comp_use_layers(TRUE);
    pend_y0 = split, pend_y1 = r0 + RING_ROWS;
    pend_x = c0, pend_xe = c0 + RING_PX;
    tpend_y0 = r0, tpend_y1 = top;
    tpend_x = c0, tpend_xe = c0 + RING_PX;
}

/* The next piece of the pending rows (a tile's width of the band, 16 rows: the bands stay as
 * they are when follow adds rows); FALSE: none left. */
static BOOL fill_piece(void)
{
    LONG y1, x;
    if (pend_y0 < r0) /* the window moved down: those rows went, the band is another */
        pend_y0 = r0, pend_x = c0, pend_xe = c0 + RING_PX;
    if (pend_y1 > r0 + RING_ROWS)
        pend_y1 = r0 + RING_ROWS; /* moved up: those rows went */
    if (pend_y0 >= pend_y1)
        return FALSE;
    y1 = pend_y0 + 16;
    if (y1 > pend_y1)
        y1 = pend_y1;
    x = pend_x > c0 ? pend_x : c0; /* columns left of the window went; follow drew new ones */
    if (x >= pend_xe || x >= c0 + RING_PX) { /* this band is done: the next */
        pend_y0 = y1;
        pend_x = c0, pend_xe = c0 + RING_PX;
        return pend_y0 < pend_y1;
    }
    strip(x, pend_y0, x + COL_STEP, y1);
    pend_x = x + COL_STEP;
    return TRUE;
}

/* The next piece of the pending rows above the view (the 16-row band at their bottom); FALSE:
 * none. */
static BOOL fill_piece_top(void)
{
    LONG y0, x;
    if (tpend_y0 < r0)
        tpend_y0 = r0; /* the window moved down: those rows went */
    if (tpend_y1 > r0 + RING_ROWS) /* moved up: those went, the band is another */
        tpend_y1 = r0 + RING_ROWS, tpend_x = c0, tpend_xe = c0 + RING_PX;
    if (tpend_y0 >= tpend_y1)
        return FALSE;
    y0 = tpend_y1 - 16;
    if (y0 < tpend_y0)
        y0 = tpend_y0;
    x = tpend_x > c0 ? tpend_x : c0;
    if (x >= tpend_xe || x >= c0 + RING_PX) { /* this band is done: the one above */
        tpend_y1 = y0;
        tpend_x = c0, tpend_xe = c0 + RING_PX;
        return tpend_y0 < tpend_y1;
    }
    strip(x, y0, x + COL_STEP, tpend_y1);
    tpend_x = x + COL_STEP;
    return TRUE;
}

static BOOL fill_pending(void)
{
    return pend_y0 < pend_y1 || tpend_y0 < tpend_y1;
}

/* The rows the view shows at (vy, mode) drawn, if any are pending. */
static void fill_ensure(LONG vy, int mode)
{
    while (pend_y0 < pend_y1 && pend_y0 < vy + band_px[mode] && fill_piece())
        ;
    while (tpend_y0 < tpend_y1 && tpend_y1 > vy && fill_piece_top())
        ;
}

static void fill_step(ULONG t0, ULONG before)
{
    while (pend_y0 < pend_y1 && us_since(t0) < PREFETCH_UNTIL_US && display_frames() == before && fill_piece())
        ;
    while (tpend_y0 < tpend_y1 && us_since(t0) < PREFETCH_UNTIL_US && display_frames() == before && fill_piece_top())
        ;
}

/* ---------------------------------------------------------------- copper */

/* Mid-screen copper work, emitted in beam order. */
typedef struct {
    UWORD line, hpos, kind, arg;
} Event;
enum { E_WRAP, E_PANEL, E_BAND };

static AGA_ONLY void build(UWORD *list, int field, LONG vx, LONG vy, int mode)
{
    BOOL sprites = mode == M_SPRITE;
    /* First fetched pixel, 64-pixel aligned. With fine scrolling the fetch starts one block
     * left of the screen and the delay d brings pixel vx to the left edge; the sprite panel
     * needs the standard fetch, so there vx itself is 64-pixel aligned and d is 0. */
    LONG q = sprites ? vx : floor_div(vx - 1, 64) * 64;
    UWORD d = (UWORD)(sprites ? 0 : q + 64 - vx);
    ULONG a0 = ring_addr(q, vy + DISP_ROW0(field)), iw;
    UWORD lines = band_px[mode] / DISP_ROWS, n;
    const Panel *pn = mode == M_PANEL ? &panel : mode == M_MINI ? &mini : NULL;
    Event ev[MAX_EVENTS];
    int nev = 0, i, j, p;
    Cop c;

    cop_init(&c, list, COP_WORDS);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    cop_move(&c, R_BPLCON1, display_bplcon1(d));
    cop_move(&c, R_BPLCON2, 0x0224);
    /* Colour 0 (border and the blank line) is reloaded every frame: something in the OS
     * resets it while the display is taken over. */
    cop_move(&c, R_BPLCON3, DISP_BPLCON3);
    cop_move(&c, R_COLOR, color0_hi);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_hi[p]);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3 | 0x0200);
    cop_move(&c, R_COLOR, color0_lo);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_lo[p]);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3);
    /* sprite colours from 240: pointer 249..251, sprite panel 241..255; the FPS counter's bank
     * for the sprites of its parity (fpsmeter.h) */
    cop_move(&c, R_BPLCON4, sprites ? 0x00FF : fps_bplcon4());
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, sprites ? DISP_DDFSTRT : EARLY_DDFSTRT);
    cop_move(&c, R_DDFSTOP, sprites ? DISP_DDFSTOP : EARLY_DDFSTOP);
    cop_move(&c, R_BPL1MOD, DISP_MOD(RING_W, RING_W)); /* interlace: skip the other field's row */
    cop_move(&c, R_BPL2MOD, DISP_MOD(RING_W, RING_W));
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, ring.plane[p] + a0);
    for (n = 0; n < 8; n++)
        cop_ptr(&c, R_SPRPT + 4 * n,
                sprites ? (n < SPR_PANEL_SPRITES ? sprpanel_sprite(n, field) : null_sprite)
                        : have_pointer && pointer_sprite(n, field) ? pointer_sprite(n, field)
                        : n == FPS_SPRITE && fps_sprite(field) ? fps_sprite(field) : null_sprite);
    if (sprites)
        sprpanel_band_colours(&c, 0);

    /* The line that crosses the end of the ring reads on into the guard; after it the
     * pointers go back by RING_N. Only the low words change (see ring.h). The write must
     * fall between the line's last fetch and the next line's first. */
    iw = (RING_N - a0 + DISP_ROWS * RING_W - 1) / (DISP_ROWS * RING_W);
    if (iw < lines) {
        Event e = { (UWORD)(sprites ? iw : iw - 1), (UWORD)(sprites ? 0x06 : disp.wrap_hpos), E_WRAP, 0 };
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
                cop_move(&c, R_BPLPT + 4 * p + 2, (UWORD)(ULONG)(ring.plane[p] + a0 + iw * DISP_ROWS * RING_W - RING_N));
            break;
        case E_PANEL:
            /* One blank line between map and panel gives the copper time to switch. */
            cop_move(&c, R_BPLCON0, DISP_BPLCON0_OFF);
            cop_move(&c, R_BPLCON1, DISP_BPLCON1);
            for (p = 0; p < 8; p++)
                cop_ptr(&c, R_BPLPT + 4 * p, pn->plane[p] + (DISP_ROWS + DISP_ROW0(field)) * RING_W);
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

#ifdef H2_RTG
/* RTG: what the card shows (the view at shown_vx, shown_vy in shown_mode), and the panels' rectangles
 * changed since they were written (panel_changed). */
static LONG shown_vx, shown_vy;
static int shown_mode = -1;
static ULONG shown_epoch; /* display_claim's: another screen since then, all is written again */
static WORD pd[2][4]; /* per panel x0, y0, x1, y1 (plane pixels), x0 >= x1: none */

void panel_changed(const UBYTE *plane0, WORD x, WORD y, WORD w, WORD h)
{
    int k = plane0 == panel.plane[0] ? 0 : plane0 == mini.plane[0] ? 1 : -1;
    WORD *d;
    if (k < 0 || w <= 0 || h <= 0)
        return;
    d = pd[k];
    if (d[0] >= d[2])
        d[0] = x, d[1] = y, d[2] = (WORD)(x + w), d[3] = (WORD)(y + h);
    else {
        if (x < d[0]) d[0] = x;
        if (y < d[1]) d[1] = y;
        if (x + w > d[2]) d[2] = (WORD)(x + w);
        if (y + h > d[3]) d[3] = (WORD)(y + h);
    }
}

/* The panel's rows y0..y1 (from row 1: row 0 is the blank line under the map, as on AGA) and
 * columns x0..x1 (screen pixels) to the screen below the map band. */
static void panel_write(const Panel *pn, WORD band, WORD x0, WORD y0, WORD x1, WORD y1)
{
    if (y0 < 1)
        y0 = 1;
    if (y1 > (WORD)pn->h)
        y1 = (WORD)pn->h;
    if (y1 > SCREEN_H - band)
        y1 = (WORD)(SCREEN_H - band);
    if (x0 < 0)
        x0 = 0;
    if (x1 > SCREEN_W)
        x1 = SCREEN_W;
    if (x0 < x1 && y0 < y1)
        display_write(pn->plane[0] + (ULONG)y0 * RING_PX + UI_PANEL_PLANE_X + x0, RING_PX, x0, (WORD)(band + y0),
                      (WORD)(x1 - x0), (WORD)(y1 - y0));
}

static void show(LONG vx, LONG vy, int mode)
{
    WORD band = (WORD)band_px[mode];
    const Panel *pn = mode == M_PANEL ? &panel : mode == M_MINI ? &mini : NULL;
    int k = mode == M_PANEL ? 0 : mode == M_MINI ? 1 : -1;
    LONG dx = vx - shown_vx, dy = vy - shown_vy;
    fill_ensure(vy, mode); /* the rows below the view after a fill, if it shows them now */
    if (shown_epoch != display_epoch()) {
        shown_mode = -1;
        shown_epoch = display_claim();
    }
    if (mode != shown_mode || dx >= SCREEN_W || -dx >= SCREEN_W || dy >= band || -dy >= band) {
        ring_to_screen(&ring, vx, vy, 0, 0, SCREEN_W, band);
        ring.ndirty = 0;
        if (pn) {
            static UBYTE black[SCREEN_W];
            display_write(black, 0, 0, band, SCREEN_W, 1); /* the line between map and panel */
            panel_write(pn, band, 0, 0, SCREEN_W, (WORD)pn->h);
            pd[k][0] = pd[k][2] = 0;
        }
    } else {
        if (dx || dy) { /* the card moves the picture; the strips that come into view from the ring */
            display_scroll((WORD)dx, (WORD)dy, 0, 0, SCREEN_W, band);
            if (dx > 0)
                ring_to_screen(&ring, vx + SCREEN_W - dx, vy, (WORD)(SCREEN_W - dx), 0, (WORD)dx, band);
            else if (dx < 0)
                ring_to_screen(&ring, vx, vy, 0, 0, (WORD)-dx, band);
            if (dy > 0)
                ring_to_screen(&ring, vx, vy + band - dy, 0, (WORD)(band - dy), SCREEN_W, (WORD)dy);
            else if (dy < 0)
                ring_to_screen(&ring, vx, vy, 0, 0, SCREEN_W, (WORD)-dy);
        }
        ring_flush(&ring, vx, vy, SCREEN_W, band);
        if (pn && pd[k][0] < pd[k][2]) {
            panel_write(pn, band, (WORD)(pd[k][0] - UI_PANEL_PLANE_X), pd[k][1], (WORD)(pd[k][2] - UI_PANEL_PLANE_X), pd[k][3]);
            pd[k][0] = pd[k][2] = 0;
        }
    }
    shown_vx = vx, shown_vy = vy, shown_mode = mode;
    display_pointer_show(have_pointer);
    display_pointer_update();
}

#else
static void show(LONG vx, LONG vy, int mode)
{
    fill_ensure(vy, mode); /* the rows below the view after a fill, if it shows them now */
    back ^= 1;
    build(lists[back][0], 0, vx, vy, mode);
    if (DISP_ROWS > 1)
        build(lists[back][1], 1, vx, vy, mode);
    display_show(lists[back][0], lists[back][1]);
}
#endif

/* ---------------------------------------------------------------- loading */

#ifdef H2_RTG
/* RTG: chunky, RING_PX bytes per row, in fast RAM (plane[0]; the other planes the same). */
static BOOL load_panel(const char *dir, const char *name, Panel *pn)
{
    ULONG len;
    UBYTE *f = load_data(dir, name, &len, MEMF_ANY), *m;
    int p;
    if (!f)
        return FALSE;
    pn->h = (UWORD)((f[6] << 8) | f[7]);
    if (memcmp(f, "H2PN", 4) || ((f[4] << 8) | f[5]) != RING_PX || len < 8 + (ULONG)RING_PX * pn->h) {
        Printf("%s: not a %ld-pixel chunky panel\n", (ULONG)name, (LONG)RING_PX);
        FreeVec(f);
        return FALSE;
    }
    pn->size = (ULONG)RING_PX * pn->h;
    if (!(m = AllocMem(pn->size, MEMF_ANY))) {
        FreeVec(f);
        return FALSE;
    }
    CopyMem(f + 8, m, pn->size);
    for (p = 0; p < 8; p++)
        pn->plane[p] = m;
    FreeVec(f);
    return TRUE;
}
#else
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
#endif

/* The whole map in the panel's radar box: each tile's ground colour. */
static Fog fog;
static World world;
static LONG view_x, view_y; /* where the view is: dialogs sit on it */
static int view_mode;
static BOOL auto_dialogs;   /* test rig: dialogs answer themselves (Yes / OK) */
static const char *sphinx_answer; /* test rig: what it types for the Sphinx (NULL: nothing) */
static BOOL hide_map;       /* hot seat: between two players' turns the fog covers everything,
                             * the radar and the panel's lists are empty */

enum { RX = 64 + 16, RY = 16, RW = 144, RH = 144 };

/* The radar pixels of map tiles tx0..tx1 x ty0..ty1: per radar row the colours of its map
 * tiles (each tile once), 16 pixels turned to plane words at a time (one chip RAM write per
 * plane and word); a row that shows the same map row as the one before (maps smaller than
 * the radar) writes the same words again. */
#ifdef H2_RTG
static void draw_radar_area(Panel *pn, LONG tx0, LONG ty0, LONG tx1, LONG ty1)
{
    static UWORD col[RW];
    static LONG col_w;
    int u, v, u0, u1, v0, v1;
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
    if (col_w != map_w) {
        for (u = 0; u < RW; u++)
            col[u] = (UWORD)(u * map_w / RW);
        col_w = map_w;
    }
    for (v = v0; v < v1; v++) {
        LONG row = (LONG)(v * map_h / RH) * map_w;
        const UBYTE *fb = fog.bits ? fog.bits + row : NULL;
        const SceneTile *sc = scene + row;
        UBYTE fbit = (UBYTE)FOG_BIT(world.human), *d = pn->plane[0] + (ULONG)(RY + v) * RING_PX + RX;
        for (u = u0; u < u1; u++) {
            LONG t = col[u];
            d[u] = hide_map || (fb && (fb[t] & fbit)) ? 0 : ground_colour[sc[t].variant & TILE_INDEX];
        }
    }
    panel_changed(pn->plane[0], (WORD)(RX + u0), (WORD)(RY + v0), (WORD)(u1 - u0), (WORD)(v1 - v0));
}
#else
static void draw_radar_area(Panel *pn, LONG tx0, LONG ty0, LONG tx1, LONG ty1)
{
    static UWORD col[RW];
    static LONG col_w;
    static UBYTE ck[RW];
    static UWORD pw[RW / 16 + 1][8];
    int u, v, p, u0, u1, v0, v1;
    LONG last_row = -1;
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
    if (col_w != map_w) { /* the map column of each radar column, once (no divisions per pixel) */
        for (u = 0; u < RW; u++)
            col[u] = (UWORD)(u * map_w / RW);
        col_w = map_w;
    }
    /* whole words (RX is a multiple of 16, RW of 16 too) */
    u0 &= ~15;
    u1 = (u1 + 15) & ~15;
    if (u1 > RW)
        u1 = RW;
    for (v = v0; v < v1; v++) {
        LONG row = (LONG)(v * map_h / RH) * map_w;
        UWORD *o = (UWORD *)NULL;
        ULONG o0 = (ULONG)(RY + v) * RING_W + (RX >> 3) + (u0 >> 3);
        int g, ng = (u1 - u0) >> 4;
        if (row != last_row) {
            const UBYTE *fb = fog.bits ? fog.bits + row : NULL;
            const SceneTile *sc = scene + row;
            UBYTE fbit = (UBYTE)FOG_BIT(world.human), c = 0;
            LONG last = -1;
            for (u = u0; u < u1; u++) {
                LONG t = col[u];
                if (t != last) {
                    last = t;
                    c = hide_map || (fb && (fb[t] & fbit)) ? 0 : ground_colour[sc[t].variant & TILE_INDEX];
                }
                ck[u] = c;
            }
            for (g = 0; g < ng; g++) {
                UBYTE a[8], b[8];
                c2p8(ck + u0 + g * 16, a); /* c2p.h */
                c2p8(ck + u0 + g * 16 + 8, b);
                for (p = 0; p < 8; p++)
                    pw[g][p] = (UWORD)(a[p] << 8 | b[p]);
            }
            last_row = row;
        }
        for (p = 0; p < 8; p++) { /* (chip RAM: longwords where aligned, half the writes) */
            o = (UWORD *)(pn->plane[p] + o0);
            g = 0;
            if (((ULONG)o & 2) && g < ng)
                o[g] = pw[g][p], g++;
            for (; g + 1 < ng; g += 2)
                *(ULONG *)(o + g) = (ULONG)pw[g][p] << 16 | pw[g + 1][p];
            if (g < ng)
                o[g] = pw[g][p];
        }
    }
}
#endif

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
/* After the monsters: the boats and the mine guardians (extras_sync, in the boats section). */
#define EXTRA_MOVERS 48
static UWORD extra_base = HERO_MOVERS; /* the first of them */
static void extra_mover(UWORD k, ULONG anim, Mover *m);
static UWORD *marks;  /* per tile: route mark sprite id + 1 */
static int sel = -1;  /* the selected hero */
static int sel_castle = -1;
static ULONG hero_clock;

/* A walking hero's next frame, composed ahead in the frame between two steps (prefetch):
 * the mover it will be, valid for the tick it was made in. */
static Mover step_pred[MAX_HEROES];
static ULONG step_tick[MAX_HEROES];
static BOOL step_on[MAX_HEROES];
/* The same for the monsters' next idle frames (prefetch_monsters), per monster mover. */
static Mover *mon_pred;
static ULONG *mon_ptick;
static UBYTE *mon_pon;

#ifdef RING_VERIFY
static ULONG verify_bad, verify_tiles, verify_cbad; /* test build: the ring against the composites after box puts */
#endif

/* Tiles uncovered by the fog wait here and are put a few per frame (a step can uncover a
 * few dozen; all at once would not fit into the frame). */
#define FOG_QUEUE 512
#define FOG_PER_FRAME 6
static ULONG fog_queue[FOG_QUEUE];
static UWORD fog_q_head, fog_q_len;

static BOOL ring_shaded; /* dd_shade: the ring is not what the composites say */

/* Is tile (tx, ty) waiting in the fog queue (its composite may be newer than the ring)? */
static BOOL fog_queued(LONG tx, LONG ty)
{
    ULONG t = (ULONG)ty * map_w + tx;
    UWORD k;
    for (k = 0; k < fog_q_len; k++)
        if (fog_queue[(fog_q_head + k) % FOG_QUEUE] == t)
            return TRUE;
    return FALSE;
}

/* Put tile (tx, ty)'s composite c: only within box (map pixels) when the tile's composite
 * (ready before the change, so the ring shows it) changed only there. */
static void put_tile(LONG tx, LONG ty, const ULONG *c, const RClip *win, const RClip *box)
{
    if (box && ((fog_q_len && fog_queued(tx, ty)) || ring_shaded))
        box = NULL; /* composed with the new fog ahead of its turn, or the ring shaded (dd_shade): all of it */
    if (box)
        ring_put_comp_box(&ring, tx, ty, c, win, box);
    else
        ring_put_comp(&ring, tx, ty, c, win);
#ifdef RING_VERIFY
    if (box) {
        verify_tiles++; /* (checked at the frame's end: one change can take several puts) */
    }
#endif
}

/* redraw_tiles for mover i's change into step_pred[i]: the composites made ahead go in (box:
 * the pixels that changed, NULL: all of the tiles). */
static void redraw_step_tiles(UWORD i, LONG tx0, LONG ty0, LONG tx1, LONG ty1, const RClip *box)
{
    RClip win = { (WORD)c0, (WORD)r0, (WORD)(c0 + RING_PX), (WORD)(r0 + RING_ROWS) };
    LONG tx, ty;
    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++) {
            BOOL ready;
            if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
                continue;
            if ((tx + 1) * TILE <= win.x0 || tx * TILE >= win.x1 || (ty + 1) * TILE <= win.y0 || ty * TILE >= win.y1) {
                comp_dirty(tx, ty); /* outside the ring: its composite (if kept) is out of date */
                continue;
            }
            ready = box && comp_ready(tx, ty);
            comp_take_step_box(tx, ty, i, box); /* (not made ahead: box's rows composed now) */
            put_tile(tx, ty, comp_get(tx, ty), &win, ready ? box : NULL);
        }
}

/* Put tiles tx0..tx1 x ty0..ty1 again from their composites (those in the ring window); box as
 * for redraw_step_tiles. */
static void redraw_tiles_box(LONG tx0, LONG ty0, LONG tx1, LONG ty1, const RClip *box)
{
    RClip win = { (WORD)c0, (WORD)r0, (WORD)(c0 + RING_PX), (WORD)(r0 + RING_ROWS) };
    LONG tx, ty;
    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++) {
            BOOL ready;
            if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
                continue;
            if ((tx + 1) * TILE <= win.x0 || tx * TILE >= win.x1 || (ty + 1) * TILE <= win.y0 || ty * TILE >= win.y1) {
                comp_dirty(tx, ty); /* outside the ring: its composite (if kept) is out of date */
                continue;
            }
            ready = box && comp_ready(tx, ty);
            comp_redo_box(tx, ty, ready ? box : NULL); /* (box's rows now, or all of it when it is asked for) */
            if (!comp_fogged(tx, ty)) /* under the fog all over it looks the same */
                put_tile(tx, ty, comp_get(tx, ty), &win, ready ? box : NULL);
        }
}

static void redraw_tiles(LONG tx0, LONG ty0, LONG tx1, LONG ty1)
{
    redraw_tiles_box(tx0, ty0, tx1, ty1, NULL);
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

static void queue_tile(LONG tx, LONG ty, UWORD old_dir)
{
    comp_fog_changed(tx, ty, old_dir); /* nothing composed ahead with the old fog is used meanwhile */
    if (fog_q_len < FOG_QUEUE) {
        fog_queue[(fog_q_head + fog_q_len) % FOG_QUEUE] = (ULONG)ty * map_w + tx;
        fog_q_len++;
    } else
        redraw_tiles(tx, ty, tx, ty);
}

/* (at most FOG_PER_FRAME tiles, and while the frame is younger than FOG_UNTIL_US since t0: at
 * least one) */
#define FOG_UNTIL_US 8000
static void drain_fog_queue(ULONG t0)
{
    RClip win = { (WORD)c0, (WORD)r0, (WORD)(c0 + RING_PX), (WORD)(r0 + RING_ROWS) };
    int n;
    for (n = 0; n < FOG_PER_FRAME && fog_q_len && (!n || us_since(t0) < FOG_UNTIL_US); n++) {
        ULONG t = fog_queue[fog_q_head];
        LONG tx = (LONG)(t % map_w), ty = (LONG)(t / map_w);
        fog_q_head = (UWORD)((fog_q_head + 1) % FOG_QUEUE);
        fog_q_len--;
        /* marked when queued (queue_tile), mostly composed ahead since (prefetch): put it */
        if ((tx + 1) * TILE > win.x0 && tx * TILE < win.x1 && (ty + 1) * TILE > win.y0 && ty * TILE < win.y1)
            ring_put_comp(&ring, tx, ty, comp_get(tx, ty), &win);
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
                    queue_tile(mx, my, before[ty * n + tx]);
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
    Mover old = movers[i];
    comp_mover_tiles(&movers[i], &a0, &b0, &a1, &b1);
    if (i < HERO_MOVERS)
        put_hero_mover(i, anim_tick);
    else if (i >= extra_base)
        extra_mover((UWORD)(i - extra_base), anim_tick, &movers[i]);
    else
        monster_mover((UWORD)(i - HERO_MOVERS), anim_tick, &movers[i]);
    if (i >= HERO_MOVERS && i < extra_base && mon_pon && mon_pon[i - HERO_MOVERS]) { /* a monster's next frame */
        UWORD k = (UWORD)(i - HERO_MOVERS);
        BOOL hit = mon_ptick[k] == anim_tick && comp_mover_same(&mon_pred[k], &movers[i]);
        mon_pon[k] = 0;
        if (hit && comp_mover_changed_tiles(&old, &movers[i], &c, &d, &e, &f)) {
            RClip box;
            redraw_step_tiles(i, c, d, e, f, comp_mover_changed_box(&old, &movers[i], &box) ? &box : NULL);
            return;
        }
    }
    if (i < HERO_MOVERS && step_on[i]) {
        BOOL hit = step_tick[i] == anim_tick && comp_mover_same(&step_pred[i], &movers[i]);
        step_on[i] = FALSE;
        if (hit && comp_mover_changed_tiles(&old, &movers[i], &c, &d, &e, &f)) {
            RClip box;
            BOOL in_box = comp_mover_changed_box(&old, &movers[i], &box);
            if (movers[i].tx != otx || movers[i].ty != oty)
                comp_mover_moved(i, otx, oty);
            redraw_step_tiles(i, c, d, e, f, in_box ? &box : NULL); /* as predicted: composed ahead */
            stats.steps_ahead++;
            return;
        }
    }
    if (!memcmp(&old, &movers[i], sizeof old))
        return; /* the same frame as before (a monster's idle sequence holds some): nothing to draw */
    if (movers[i].tx != otx || movers[i].ty != oty)
        comp_mover_moved(i, otx, oty);
    else if (comp_mover_changed_tiles(&old, &movers[i], &c, &d, &e, &f)) {
        RClip box;
        /* only the pieces that changed (a flag waving: its tiles, its pixels) */
        redraw_tiles_box(c, d, e, f, comp_mover_changed_box(&old, &movers[i], &box) ? &box : NULL);
        return;
    }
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

/* Redraw the tiles of mark id (sprite id + 1) on tile t: placed as compose_marks does, it
 * reaches a little into the neighbours. */
static void redraw_mark(ULONG t, UWORD id)
{
    LONG x = (LONG)(t % map_w), y = (LONG)(t / map_w);
    const SpriteRec *r;
    LONG px, py;
    if (!id) {
        redraw_tiles(x - 1, y - 1, x + 1, y + 1);
        return;
    }
    r = &sprites[id - 1];
    px = x * TILE + r->ox - 12, py = y * TILE + r->oy + 2;
    {
        RClip box = { (WORD)px, (WORD)py, (WORD)(px + r->w), (WORD)(py + r->h) }; /* only the mark's pixels change */
        redraw_tiles_box(floor_div(px, TILE), floor_div(py, TILE), floor_div(px + (LONG)r->w - 1, TILE),
                         floor_div(py + (LONG)r->h - 1, TILE), &box);
    }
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
            redraw_mark(old_tiles[k], old_ids[k]);
    for (k = 0; k < nmarked; k++) {
        UWORD j;
        BOOL same = FALSE;
        for (j = 0; j < nold && !same; j++)
            same = old_tiles[j] == mark_tiles[k] && old_ids[j] == mark_ids[k];
        if (!same)
            redraw_mark(mark_tiles[k], mark_ids[k]);
    }
}

static void open_hero_screen(int i);
static ULONG stopped_at; /* when a hero last stopped (stop_hero; the route log) */

/* Click on map tile (tx, ty): select a hero, plan a route, or start walking it. */
static void map_click(LONG tx, LONG ty)
{
    LONG ti = ty * map_w + tx;
    Hero *h;
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    if (world.hero_at[ti]) {
        int i = world.hero_at[ti] - 1;
        if (i == sel && !world.heroes[i].moving) {
            open_hero_screen(i); /* the focused hero again: Game::OpenHeroesDialog */
            return;
        }
        if (i != sel && world.heroes[i].color == world.human) {
            /* CURSOR_HERO_MEET: the focused hero can walk there to meet it; else it takes the focus */
            if (sel >= 0 && !(h = &world.heroes[sel])->moving && hero_in_castle(&world, i) < 0) {
                if (h->path.dest == ti && h->path.len > h->path.done) {
                    h->moving = 1;
                    return;
                }
                static Path meet; /* 1 KB: not on the stack */
                path_update_to(&pf, &world, h, (int32_t)ti);
                if (path_build(&pf, &world, (int32_t)ti, &meet) > 0) {
                    h->path = meet;
                    set_marks(sel);
                    return;
                }
            }
            sel = i;
            sel_castle = -1;
            set_marks(sel);
            return;
        }
        /* another player's hero: an ally's is left alone (Cursor::POINTER), an enemy's is the
         * route's end (CURSOR_HERO_FIGHT) */
        if (i == sel || world_friends(&world, world.human, world.heroes[i].color))
            return;
    }
    if (sel < 0 || (h = &world.heroes[sel])->moving)
        return;
    if (h->path.dest == ti) {
        if (h->path.len > h->path.done)
            h->moving = 1; /* the second click on the destination: go */
        return;
    }
    {
        /* (the tiles the spare time explored already, prefetch_route: when the search is this one) */
        ULONG t0 = now(), us, ahead = pf.start == world_index(&world, h->x, h->y) && pf.start_points == h->move_points ? pf.qdone : 0;
        path_update_to(&pf, &world, h, (int32_t)ti);
        if ((us = us_since(t0)) >= 50000)
            Printf("route: the search from (%ld,%ld) took %ld ms (%s %ld tiles, %ld of them explored ahead, %ld ms after the hero stopped)\n",
                   (LONG)h->x, (LONG)h->y, us / 1000, pf.use_day ? "today's" : "the whole map's", (ULONG)(pf.use_day ? pf.day_n : pf.qn),
                   pf.use_day ? 0 : ahead, us_since(stopped_at) / 1000);
    }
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
static void adv_event(int i, ActionResult *r);
static void extras_touch(const int32_t *tiles, int n);
static void extras_sync(void);
static int run_dialog(const DlgSpec *spec);
static void message(const char *title, const char *body);
static BOOL game_over_check(void);
static BOOL game_over_done;  /* the game has ended (its dialogs shown): back to the main menu */
static BOOL go_test_no_ai;   /* GAMEOVERTEST=BANISH: the days pass without the computer players */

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
        case AR_MONSTER: ic->bank = ICN_MONS32, ic->index = (UWORD)monster_mons32_index(r->id); break; /* Visions */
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
        for (m = HERO_MOVERS; m < extra_base; m++)
            if (mon_tile[m - HERO_MOVERS] == (ULONG)t && world.types[t] != OBJ_MONSTER && mon_id[m - HERO_MOVERS] != 0xFF) {
                mon_id[m - HERO_MOVERS] = 0xFF; /* defeated, joined or fled */
                update_mover(m);
            }
        redraw_tiles(x - 1, y - 1, x + 1, y + 1);
    }
    if (r->nchanged || r->object_gone)
        path_reset(&pf);
    extras_touch(r->changed, r->nchanged); /* a boat came or went, a mine's guards */
    r->nchanged = 0;
}

static const char *data_dir; /* the installed data (DIR) */

/* After a battle: the adventure map's display again. */
static void battle_restore(void *u)
{
    (void)u;
    if (!comp_unpark()) /* the composites' memory, lent to a battle */
        PutStr("map: no memory for the composites after the battle\n");
    PutStr("battle: the map's memory back\n");
    log_sync();
    show(view_x, view_y, view_mode);
    display_palette(pal);
    fps_reset();
    PutStr("battle: the map on screen\n");
    log_sync();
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
        snprintf(body, sizeof body, "%s is victorious! Enemy creatures killed: %lu, your losses: %lu. Experience: %lu.",
                h->name, (unsigned long)killed, (unsigned long)lost, (unsigned long)br->exp[0]);
    else if (br->res[0] & (BR_RETREAT | BR_SURRENDER))
        snprintf(body, sizeof body, "%s has fled the battle.", h->name);
    else
        snprintf(body, sizeof body, "%s is defeated. Your losses: %lu.", h->name, (unsigned long)lost);
    message(won ? "Victory" : "Defeat", body);
}

static void update_panel(void);
static BOOL update_lists(BOOL force);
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

/* The terrain theme under the focus (fheroes2 Interface::Basic::SetFocus), read in the next
 * frames' spare time (music_play_async). */
static void focus_music(void)
{
    if (sel >= 0 && !world.heroes[sel].gone)
        music_play_async(terrain_mus(world_index(&world, world.heroes[sel].x, world.heroes[sel].y)));
    else if (sel_castle >= 0)
        music_play_async(terrain_mus(world_index(&world, world.castles[sel_castle].x, world.castles[sel_castle].y)));
}

/* Hero steps: WSND1x by the ground it walks on (fheroes2 Heroes::Move: PlayWalkSound). */
static int walk_sfx(LONG tile)
{
    static const BYTE snd[9] = { 5, 5, 3, 2, 3, 4, 6, 1, 0 }; /* desert snow swamp wasteland beach lava dirt grass water */
    unsigned g = ground_of_terrain(world.map.tiles[tile].terrain), k;
    for (k = 0; k < 9 && !(g & (1u << k)); k++)
        ;
    return M82_WSND10 + (k < 9 ? snd[k] : 1);
}

static void walk_sound(const Hero *h)
{
    if (h->color == world.human)
        sfx_play(walk_sfx(world_index(&world, h->x, h->y)), SFX_ANY, SFX_PRI_LOW);
}

/* Map tiles whose objects changed outside a visit (a castle's sprite, a boat): the scene,
 * the composites and the ring again. */
static void map_tiles_changed(const int32_t *tiles, int n)
{
    int k;
    for (k = 0; k < n; k++) {
        LONG t = tiles[k], x = t % map_w, y = t / map_w;
        scene_update_tile(&world.map, (ULONG)t);
        comp_tile_changed(x, y);
        redraw_tiles(x - 1, y - 1, x + 1, y + 1);
    }
    if (n)
        path_reset(&pf);
    extras_touch(tiles, n);
}

static FsHookFn hero_hook; /* the test rig's script for the hero screens, NULL normally */
static void *hero_hook_user;

/* The castle screen for castle c (Castle::OpenDialog), hero the visiting hero or -1. The
 * panel shows what changed afterwards. */
static void open_castle(int c, int hero)
{
    CastleScreenCtx *cc = &castle_ctx;
    BOOL ok;
    CsHookFn hook = cc->hook;
    void *hook_user = cc->hook_user;
    ULONG t_back;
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
    cc->hero_hook = hero_hook; /* the hero screen's (the test rig) */
    cc->hero_hook_user = hero_hook_user;
    cc->anim_vbl = (UBYTE)(settings_get(SET_ANIMATION) == ANIMD_LOW ? 0 : settings_get(SET_ANIMATION) == ANIMD_REDUCED ? 20 : 10);
    if (world.castles[c].race < 6)
        music_play(castle_mus[world.castles[c].race]); /* Castle::OpenDialog */
    if (!castlescreen_chip_ok())
        music_stop(); /* the castle's own module did not leave room for the screen */
    comp_park(); /* back in battle_restore */
    ok = castlescreen_run(cc) >= 0;
    comp_unpark(); /* (if the screen did not open) */
    t_back = now();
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
    {
        /* what the castle screen changed on the map: a new castle's sprite, a boat */
        map_tiles_changed(cc->changed, cc->nchanged);
        if (cc->hired >= 0) { /* a hero hired in the castle: Heroes::Recruit's Scout */
            const Hero *h = &world.heroes[cc->hired];
            update_mover((UWORD)cc->hired);
            reveal(h->x, h->y, fog_hero_scout_radius(&h->st), h->color);
        }
    }
    focus_music();
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
    Printf("castle: back to the map in %ld ms\n", us_since(t_back) / 1000);
}

/* ---------------------------------------------------------------- the hero screens (heroscreen.h) */

static void map_snapshot(void);
static void select_hero(int i);
static void msg_audio(const ActMessage *m);

/* Open the fscreen.h full screen over a picture of the map; FALSE (and a message) without
 * the chip RAM. *stopped: the music was stopped to make room. */
static BOOL hero_fs_open(BOOL *stopped)
{
    *stopped = FALSE;
    comp_park(); /* the map's composites lend their fast RAM to the screen (back in battle_restore) */
    if (!fs_chip_ok()) {
        music_stop(); /* its module may be what is in the way */
        *stopped = TRUE;
    }
    if (!fs_open(data_dir, pal, have_pointer)) {
        comp_unpark();
        if (*stopped)
            focus_music();
        Printf("hero screens: no memory for the full screen (chip %ld KB free, largest %ld KB)\n", AvailMem(MEMF_CHIP) / 1024,
               AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024);
        if (!hero_hook) /* the test rig: no message waiting for a click */
            message(NULL, "There is not enough memory for this screen.");
        return FALSE;
    }
    map_snapshot();
    fs_copy(fs_comp(), fs_back(), 0, 0, FS_W, FS_H);
    fs_mark_all();
    if (hero_hook)
        fs_set_hook(hero_hook, hero_hook_user);
    return TRUE;
}

/* What a hero screen changed: a dismissed hero off the map (fheroes2 ResetFocus), the panel. */
static void hero_screen_done(const HeroScreenCtx *hc, int a, int b)
{
    int k;
    Printf("hero screen: open %ld ms, %ld frames; chip %ld KB (free before %ld KB), fast %ld KB\n", hc->open_us / 1000, hc->frames,
           hc->chip_used / 1024, hc->chip_free_before / 1024, hc->fast_used / 1024);
    if (hc->dismissed) {
        update_mover((UWORD)hc->hero);
        if (sel == hc->hero) {
            sel = -1;
            set_marks(-1);
            for (k = 0; k < world.nheroes && sel < 0; k++) /* the next hero, else the first castle */
                if (world.heroes[k].color == world.human && !world.heroes[k].gone)
                    select_hero(k);
            for (k = 0; k < world.ncastles && sel < 0 && sel_castle < 0; k++)
                if (world.castles[k].color == world.human)
                    sel_castle = k;
        }
    }
    for (k = 0; k < 2; k++) { /* a Telescope moved over: the hero sees farther (Scout) */
        int i = k ? b : a;
        if (i >= 0 && !world.heroes[i].gone)
            reveal(world.heroes[i].x, world.heroes[i].y, fog_hero_scout_radius(&world.heroes[i].st), world.heroes[i].color);
    }
    if (sel >= 0)
        set_marks(sel); /* the move points may have changed with the army */
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
}

/* Game::OpenHeroesDialog for hero i (its portrait in the panel clicked again, or the hero on
 * the map). */
static void open_hero_screen(int i)
{
    static HeroScreenCtx hc;
    BOOL stopped;
    if (i < 0 || world.heroes[i].gone || !hero_fs_open(&stopped))
        return;
    memset(&hc, 0, sizeof hc);
    hc.dir = data_dir;
    hc.palette = pal;
    hc.pointer = have_pointer;
    hc.world = &world;
    hc.hero = i;
    hc.restore = battle_restore;
    hc.hook = hero_hook;
    hc.hook_user = hero_hook_user;
    if (heroscreen_run(&hc) < 0)
        fs_close(battle_restore, NULL);
    if (stopped)
        focus_music();
    hero_screen_done(&hc, hc.hero, -1);
}

/* Heroes::MeetingDialog: hero i walked into hero other, both the human player's. */
static void open_meeting(int i, int other)
{
    static HeroScreenCtx hc;
    BOOL stopped;
    if (!hero_fs_open(&stopped))
        return;
    memset(&hc, 0, sizeof hc);
    hc.dir = data_dir;
    hc.palette = pal;
    hc.pointer = have_pointer;
    hc.world = &world;
    hc.hero = i;
    hc.restore = battle_restore;
    hc.hook = hero_hook;
    hc.hook_user = hero_hook_user;
    if (heroscreen_meeting(&hc, other) < 0)
        fs_close(battle_restore, NULL);
    if (stopped)
        focus_music();
    hero_screen_done(&hc, i, other);
}

/* Dialog::RecruitMonster for a dwelling on the map (RecruitMonsterFromTile): how many to buy. */
static ULONG map_recruit(int i, const ActQuestion *q)
{
    LONG most = (LONG)q->max, afford = funds_quotient(world.kingdoms[world.heroes[i].color].res, q->cost);
    ULONG max = (ULONG)(afford < most ? afford : most), n;
    BOOL stopped;
    if (auto_dialogs || !hero_fs_open(&stopped)) /* the test rig: all that can be paid for */
        return max;
    n = recruit_fs(q->monster, q->max, max, world.kingdoms[world.heroes[i].color].res, HS_PHASE_DIALOG);
    fs_close(battle_restore, NULL);
    if (stopped)
        focus_music();
    return n;
}

/* run_dialog for a dialog taller than the map band (the level-up's, the Arena's): the panel
 * goes while it is open, the map fills the screen under it. */
static int tall_dialog(const DlgSpec *spec)
{
    static Dialog d; /* 1.7 KB: not on the stack */
    int was = view_mode, r;
    WORD h = 0;
    if (dialog_layout(&d, spec, FS_H)) {
        h = (WORD)d.cv.h;
        dialog_free(&d);
    }
    if (h <= (WORD)band_px[view_mode] || view_mode == M_SPRITE)
        return run_dialog(spec);
    view_mode = M_FULL;
    r = run_dialog(spec);
    view_mode = was;
    show(view_x, view_y, view_mode);
    return r;
}

/* Dialog::SelectSkillFromArena: the primary skill to train (PS_*). */
static int arena_choice(const ActMessage *m)
{
    static DlgSpec s;
    static UBYTE chosen;
    int k;
    memset(&s, 0, sizeof s);
    s.title = m->title[0] ? m->title : NULL;
    s.body = m->text;
    s.buttons = DLG_OK;
    s.choice = 1;
    s.chosen = &chosen;
    chosen = 0;
    s.nicons = 3;
    for (k = 0; k < 3; k++) { /* XPRIMARY: attack, defense, power; selected 4.. */
        s.icons[k].bank = BANK_XPRIMARY;
        s.icons[k].index = (UWORD)k;
        s.icons[k].sel_index = (UWORD)(4 + k);
        strcpy(s.icons[k].caption, primary_string((unsigned)(PS_ATTACK + k)));
    }
    tall_dialog(&s);
    return PS_ATTACK + chosen;
}

/* The visit whose messages wait (visit() shows them after the action): a level-up's dialog
 * shows them first, as fheroes2 does (the message, then IncreaseExperience). */
static ActionResult *visit_r;
static int visit_shown;

/* Dialog::LevelUpSelectSkill (world_set_level_up_hook): the primary skill's gain, then the
 * choice between the two secondary skills offered (one: learnt; none: the gain only). */
static unsigned level_up_choice(void *user, const World *w, int hero, unsigned primary, unsigned sec1, unsigned sec2)
{
    static DlgSpec s;
    static char body[200], name[2][32], lvl[2][12];
    const HeroStats *st = &w->heroes[hero].st;
    unsigned off[2], k, n = sec1 == SK_NONE ? 0 : sec2 == SK_NONE ? 1 : 2;
    int r;
    (void)user;
    if (visit_r) /* the visit's messages before it */
        for (; visit_shown < visit_r->nmsg; visit_shown++)
            if (visit_r->msg[visit_shown].style == AMS_DIALOG) {
                msg_audio(&visit_r->msg[visit_shown]);
                act_dialog(&visit_r->msg[visit_shown], DLG_OK);
            }
    sfx_play(M82_NWHEROLV, SFX_ANY, SFX_PRI_NORMAL);
    off[0] = sec1, off[1] = sec2;
    memset(&s, 0, sizeof s);
    strcpy(body, w->heroes[hero].name);
    strcat(body, " has gained a level.\n\n");
    strcat(body, primary_string(primary));
    strcat(body, " +1");
    for (k = 0; k < n; k++) {
        unsigned l = herostats_skill_level(st, off[k]) + 1;
        skill_full_string(off[k], l, name[k], sizeof name[k]);
        strcpy(lvl[k], skill_level_string(l));
        s.icons[k].bank = BANK_SECSKILL;
        s.icons[k].index = (UWORD)off[k];
        s.icons[k].top = skill_string(off[k]);
        s.icons[k].bottom = lvl[k];
    }
    s.nicons = (int)n;
    if (n == 1) { /* DialogOneSecondary */
        strcat(body, "\n\nYou have learned ");
        strcat(body, name[0]);
        strcat(body, ".");
    } else if (n == 2) { /* DialogSelectSecondary */
        strcat(body, "\n\nYou may learn either:\n");
        strcat(body, name[0]);
        strcat(body, "\nor\n");
        strcat(body, name[1]);
    } else { /* DialogPrimaryOnly: the skill's picture with +1 */
        s.nicons = 1;
        s.icons[0].bank = BANK_PRIMSKIL;
        s.icons[0].index = (UWORD)(primary - PS_ATTACK);
        strcpy(s.icons[0].caption, "+1");
    }
    s.body = body;
    s.buttons = n == 2 ? DLG_LEARN : DLG_OK;
    r = tall_dialog(&s);
    Printf("level up: %s %s +1, %s\n", (ULONG)w->heroes[hero].name, (ULONG)primary_string(primary),
           (ULONG)(n ? name[n == 2 && r == 1 ? 1 : 0] : "no secondary skill"));
    return n == 2 && r == 1 ? sec2 : sec1;
}

/* A visit's sounds (action.h ASND_*, fheroes2 heroes_action.cpp): a dialog's theme plays
 * while it is open (MusicalEffectPlayer), its sound if there is no module for the theme. */
static void act_sound(unsigned snd)
{
    static const UWORD m82[ASND_COUNT] = { 0, M82_PICKUP01, M82_TREASURE, M82_EXPERNCE, M82_GOODLUCK, M82_BADLUCK,
                                           M82_GOODMRLE, M82_BADMRLE, M82_KILLFADE, M82_RSBRYFZL, M82_DIGSOUND };
    if (snd == ASND_NONE || snd >= ASND_COUNT)
        return;
    sfx_play(snd == ASND_PICKUP ? M82_PICKUP01 + (int)(now() % 7) : m82[snd], SFX_ANY, SFX_PRI_NORMAL); /* not the game's seed */
}

static void msg_audio(const ActMessage *m)
{
    if (m->theme && music_available(m->theme))
        music_play_event(m->theme);
    else
        act_sound(m->sound);
}

static BattleOpts *battle_opts_get(void);
static void battle_opts_put(const BattleScreenCtx *c);

/* Hero i visits tile (fheroes2 Heroes::Action), with all its dialogs. FALSE if nothing happens
 * there. */
static BOOL visit(int i, LONG tile)
{
    static ActionResult r; /* 3.4 KB: not on the stack */
    visit_r = &r, visit_shown = 0;
    if (!action_visit(&world, i, (int)tile, &r)) {
        visit_r = NULL;
        return FALSE;
    }
    for (;;) {
        int k;
        for (k = visit_shown; k < r.nmsg; k++) /* those a level-up did not show already */
            if (r.msg[k].style == AMS_DIALOG) {
                msg_audio(&r.msg[k]);
                act_dialog(&r.msg[k], DLG_OK);
            }
        r.nmsg = 0;
        visit_shown = 0;
        act_sound(r.sound);
        r.sound = ASND_NONE;
        apply_changes(&r);
        adv_event(i, &r); /* the tower's fog, boats, the puzzle, the Eyes of the Magi, Magellan's Maps */
        if (r.event == AE_OPEN_CASTLE && world.heroes[i].color == world.human && !auto_dialogs)
            open_castle(r.event_arg, i);
        if (r.event == AE_MEET_HERO && world.heroes[i].color == world.human && !auto_dialogs)
            open_meeting(i, r.event_arg);
        r.event = AE_NONE;
        if (r.hero_lost) { /* the Daemon Cave, the Sphinx: BattleLose without a battle */
            world_remove_hero(&world, i);
            if (sel == i)
                sel = -1;
            update_hero(i);
            update_lists(TRUE);
            break;
        }
        if (r.q.kind == AQ_TEXT) { /* Dialog::inputString: the Sphinx's riddle */
            static char answer[32];
            static DlgSpec ds;
            msg_audio(&r.q.msg);
            answer[0] = 0;
            if (auto_dialogs && sphinx_answer)
                snprintf(answer, sizeof answer, "%s", sphinx_answer);
            memset(&ds, 0, sizeof ds);
            ds.title = r.q.msg.title;
            ds.body = r.q.msg.text;
            ds.buttons = DLG_OK;
            ds.edit = answer;
            ds.edit_max = 13; /* the map editor's answers are 12 letters at most */
            run_dialog(&ds);
            Printf("sphinx: answered \"%s\"\n", (ULONG)answer);
            visit_shown = 0;
            if (!action_answer_text(&world, &r, answer))
                break;
            continue;
        }
        if (r.q.kind != AQ_NONE) {
            int choice;
            msg_audio(&r.q.msg);
            switch (r.q.kind) {
            case AQ_RECRUIT: choice = (int)map_recruit(i, &r.q); break; /* the recruit dialog is the question */
            case AQ_SKILL: choice = arena_choice(&r.q.msg); break;
            default: choice = act_dialog(&r.q.msg, DLG_YES_NO) == DLG_BUTTON_YES; break;
            }
            visit_shown = 0;
            if (!action_answer(&world, &r, choice))
                break;
            continue;
        }
        if (r.battle.active) {
            static BattleResult br;
            static BattleScreenCtx bsc;
            int won;
            ULONG t_back;
            memset(&bsc, 0, sizeof bsc);
            bsc.dir = data_dir;
            bsc.palette = pal;
            bsc.pointer = have_pointer;
            bsc.grid = (UBYTE)settings_get(SET_BATTLE_GRID);
            bsc.opts = battle_opts_get();
            bsc.restore = battle_restore;
            bsc.auto_combat = auto_dialogs; /* the test rig plays both sides */
            bsc.no_result_dialog = FALSE; /* the test rig's closes itself */
            bsc.castle_race = (BYTE)(r.battle.castle >= 0 ? world.castles[r.battle.castle].race : -1);
            /* Battles: Auto Resolve (fheroes2 BattleAutoResolve): no battle screen, the result */
            mem_check("the map, before the battle");
            if (!settings_get(SET_BATTLES)) {
                comp_park(); /* the battle screen needs the fast RAM (a big map leaves little) */
                file_cache_drop(); /* and in one piece */
            }
            won = fight(&world, i, &r, &br, settings_get(SET_BATTLES) ? NULL : battlescreen_fight, &bsc);
            comp_unpark(); /* (if the battle did not show: quick combat) */
            t_back = now();
            battle_opts_put(&bsc);
            if (won < 0)
                break;
            if (!bsc.shown || bsc.no_result_dialog)
                battle_message(i, &br, won);
            focus_music(); /* the battle music is left running */
            if (bsc.shown)
                Printf("battle: back to the map in %ld ms; stack used %ld bytes so far\n", us_since(t_back) / 1000, stack_used(NULL)), log_sync();
            if (world.heroes[i].gone) {
                if (sel == i)
                    sel = -1;
                update_hero(i);
            }
            visit_shown = 0;
            if (!action_battle_done(&world, &r, won, &br.army[1]))
                break;
            if (world.heroes[i].gone)
                break;
            continue;
        }
        break;
    }
    visit_r = NULL;
    apply_changes(&r);
    update_hero(i);
    set_marks(i);
    if (!world.heroes[i].gone) /* Scouting learned (Witch's Hut, a level-up), a Telescope: Heroes::Scout */
        reveal(world.heroes[i].x, world.heroes[i].y, fog_hero_scout_radius(&world.heroes[i].st), world.heroes[i].color);
    return TRUE;
}

static void stop_hero(Hero *h)
{
    stopped_at = now();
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
            game_over_check(); /* checkGameOver after the hero's action */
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
            music_play_async(terrain_mus(to)); /* read in the frames' spare time */
        if (h->path.done >= h->path.len) {
            h->path.dest = -1;
            stop_hero(h);
            set_marks(i);
            update_hero(i);
            visit(i, to);
            game_over_check();
            return;
        } else if (h->under == OBJ_EVENT && visit(i, to)) {
            /* Heroes::Move runs Action on every step: an event for this colour stops the hero
             * (ActionToEvent's SetMove( false ); the rest of the route stays) */
            if (!h->gone)
                stop_hero(h), set_marks(i), update_hero(i);
            game_over_check();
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
static const char *dialog_shot_prefix; /* GAMEOVERTEST: every dialog, labelled prefix + a number */
static int dialog_shot_n;

/* Show a dialog over the map until a button is clicked (or Return / Esc); returns it. */
static int run_dialog(const DlgSpec *spec)
{
    static Dialog d; /* 1.7 KB: not on the stack */
    static DlgSpec cur;
    static char edit_body[ACT_TEXT + 64];
    struct Window *w = display_window();
    LONG mx, my;
    int result = DLG_NONE;
    ULONG t_modal = now();
    if (panel_pending) { /* the panel as it is now, under the dialog */
        panel_pending = FALSE;
        update_panel();
    }
    cur = *spec;
    if (spec->edit) /* the line typed so far, with a cursor */
        snprintf(edit_body, sizeof edit_body, "%s\n\n%s_", spec->body, spec->edit), cur.body = edit_body;
    if (!dialog_layout(&d, &cur, (WORD)band_px[view_mode]))
        return DLG_NONE;
    mx = floor_div(view_x, 8) * 8 + d.x; /* byte aligned in the map */
    my = view_y + d.y;
    ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, FALSE);
    dialog_render(&d);
    ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, TRUE);
    if (dialog_shot || dialog_shot_prefix) {
        char label[32];
        if (dialog_shot)
            strcpy(label, dialog_shot);
        else
            snprintf(label, sizeof label, "%s%d", dialog_shot_prefix, ++dialog_shot_n);
        show(view_x, view_y, view_mode);
        display_wait_frame();
        display_wait_frame();
        shot(label);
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
            UWORD code = m->Code, qual = m->Qualifier;
            WORD px = (WORD)(m->MouseX + (view_x - floor_div(view_x, 8) * 8)), py = m->MouseY;
            ReplyMsg((struct Message *)m);
            if (spec->edit && cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX) && (code & 0x7F) != 0x44 && (code & 0x7F) != 0x43) {
                size_t l = strlen(spec->edit);
                int ch = fs_key_char(code, qual);
                if (code == FS_K_BACKSPACE && l)
                    spec->edit[l - 1] = 0;
                else if (ch >= 32 && ch < 127 && l + 1 < spec->edit_max)
                    spec->edit[l] = (char)ch, spec->edit[l + 1] = 0;
                else
                    continue;
                /* the dialog again with the new line (it may need another height) */
                {
                    RClip c = { (WORD)mx, (WORD)my, (WORD)(mx + d.cv.w), (WORD)(my + d.cv.h) };
                    c.x0 &= ~15;
                    c.x1 = (WORD)((c.x1 + 15) & ~15);
                    put_region(&c);
                }
                dialog_free(&d);
                snprintf(edit_body, sizeof edit_body, "%s\n\n%s_", spec->body, spec->edit);
                if (!dialog_layout(&d, &cur, (WORD)band_px[view_mode]))
                    return DLG_NONE;
                mx = floor_div(view_x, 8) * 8 + d.x;
                my = view_y + d.y;
                ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, FALSE);
                dialog_render(&d);
                ring_copy_rect(&ring, mx, my, d.cv.bpr, d.cv.h, d.cv.plane, d.cv.bpr, TRUE);
                continue;
            }
            if (have_pointer && (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS))
                pointer_move(m->MouseX, m->MouseY);
            if (spec->buttons == DLG_NO_BUTTONS && ((cls == IDCMP_MOUSEBUTTONS && (code == MENUUP || code == SELECTDOWN)) ||
                                                    (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX))))
                result = DLG_BUTTON_OK; /* a right-click's information: until the button is let go */
            else if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN && dialog_hit(&d, px, py) != DLG_NONE) {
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
    fps_reset(); /* the counter measures the map, not the time the dialog waited */
    modal_us += us_since(t_modal);
    modal_n++;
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

/* Game::DialogPlayers: a message to a player with its crest; fmt's %s is the colour's name.
 * SIMPLIFIED: the crest alone, without the BRCREST frame (image 6) around it. */
static void player_message(int colour, const char *title, const char *fmt)
{
    static const char *const names[6] = { "Blue", "Green", "Red", "Yellow", "Orange", "Purple" };
    static char body[200];
    DlgSpec s;
    snprintf(body, sizeof body, fmt, colour >= 0 && colour < 6 ? names[colour] : "");
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = DLG_OK;
    if (colour >= 0 && colour < 6) {
        s.nicons = 1;
        s.icons[0].bank = BANK_BRCREST;
        s.icons[0].index = (UWORD)colour;
    }
    frame(view_x, view_y, view_mode);
    run_dialog(&s);
}

/* What a lost kingdom changes on the map (gameover_kingdom_lost): flags, heroes gone. */
static void go_tiles(const int32_t *tiles, int n, void *user)
{
    (void)user;
    map_tiles_changed(tiles, n);
}

static void go_hero(int hero, void *user)
{
    (void)user;
    if (sel == hero)
        sel = -1;
    update_hero(hero);
}

static const GoHooks go_hooks = { go_tiles, go_hero, NULL };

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

static BOOL update_lists(BOOL force) /* TRUE: drawn (something changed) */
{
    ListHero lh[LIST_SLOTS];
    ListCastle lc[LIST_SLOTS];
    int k, sh = -1, sc = -1;
    ULONG key = 0;
    nhero_list = ncastle_list = 0;
    for (k = 0; k < world.nheroes && !hide_map; k++)
        if (world.heroes[k].color == world.human)
            hero_list[nhero_list++] = k;
    for (k = 0; k < world.ncastles && !hide_map; k++)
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
        return FALSE;
    if (force)
        panellist_invalidate();
    list_key = key;
    panellist_draw(lh, lc, sh, sc);
    return TRUE;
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
static void file_menu(void);
static void kingdom_menu(void);
static void system_menu(void);
static void adv_cast_spell(void);
static void adv_options(void);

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
    case B_KINGDOM: /* Interface::AdventureMap::EventKingdomInfo */
        kingdom_menu();
        break;
    case B_FILE:
        file_menu();
        break;
    case B_SYSTEM: /* EventSystemDialog */
        system_menu();
        break;
    case B_SPELL: /* EventCastSpell */
        adv_cast_spell();
        break;
    case B_ADVENTURE: /* EventAdventureDialog */
        adv_options();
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
        if (hit >= 0 && hit < LIST_SLOTS && hit < nhero_list) {
            if (hero_list[hit] == sel) /* HeroesIcons: a click on the selected hero opens its screen */
                open_hero_screen(sel);
            else
                select_hero(hero_list[hit]);
        }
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

static BOOL update_panel_some(int max_fields);

#define PANEL_ALL 0x7FFF
static void update_panel(void)
{
    update_panel_some(PANEL_ALL);
}

/* update_panel drawing at most max_fields of the info fields; FALSE: some are left. */
static BOOL update_panel_some(int max_fields)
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
    if (hide_map) {
        if (update_lists(FALSE) && max_fields < PANEL_ALL) /* empty */
            return FALSE; /* the fields in the next call */
    } else if (world.human < 6) {
        int nc, nt;
        for (r = 0; r < RES_COUNT; r++)
            pi.res[r] = world.kingdoms[world.human].res[r]; /* both in fheroes2 resource order */
        if (update_lists(FALSE) && max_fields < PANEL_ALL)
            return FALSE; /* the fields in the next call */
        world_count_castles(&world, world.human, &nc, &nt);
        pi.castles = (UWORD)nc;
        pi.towns = (UWORD)nt;
    }
    return panelinfo_draw_some(&pi, max_fields);
}

/* ---------------------------------------------------------------- boats, the spells, the world view, the puzzle */

/* The movers after the monsters: the boats without a hero on them (fheroes2 draws them as heroes
 * are drawn: getBoatSpritesPerTile, 11 pixels up), the guardians of mines
 * (getMineGuardianSpritesPerTile: OBJNXTRA) and the ghosts of haunted ones
 * (redrawFlyingGhostsOnMap: OBJNHAUN, its 15 frames by the animation tick). */
enum { EX_NONE, EX_BOAT, EX_GUARD, EX_GHOST };
#define ICN_OBJNHAUN 10
#define ICN_OBJNXTRA 39
static LONG extra_tile[EXTRA_MOVERS];
static UBYTE extra_kind[EXTRA_MOVERS], extra_index[EXTRA_MOVERS];

static void extra_mover(UWORD k, ULONG anim, Mover *m)
{
    LONG t = extra_tile[k], id;
    memset(m, 0, sizeof *m);
    m->body = m->flag = m->shadow = MV_NONE;
    if (extra_kind[k] == EX_NONE || t < 0)
        return;
    m->tx = m->nx = (WORD)(t % map_w);
    m->ty = m->ny = (WORD)(t / map_w);
    if (extra_kind[k] == EX_BOAT) {
        UBYTE ix = extra_index[k];
        m->kind = MK_HERO;
        m->flip = ix >= 128; /* the left directions: index + 128, mirrored */
        if ((id = sprite_id(ICN_BOAT32, ix % 128)) >= 0) {
            const SpriteRec *r = &sprites[id];
            m->body = (UWORD)id;
            m->bx = (WORD)(m->flip ? TILE + 1 - r->ox - (WORD)r->w : r->ox);
            m->by = (WORD)(r->oy + TILE - 11);
        }
        if ((id = sprite_id(BANK_BOATSHAD, ix % 128)) >= 0) {
            m->shadow = (UWORD)id;
            m->sx = sprites[id].ox;
            m->sy = (WORD)(TILE + sprites[id].oy - 11);
        }
        return;
    }
    m->kind = MK_STATIC;
    id = extra_kind[k] == EX_GUARD ? sprite_id(ICN_OBJNXTRA, extra_index[k]) : sprite_id(ICN_OBJNHAUN, anim % 15);
    if (id >= 0) {
        m->body = (UWORD)id;
        m->bx = sprites[id].ox;
        m->by = sprites[id].oy;
    }
}

/* What the extras should show now: the map's boats, the guarded mines. */
static int extras_wanted(LONG *t, UBYTE *kind, UBYTE *index)
{
    const AdvState *a = advmap_of(&world);
    ULONG n = (ULONG)map_w * map_h, i;
    int nw = 0, k;
    for (i = 0; i < n && nw < EXTRA_MOVERS; i++)
        if (world.types[i] == OBJ_BOAT) {
            const MapPart *p = mp2_main_part(&world.map, &world.map.tiles[i]);
            t[nw] = (LONG)i, kind[nw] = EX_BOAT;
            index[nw++] = (UBYTE)(p && p->icn_type == ICN_BOAT32 ? p->index : 18); /* the map's own boats: BOAT32 18 */
        }
    for (k = 0; a && k < a->nguards && nw < EXTRA_MOVERS; k++)
        if (a->guards[k].count) {
            t[nw] = a->guards[k].tile;
            kind[nw] = (UBYTE)(a->guards[k].spell == SPELL_HAUNT ? EX_GHOST : EX_GUARD);
            index[nw++] = (UBYTE)(a->guards[k].spell == SPELL_HAUNT ? 0 : a->guards[k].spell - SPELL_SETEGUARDIAN);
        }
    return nw;
}

/* At the start of a game (heroes_init, before comp_set_movers): nothing is drawn yet. */
static void extras_init(void)
{
    static LONG t[EXTRA_MOVERS];
    static UBYTE kind[EXTRA_MOVERS], index[EXTRA_MOVERS];
    int n = extras_wanted(t, kind, index), k;
    for (k = 0; k < EXTRA_MOVERS; k++) {
        extra_tile[k] = k < n ? t[k] : -1;
        extra_kind[k] = (UBYTE)(k < n ? kind[k] : EX_NONE);
        extra_index[k] = (UBYTE)(k < n ? index[k] : 0);
        extra_mover((UWORD)k, 0, &movers[extra_base + k]);
    }
}

/* The map changed: the extras that went go, the new ones come (each redrawn). */
static void extras_sync(void)
{
    static LONG t[EXTRA_MOVERS];
    static UBYTE kind[EXTRA_MOVERS], index[EXTRA_MOVERS], shown[EXTRA_MOVERS];
    int n, k, j;
    if (!movers)
        return;
    n = extras_wanted(t, kind, index);
    memset(shown, 0, sizeof shown);
    for (k = 0; k < EXTRA_MOVERS; k++) {
        if (extra_kind[k] == EX_NONE)
            continue;
        for (j = 0; j < n && (shown[j] || t[j] != extra_tile[k] || kind[j] != extra_kind[k] || index[j] != extra_index[k]); j++)
            ;
        if (j < n)
            shown[j] = 1;
        else {
            extra_kind[k] = EX_NONE;
            extra_tile[k] = -1;
            update_mover((UWORD)(extra_base + k));
        }
    }
    for (j = 0; j < n; j++) {
        if (shown[j])
            continue;
        for (k = 0; k < EXTRA_MOVERS && extra_kind[k] != EX_NONE; k++)
            ;
        if (k == EXTRA_MOVERS)
            break;
        extra_kind[k] = kind[j], extra_tile[k] = t[j], extra_index[k] = index[j];
        update_mover((UWORD)(extra_base + k));
    }
}

/* Tiles changed: if a boat or a guard is or was there, the extras again. */
static void extras_touch(const int32_t *tiles, int n)
{
    int i, k;
    for (i = 0; i < n; i++) {
        BOOL hit = world.types[tiles[i]] == OBJ_BOAT || advmap_guard(&world, tiles[i]) != NULL;
        for (k = 0; k < EXTRA_MOVERS && !hit; k++)
            hit = extra_kind[k] != EX_NONE && extra_tile[k] == tiles[i];
        if (hit) {
            extras_sync();
            return;
        }
    }
}

/* The rules moved hero i (boarding, going ashore, a spell): its mover, what it sees from there
 * (Heroes::Scout), the view and the music when it is the focus. */
static void hero_relocated(int i)
{
    Hero *h = &world.heroes[i];
    extras_sync();
    update_hero(i);
    reveal(h->x, h->y, fog_hero_scout_radius(&h->st), h->color);
    path_reset(&pf);
    if (i == sel) {
        set_marks(i);
        center_on(h->x, h->y);
        music_play_async(terrain_mus(world_index(&world, h->x, h->y)));
    }
}

static BOOL adv_auto; /* the test rig: the choices on the map are made by script */
static char at_prefix[24]; /* ADVTEST: before the screenshot labels (LABEL, the test's letter) */
static const char *at_label_arg = "";

static void at_shot(const char *label)
{
    char l[40];
    snprintf(l, sizeof l, "%s%s", at_prefix, label);
    shot(l);
}
static void fs_back_to_map(BOOL stopped);

/* Frames with the map as it is; TRUE if a click or a key cut them short. */
static BOOL adv_wait(int frames)
{
    struct Window *w = display_window();
    BOOL cut = FALSE;
    int f;
    for (f = 0; f < frames && !cut; f++) {
        struct IntuiMessage *m;
        frame(view_x, view_y, view_mode);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if ((m->Class == IDCMP_MOUSEBUTTONS && m->Code == SELECTDOWN) || (m->Class == IDCMP_RAWKEY && !(m->Code & IECODE_UP_PREFIX)))
                cut = TRUE;
            ReplyMsg((struct Message *)m);
        }
    }
    return cut;
}

static void adv_ctx(AdvScreenCtx *c)
{
    memset(c, 0, sizeof *c);
    c->dir = data_dir;
    c->world = &world;
    c->fog = fog.bits ? &fog : NULL;
    c->colour = world.human;
}

/* ViewWorld::ViewWorldWindow over the map (the View spells, the adventure options). */
static void adv_view_world(int mode)
{
    static AdvScreenCtx c;
    BOOL stopped;
    if (!hero_fs_open(&stopped))
        return;
    adv_ctx(&c);
    viewworld_run(&c, mode);
    fs_back_to_map(stopped);
}

/* Puzzle::ShowMapsDialog with its music (MUS::PUZZLE once, then the map's again). */
static void adv_puzzle(void)
{
    static AdvScreenCtx c;
    BOOL stopped;
    if (!hero_fs_open(&stopped))
        return;
    adv_ctx(&c);
    if (music_available(MUS_PUZZLE))
        music_play_event(MUS_PUZZLE);
    puzzle_run(&c);
    fs_back_to_map(TRUE);
}

/* ActionToHutMagi: each Eye of the Magi clears the fog around it and is shown a moment (a
 * click or a key skips the rest), then the view is back on the hero. */
static void adv_magi_eyes(int i)
{
    static int32_t eyes[64];
    const Hero *h = &world.heroes[i];
    int n = advmap_eyes_of_magi(&world, eyes, 64), k;
    BOOL skip = h->color != world.human || auto_dialogs;
    LONG vx = view_x, vy = view_y;
    for (k = 0; k < n; k++) {
        LONG x = eyes[k] % map_w, y = eyes[k] / map_w;
        reveal(x, y, FOG_DIST_MAGI_EYES, h->color);
        if (skip)
            continue;
        vx = x * TILE + TILE / 2 - SCREEN_W / 2;
        vy = y * TILE + TILE / 2 - band_px[view_mode] / 2;
        clamp(&vx, &vy, view_mode);
        frame(vx, vy, view_mode);
        skip = adv_wait(7 * ANIM_FRAMES); /* maxDelay: 7 animation ticks */
    }
    if (n)
        center_on(h->x, h->y);
}

/* World::ActionForMagellanMaps: every water tile seen; the whole map drawn again. */
static void adv_magellan(UBYTE colour)
{
    if (!fog.bits || !fog_clear_water(&fog, &world.map, colour) || colour != world.human)
        return;
    comp_dirty_all();
    redraw_tiles(floor_div(view_x, TILE) - 2, floor_div(view_y, TILE) - 2, floor_div(view_x + SCREEN_W, TILE) + 2,
                 floor_div(view_y + band_px[view_mode], TILE) + 2);
    draw_radar(&panel);
}

/* The events of a visit or a spell that are this section's. */
static void adv_event(int i, ActionResult *r)
{
    const Hero *h = &world.heroes[i];
    BOOL human = h->color == world.human && !h->gone;
    switch (r->event) {
    case AE_CLEAR_FOG: /* ActionToObservationTower */
        reveal(r->event_arg % map_w, r->event_arg / map_w, FOG_DIST_OBS_TOWER, h->color);
        break;
    case AE_BOARD_BOAT:
    case AE_DISEMBARK:
    case AE_HERO_MOVED:
        hero_relocated(i);
        break;
    case AE_TELEPORT: /* ActionToTeleports / Whirlpools: fades out and in (SIMPLIFIED: the sound only) */
        act_sound(ASND_KILLFADE);
        hero_relocated(i);
        break;
    case AE_PRISONER: /* Heroes::Recruit: the freed hero, his Scout, the kingdom's list */
        if (r->event_arg >= 0 && r->event_arg < world.nheroes) {
            const Hero *p = &world.heroes[r->event_arg];
            update_mover((UWORD)r->event_arg);
            reveal(p->x, p->y, fog_hero_scout_radius(&p->st), p->color);
            panelinfo_invalidate();
            update_lists(TRUE);
        }
        break;
    case AE_MAGI_EYES:
        adv_magi_eyes(i);
        break;
    case AE_MAGELLAN:
        adv_magellan(h->color);
        break;
    case AE_PUZZLE: /* the obelisk's piece: the puzzle at once */
        if (human && !auto_dialogs)
            adv_puzzle();
        break;
    case AE_VIEW_WORLD:
        if (human)
            adv_view_world((int)r->event_arg);
        break;
    default:
        break;
    }
}

/* Interface::AdventureMap::GetDimensionDoorDestination: the radar's place shows VIEWDDOR with
 * an exit button, the map outside the hero's 15 x 15 tiles is darkened; a click on a tile the
 * hero may go to (advspell_dd_ok) picks it, Exit, Esc or the right button cancel. -1 if none. */
static void dd_shade(const Hero *h, BOOL on)
{
    static ULONG c[8 * TILE];
    RClip win = { (WORD)c0, (WORD)r0, (WORD)(c0 + RING_PX), (WORD)(r0 + RING_ROWS) };
    LONG tx0 = floor_div(view_x, TILE), tx1 = floor_div(view_x + SCREEN_W - 1, TILE);
    LONG ty0 = floor_div(view_y, TILE), ty1 = floor_div(view_y + band_px[view_mode] - 1, TILE), tx, ty;
    int y;
    ring_shaded = on;
    if (!on) {
        redraw_tiles(tx0, ty0, tx1, ty1);
        return;
    }
    for (ty = ty0; ty <= ty1; ty++)
        for (tx = tx0; tx <= tx1; tx++) {
            if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h ||
                (tx >= h->x - DD_DISTANCE / 2 && tx <= h->x + DD_DISTANCE / 2 && ty >= h->y - DD_DISTANCE / 2 && ty <= h->y + DD_DISTANCE / 2))
                continue;
            CopyMem((APTR)comp_get(tx, ty), c, sizeof c);
#ifdef H2_RTG /* the original's strong darkening */
            for (y = 0; y < TILE * TILE; y++)
                ((UBYTE *)c)[y] = h2_xform[0][((UBYTE *)c)[y]];
#else
            for (y = 0; y < TILE; y++)
                c[7 * TILE + y] = 0xFFFFFFFFUL; /* the shadow half of the palette */
#endif
            ring_put_comp(&ring, tx, ty, c, &win);
        }
}

static void dd_panel(BOOL on)
{
    Canvas cv;
    int p;
    if (view_mode != M_PANEL)
        return;
    if (!on) {
        draw_radar(&panel);
        return;
    }
    for (p = 0; p < 8; p++)
        cv.plane[p] = panel.plane[p];
#ifdef H2_RTG
    cv.bpr = RING_PX, cv.w = RING_PX, cv.h = panel.h, cv.mem = NULL;
#else
    cv.bpr = RING_W, cv.w = RING_W * 8, cv.h = panel.h, cv.mem = NULL;
#endif
    canvas_sprite(&cv, BANK_VIEWDDOR, 0, RX, RY, FALSE);
    canvas_sprite(&cv, BANK_LGNDXTRA, 4, RX + 32, RY + RH - 37, FALSE);
#ifdef H2_RTG
    panel_changed(panel.plane[0], RX, RY, RW, RH);
#endif
}

static void dd_quick_info(WORD px, WORD py);

static LONG pick_dd_tile(int i)
{
    const Hero *h = &world.heroes[i];
    struct Window *w = display_window();
    LONG vx = h->x * TILE + TILE / 2 - SCREEN_W / 2, vy = h->y * TILE + TILE / 2 - band_px[view_mode] / 2, result = -2;
    clamp(&vx, &vy, view_mode);
    frame(vx, vy, view_mode);
    frame(vx, vy, view_mode);
    dd_shade(h, TRUE);
    dd_panel(TRUE);
    if (adv_auto) { /* the test rig: a tile 4 to 6 to the right or the left */
        LONG t, best = -1;
        for (t = 0; t < (LONG)map_w * map_h && best < 0; t++) {
            LONG dx = t % map_w - h->x, dy = t / map_w - h->y;
            if ((dx >= 4 || dx <= -4) && dy >= -2 && dy <= 2 && advspell_dd_ok(&world, i, (int)t))
                best = t;
        }
        show(view_x, view_y, view_mode);
        display_wait_frame();
        at_shot("dd");
        result = best;
    }
    while (result == -2) {
        struct IntuiMessage *m;
        show(view_x, view_y, view_mode);
        display_wait_frame();
        while (result == -2 && (m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            WORD px = m->MouseX, py = m->MouseY;
            ReplyMsg((struct Message *)m);
            if (have_pointer && (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS))
                pointer_move(px, py);
            if (cls == IDCMP_MOUSEBUTTONS && code == SELECTDOWN) {
                if (py < band_px[view_mode]) {
                    LONG t = floor_div(view_x + px, TILE) + floor_div(view_y + py, TILE) * map_w;
                    if (advspell_dd_ok(&world, i, (int)t))
                        result = t;
                } else if (view_mode == M_PANEL && px >= RX - UI_PANEL_PLANE_X + 32 && px < RX - UI_PANEL_PLANE_X + 112 &&
                           py - UI_PANEL_Y >= RY + RH - 37 && py - UI_PANEL_Y < RY + RH - 12)
                    result = -1; /* Exit */
            } else if (cls == IDCMP_MOUSEBUTTONS && code == MENUDOWN) {
                if (py < band_px[view_mode])
                    dd_quick_info(px, py); /* fheroes2: Dialog::QuickInfo of the tile */
                else
                    result = -1;
            } else if (cls == IDCMP_RAWKEY && (code & 0x7F) == 0x45 && !(code & IECODE_UP_PREFIX))
                result = -1;
        }
    }
    dd_panel(FALSE);
    dd_shade(h, FALSE);
    return result;
}

/* Interface::AdventureMap::EventCastSpell: the focused hero's book (adventure spells), then the
 * spell's own choice (a tile, a town), Heroes::ActionSpellCast and what it shows. */
static void adv_cast_spell(void)
{
    static HeroScreenCtx hc;
    static ActionResult r;
    int i = sel, sp, k;
    int32_t target = -1;
    BOOL stopped;
    Hero *h;
    if (i < 0 || world.heroes[i].gone)
        return;
    h = &world.heroes[i];
    {
        LONG vx = h->x * TILE + TILE / 2 - SCREEN_W / 2, vy = h->y * TILE + TILE / 2 - band_px[view_mode] / 2;
        clamp(&vx, &vy, view_mode);
        frame(vx, vy, view_mode); /* centred on the hero before the book opens */
    }
    if (!hero_fs_open(&stopped))
        return;
    memset(&hc, 0, sizeof hc);
    hc.dir = data_dir;
    hc.palette = pal;
    hc.pointer = have_pointer;
    hc.world = &world;
    hc.hero = i;
    hc.restore = battle_restore;
    hc.hook = hero_hook;
    hc.hook_user = hero_hook_user;
    sp = heroscreen_cast_book(&hc, fog.bits ? &fog : NULL);
    if (sp < 0)
        fs_close(battle_restore, NULL);
    if (stopped)
        focus_music();
    Printf("cast spell: %s\n", (ULONG)(sp > 0 ? spell_info((unsigned)sp)->name : "none"));
    if (sp <= 0)
        return;
    if (sp == SPELL_DIMENSIONDOOR && (target = pick_dd_tile(i)) < 0)
        return;
    if (sp == SPELL_TOWNPORTAL) {
        static AdvScreenCtx c;
        if (!hero_fs_open(&stopped))
            return;
        adv_ctx(&c);
        target = townportal_run(&c, i);
        fs_back_to_map(stopped);
        if (target < 0)
            return;
    }
    if (sp == SPELL_VISIONS) { /* a dialog for each monster near, nearest first */
        static int32_t mon[32];
        static ActMessage vm;
        int n = advspell_visions(&world, fog.bits ? &fog : NULL, i, mon, 32);
        for (k = 0; k < n; k++) {
            advspell_vision_message(&world, i, mon[k], &vm);
            act_dialog(&vm, DLG_OK);
        }
    }
    if (!advspell_cast(&world, i, (unsigned)sp, target, &r))
        return;
    Printf("cast %s: hero at (%ld,%ld), %ld spell points, %ld move points left\n", (ULONG)spell_info((unsigned)sp)->name, (LONG)h->x,
           (LONG)h->y, (LONG)h->st.spell_points, (LONG)h->move_points);
    for (k = 0; k < r.nmsg; k++) {
        msg_audio(&r.msg[k]);
        act_dialog(&r.msg[k], DLG_OK);
    }
    act_sound(r.sound);
    apply_changes(&r);
    extras_sync();
    adv_event(i, &r);
    update_hero(i);
    set_marks(i);
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
}

/* Interface::AdventureMap::EventDigArtifact */
static void adv_dig(void)
{
    static ActionResult r;
    int res, k;
    if (sel < 0 || world.heroes[sel].gone)
        return;
    res = advmap_dig(&world, sel, &r);
    for (k = 0; k < r.nmsg; k++) {
        msg_audio(&r.msg[k]);
        act_dialog(&r.msg[k], DLG_OK);
    }
    if (res > 0)
        focus_music(); /* after the Ultimate Artifact's music */
    apply_changes(&r);
    update_hero(sel);
    set_marks(sel);
    panelinfo_invalidate();
    update_panel();
    Printf("dig: %ld\n", (LONG)res);
    if (res >= 0)
        game_over_check(); /* the Ultimate Artifact may win the game */
}

/* Interface::AdventureMap::EventAdventureDialog */
static BOOL camp_info(void);
static void adv_options(void)
{
    static AdvScreenCtx c;
    BOOL stopped;
    int r;
    if (!hero_fs_open(&stopped))
        return;
    adv_ctx(&c);
    r = advopts_run(&c, sel >= 0);
    if (r == AO_WORLD)
        viewworld_run(&c, VW_ONLY_VISIBLE);
    else if (r == AO_PUZZLE) {
        if (music_available(MUS_PUZZLE))
            music_play_event(MUS_PUZZLE);
        puzzle_run(&c);
        stopped = TRUE; /* the map's music again */
    }
    fs_back_to_map(stopped);
    if (r == AO_INFO && campaign.active) /* EventScenarioInformation: the campaign's screen */
        camp_info();
    else if (r == AO_INFO) /* TODO: Dialog::GameInfo */
        message(NULL, "Not in this version yet.");
    else if (r == AO_DIG)
        adv_dig();
}

/* Game::HotKeyEvent WORLD_CAST_SPELL (C), WORLD_ADVENTURE_OPTIONS (A), WORLD_PUZZLE_MAP (P),
 * WORLD_DIG_ARTIFACT (D), WORLD_VIEW_WORLD (V): raw key codes. */
static void adv_hotkey(UWORD key)
{
    switch (key) {
    case 0x33: adv_cast_spell(); break;
    case 0x20: adv_options(); break;
    case 0x19: adv_puzzle(); break;
    case 0x22: adv_dig(); break;
    case 0x34: adv_view_world(VW_ONLY_VISIBLE); break;
    }
}

/* ---------------------------------------------------------------- right-click information */

/* fheroes2 Dialog::QuickInfo (dialog/dialog_quickinfo.cpp) for the map, the panel's hero and
 * castle lists (HeroesIcons / CastleIcons::ActionListPressRight: QuickInfoAtPosition), the radar
 * (Radar::QueueEventProcessing: "World Map"), the buttons (ButtonsPanel::QueueEventProcessing)
 * and the status window (StatusWindow::QueueEventProcessing). The texts: qinfo.h; the windows:
 * quickinfo.h. A window is drawn into the map's ring like run_dialog's dialogs (fast RAM canvas,
 * no chip RAM) and stays while the right button is held.
 * Differences: the lists are at the bottom here, so their windows stand on the panel's top edge
 * above the slot (fheroes2: left of the lists at their top); the radar does not show where the
 * hero or castle is meanwhile (RadarUpdater). */

static const char *qi_shot; /* the test rig: the next window is shot with this label and closes */

/* Until the right button is let go (a click or a key closes it too). */
static void qi_wait_release(void)
{
    struct Window *w = display_window();
    BOOL up = FALSE;
    while (!up) {
        struct IntuiMessage *m;
        show(view_x, view_y, view_mode);
        display_wait_frame();
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG cls = m->Class;
            UWORD code = m->Code;
            if (have_pointer && (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS))
                pointer_move(m->MouseX, m->MouseY);
            if ((cls == IDCMP_MOUSEBUTTONS && (code == MENUUP || code == SELECTDOWN)) || (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX)))
                up = TRUE;
            ReplyMsg((struct Message *)m);
        }
    }
}

/* q's window: centred on the tile under (sx, sy) and kept in the map band
 * (Interface::getPopupWindowPosition), or with on_panel above the panel at sx. */
static void qi_window(const QInfo *q, WORD sx, WORD sy, BOOL on_panel)
{
    Canvas cv;
    UBYTE *mem, *under[8];
    WORD ww, wh, x, y, off, band = (WORD)band_px[view_mode];
    LONG mx, my;
    ULONG pb;
    int p;
    quickinfo_size(q->kind, &ww, &wh);
    if (!ww || wh > band)
        return;
    if (on_panel)
        x = (WORD)(sx - ww / 2), y = (WORD)(band - wh);
    else {
        x = (WORD)(floor_div(view_x + sx, TILE) * TILE - view_x + TILE / 2 - ww / 2);
        y = (WORD)(floor_div(view_y + sy, TILE) * TILE - view_y + TILE / 2 - wh / 2);
    }
    if (x > SCREEN_W - ww) x = (WORD)(SCREEN_W - ww);
    if (y > band - wh) y = (WORD)(band - wh);
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    mx = floor_div(view_x + x, 8) * 8; /* byte aligned in the map */
    my = view_y + y;
    off = (WORD)(view_x + x - mx);
    cv.w = (UWORD)((off + ww + 15) & ~15);
    cv.h = (UWORD)wh;
#ifdef H2_RTG /* chunky: what was there, then the window, w bytes per row each */
    cv.bpr = cv.w;
    pb = (ULONG)cv.bpr * cv.h;
    if (!(mem = AllocVec(2 * pb, MEMF_ANY)))
        return;
    for (p = 0; p < 8; p++)
        under[p] = mem, cv.plane[p] = mem + pb;
    cv.mem = NULL;
    ring_copy_rect(&ring, mx, my, cv.bpr, cv.h, under, cv.bpr, FALSE);
    CopyMem(mem, mem + pb, pb);
#else
    cv.bpr = (UWORD)(cv.w / 8);
    pb = (ULONG)cv.bpr * cv.h;
    if (!(mem = AllocVec(16 * pb, MEMF_ANY)))
        return;
    for (p = 0; p < 8; p++)
        under[p] = mem + p * pb, cv.plane[p] = mem + (8 + p) * pb;
    cv.mem = NULL;
    ring_copy_rect(&ring, mx, my, cv.bpr, cv.h, under, cv.bpr, FALSE);
    CopyMem(mem, mem + 8 * pb, 8 * pb);
#endif
    quickinfo_draw(&cv, off, 0, &world, world.human, q);
    ring_copy_rect(&ring, mx, my, cv.bpr, cv.h, cv.plane, cv.bpr, TRUE);
    if (qi_shot) {
        show(view_x, view_y, view_mode);
        display_wait_frame();
        display_wait_frame();
        shot(qi_shot);
        qi_shot = NULL;
    } else
        qi_wait_release();
    ring_copy_rect(&ring, mx, my, cv.bpr, cv.h, under, cv.bpr, TRUE); /* what was there, exactly */
    FreeVec(mem);
    fps_reset();
}

/* fheroes2::showStandardTextMessage( title, text, Dialog::ZERO ): until the button is let go. */
static void qi_message(const char *title, const char *body)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = DLG_NO_BUTTONS;
    run_dialog(&s);
}

/* The adventure buttons' right-click texts (ButtonsPanel), in ADVBTNS order. */
static const char *const button_tips[8][2] = {
    { "Next Hero", "Select the next Hero." },
    { "Hero Movement", "Start the Hero's movement along the current path or re-visit the object occupied by the Hero. Press and hold this "
                       "button to reset the Hero's path." },
    { "Kingdom Summary", "View a summary of your Kingdom." },
    { "Cast Spell", "Cast an adventure spell." },
    { "End Turn", "End your turn and let the computer take its turn." },
    { "Adventure Options", "Bring up the adventure options menu." },
    { "File Options", "Bring up the file options menu, allowing you to load, save, start a new game or quit." },
    { "System Options", "Bring up the system options menu, allowing you to customize your game." },
};

/* The right button went down at (px, py) of the screen. */
static void right_click(int mode, WORD px, WORD py)
{
    static QInfo q;
    int k;
    if (hide_map)
        return; /* hot seat: between two players' turns */
    if (py < band_px[mode]) { /* Interface::AdventureMap::mouseCursorAreaPressRight */
        LONG tx = floor_div(view_x + px, TILE), ty = floor_div(view_y + py, TILE);
        if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
            return;
        qinfo_map(&world, fog.bits ? &fog : NULL, world.human, sel, (int)(ty * map_w + tx), &q);
        qi_window(&q, px, py, FALSE);
    } else if (mode == M_PANEL) {
        WORD x = px, y = (WORD)(py - UI_PANEL_Y);
        int hit = panellist_hit(x, y);
        memset(&q, 0, sizeof q);
        if (hit >= 0 && hit < LIST_SLOTS) {
            if (hit < nhero_list) {
                q.kind = QI_HERO, q.index = hero_list[hit];
                qi_window(&q, px, py, TRUE);
            }
            return;
        }
        if (hit >= LIST_SLOTS) {
            if (hit - LIST_SLOTS < ncastle_list) {
                q.kind = QI_CASTLE, q.index = castle_list[hit - LIST_SLOTS];
                qi_window(&q, px, py, TRUE);
            }
            return;
        }
        if (x >= RX - UI_PANEL_PLANE_X && x < RX - UI_PANEL_PLANE_X + RW && y >= RY && y < RY + RH) {
            qi_message("World Map", "A miniature view of the known world. Left click to move viewing area.");
            return;
        }
        for (k = 0; k < 8; k++) {
            WORD bx = (WORD)(336 + (k % 4) * 36), by = (WORD)(16 + (k / 4) * 36);
            if (x >= bx && x < bx + 36 && y >= by && y < by + 36) {
                qi_message(button_tips[k][0], button_tips[k][1]);
                return;
            }
        }
        if (x >= 336 && y >= 16)
            qi_message("Status Window", "This window provides information on the status of your hero or kingdom, and shows the date.");
    } else if (mode == M_MINI) {
        static const UBYTE mini_buttons[6] = { B_NEXT_HERO, B_MOVE, B_KINGDOM, B_SPELL, B_END_TURN, B_SYSTEM };
        WORD y = (WORD)(py - UI_MINI_Y);
        for (k = 0; k < 6; k++) {
            WORD bx = (WORD)(UI_TOGGLE_X - 4 - 6 * 26 + k * 26);
            if (px >= bx && px < bx + 25 && y >= 3 && y < 28)
                qi_message(button_tips[mini_buttons[k]][0], button_tips[mini_buttons[k]][1]);
        }
    }
}

/* Dialog::QuickInfo( tile ) while Dimension Door picks a tile (GetDimensionDoorDestination). */
static void dd_quick_info(WORD px, WORD py)
{
    static QInfo q;
    LONG tx = floor_div(view_x + px, TILE), ty = floor_div(view_y + py, TILE);
    if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h)
        return;
    memset(&q, 0, sizeof q);
    q.kind = QI_TILE;
    qinfo_tile_text(&world, fog.bits ? &fog : NULL, world.human, sel, (int)(ty * map_w + tx), q.text, sizeof q.text);
    qi_window(&q, px, py, FALSE);
}

/* ---------------------------------------------------------------- ADVTEST */

typedef struct {
    UBYTE phase; /* the fscreen phase it waits for, 0 any */
    char op;     /* 'S' screenshot, 'B' the book's spell a, 'A' advscreen_pos(a, b), 'O' the dialog's OK, 'E' Esc */
    WORD a, b;
    const char *label;
} AdvStep;

static const AdvStep *at_steps;
static int at_i, at_wait, at_idle, at_nev, at_iev;
static FsInput at_ev[4];
static int at_book[12], at_nbook; /* the test hero's adventure spells in the book's order */
static int at_refused;                /* the book's "cannot cast" messages so far */

static void at_start(const AdvStep *s)
{
    at_steps = s;
    at_i = at_wait = at_idle = at_nev = at_iev = 0;
}

static void at_click(WORD x, WORD y)
{
    if (have_pointer)
        pointer_move(x, y);
    memset(at_ev, 0, sizeof at_ev);
    at_ev[0].kind = FS_IN_MOVE, at_ev[0].x = x, at_ev[0].y = y;
    at_ev[1].kind = FS_IN_DOWN, at_ev[1].x = x, at_ev[1].y = y;
    at_ev[2].kind = FS_IN_UP, at_ev[2].x = x, at_ev[2].y = y;
    at_nev = 3, at_iev = 0;
}

static int at_hook(void *user, int phase, FsInput *in)
{
    const AdvStep *st;
    WORD x = 0, y = 0;
    (void)user;
    if (at_iev < at_nev) {
        *in = at_ev[at_iev++];
        return 1;
    }
    at_nev = at_iev = 0;
    if (!at_steps || !at_steps[at_i].op || (at_steps[at_i].phase && at_steps[at_i].phase != phase)) {
        /* a message the script did not ask for (a spell refused): shot, OK; the script done
         * and the book still open: closed */
        if ((phase == HS_PHASE_DIALOG || phase == AS_PHASE_DIALOG || (phase == HS_PHASE_BOOK && (!at_steps || !at_steps[at_i].op))) &&
            ++at_wait >= 25) {
            at_wait = 0;
            if (phase == HS_PHASE_BOOK) {
                memset(in, 0, sizeof *in);
                in->kind = FS_IN_KEY, in->code = FS_K_ESC;
                return 1;
            }
            {
                char l[16];
                snprintf(l, sizeof l, "refused%d", ++at_refused);
                display_wait_frame();
                at_shot(l);
            }
            if (fs_dialog_button_pos(DLG_BUTTON_OK, &x, &y)) {
                at_click(x, y);
                *in = at_ev[at_iev++];
                return 1;
            }
            return 0;
        }
        if (++at_idle > 1500) { /* stuck: out */
            Printf("adv test: stuck at step %ld in phase %ld\n", (LONG)at_i, (LONG)phase);
            memset(in, 0, sizeof *in);
            in->kind = FS_IN_KEY, in->code = FS_K_ESC;
            at_idle = 0;
            return 1;
        }
        return 0;
    }
    at_idle = 0;
    if (++at_wait < 25)
        return 0;
    at_wait = 0;
    st = &at_steps[at_i++];
    switch (st->op) {
    case 'S':
        display_wait_frame();
        at_shot(st->label);
        break;
    case 'B': {
        int k;
        for (k = 0; k < at_nbook && at_book[k] != st->a; k++)
            ;
        if (k < at_nbook && heroscreen_pos(HP_BOOK_SPELL, k, &x, &y))
            at_click(x, y);
        else
            Printf("adv test: spell %ld not in the book\n", (LONG)st->a);
        break;
    }
    case 'A':
        if (advscreen_pos(st->a, st->b, &x, &y))
            at_click(x, y);
        break;
    case 'O':
        if (fs_dialog_button_pos(DLG_BUTTON_OK, &x, &y))
            at_click(x, y);
        break;
    case 'E':
        memset(in, 0, sizeof *in);
        in->kind = FS_IN_KEY, in->code = FS_K_ESC;
        return 1;
    }
    if (at_iev < at_nev) {
        *in = at_ev[at_iev++];
        return 1;
    }
    return 0;
}

/* The test hero gets these spells (the book's order: by name, as heroscreen.c sorts). */
static void at_spells(Hero *h, const int *sp, int n)
{
    int k, j;
    if (!herostats_has_spell_book(&h->st))
        herostats_add_artifact(&h->st, ART_MAGIC_BOOK);
    for (k = 0; k < n; k++)
        h->st.spells[sp[k] / 32] |= 1u << (sp[k] % 32);
    h->st.knowledge = 30;
    h->st.spell_points = 300;
    at_nbook = 0;
    for (k = SPELL_VIEWMINES; k <= SPELL_SETWGUARDIAN; k++)
        if (herostats_knows_spell(&h->st, (unsigned)k) && at_nbook < 12)
            at_book[at_nbook++] = k;
    for (k = 1; k < at_nbook; k++) {
        int v = at_book[k];
        for (j = k; j > 0 && strcmp(spell_info((unsigned)at_book[j - 1])->name, spell_info((unsigned)v)->name) > 0; j--)
            at_book[j] = at_book[j - 1];
        at_book[j] = v;
    }
}

static const char *at_label(const char *l) /* dialog_shot's label with the prefix */
{
    static char b[4][40];
    static int k;
    k = (k + 1) % 4;
    snprintf(b[k], sizeof b[k], "%s%s", at_prefix, l);
    return b[k];
}

static void at_frames(int n)
{
    while (n-- > 0) {
        LONG vx = view_x, vy = view_y;
        if (want_vx >= 0)
            vx = want_vx, vy = want_vy, want_vx = -1;
        clamp(&vx, &vy, view_mode);
        frame(vx, vy, view_mode);
    }
}

/* Walk hero i to tile t (two clicks, as the player does), new days on the way; FALSE if no route. */
static BOOL at_walk(int i, LONG t, const char *mid)
{
    Hero *h = &world.heroes[i];
    int f, days = 0;
    ULONG late0, frames0;
    map_click(t % map_w, t / map_w);
    if (h->path.dest != t) {
        Printf("adv test: no route to (%ld,%ld)\n", t % map_w, t / map_w);
        return FALSE;
    }
    Printf("adv test: %s walks %ld steps to (%ld,%ld)\n", (ULONG)h->name, (LONG)h->path.len, t % map_w, t / map_w);
    map_click(t % map_w, t / map_w);
    late0 = stats.late, frames0 = stats.frames;
    for (f = 0; f < 8000; f++) {
        LONG vx = movers[i].tx * TILE + movers[i].bx - SCREEN_W / 2, vy = movers[i].ty * TILE + movers[i].by - band_px[view_mode] / 2;
        clamp(&vx, &vy, view_mode);
        frame(vx, vy, view_mode);
        if (mid && f == 40)
            at_shot(mid);
        if (!h->moving) {
            if (h->gone || h->path.dest < 0 || h->path.done >= h->path.len || days > 6)
                break;
            end_turn();
            days++;
            h->moving = 1;
        }
    }
    Printf("adv test: walked in %ld frames, %ld late\n", stats.frames - frames0, stats.late - late0);
    at_frames(4);
    return TRUE;
}

/* ADVTEST=OBJECTS helpers: the first tile of an object type (with tilestate's m0 set if
 * need_meta), -1 if none. */
static LONG at_find(unsigned type, BOOL need_meta)
{
    LONG t;
    for (t = 0; t < (LONG)map_w * map_h; t++)
        if (world.types[t] == type && !world.hero_at[t]) {
            const TileMeta *m = tilestate_get(&world, (int)t);
            if (!need_meta || (m && m->m0))
                return t;
        }
    return -1;
}

/* Hero i put on a free tile next to t (on water if water) from which a step onto t is allowed;
 * FALSE if there is none. */
static BOOL at_next_to(int i, LONG t, BOOL water)
{
    static const UBYTE dirs[8] = { D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_RIGHT, D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT };
    Hero *h = &world.heroes[i];
    int k;
    for (k = 0; k < 8; k++) {
        int n = dir_neighbour(&world.map, (int)t, dirs[k]), j;
        unsigned back = dirs[(k + 4) % 8];
        if (n < 0 || world.hero_at[n] || world.types[n] >= 128 || !(world.pass[n] & D_CENTER) || tile_is_water(&world.map, n) != water)
            continue;
        j = dir_neighbour(&world.map, n, back);
        if (j != (int)t || !pass_can_move_ex(&world.map, world.pass, world.types, n, back, h->color))
            continue;
        advmap_move_hero(&world, i, n);
        h->move_points = 3000;
        h->path.len = h->path.done = 0, h->path.dest = -1;
        hero_relocated(i);
        at_frames(4);
        return TRUE;
    }
    Printf("adv test: no tile next to (%ld,%ld)\n", t % map_w, t / map_w);
    return FALSE;
}

/* ADVTEST=OBJECTS (ColosCav has all of them): a map event on the way (the hero stops on it), then
 * the hero next to stone liths, a whirlpool, a Daemon Cave, a Sphinx (the right answer typed),
 * the Alchemist's Tower (with a cursed artifact), the Sirens, a jail, a Traveller's Tent and a
 * barrier of its colour, stepping onto / up to each; every dialog a screenshot (obj-1...). */
static void at_objects(int i)
{
    Hero *h = &world.heroes[i];
    static const UBYTE dirs[4] = { D_TOP, D_RIGHT, D_BOTTOM, D_LEFT };
    LONG t;
    int k, before;
    char pre[40];
    snprintf(pre, sizeof pre, "%sobj-", at_prefix);
    dialog_shot_prefix = pre;
    dialog_shot_n = 0;
    for (k = 0; k < ARMY_SLOTS; k++) /* enough for the Daemon's servants */
        if (h->st.army.t[k].count)
            h->st.army.t[k].count = (UWORD)(h->st.army.t[k].count * 20 < 60000 ? h->st.army.t[k].count * 20 : 60000);
    world.kingdoms[world.human].res[RS_GOLD] += 5000;
    /* a map event for this colour, crossed on a straight route of 2 steps */
    for (t = 0; t < (LONG)map_w * map_h; t++) {
        const TileMeta *m = tilestate_get(&world, (int)t);
        if (world.types[t] != OBJ_EVENT || !m || !(m->m0 & 1u << world.human))
            continue;
        for (k = 0; k < 4; k++) {
            int a = dir_neighbour(&world.map, (int)t, dirs[k]), b = dir_neighbour(&world.map, (int)t, dirs[(k + 2) % 4]);
            if (a < 0 || b < 0 || world.types[a] >= 128 || world.types[b] >= 128 || world.hero_at[a] || world.hero_at[b] ||
                tile_is_water(&world.map, a) || tile_is_water(&world.map, b) || !(world.pass[a] & D_CENTER) || !(world.pass[b] & D_CENTER))
                continue;
            advmap_move_hero(&world, i, a);
            h->move_points = 3000;
            hero_relocated(i);
            at_frames(4);
            map_click(b % map_w, b / map_w);
            if (h->path.dest != b || h->path.len != 2)
                continue;
            map_click(b % map_w, b / map_w);
            for (before = 0; before < 400 && h->moving; before++)
                at_frames(1);
            Printf("adv test: event at (%ld,%ld): the hero stopped at (%ld,%ld), %ld of %ld steps\n", t % map_w, t / map_w, (LONG)h->x,
                   (LONG)h->y, (LONG)h->path.done, (LONG)h->path.len);
            at_shot("event");
            break;
        }
        if (k < 4)
            break;
    }
    if (t == (LONG)map_w * map_h)
        Printf("adv test: no event to cross\n");
    if ((t = at_find(OBJ_STONE_LITHS, FALSE)) >= 0 && at_next_to(i, t, FALSE) && at_walk(i, t, NULL))
        Printf("adv test: stone liths at (%ld,%ld): the hero came out at (%ld,%ld)\n", t % map_w, t / map_w, (LONG)h->x, (LONG)h->y);
    if ((t = at_find(OBJ_WHIRLPOOL, FALSE)) >= 0 && at_next_to(i, t, TRUE) && at_walk(i, t, NULL))
        Printf("adv test: whirlpool at (%ld,%ld): the hero came out at (%ld,%ld)\n", t % map_w, t / map_w, (LONG)h->x, (LONG)h->y);
    if ((t = at_find(OBJ_SIRENS, FALSE)) >= 0 && at_next_to(i, t, TRUE)) {
        ULONG exp = h->st.experience;
        at_walk(i, t, NULL);
        Printf("adv test: sirens: experience %ld -> %ld\n", (LONG)exp, (LONG)h->st.experience);
    }
    /* back on land for the rest */
    if ((t = at_find(OBJ_DAEMON_CAVE, FALSE)) >= 0 && at_next_to(i, t, FALSE)) {
        LONG gold = world.kingdoms[world.human].res[RS_GOLD];
        at_walk(i, t, NULL);
        Printf("adv test: daemon cave: gold %ld -> %ld, the hero %s\n", gold, (LONG)world.kingdoms[world.human].res[RS_GOLD],
               (ULONG)(h->gone ? "died" : "lives"));
    }
    if (!h->gone && (t = at_find(OBJ_SPHINX, TRUE)) >= 0 && at_next_to(i, t, FALSE)) {
        unsigned size;
        const uint8_t *b = tilestate_block(&world, (int)t, &size);
        static char answer[16];
        snprintf(answer, sizeof answer, "%s", b && size >= SPHINX_BLOCK_MIN ? (const char *)b + 32 : "");
        sphinx_answer = answer;
        at_walk(i, t, NULL);
        sphinx_answer = NULL;
        Printf("adv test: sphinx answered \"%s\": the hero %s\n", (ULONG)answer, (ULONG)(h->gone ? "died" : "lives"));
    }
    if (!h->gone && (t = at_find(OBJ_ALCHEMIST_TOWER, FALSE)) >= 0 && at_next_to(i, t, FALSE)) {
        herostats_add_artifact(&h->st, ART_TAX_LIEN);
        at_walk(i, t, NULL);
        Printf("adv test: alchemist: %ld cursed artifacts left\n", (LONG)action_cursed_artifacts(&h->st));
    }
    if (!h->gone && (t = at_find(OBJ_JAIL, TRUE)) >= 0 && at_next_to(i, t, FALSE)) {
        before = kingdom_hero_count(&world, world.human);
        at_walk(i, t, NULL);
        Printf("adv test: jail: heroes %ld -> %ld\n", (LONG)before, (LONG)kingdom_hero_count(&world, world.human));
        at_shot("jail");
    }
    if (!h->gone && (t = at_find(OBJ_TRAVELLER_TENT, TRUE)) >= 0 && at_next_to(i, t, FALSE)) {
        unsigned colour = tilestate_get(&world, (int)t)->m0;
        LONG bar;
        at_walk(i, t, NULL);
        for (bar = 0; bar < (LONG)map_w * map_h; bar++)
            if (world.types[bar] == OBJ_BARRIER && tilestate_get(&world, (int)bar) && tilestate_get(&world, (int)bar)->m0 == colour)
                break;
        if (bar < (LONG)map_w * map_h && at_next_to(i, bar, FALSE)) {
            at_walk(i, bar, NULL);
            Printf("adv test: barrier of colour %ld at (%ld,%ld): %s\n", (LONG)colour, bar % map_w, bar / map_w,
                   (ULONG)(world.types[bar] == OBJ_BARRIER ? "still there" : "gone"));
            at_shot("barrier");
        }
    }
    dialog_shot_prefix = NULL;
    Printf("adv test: objects done, %ld dialogs\n", (LONG)dialog_shot_n);
}

/* ADVTEST=QINFO: the right-click information by script, each window a screenshot (qi_shot):
 * the player's hero, an enemy hero brought next to it (limited, then after Identify Hero), the
 * player's castle, an enemy castle in sight (without, then with a Thieves' Guild), the nearest
 * monster (an estimate, then under Visions), a resource, a mine, an object, the ground, a fogged
 * tile, the panel's hero and castle lists, the radar and a button. */
static LONG qi_nearest(const Hero *h, int type, BOOL fogged) /* -1 if none; type -1: any action object */
{
    LONG t, best = -1, bd = 0;
    for (t = 0; t < (LONG)map_w * map_h; t++) {
        unsigned ty = world.types[t];
        BOOL fg = fog.bits && fog_is(&fog, (int)t, world.human);
        LONG dx = t % map_w - h->x, dy = t / map_w - h->y;
        if (fg != fogged || (type >= 0 && ty != (unsigned)type) ||
            (type < 0 && (ty < 128 || ty == OBJ_HERO || ty == OBJ_MONSTER || ty == OBJ_CASTLE || ty == OBJ_RESOURCE || ty == OBJ_MINE ||
                          ty == OBJ_ACTION_COAST || ty == OBJ_EVENT || ty == OBJ_BOAT)))
            continue;
        if (best < 0 || dx * dx + dy * dy < bd)
            best = t, bd = dx * dx + dy * dy;
    }
    return best;
}

static void qi_at(LONG t, const char *label)
{
    static QInfo q;
    char b[QINFO_TEXT];
    int k;
    if (t < 0) {
        Printf("qinfo test: %s: none\n", (ULONG)label);
        return;
    }
    center_on(t % map_w, t / map_w);
    at_frames(4);
    qinfo_map(&world, fog.bits ? &fog : NULL, world.human, sel, (int)t, &q);
    for (k = 0; q.text[k]; k++)
        b[k] = q.text[k] == '\n' ? '|' : q.text[k];
    b[k] = 0;
    Printf("qinfo test: %s at (%ld,%ld): kind %ld index %ld '%s'\n", (ULONG)label, t % map_w, t / map_w, (LONG)q.kind, (LONG)q.index, (ULONG)b);
    qi_shot = at_label(label);
    right_click(view_mode, (WORD)((t % map_w) * TILE - view_x + TILE / 2), (WORD)((t / map_w) * TILE - view_y + TILE / 2));
    qi_shot = NULL;
}

static void qi_test(int i)
{
    static ActionResult r;
    static const int spells[] = { SPELL_IDENTIFYHERO, SPELL_VISIONS };
    Hero *h = &world.heroes[i];
    LONG ht = world_index(&world, h->x, h->y), t;
    int e, k, c;
    WORD x, y;
    at_spells(h, spells, 2);
    qi_at(ht, "hero-own");
    /* an enemy hero two tiles away */
    for (e = 0; e < world.nheroes && (world.heroes[e].gone || world.heroes[e].color >= 6 || world.heroes[e].color == world.human); e++)
        ;
    for (t = -1, k = 2; e < world.nheroes && t < 0 && k <= 4; k++) {
        static const BYTE d[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 1, 1 }, { -1, 1 }, { 1, -1 }, { -1, -1 } };
        int j;
        for (j = 0; j < 8 && t < 0; j++) {
            LONG nx = h->x + d[j][0] * k, ny = h->y + d[j][1] * k, nt = ny * map_w + nx;
            if (nx >= 0 && ny >= 0 && nx < map_w && ny < map_h && world.types[nt] < 128 && !world.hero_at[nt] && (world.pass[nt] & D_CENTER) &&
                !tile_is_water(&world.map, (int)nt) && world.types[nt] != OBJ_EVENT)
                t = nt;
        }
    }
    if (t >= 0) {
        advmap_move_hero(&world, e, (int)t);
        hero_relocated(e);
        qi_at(t, "hero-enemy");
        if (advspell_cast(&world, i, SPELL_IDENTIFYHERO, -1, &r))
            qi_at(t, "hero-identified");
    } else
        Printf("qinfo test: no enemy hero\n");
    /* castles */
    for (c = 0; c < world.ncastles && world.castles[c].color != world.human; c++)
        ;
    if (c < world.ncastles)
        qi_at(world_index(&world, world.castles[c].x, world.castles[c].y), "castle-own");
    {
        LONG best = -1, bd = 0;
        int o;
        for (o = 0; o < world.ncastles; o++) {
            const Castle *cs = &world.castles[o];
            LONG ct = world_index(&world, cs->x, cs->y), dx = cs->x - h->x, dy = cs->y - h->y;
            if (cs->color == world.human)
                continue;
            if (best < 0 || dx * dx + dy * dy < bd)
                best = ct, bd = dx * dx + dy * dy;
        }
        if (best >= 0 && fog.bits && fog_is(&fog, (int)best, world.human)) /* out of sight: as if a hero had been there */
            reveal(best % map_w, best / map_w, 3, world.human);
        qi_at(best, "castle-other");
        if (best >= 0 && c < world.ncastles) {
            world.castles[c].buildings |= BUILD_THIEVESGUILD;
            qi_at(best, "castle-guild");
            world.castles[c].buildings &= ~BUILD_THIEVESGUILD;
        }
    }
    /* a monster, then under Visions */
    if ((t = qi_nearest(h, OBJ_MONSTER, FALSE)) < 0 && (t = qi_nearest(h, OBJ_MONSTER, TRUE)) >= 0)
        reveal(t % map_w, t / map_w, 2, world.human);
    qi_at(t, "monster");
    if (t >= 0) {
        if (!advspell_visions_mark(&world, fog.bits ? &fog : NULL, i) || !advmap_vision_has(&world, world.human, (int32_t)t))
            advmap_vision_add(&world, world.human, (int32_t)t); /* out of the spell's reach: as if it were in it */
        qi_at(t, "monster-visions");
    }
    qi_at(qi_nearest(h, OBJ_RESOURCE, FALSE), "resource");
    qi_at(qi_nearest(h, OBJ_MINE, FALSE), "mine");
    qi_at(qi_nearest(h, -1, FALSE), "object");
    for (t = ht + 1; t < (LONG)map_w * map_h && world.types[t] != OBJ_NONE; t++)
        ;
    qi_at(t < (LONG)map_w * map_h ? t : -1, "ground");
    qi_at(qi_nearest(h, OBJ_NONE, TRUE), "fog");
    /* the panel */
    select_hero(i);
    at_frames(4);
    if (view_mode == M_PANEL) {
        for (k = 0; k < 2; k++) {
            BOOL found = FALSE;
            for (y = 0; y < 180 && !found; y += 4)
                for (x = 0; x < 640 && !found; x += 4)
                    if (panellist_hit(x, y) == k * LIST_SLOTS)
                        found = TRUE;
            if (found) {
                qi_shot = at_label(k ? "list-castle" : "list-hero");
                right_click(M_PANEL, (WORD)(x + 4), (WORD)(UI_PANEL_Y + y + 4)); /* inside the slot */
                qi_shot = NULL;
            }
        }
        dialog_shot = at_label("radar");
        right_click(M_PANEL, (WORD)(RX - UI_PANEL_PLANE_X + RW / 2), (WORD)(UI_PANEL_Y + RY + RH / 2));
        dialog_shot = at_label("button");
        right_click(M_PANEL, 336 + 36 * 0 + 18, UI_PANEL_Y + 16 + 36 + 18); /* End Turn */
        dialog_shot = NULL;
    }
    at_frames(4);
    at_shot("map");
}

/* ADVTEST=SPELLS: the book, View All (zoomed), Dimension Door, Town Portal, View Mines, Visions,
 * Summon Boat, Identify Hero; the adventure options, the puzzle with pieces, digging.
 * ADVTEST=BOATS: the nearest boat boarded, a voyage, ashore, Summon Boat; a shipyard's boat. */
static void adv_test(const char *kind)
{
    static const int spells[] = { SPELL_VIEWALL, SPELL_VIEWMINES, SPELL_DIMENSIONDOOR, SPELL_TOWNPORTAL, SPELL_VISIONS,
                                  SPELL_SUMMONBOAT, SPELL_IDENTIFYHERO, SPELL_TOWNGATE, SPELL_SETFGUARDIAN, SPELL_HAUNT };
    static const AdvStep s_guard[] = { { HS_PHASE_BOOK, 'B', SPELL_SETFGUARDIAN, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_haunt[] = { { HS_PHASE_BOOK, 'B', SPELL_HAUNT, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_viewall[] = { { HS_PHASE_BOOK, 'S', 0, 0, "book" }, { HS_PHASE_BOOK, 'B', SPELL_VIEWALL, 0, NULL },
                                         { AS_PHASE_WORLD, 'S', 0, 0, "viewall" }, { AS_PHASE_WORLD, 'A', AP_WORLD_ZOOM, 0, NULL },
                                         { AS_PHASE_WORLD, 'S', 0, 0, "viewall-zoom" }, { AS_PHASE_WORLD, 'A', AP_WORLD_MAP, 4, NULL },
                                         { AS_PHASE_WORLD, 'S', 0, 0, "viewall-moved" }, { AS_PHASE_WORLD, 'A', AP_WORLD_EXIT, 0, NULL },
                                         { 0, 0, 0, 0, NULL } };
    static const AdvStep s_dd[] = { { HS_PHASE_BOOK, 'B', SPELL_DIMENSIONDOOR, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_portal[] = { { HS_PHASE_BOOK, 'B', SPELL_TOWNPORTAL, 0, NULL }, { AS_PHASE_PORTAL, 'S', 0, 0, "portal" },
                                        { AS_PHASE_PORTAL, 'A', AP_PORTAL_ROW, 0, NULL }, { AS_PHASE_PORTAL, 'O', 0, 0, NULL },
                                        { 0, 0, 0, 0, NULL } };
    static const AdvStep s_mines[] = { { HS_PHASE_BOOK, 'B', SPELL_VIEWMINES, 0, NULL }, { AS_PHASE_WORLD, 'S', 0, 0, "viewmines" },
                                       { AS_PHASE_WORLD, 'A', AP_WORLD_EXIT, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_visions[] = { { HS_PHASE_BOOK, 'B', SPELL_VISIONS, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_identify[] = { { HS_PHASE_BOOK, 'B', SPELL_IDENTIFYHERO, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_summon[] = { { HS_PHASE_BOOK, 'B', SPELL_SUMMONBOAT, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_gate[] = { { HS_PHASE_BOOK, 'B', SPELL_TOWNGATE, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_puzzle[] = { { AS_PHASE_OPTIONS, 'S', 0, 0, "options" }, { AS_PHASE_OPTIONS, 'A', AP_OPTION, AO_PUZZLE, NULL },
                                        { AS_PHASE_PUZZLE, 'S', 0, 0, "puzzle" }, { AS_PHASE_PUZZLE, 'A', AP_PUZZLE_EXIT, 0, NULL },
                                        { 0, 0, 0, 0, NULL } };
    static const AdvStep s_world[] = { { AS_PHASE_OPTIONS, 'A', AP_OPTION, AO_WORLD, NULL }, { AS_PHASE_WORLD, 'S', 0, 0, "world" },
                                       { AS_PHASE_WORLD, 'A', AP_WORLD_EXIT, 0, NULL }, { 0, 0, 0, 0, NULL } };
    static const AdvStep s_dig[] = { { AS_PHASE_OPTIONS, 'A', AP_OPTION, AO_DIG, NULL }, { 0, 0, 0, 0, NULL } };
    Hero *h;
    int i, k;
    ULONG t0;
    for (i = 0; i < world.nheroes && (world.heroes[i].gone || world.heroes[i].color != world.human); i++)
        ;
    if (i == world.nheroes) {
        Printf("adv test: no hero\n");
        return;
    }
    h = &world.heroes[i];
    snprintf(at_prefix, sizeof at_prefix, "%s%c-", at_label_arg, (char)(kind[0] | 0x20));
    select_hero(i);
    at_frames(4);
    hero_hook = at_hook;
    hero_hook_user = NULL;
    auto_dialogs = TRUE;
    adv_auto = TRUE;
    if (!gf_stricmp(kind, "QINFO")) /* the right-click information */
        qi_test(i);
    else if (!gf_stricmp(kind, "OBJECTS"))
        at_objects(i);
    else if (!gf_stricmp(kind, "WORLD")) { /* View All on this map, zoomed */
        at_spells(h, spells, 10);
        at_start(s_viewall);
        adv_cast_spell();
    } else if (!gf_stricmp(kind, "BOATS")) {
        static Path p;
        LONG b = -1, t, c = -1;
        ULONG best = 0;
        h->move_points = 3000;
        path_update(&pf, &world, h);
        for (t = 0; t < (LONG)map_w * map_h; t++)
            if (world.types[t] == OBJ_BOAT && path_cost(&pf, (int32_t)t) && (b < 0 || path_cost(&pf, (int32_t)t) < best))
                b = t, best = path_cost(&pf, (int32_t)t);
        if (b < 0) {
            Printf("adv test: no boat to reach\n");
            goto done;
        }
        at_frames(2);
        at_shot("before");
        at_walk(i, b, NULL);
        Printf("adv test: boarded %ld at (%ld,%ld), on the water %ld, %ld points\n", (LONG)(world_index(&world, h->x, h->y) == b),
               (LONG)h->x, (LONG)h->y, (LONG)hero_on_boat(&world, h), (LONG)h->move_points);
        at_shot("boarded");
        /* a voyage: the water tile 5 to 8 steps away the route reaches first, then a coast */
        end_turn();
        at_frames(4);
        {
            /* the route search from the water, in the frames' spare time (prefetch_route), then the
             * click's share */
            ULONG t0 = now();
            int f;
            path_reset(&pf);
            path_update(&pf, &world, h);
            Printf("adv test: the search from the water %ld ms\n", us_since(t0) / 1000);
            path_reset(&pf);
            for (f = 0; f < 1000 && (pf.start < 0 || pf.pending); f++)
                at_frames(1);
            t0 = now();
            path_update(&pf, &world, h);
            Printf("adv test: the search from the water in the spare time of %ld frames, then %ld ms\n", (LONG)f, us_since(t0) / 1000);
            /* a click half a day and a day off before the spare time did any of it: today's search
             * (path_update_to), the same cost as the whole one's */
            for (f = 2; f >= 1; f--) {
                LONG best = -1;
                ULONG c, cw;
                for (t = 0; t < (LONG)map_w * map_h; t++)
                    if ((c = path_cost(&pf, (int32_t)t)) && c <= h->move_points / f && pf.nodes[t].from >= 0 &&
                        (best < 0 || c > path_cost(&pf, (int32_t)best)))
                        best = t;
                if (best < 0)
                    continue;
                cw = path_cost(&pf, (int32_t)best);
                path_reset(&pf);
                t0 = now();
                path_update_to(&pf, &world, h, (int32_t)best);
                c = path_cost(&pf, (int32_t)best);
                Printf("adv test: a click %s off at sea: %ld ms, today's search %ld tiles, cost %ld (the whole search's %ld)%s\n",
                       f == 2 ? "half a day" : "a day", us_since(t0) / 1000, (LONG)pf.day_n, (LONG)c, (LONG)cw,
                       pf.use_day && c == cw && path_build(&pf, &world, (int32_t)best, &p) > 0 ? "" : " FAIL");
                path_reset(&pf);
                path_update(&pf, &world, h);
            }
        }
        for (t = 0, b = -1; t < (LONG)map_w * map_h && b < 0; t++)
            if (world.types[t] == OBJ_NONE && tile_is_water(&world.map, (int)t) && path_build(&pf, &world, (int32_t)t, &p) >= 5 && p.len <= 8 &&
                path_cost(&pf, (int32_t)t) <= h->move_points)
                b = t;
        if (b >= 0) {
            at_walk(i, b, "sailing");
            at_shot("sailed");
            Printf("adv test: sailed to (%ld,%ld), %ld points left of %ld\n", (LONG)h->x, (LONG)h->y, (LONG)h->move_points,
                   (LONG)world_max_move_points(&world, h));
        }
        end_turn();
        at_frames(4);
        path_update(&pf, &world, h);
        for (t = 0, best = 0; t < (LONG)map_w * map_h; t++)
            if (!tile_is_water(&world.map, (int)t) && world.types[t] < 128 && path_cost(&pf, (int32_t)t) && (c < 0 || path_cost(&pf, (int32_t)t) < best))
                c = t, best = path_cost(&pf, (int32_t)t);
        if (c >= 0) {
            LONG from = -1, dx, dy;
            at_walk(i, c, NULL);
            for (dy = -1; dy <= 1; dy++) /* the boat it came in: next to it, its colour */
                for (dx = -1; dx <= 1; dx++)
                    if (h->x + dx >= 0 && h->y + dy >= 0 && h->x + dx < map_w && h->y + dy < map_h &&
                        world.types[(h->y + dy) * map_w + h->x + dx] == OBJ_BOAT &&
                        advmap_boat_color(&world, (int)((h->y + dy) * map_w + h->x + dx)) == h->color)
                        from = (h->y + dy) * map_w + h->x + dx;
            Printf("adv test: ashore at (%ld,%ld): on land %ld, its boat at (%ld,%ld)\n", (LONG)h->x, (LONG)h->y, (LONG)!hero_on_boat(&world, h),
                   from % map_w, from / map_w);
            at_shot("ashore");
        }
        /* Summon Boat from the shore, the next day */
        end_turn();
        at_frames(4);
        at_spells(h, spells, 10);
        at_start(s_summon);
        adv_cast_spell();
        at_frames(8);
        at_shot("summoned");
        /* the shipyard of the player's castle by the sea */
        for (k = 0; k < world.ncastles; k++)
            if (world.castles[k].color == world.human && castle_boat_tile(&world, k) >= 0 && !castle_has_boat(&world, k)) {
                int32_t ch[4];
                int n;
                world.castles[k].buildings |= BUILD_SHIPYARD;
                world.kingdoms[world.human].res[RS_GOLD] += BOAT_COST_GOLD;
                world.kingdoms[world.human].res[RS_WOOD] += BOAT_COST_WOOD;
                n = castle_buy_boat(&world, k, ch, 4);
                map_tiles_changed(ch, n);
                Printf("adv test: %s bought a boat: %ld at (%ld,%ld)\n", (ULONG)world.castles[k].name, (LONG)n, ch[0] % map_w, ch[0] / map_w);
                center_on(ch[0] % map_w, ch[0] / map_w);
                at_frames(4);
                at_shot("shipyard");
                break;
            }
    } else { /* SPELLS */
        TileState *ts = tilestate_of(&world);
        at_spells(h, spells, 10);
        /* some obelisks visited: pieces for the puzzle */
        for (k = 0, i = 0; ts && k < ts->n && i < 3; k++)
            if (ts->meta[k].type == OBJ_OBELISK) {
                visit_set(&world, sel, ts->meta[k].tile, OBJ_OBELISK, 1);
                i++;
            }
        advmap_puzzle_update(&world, h->color);
        i = sel;
        t0 = now();
        at_start(s_viewall);
        adv_cast_spell();
        Printf("adv test: View All done in %ld ms\n", us_since(t0) / 1000);
        at_start(s_dd);
        adv_cast_spell();
        at_frames(8);
        at_shot("dd-after");
        at_start(s_mines);
        adv_cast_spell();
        dialog_shot = at_label("visions");
        at_start(s_visions);
        adv_cast_spell();
        dialog_shot = at_label("identify");
        at_start(s_identify);
        adv_cast_spell();
        at_start(s_portal);
        adv_cast_spell();
        at_frames(8);
        at_shot("portal-after");
        dialog_shot = at_label("gate");
        at_start(s_gate);
        adv_cast_spell(); /* in a town already: the book says why */
        at_start(s_summon);
        adv_cast_spell();
        at_frames(8);
        at_shot("summon-after");
        /* the guardians and the ghosts on the nearest mine, made the player's */
        {
            LONG t, best = -1, bd = 0;
            for (t = 0; t < (LONG)map_w * map_h; t++)
                if (world.types[t] == OBJ_MINE && !world.hero_at[t]) {
                    LONG dx = t % map_w - h->x, dy = t / map_w - h->y;
                    if (best < 0 || dx * dx + dy * dy < bd)
                        best = t, bd = dx * dx + dy * dy;
                }
            if (best >= 0) {
                static ActionResult cr;
                memset(&cr, 0, sizeof cr);
                action_capture(&world, (int)best, world.human, &cr);
                map_tiles_changed(cr.changed, cr.nchanged);
                advmap_move_hero(&world, sel, (int)best);
                hero_relocated(sel);
                h->move_points = world_max_move_points(&world, h);
                at_frames(8);
                at_start(s_guard);
                adv_cast_spell();
                at_frames(8);
                at_shot("guardian");
                at_start(s_haunt);
                adv_cast_spell();
                at_frames(20);
                at_shot("haunt");
                Printf("adv test: mine at (%ld,%ld): owner %ld, guards %ld\n", best % map_w, best / map_w, (LONG)action_owner(&world, (int)best),
                       (LONG)(advmap_guard(&world, (int)best) ? advmap_guard(&world, (int)best)->count : 0));
            }
        }
        at_start(s_puzzle);
        adv_options();
        at_start(s_world);
        adv_options();
        dialog_shot = at_label("dig");
        at_start(s_dig);
        adv_options();
        /* the next day: a hole on the first clear tile near the hero, then the Ultimate Artifact */
        end_turn();
        at_frames(4);
        {
            const AdvState *a = advmap_of(&world);
            LONG t, best = -1, bd = 0;
            for (t = 0; t < (LONG)map_w * map_h; t++)
                if (advmap_tile_diggable(&world, (int)t) && !world.hero_at[t] && t != a->ultimate_tile &&
                    !(fog.bits && fog_is(&fog, (int)t, world.human))) {
                    LONG dx = t % map_w - h->x, dy = t / map_w - h->y;
                    if (best < 0 || dx * dx + dy * dy < bd)
                        best = t, bd = dx * dx + dy * dy;
                }
            if (best >= 0) {
                advmap_move_hero(&world, sel, (int)best);
                hero_relocated(sel);
                h->move_points = world_max_move_points(&world, h);
                dialog_shot = at_label("dig-nothing");
                at_start(s_dig);
                adv_options();
                advmap_move_hero(&world, sel, (int)best + 1 < (LONG)map_w * map_h && !world.hero_at[best + 1] ? (int)best + 1 : (int)best);
                hero_relocated(sel);
                at_frames(8);
                at_shot("hole");
            }
            if (a->ultimate_tile >= 0 && !world.hero_at[a->ultimate_tile]) {
                end_turn();
                at_frames(4);
                advmap_move_hero(&world, sel, a->ultimate_tile);
                hero_relocated(sel);
                h->move_points = world_max_move_points(&world, h);
                while (h->st.artifacts[HERO_ARTIFACTS - 1] != ART_UNKNOWN)
                    h->st.artifacts[HERO_ARTIFACTS - 1] = ART_UNKNOWN;
                dialog_shot = at_label("ultimate");
                at_start(s_dig);
                adv_options();
                Printf("adv test: the Ultimate Artifact at (%ld,%ld) found %ld, the hero has it %ld\n", (LONG)(a->ultimate_tile % map_w),
                       (LONG)(a->ultimate_tile / map_w), (LONG)a->ultimate_found, (LONG)herostats_has_artifact(&h->st, a->ultimate_art));
            }
        }
        at_frames(4);
        at_shot("map");
    }
done:
    at_steps = NULL;
    hero_hook = NULL;
    auto_dialogs = FALSE;
    adv_auto = FALSE;
    dialog_shot = NULL;
}

/* ---------------------------------------------------------------- the computer players' turns */

static void game_focus(LONG *vx, LONG *vy, int mode);

/* fheroes2 Settings::AIMoveSpeed (0..10, default 5): how the computer players' heroes are
 * shown where the human player can see them. 0: not at all (their turns are instant), 1..9:
 * walking, slow to fast, 10: no walking animation (a jump per step, the view following).
 * Hidden moves are always instant. TODO: the Amiga settings menu; for now AISPEED. */
static int ai_move_speed = 5;
/* Display frames (50 Hz) per tile walked by speed: fheroes2 SetupHeroMovement's delay x 32
 * frames per tile / multiplier (speed 5: 10 ms x 32 = 320 ms, as fast as the human's). */
static const UBYTE ai_tile_frames[11] = { 0, 29, 26, 22, 19, 16, 13, 10, 6, 3, 0 };
/* The human player's heroes (Settings::HeroesMoveSpeed, 1..10): the same table, 10 a tile per
 * frame. The map scrolls by scroll_px[scroll speed] pixels per frame (1 slow .. 4 very fast). */
static int hero_speed = 5;
static const UBYTE scroll_px[5] = { 8, 4, 8, 16, 32 };
static int scroll_step = 8;

static BOOL in_ai_turn;     /* walk() leaves the heroes alone meanwhile */
static int ai_walker = -1;  /* the computer player's hero being shown walking */
static UBYTE ai_dir[MAX_HEROES]; /* the direction each hero was last shown facing */
static int ai_colour;       /* the kingdom whose turn it is */
static unsigned ai_shown_progress = 99;
static ULONG ai_t0, ai_shown_grains, ai_steps_shown, ai_frames_shown;
static const char *ai_walk_shot; /* AITEST: a screenshot of the first visible walk */
static char ai_shot_prefix[12];  /* AITEST: its kind, before the screenshot labels */

static void ai_shot(const char *label)
{
    char l[32];
    if (!ai_shot_prefix[0])
        return; /* not AITEST */
    strcpy(l, ai_shot_prefix);
    strcat(l, label);
    shot(l);
}
static BOOL ai_moved_view;  /* the view followed a computer player's hero */
static BattleScreenCtx ai_bsc;
static int ai_human_battles; /* battles against the human player so far */

/* fheroes2 StatusPanel::_drawAITurns: the hourglass in the panel's status box, its grains
 * falling (one frame per map animation tick, from when the progress went back to 0). */
static void ai_status(BOOL force)
{
    ULONG grains = us_since(ai_t0) / 240000UL; /* ANIM_FRAMES ticks at 50 Hz */
    unsigned p = ai_shown_progress == 99 ? 0 : ai_shown_progress;
    if (!force && (grains == ai_shown_grains || !anim_frames)) /* no animation: only a new progress */
        return;
    ai_shown_grains = grains;
    panelinfo_ai_turn(ai_colour, p, grains);
}

static void ai_progress(unsigned value, void *user)
{
    (void)user;
    if (value != ai_shown_progress) {
        if (value == 0)
            ai_t0 = now(); /* the grains start again */
        ai_shown_progress = value;
        ai_status(TRUE);
    } else
        ai_status(FALSE);
}

/* fheroes2 AIIsShowAnimationForHero: the hero's tile or the next one on its way is visible,
 * or barely visible (at the edge of the fog), to the human player. */
static BOOL ai_visible(LONG from, LONG to)
{
    if (!fog.bits || world.human >= 6 || ai_move_speed <= 0)
        return FALSE;
    return fog.dir[from] != DIRECTION_ALL || fog.dir[to] != DIRECTION_ALL;
}

/* Input during the computer players' turns: the pointer moves, the rest is dropped. */
static void ai_pump(void)
{
    struct Window *w = display_window();
    struct IntuiMessage *m;
    while (w && (m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        ULONG cls = m->Class;
        WORD px = m->MouseX, py = m->MouseY;
        ReplyMsg((struct Message *)m);
        if (have_pointer && (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS))
            pointer_move(px, py);
    }
}

/* n displayed frames with the view on map pixel (cx, cy) (fheroes2 GameArea::SetCenter). */
static void ai_view(LONG cx, LONG cy, int n)
{
    LONG vx = cx - SCREEN_W / 2, vy = cy - band_px[view_mode] / 2;
    clamp(&vx, &vy, view_mode);
    if (labs(want_c0(vx) - c0) >= RING_PX || labs(want_r0(vy, view_mode) - r0) >= RING_ROWS) {
        /* far away: the ring is filled again rather than scrolled there strip by strip */
        blit_begin(FALSE);
        fill(vx, vy, view_mode);
        blit_end();
    }
    ai_moved_view = TRUE;
    while (n-- > 0) {
        ai_pump();
        ai_status(FALSE);
        frame(vx, vy, view_mode);
        ai_frames_shown++;
    }
}

/* The same centred on hero i where it is drawn now (then ShiftCenter as it walks: 4 pixels
 * per walking frame). */
static void ai_frames(int i, int n)
{
    const Hero *h = &world.heroes[i];
    UWORD f = h->sprite % 9;
    LONG cx = h->x * TILE + TILE / 2, cy = h->y * TILE + TILE / 2;
    if (h->moving && h->sprite < 45 && f > 1) {
        cx += tile_step_x(h->dir) * 4 * (f - 1);
        cy += tile_step_y(h->dir) * 4 * (f - 1);
    }
    ai_view(cx, cy, n);
}

/* A computer player's hero stepped from tile from to tile to (it stands on to already): shown
 * turning and walking if the human player can see it (fheroes2 AI::HeroesMove), else just put
 * there. */
static void ai_step(World *w, int hero, int from, int to, void *user)
{
    Hero *h = &w->heroes[hero];
    UBYTE dir = h->dir, frames = ai_tile_frames[ai_move_speed > 10 ? 10 : ai_move_speed];
    int16_t len = h->path.len, done = h->path.done;
    int32_t dest = h->path.dest;
    Step s0 = h->path.steps[0];
    int k;
    (void)user;
    if (!ai_visible(from, to)) {
        ai_dir[hero] = dir;
        update_mover((UWORD)hero);
        ai_status(FALSE);
        return;
    }
    /* as walk() draws a step: on the tile it leaves, moving towards the next */
    h->x = (int16_t)(from % map_w);
    h->y = (int16_t)(from / map_w);
    h->moving = 1;
    h->path.len = 1;
    h->path.done = 0;
    h->path.steps[0].dir = dir;
    ai_walker = hero;
    if (frames) {
        int per = frames / 8 > 0 ? frames / 8 : 1;
        h->dir = ai_dir[hero];
        h->sprite = dir_frame0(h->dir);
        for (k = 0; k < 16 && h->dir != dir; k++) {
            turn_step(h, dir);
            update_mover((UWORD)hero);
            ai_frames(hero, per);
        }
        h->dir = dir;
        for (k = 1; k <= 8; k++) {
            int n = k * frames / 8 - (k - 1) * frames / 8;
            if (!n)
                continue; /* fast: frames are skipped (fheroes2's multiplier) */
            h->sprite = (UBYTE)(dir_frame0(dir) + k);
            update_mover((UWORD)hero);
            ai_frames(hero, n);
            if (k == 4 && ai_walk_shot) {
                ai_shot(ai_walk_shot);
                ai_walk_shot = NULL;
            }
        }
    }
    h->x = (int16_t)(to % map_w);
    h->y = (int16_t)(to / map_w);
    h->moving = 0;
    h->path.len = len;
    h->path.done = done;
    h->path.dest = dest;
    h->path.steps[0] = s0;
    h->sprite = dir_frame0(dir);
    ai_walker = -1;
    ai_dir[hero] = dir;
    update_mover((UWORD)hero);
    if (!frames)
        ai_frames(hero, 1); /* speed 10: a jump, the view on it */
    ai_steps_shown++;
}

static void ai_visit(World *w, int hero, int tile, const ActionResult *r, void *user)
{
    static ActionResult cp; /* apply_changes clears the changed tiles, which the AI goes on to use */
    (void)tile, (void)user;
    cp = *r;
    apply_changes(&cp);
    if ((r->event == AE_BOARD_BOAT || r->event == AE_DISEMBARK || r->event == AE_HERO_MOVED || r->event == AE_TELEPORT) && hero >= 0 &&
        hero < w->nheroes) {
        /* AIToBoat / AIToCoast, Dimension Door, Town Gate / Town Portal: the hero is on its new
         * tile (SIMPLIFIED: no fading); the boats again; shown a moment where the player sees it */
        const Hero *h = &w->heroes[hero];
        LONG to = world_index(w, h->x, h->y);
        if (hero < MAX_HEROES)
            ai_dir[hero] = h->dir;
        extras_sync();
        update_mover((UWORD)hero);
        if (r->event_arg >= 0 && ai_visible(r->event_arg, to))
            ai_frames(hero, r->event == AE_HERO_MOVED || r->event == AE_TELEPORT ? 12 : 4);
    }
    ai_status(FALSE);
}

static void ai_map_changed(World *w, const int32_t *tiles, int n, void *user)
{
    (void)w, (void)user;
    map_tiles_changed(tiles, n);
}

static void ai_hero_changed(World *w, int hero, void *user)
{
    (void)user;
    if (hero == sel && w->heroes[hero].gone) {
        sel = -1; /* the human player lost the hero */
        set_marks(-1);
    }
    if (hero < MAX_HEROES)
        ai_dir[hero] = w->heroes[hero].dir;
    update_mover((UWORD)hero);
}

/* The test rig's battle screen script (AITEST): screenshots of the battle and of its result,
 * which it closes. */
static struct {
    int frames, in_phase, phase;
} ai_bh;

static int ai_battle_hook(void *user, const Battle *b, int phase, BsInput *in)
{
    (void)user, (void)b;
    if (phase != ai_bh.phase)
        ai_bh.in_phase = 0, ai_bh.phase = phase;
    ai_bh.in_phase++;
    if (++ai_bh.frames == 30) {
        bgfx_freeze(TRUE);
        ai_shot("battle");
        bgfx_freeze(FALSE);
    }
    if (phase != BS_PHASE_RESULT && phase != BS_PHASE_DIALOG)
        return 0;
    if (ai_bh.in_phase == 8 && phase == BS_PHASE_RESULT) {
        bgfx_freeze(TRUE);
        ai_shot("result");
        bgfx_freeze(FALSE);
    }
    if (ai_bh.in_phase != 12)
        return 0;
    in->kind = BS_IN_KEY;
    in->code = 0x44; /* Return: OK */
    return 1;
}

/* The defender's side of a battle that was not shown (not enough chip RAM): fheroes2's summary
 * for the human player, as a message. */
static void ai_battle_message(const BattleResult *br, const char *name, BOOL hero)
{
    static char body[160];
    ULONG lost = 0, killed = 0;
    int k;
    for (k = 0; k < ARMY_SLOTS; k++)
        lost += br->killed[1][k], killed += br->killed[0][k];
    if (br->winner == 1)
        snprintf(body, sizeof body, "%s is victorious! Enemy creatures killed: %lu, your losses: %lu. Experience: %lu.", name,
                (unsigned long)killed, (unsigned long)lost, (unsigned long)br->exp[1]);
    else if (br->res[1] & (BR_RETREAT | BR_SURRENDER))
        snprintf(body, sizeof body, "%s has fled the battle.", name);
    else if (hero)
        snprintf(body, sizeof body, "Your forces suffer a bitter defeat, and %s abandons your cause. Your losses: %lu.", name, (unsigned long)lost);
    else
        snprintf(body, sizeof body, "Your forces suffer a bitter defeat: %s is lost. Your losses: %lu.", name, (unsigned long)lost);
    message(br->winner == 1 ? "Victory" : "Defeat", body);
}

/* AiBattleFn: a battle of a computer player's hero. Against the human player's hero or castle
 * it is fought on the battle screen with the human player in command of the defence (fheroes2
 * Battle::Loader with the human's army); between computer players as before, unseen. */
static void ai_battle(World *w, int hero, const ActBattle *b, AiBattleOutcome *out, void *user)
{
    int enemy = b->enemy_hero, i;
    /* any human player's (hot seat: the defender commands its side) */
    BOOL vs_hero = enemy >= 0 && w->heroes[enemy].color < 6 && w->kingdoms[w->heroes[enemy].color].control == CONTROL_HUMAN;
    BOOL vs_castle = b->castle >= 0 && w->castles[b->castle].color < 6 && w->kingdoms[w->castles[b->castle].color].control == CONTROL_HUMAN;
    const BattleResult *br;
    const char *name;
    LONG t;
    ULONG chip = AvailMem(MEMF_CHIP);
    if (w->human >= 6 || (!vs_hero && !vs_castle)) {
        ai_battle_engine(w, hero, b, out, user);
        return;
    }
    name = enemy >= 0 ? w->heroes[enemy].name : w->castles[b->castle].name;
    ai_human_battles++;
    Printf("AI battle: %s attacks %s (%s)\n", (ULONG)w->heroes[hero].name, (ULONG)name,
           (ULONG)(b->castle >= 0 ? castle_is_castle(&w->castles[b->castle]) ? "siege" : "town" : "hero"));
    /* the dueling heroes on the map first (AIToHeroes / AIToCastle redraw the game area) */
    t = b->tile >= 0 ? b->tile : world_index(w, w->heroes[hero].x, w->heroes[hero].y);
    ai_view((t % map_w) * TILE + TILE / 2, (t / map_w) * TILE + TILE / 2, 10);
    memset(&ai_bsc, 0, sizeof ai_bsc);
    ai_bsc.dir = data_dir;
    ai_bsc.palette = pal;
    ai_bsc.pointer = have_pointer;
    ai_bsc.grid = (UBYTE)settings_get(SET_BATTLE_GRID);
    ai_bsc.opts = battle_opts_get();
    ai_bsc.restore = battle_restore;
    ai_bsc.castle_race = (BYTE)(b->castle >= 0 ? w->castles[b->castle].race : -1);
    if (auto_dialogs) { /* the test rig: both sides played by the AI, screenshots */
        ai_bsc.auto_combat = 1;
        ai_bsc.hook = ai_battle_hook;
        memset(&ai_bh, 0, sizeof ai_bh);
        ai_bh.phase = -1;
    }
    if (!battlescreen_chip_ok())
        music_stop(); /* the computer turn's module may be what is in the way */
    mem_check("the map, before the battle");
    if (!settings_get(SET_BATTLES)) {
        comp_park();
        file_cache_drop();
    }
    br = ai_battle_fight(w, hero, b, out, settings_get(SET_BATTLES) ? NULL : battlescreen_fight, &ai_bsc);
    comp_unpark();
    battle_opts_put(&ai_bsc);
    Printf("AI battle: %s; screen %s, %ld commands, %ld frames (%ld late); chip free %ld KB before, %ld KB after\n",
           (ULONG)(out->won ? "the attacker won" : "the defender won"), (ULONG)(ai_bsc.shown ? "shown" : "not shown"),
           ai_bsc.commands, ai_bsc.frames, ai_bsc.late, chip / 1024, AvailMem(MEMF_CHIP) / 1024);
    if (br && !ai_bsc.shown)
        ai_battle_message(br, name, enemy >= 0);
    if (enemy >= 0 && !w->heroes[enemy].gone) /* the defender's level-up may have been Scouting */
        reveal(w->heroes[enemy].x, w->heroes[enemy].y, fog_hero_scout_radius(&w->heroes[enemy].st), w->heroes[enemy].color);
    /* AIBattleLose: the losing hero fades with the KILLFADE sound (SIMPLIFIED: no fading) */
    if (!out->won || enemy >= 0)
        sfx_play(M82_KILLFADE, SFX_ANY, SFX_PRI_NORMAL);
    music_play(MUS_COMPUTER_TURN);
    for (i = 0; i < 2; i++)
        frame(view_x, view_y, view_mode);
    ai_status(TRUE);
}

/* AiHooks.stop: checkGameOver after each move of a computer player's hero. */
static int ai_stop(World *w, void *user)
{
    (void)w, (void)user;
    return game_over_check();
}

/* ---------------------------------------------------------------- hot seat */

/* fheroes2 Interface::AdventureMap::StartGame with several human players (Game::TYPE_HOTSEAT):
 * the humans play in turn by colour, then the computer players. Between two humans the map is
 * covered by fog (updateFogDirectionsInArea for no colour), the radar and the lists are empty,
 * NEW_MONTH plays and "%{color} player's turn." waits for the next player; then the map shows
 * that player's fog, focus (Player::Focus, kept per kingdom) and lists. The computer players'
 * turns show what any human player sees (hotSeatAIFogColors without alliances). */
static int go_current = -1; /* game_over_check: the colour whose turn it is, -1 World.human
                             * (C_NONE between the days) */

/* The selection into the current kingdom's focus. */
static void focus_save(void)
{
    if (world.human < 6)
        world.kingdoms[world.human].focus = (int16_t)(sel >= 0 ? sel + 1 : sel_castle >= 0 ? -(sel_castle + 1) : 0);
}

/* The kingdom's focus, if it is still its own, selected and in the middle of the view. */
static BOOL focus_restore(LONG *vx, LONG *vy, int mode)
{
    int f = world.human < 6 ? world.kingdoms[world.human].focus : 0, k;
    LONG tx, ty;
    sel = sel_castle = -1;
    if (f > 0 && (k = f - 1) < world.nheroes && !world.heroes[k].gone && world.heroes[k].color == world.human)
        sel = k, tx = world.heroes[k].x, ty = world.heroes[k].y;
    else if (f < 0 && (k = -f - 1) < world.ncastles && world.castles[k].color == world.human)
        sel_castle = k, tx = world.castles[k].x, ty = world.castles[k].y;
    else
        return FALSE;
    *vx = tx * TILE + TILE / 2 - SCREEN_W / 2;
    *vy = ty * TILE + TILE / 2 - band_px[mode] / 2;
    return TRUE;
}

/* The fog's view changed: every composite again, the ring at (vx, vy), the radar. */
static void fog_view(uint8_t mask, LONG vx, LONG vy)
{
    ULONG t0 = now(), t1, t2;
    if (!fog.bits)
        return;
    fog_set_view_mask(&fog, mask);
    t1 = us_since(t0);
    comp_dirty_all();
    blit_begin(FALSE);
    fill(vx, vy, view_mode);
    blit_end();
    t2 = us_since(t0);
    draw_radar(&panel);
    Printf("hot seat: fog view %lx, the map again in %ld ms (fog %ld ms, composites %ld ms, radar %ld ms)\n", (ULONG)mask,
           us_since(t0) / 1000, t1 / 1000, (t2 - t1) / 1000, (us_since(t0) - t2) / 1000);
}

/* The computer players' turns in a hot seat game: what the human players see together. */
static void hot_seat_ai_view(void)
{
    uint8_t m = world_human_colors(&world), v = 0;
    int c;
    for (c = 0; c < 6; c++)
        if (m & (1u << c))
            v |= FOG_BIT(c);
    sel = sel_castle = -1;
    set_marks(-1);
    fog_view(v, view_x, view_y);
    update_lists(TRUE);
    update_panel();
}

static void turn_start_warnings(void);

/* Kingdom::ActionNewDayResourceUpdate's dialogs: an event with resources shows them
 * (showResourceMessage), one without only its text, if it has one. */
static void day_event_shown(const char *text, const int32_t delta[RS_COUNT], void *user)
{
    static DlgSpec ds;
    ActMessage m;
    int rs, any = 0;
    (void)user;
    memset(&m, 0, sizeof m);
    for (rs = 0; rs < RS_COUNT && m.nrewards < ACT_REWARDS; rs++)
        if (delta[rs]) {
            m.rewards[m.nrewards].kind = AR_RESOURCE, m.rewards[m.nrewards].id = (uint8_t)rs;
            m.rewards[m.nrewards++].value = delta[rs];
            any = 1;
        }
    Printf("day event: %s\n", (ULONG)text);
    if (!any && !text[0])
        return;
    memset(&ds, 0, sizeof ds);
    ds.body = text;
    ds.buttons = DLG_OK;
    ds.icons_wrap = m.nrewards > 4;
    reward_icons(&m, &ds);
    run_dialog(&ds);
}

static void day_event_logged(const char *text, const int32_t delta[RS_COUNT], void *user)
{
    (void)delta, (void)user;
    Printf("day event (no dialog): %.60s\n", (ULONG)text);
}

/* The map's daily events at the beginning of human player colour's turn (not after a load). */
static void day_events(int colour)
{
    if (colour < 0 || colour >= 6 || game_over_done)
        return;
    frame(view_x, view_y, view_mode);
    if (world_day_events(&world, (uint8_t)colour, 0, auto_dialogs ? day_event_logged : day_event_shown, NULL)) {
        panelinfo_invalidate();
        update_panel();
    }
}

/* The first day's events of a new game; a game the test rig started by script (MAP and a test)
 * gets them without the dialogs. */
static void day_events_start(BOOL scripted)
{
    BOOL a = auto_dialogs;
    auto_dialogs = auto_dialogs || scripted;
    day_events(world.human);
    auto_dialogs = a;
}

/* The turn of human player colour in a hot seat game (see above). */
static void hot_seat_turn(int colour)
{
    LONG vx = view_x, vy = view_y;
    if (colour < 0 || colour >= 6)
        return;
    Printf("hot seat: %ld player's turn, day %ld\n", (LONG)colour, (LONG)world.day);
    hide_map = TRUE;
    sel = sel_castle = -1;
    set_marks(-1);
    world.human = (uint8_t)colour;
    fog_view(0, vx, vy); /* everything fogged */
    update_lists(TRUE);
    update_panel();
    frame(view_x, view_y, view_mode);
    music_stop();
    music_play_once(MUS_NEW_MONTH);
    player_message(colour, NULL, "%s player's turn.");
    music_stop();
    hide_map = FALSE;
    if (!focus_restore(&vx, &vy, view_mode))
        game_focus(&vx, &vy, view_mode);
    clamp(&vx, &vy, view_mode);
    view_x = vx, view_y = vy;
    want_vx = vx, want_vy = vy;
    fog_view(FOG_BIT(colour), vx, vy);
    path_reset(&pf);
    if (sel >= 0)
        set_marks(sel);
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
    focus_music();
    fps_reset();
}

static void ai_turns(void)
{
    static AiHooks hk;
    int c, i;
    music_play(MUS_COMPUTER_TURN); /* AI::Planner::KingdomTurn */
    memset(&hk, 0, sizeof hk);
    hk.fog = fog.bits ? &fog : NULL;
    hk.battle = ai_battle;
    hk.hero_step = ai_step;
    hk.visit = ai_visit;
    hk.hero_removed = ai_hero_changed;
    hk.hero_added = ai_hero_changed;
    hk.progress = ai_progress;
    hk.map_changed = ai_map_changed;
    hk.stop = ai_stop;
    if (world_hot_seat(&world))
        hot_seat_ai_view();
    in_ai_turn = TRUE;
    ai_moved_view = FALSE;
    for (i = 0; i < world.nheroes && i < MAX_HEROES; i++)
        ai_dir[i] = world.heroes[i].dir;
    for (c = 0; c < 6 && !game_over_done; c++)
        if (world.kingdoms[c].control == CONTROL_AI && world.kingdoms[c].playing && !go_test_no_ai) {
            static AiTurnStats st;
            ULONG t0 = now(), late0;
            memset(&st, 0, sizeof st);
            hk.stats = &st;
            ai_colour = c;
            ai_shown_progress = 99;
            ai_steps_shown = ai_frames_shown = 0;
            late0 = stats.late;
            prof_begin(); /* a profiler zone (profile.h): make profile PROFTEST=tests/ai-turn.autorun */
            ai_kingdom_turn(&world, (uint8_t)c, &hk);
            prof_end();
            Printf("AI %ld turn: %ld ms, %ld searches, %ld steps (%ld shown, %ld frames, %ld late), %ld visits, %ld battles, %ld built, %ld recruited\n",
                   (LONG)c, (LONG)(us_since(t0) / 1000), (LONG)st.searches, (LONG)st.steps, ai_steps_shown, ai_frames_shown,
                   stats.late - late0,
                   (LONG)st.visits, (LONG)st.battles, (LONG)st.built, (LONG)st.recruited);
            game_over_check(); /* after each player's turn */
        }
    in_ai_turn = FALSE;
    panelinfo_ai_turn(-1, 0, 0); /* the date again */
    ai_pump();
    path_reset(&pf);
    draw_radar(&panel);
    /* the human player's turn: the focus as it was, or the first hero / castle if it was lost
     * (Interface::AdventureMap::ResetFocus); if the view went elsewhere, back on it */
    if (sel_castle >= 0 && world.castles[sel_castle].color != world.human)
        sel_castle = -1;
    if (sel < 0 && sel_castle < 0) {
        LONG vx = view_x, vy = view_y;
        game_focus(&vx, &vy, view_mode);
    }
    if (ai_moved_view) {
        if (sel >= 0)
            center_on(world.heroes[sel].x, world.heroes[sel].y);
        else if (sel_castle >= 0)
            center_on(world.castles[sel_castle].x, world.castles[sel_castle].y);
        else
            want_vx = view_x, want_vy = view_y; /* the adventure loop's own view is stale */
    }
    update_lists(TRUE);
    update_panel();
}

/* Interface::AdventureMap::HumanTurn at the start of a human player's turn:
 * ShowWarningLostTownsDialog. */
static void turn_start_warnings(void)
{
    static char body[128];
    unsigned days;
    int nc, nt;
    if (world.human >= 6)
        return;
    days = world.kingdoms[world.human].lost_town_days;
    world_count_castles(&world, world.human, &nc, &nt);
    if (nc + nt == 0 && days == 1)
        player_message(world.human, "Beware!", "%s player, this is your last day to capture a town, or you will be banished from this land.");
    else if (nc + nt == 0 && days > 0 && days <= KINGDOM_LOST_TOWN_DAYS) {
        snprintf(body, sizeof body, "%%s player, you only have %u days left to capture a town, or you will be banished from this land.", days);
        player_message(world.human, "Beware!", body);
    }
}

/* End of the turn: the next human player in a hot seat game, else the computer players move,
 * then the next day, the heroes rested (fheroes2 Heroes::ActionNewDay). */
static void end_turn(void)
{
    BOOL hot = world_hot_seat(&world);
    if (game_over_done)
        return;
    if (world.human < 6 && gameover_in_game(&world, world.human)) {
        /* Interface::AdventureMap::HumanTurn, at its end: the warnings without a town */
        int nc, nt;
        unsigned days = world.kingdoms[world.human].lost_town_days;
        world_count_castles(&world, world.human, &nc, &nt);
        if (nc + nt == 0 && days > KINGDOM_LOST_TOWN_DAYS)
            player_message(world.human, "Beware!",
                           "%s player, you have lost your last town. If you do not conquer another town in the next week, you will be eliminated.");
        else if (nc + nt == 0 && days == 1)
            player_message(world.human, "Defeat!", "%s player, your heroes abandon you, and you are banished from this land.");
    }
    focus_save();
    if (hot) {
        int next;
        if (game_over_check()) /* after each player's turn */
            return;
        if ((next = world_next_human(&world, world.human)) != C_NONE) {
            hot_seat_turn(next);
            day_events(next);
            if (!game_over_check()) /* the beginning of a human player's turn */
                turn_start_warnings();
            return;
        }
    }
    ai_turns();
    if (game_over_done)
        return;
    gameover_set_hooks(&go_hooks); /* a kingdom banished at the start of the day */
    world_new_day(&world);
    gameover_set_hooks(NULL);
    go_current = C_NONE;
    if (game_over_check()) { /* at the beginning of the new day */
        go_current = -1;
        return;
    }
    go_current = -1;
    path_reset(&pf);
    if (hot) {
        hot_seat_turn(world_next_human(&world, C_NONE));
        day_events(world.human);
        if (game_over_check())
            return;
    } else {
        music_stop(); /* Game::StartGame: the human's turn starts with the focus's theme */
        focus_music();
    }
    if (date_begin_week(world.day) && date_week_count(world.day) > 1)
        music_play_event(date_begin_month(world.day) ? MUS_NEW_MONTH : MUS_NEW_WEEK);
    if (!hot)
        day_events(world.human);
    if (sel >= 0)
        set_marks(sel);
    turn_start_warnings();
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

/* The movers, the route marks, the pathfinder and the fog for the world loaded. fresh: a new
 * game (the fog starts as fheroes2's does); otherwise the fog came with the save. */
static BOOL heroes_init(BOOL fresh)
{
    ULONG n = (ULONG)map_w * map_h, t, t0 = now(), t_movers, t_fog, t_radar;
    UWORD i, nmon = 0;
    if (path_init(&pf, &world) != 0 || !(marks = AllocVec(n * 2, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (t = 0; t < n; t++)
        if (world.types[t] == OBJ_MONSTER)
            nmon++;
    nmovers = (UWORD)(HERO_MOVERS + nmon);
    movers = AllocVec((nmovers + EXTRA_MOVERS + 1) * sizeof(Mover), MEMF_ANY | MEMF_CLEAR);
    mon_tile = AllocVec((nmon + 1) * sizeof(ULONG), MEMF_ANY);
    mon_id = AllocVec(nmon + 1, MEMF_ANY);
    if (!movers || !mon_tile || !mon_id)
        return FALSE;
    /* (none: the monsters' frames are not composed ahead) */
    if ((mon_ptick = AllocVec((nmon + 1) * (sizeof(ULONG) + sizeof(Mover) + 1), MEMF_ANY | MEMF_CLEAR)) != NULL) {
        mon_pred = (Mover *)(mon_ptick + nmon + 1);
        mon_pon = (UBYTE *)(mon_pred + nmon + 1);
    }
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
    extra_base = nmovers; /* the boats and the guardians after the monsters */
    nmovers = (UWORD)(nmovers + EXTRA_MOVERS);
    extras_init();
    Printf("%ld monsters on the map\n", (LONG)nmon);
    t_movers = us_since(t0);
    if (world.human < 6 && fresh) {
        if (fog_init(&fog, map_w, map_h, world.human) != 0)
            return FALSE;
        fog_game_start(&fog, &world);
    }
    comp_set_fog(fog.bits ? fog.dir : NULL);
    t_fog = us_since(t0);
    draw_radar(&panel);
    t_radar = us_since(t0);
    comp_set_marks(marks);
    {
        BOOL ok = comp_set_movers(movers, nmovers);
        Printf("map load heroes: movers %ld ms, fog %ld ms, radar %ld ms, comp movers %ld ms\n", t_movers / 1000,
               (t_fog - t_movers) / 1000, (t_radar - t_fog) / 1000, (us_since(t0) - t_radar) / 1000);
        return ok;
    }
}

/* Scripted test: the first hero walks to a reachable tile some way off. Screenshots of the
 * planned route, of the walk half way and of the arrival. */
static BOOL fight_test; /* HEROTEST walks to a monster instead */

static void hero_test(LONG vx, LONG vy, int mode)
{
    Hero *h;
    LONG best = -1, x, y, f, walked;
    Stats walk0;
    ULONG walk_comp0, walk_cw0;
    static UWORD walk_ms[200]; /* drawing time per frame of the walk, 0.1 ms; bit 15: composed ahead */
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
    walk0 = stats;
    walk_comp0 = comp_composed();
    walk_cw0 = ring.chip_writes;
    prof_focus_begin();
    for (f = 0; f < 6000; f++) {
        ULONG us0 = stats.us, ahead0 = stats.steps_ahead;
        follow_hero(&vx, &vy, mode);
        clamp(&vx, &vy, mode);
        frame(vx, vy, mode);
        if (f < (LONG)(sizeof walk_ms / sizeof walk_ms[0]))
            walk_ms[f] = (UWORD)((stats.us - us0) / 100 > 32767 ? 32767 : (stats.us - us0) / 100) |
                         (stats.steps_ahead != ahead0 ? 0x8000 : 0);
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
    prof_focus_end();
    {
        ULONG n = stats.frames - walk0.frames, us = stats.us - walk0.us;
        Printf("walk: %ld frames, %ld late (and %ld with a dialog); drawing avg %ld.%ld ms, worst %ld.%ld ms (whole run so far, dialogs' waits left out)\nwalk: ms per frame:", n,
               stats.late - walk0.late, stats.modal_late - walk0.modal_late, n ? us / n / 1000 : 0, n ? (us / n / 100) % 10 : 0, stats.worst_us / 1000,
               (stats.worst_us / 100) % 10);
        for (k = 0; k < walked && k < (LONG)(sizeof walk_ms / sizeof walk_ms[0]); k++)
            Printf(" %ld.%ld%s", (LONG)(walk_ms[k] & 0x7FFF) / 10, (LONG)(walk_ms[k] & 0x7FFF) % 10,
                   (ULONG)(walk_ms[k] & 0x8000 ? "*" : ""));
        Printf("\nwalk: %ld tiles composed, %ld longwords/words written to chip RAM, %ld frames composed ahead\n",
               comp_composed() - walk_comp0, ring.chip_writes - walk_cw0, stats.steps_ahead - walk0.steps_ahead);
    }
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    shot("arrived");
    Printf("music after the walk: track %ld, %s; %ld modules loaded (the last in %ld ms)\n", (LONG)music_track(),
           (ULONG)(music_playing() ? "playing" : "silent"), audio_stats()->mod_loads, audio_stats()->mod_load_us / 1000);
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
    {
        /* Then the town's other buildings (castlescreen_tour), which the test puts up first, and
         * a hero hired in the build menu if nobody is in the castle. */
        static CsTour tour;
        memset(&tour, 0, sizeof tour);
        tour.shot = shot;
        c->buildings |= BUILD_MAGEGUILD1 | BUILD_MAGEGUILD2 | BUILD_MAGEGUILD3 | BUILD_MARKETPLACE | BUILD_WELL | BUILD_THIEVESGUILD |
                        (c->race != R_NECROMANCER ? BUILD_TAVERN : 0) | ((c->flags & CF_SEA) ? BUILD_SHIPYARD : 0);
        world.kingdoms[world.human].res[RS_GOLD] += 20000;
        world.kingdoms[world.human].res[RS_WOOD] += 20;
        castle_ctx.hook = castlescreen_tour;
        castle_ctx.hook_user = &tour;
        open_castle(ci, castle_guest_hero(&world, ci));
        castle_ctx.hook = NULL;
        Printf("castle tour: step %ld, hired %ld, %ld map tiles changed; gold %ld, wood %ld, ore %ld\n", (LONG)tour.step,
               (LONG)castle_ctx.hired, (LONG)castle_ctx.nchanged, world.kingdoms[world.human].res[RS_GOLD],
               world.kingdoms[world.human].res[RS_WOOD], world.kingdoms[world.human].res[RS_ORE]);
    }
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    shot("map");
}

/* Scripted test of the computer players' turns (AITEST=HERO, CASTLE or TURN). HERO: a computer
 * player's hero is put four tiles from the human player's first hero (moved ten tiles from its
 * castle, which gets a garrison as strong as the attacker) with a much bigger army and the fog
 * around it cleared for its colour: ending the turn, it walks there in view and
 * attacks (the battle screen, played by the AI for both sides here). CASTLE: the same at the
 * human player's first castle, the human's heroes taken off the map first, the first one's
 * army left as the garrison if there is none (a siege of the garrison). TURN: nothing changed, three turns ended (the timings). Screenshots: before, walk
 * (the first step shown), battle, result, after. */
static int count_artifacts(const HeroStats *st)
{
    int k, n = 0;
    for (k = 0; k < HERO_ARTIFACTS; k++)
        n += artifact_is_valid(st->artifacts[k]);
    return n;
}

/* AITEST: a free land tile at distance d (in tiles, in either direction) around centre that
 * hero `walker` can walk to; -1 if none. */
static LONG test_free_tile(LONG centre, int d, int walker)
{
    LONG x, y, cx = centre % map_w, cy = centre / map_w;
    path_update(&pf, &world, &world.heroes[walker]);
    for (y = cy - d; y <= cy + d; y++)
        for (x = cx - d; x <= cx + d; x++) {
            LONG t = y * map_w + x;
            if (x < 0 || y < 0 || x >= map_w || y >= map_h || (labs(x - cx) < d && labs(y - cy) < d))
                continue;
            if (world.types[t] == OBJ_NONE && !world.hero_at[t] && !(world.pass[t] & PF_WATER) && path_cost(&pf, (int32_t)t))
                return t;
        }
    return -1;
}

/* AITEST: hero i put on tile t. */
static void test_place_hero(int i, LONG t)
{
    Hero *h = &world.heroes[i];
    LONG from = world_index(&world, h->x, h->y);
    world.types[from] = h->under;
    world.hero_at[from] = 0;
    h->under = world.types[t];
    world.types[t] = OBJ_HERO;
    world.hero_at[t] = (int16_t)(i + 1);
    h->x = (int16_t)(t % map_w);
    h->y = (int16_t)(t / map_w);
    update_mover((UWORD)i);
    path_reset(&pf);
}

static void ai_test(const char *kind, LONG vx, LONG vy, int mode)
{
    int k, hh = -1, ai = -1, ci = -1, f, turns = (kind[0] | 0x20) == 't' ? 3 : 1;
    BOOL castle = (kind[0] | 0x20) == 'c';
    LONG target = -1, best = -1;
    ULONG chip0 = AvailMem(MEMF_CHIP), fast0 = AvailMem(MEMF_FAST);
    auto_dialogs = TRUE;
    for (k = 0; kind[k] && k < 8; k++)
        ai_shot_prefix[k] = (char)(kind[k] | 0x20);
    if (ai_move_speed != 5) /* not the default speed: in the labels */
        ai_shot_prefix[k++] = (char)(ai_move_speed >= 10 ? 'x' : '0' + ai_move_speed);
    ai_shot_prefix[k] = '-';
    ai_shot_prefix[k + 1] = 0;
    for (k = world.nheroes - 1; k >= 0; k--)
        if (world.heroes[k].color == world.human && !world.heroes[k].gone)
            hh = k;
    for (k = world.ncastles - 1; k >= 0; k--)
        if (world.castles[k].color == world.human)
            ci = k;
    for (k = world.nheroes - 1; k >= 0; k--)
        if (world.heroes[k].color < 6 && world.heroes[k].color != world.human && !world.heroes[k].gone &&
            world.kingdoms[world.heroes[k].color].playing)
            ai = k;
    if (turns == 1) {
        Hero *a;
        if (ai < 0 || hh < 0 || (castle && ci < 0)) {
            Printf("AI test: no computer player's hero (%ld), human hero (%ld) or castle (%ld)\n", (LONG)ai, (LONG)hh, (LONG)ci);
            return;
        }
        if (!castle) {
            /* the human hero away from its castle, so that the castle is not the nearer prize */
            if (ci >= 0)
                best = test_free_tile(world_index(&world, world.castles[ci].x, world.castles[ci].y), 10, hh);
            if (best >= 0)
                test_place_hero(hh, best);
            best = -1;
        }
        target = castle ? world_index(&world, world.castles[ci].x, world.castles[ci].y) : world_index(&world, world.heroes[hh].x, world.heroes[hh].y);
        best = test_free_tile(target, 4, hh); /* where the computer player's hero starts */
        if (best < 0) {
            PutStr("AI test: no free tile near the target\n");
            return;
        }
        if (castle) {
            Castle *c = &world.castles[ci];
            if (army_is_empty(&c->army))
                c->army = world.heroes[hh].st.army; /* the hero leaves its army behind as the garrison */
            for (k = 0; k < world.nheroes; k++)
                if (world.heroes[k].color == world.human && !world.heroes[k].gone) {
                    world_remove_hero(&world, k);
                    update_mover((UWORD)k);
                }
            sel = -1;
            set_marks(-1);
        }
        a = &world.heroes[ai];
        test_place_hero(ai, best);
        a->move_points = world_max_move_points(&world, a);
        for (k = 0; k < ARMY_SLOTS; k++)
            if (troop_is_valid(&a->st.army.t[k]))
                a->st.army.t[k].count = (uint16_t)(a->st.army.t[k].count * 20 > 9999 ? 9999 : a->st.army.t[k].count * 20);
        if (!castle && ci >= 0)
            world.castles[ci].army = a->st.army; /* as strong: not worth a siege */
        fog_clear_radius(&fog, a->x, a->y, 8, a->color); /* the computer player sees the target */
        update_mover((UWORD)ai);
        update_lists(TRUE);
        path_reset(&pf);
        Printf("AI test: %s (colour %ld, army strength %ld) put at (%ld,%ld), the target at (%ld,%ld)\n", (ULONG)a->name, (LONG)a->color,
               (LONG)army_strength(&a->st.army), best % map_w, best / map_w, target % map_w, target / map_w);
        ai_walk_shot = "walk";
    }
    vx = (target >= 0 ? target % map_w : view_x / TILE) * TILE - SCREEN_W / 2;
    vy = (target >= 0 ? target / map_w : view_y / TILE) * TILE - band_px[mode] / 2;
    clamp(&vx, &vy, mode);
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    ai_shot("before");
    Printf("AI test: AI speed %ld; chip free %ld KB, largest %ld KB, fast free %ld KB\n", (LONG)ai_move_speed, AvailMem(MEMF_CHIP) / 1024,
           AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024, AvailMem(MEMF_FAST) / 1024);
    for (k = 0; k < turns || (target >= 0 && !ai_human_battles && k < 3); k++) {
        ULONG t0 = now();
        end_turn();
        Printf("AI test: turn %ld: computer players %ld ms\n", (LONG)k + 1, us_since(t0) / 1000);
    }
    if (want_vx >= 0)
        vx = want_vx, vy = want_vy, want_vx = -1;
    clamp(&vx, &vy, mode);
    for (f = 0; f < 6; f++)
        frame(vx, vy, mode);
    display_wait_frame();
    ai_shot("after");
    if (ai >= 0) {
        const Hero *a = &world.heroes[ai];
        Printf("AI test: %s %s at (%ld,%ld), army strength %ld, %ld artifacts\n", (ULONG)a->name, (ULONG)(a->gone ? "gone" : "is"),
               (LONG)a->x, (LONG)a->y, (LONG)army_strength(&a->st.army), (LONG)count_artifacts(&a->st));
    }
    if (hh >= 0)
        Printf("AI test: the human hero %s %s, %ld artifacts\n", (ULONG)world.heroes[hh].name,
               (ULONG)(world.heroes[hh].gone || world.heroes[hh].color != world.human ? "is gone" : "is still there"), (LONG)count_artifacts(&world.heroes[hh].st));
    if (ci >= 0)
        Printf("AI test: castle %s owned by colour %ld, garrison strength %ld\n", (ULONG)world.castles[ci].name, (LONG)world.castles[ci].color,
               (LONG)army_strength(&world.castles[ci].army));
    Printf("AI test: chip free %ld KB (%ld bytes less than before), fast %ld bytes less\n", AvailMem(MEMF_CHIP) / 1024,
           (LONG)(chip0 - AvailMem(MEMF_CHIP)), (LONG)(fast0 - AvailMem(MEMF_FAST)));
}

/* ---------------------------------------------------------------- the hero screens' test (HEROSCREENTEST) */

/* Scripted test of the hero screens, with screenshots: the human player's first hero gets
 * artifacts, spells and skills and a second hero of the human player stands next to it. The hero
 * screen is opened from the panel (the hero's portrait clicked twice) and clicked through:
 * hero, primary (right-click), morale, skill, select, moved, split, armyinfo, artifacts, book,
 * formation, next, dismiss (answered No). Then the meeting (meeting, meet-army, garb, meet-arts,
 * meet-hero), a level-up (levelup), the Arena (arena), a dwelling's recruit dialog (recruit)
 * and the castle screen's hero portrait (castle-hero). */
static struct {
    int step, wait, frames, nev, iev;
    FsInput ev[6];
    int heroes;        /* how many heroes the hero screen showed (next / previous) */
} ht;

static void ht_click(WORD x, WORD y)
{
    ht.ev[0].kind = FS_IN_MOVE, ht.ev[0].x = x, ht.ev[0].y = y;
    ht.ev[1].kind = FS_IN_DOWN, ht.ev[1].x = x, ht.ev[1].y = y;
    ht.ev[2].kind = FS_IN_UP, ht.ev[2].x = x, ht.ev[2].y = y;
    ht.nev = 3, ht.iev = 0;
}

static void ht_click_at(int what, int arg)
{
    WORD x, y;
    if (heroscreen_pos(what, arg, &x, &y))
        ht_click(x, y);
    else
        Printf("hero screen test: no position for %ld/%ld\n", (LONG)what, (LONG)arg);
}

static void ht_right_at(int what, int arg)
{
    WORD x, y;
    if (!heroscreen_pos(what, arg, &x, &y))
        return;
    ht.ev[0].kind = FS_IN_MOVE, ht.ev[0].x = x, ht.ev[0].y = y;
    ht.ev[1].kind = FS_IN_RIGHT, ht.ev[1].x = x, ht.ev[1].y = y;
    ht.nev = 2, ht.iev = 0;
}

static void ht_ok(void)
{
    WORD x, y;
    if (fs_dialog_button_pos(DLG_BUTTON_OK, &x, &y))
        ht_click(x, y);
}

static void ht_shot(const char *label)
{
    display_wait_frame();
    display_wait_frame();
    shot(label);
}

/* The script's steps: what the screen must show (phase), the screenshot, the next input. */
enum {
    HT_HERO, HT_PRIMARY, HT_PRIMARY_UP, HT_MORALE, HT_MORALE_OK, HT_SKILL, HT_SKILL_OK, HT_SELECT, HT_MOVE, HT_MOVED,
    HT_SPLIT, HT_SPLIT_UP, HT_SPLIT_OK, HT_INFO, HT_INFO2, HT_INFO_EXIT, HT_ART1, HT_ART2, HT_BOOK, HT_BOOK_CLOSE,
    HT_FORMATION, HT_NEXT, HT_PREV, HT_DISMISS, HT_DISMISS_NO, HT_EXIT, HT_DONE,
    /* the meeting */
    HTM_START = 40, HTM_ARMY, HTM_ARTS, HTM_GARB, HTM_HERO, HTM_HERO_EXIT, HTM_EXIT, HTM_DONE,
    /* the recruit dialog, the castle's hero */
    HTR_START = 60, HTR_DONE, HTC_HERO = 70, HTC_DONE
};

static int ht_hook(void *u, int phase, FsInput *in)
{
    WORD x, y;
    (void)u;
    if (ht.iev < ht.nev) {
        *in = ht.ev[ht.iev++];
        return 1;
    }
    if (++ht.frames > 4000) { /* stuck: leave */
        in->kind = FS_IN_KEY, in->code = FS_K_ESC;
        return 1;
    }
    if (ht.wait > 0) {
        ht.wait--;
        return 0;
    }
    ht.wait = 8;
    switch (ht.step) {
    case HT_HERO:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_shot("hero");
        ht_right_at(HP_PRIMARY, 0);
        break;
    case HT_PRIMARY:
        if (phase != HS_PHASE_DIALOG)
            return 0;
        ht_shot("primary");
        in->kind = FS_IN_RIGHT_UP;
        ht.step++;
        return 1;
    case HT_PRIMARY_UP:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_MORALE, 0);
        break;
    case HT_MORALE:
        if (phase != HS_PHASE_DIALOG)
            return 0;
        ht_shot("morale");
        ht_ok();
        break;
    case HT_MORALE_OK:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_SECONDARY, 0);
        break;
    case HT_SKILL:
        if (phase != HS_PHASE_DIALOG)
            return 0;
        ht_shot("skill");
        ht_ok();
        break;
    case HT_SKILL_OK:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_ARMY, 0);
        break;
    case HT_SELECT:
        ht_shot("select");
        ht_click_at(HP_ARMY, 3); /* to the empty slot */
        break;
    case HT_MOVE:
        ht_shot("moved");
        ht_click_at(HP_ARMY, 3); /* select it, then a right-click on an empty slot: the split dialog */
        ht.step++;
        return 0;
    case HT_MOVED:
        ht_right_at(HP_ARMY, 4);
        break;
    case HT_SPLIT:
        if (phase != HS_PHASE_SPLIT)
            return 0;
        ht_shot("split");
        if (heroscreen_pos(HP_SPLIT_SLOTS, 3, &x, &y)) /* into three stacks */
            ht_click(x, y);
        break;
    case HT_SPLIT_UP:
        ht_shot("split3");
        ht_ok();
        break;
    case HT_SPLIT_OK:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_shot("splitted");
        ht_click_at(HP_ARMY, 1);
        break;
    case HT_INFO:
        ht_click_at(HP_ARMY, 1); /* the selected troop again */
        break;
    case HT_INFO2:
        if (phase != HS_PHASE_ARMYINFO)
            return 0;
        ht_shot("armyinfo");
        ht_click_at(HP_INFO_EXIT, 0);
        break;
    case HT_INFO_EXIT:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_ARTIFACT, 1);
        break;
    case HT_ART1:
        ht_click_at(HP_ARTIFACT, 9);
        break;
    case HT_ART2:
        ht_shot("artifacts");
        ht_click_at(HP_ARTIFACT, 0); /* the Magic Book: the spell book */
        break;
    case HT_BOOK:
        if (phase != HS_PHASE_BOOK)
            return 0;
        ht_shot("book");
        ht_click_at(HP_BOOK_CLOSE, 0);
        break;
    case HT_BOOK_CLOSE:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_GROUPED, 0);
        break;
    case HT_FORMATION:
        ht_shot("formation");
        ht_click_at(HP_NEXT, 0);
        break;
    case HT_NEXT:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_shot("next");
        ht_click_at(HP_PREV, 0);
        break;
    case HT_PREV:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_DISMISS, 0);
        break;
    case HT_DISMISS:
        if (phase != HS_PHASE_DIALOG)
            return 0;
        ht_shot("dismiss");
        if (fs_dialog_button_pos(DLG_BUTTON_NO, &x, &y))
            ht_click(x, y);
        break;
    case HT_DISMISS_NO:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_click_at(HP_EXIT, 0);
        break;
    case HTM_START:
        if (phase != HS_PHASE_MEETING)
            return 0;
        ht_shot("meeting");
        ht_click_at(HP_MOVE_ARMY, 0); /* everything to the right hero but one unit */
        break;
    case HTM_ARMY:
        ht_shot("meet-army");
        ht_click_at(HP_MOVE_ARTIFACTS, 1); /* the right hero's artifacts to the left: the Garb */
        break;
    case HTM_ARTS:
        if (phase == HS_PHASE_DIALOG) {
            ht_shot("garb");
            ht_ok();
        }
        ht.step++;
        return 0;
    case HTM_GARB:
        if (phase != HS_PHASE_MEETING)
            return 0;
        ht_shot("meet-arts");
        ht_click_at(HP_PORTRAIT, 1);
        break;
    case HTM_HERO:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_shot("meet-hero");
        ht_click_at(HP_EXIT, 0);
        break;
    case HTM_HERO_EXIT:
        if (phase != HS_PHASE_MEETING)
            return 0;
        ht_click_at(HP_EXIT, 0);
        break;
    case HTR_START:
        ht_shot("recruit");
        recruit_fs_pos(REC_OK, &x, &y);
        ht_click(x, y);
        break;
    case HTC_HERO:
        if (phase != HS_PHASE_HERO)
            return 0;
        ht_shot("castle-hero");
        ht_click_at(HP_EXIT, 0);
        break;
    default:
        return 0;
    }
    ht.step++;
    return 0;
}

/* The castle screen's part: the visiting hero's portrait, then EXIT. */
static int ht_castle_hook(void *u, int phase, CsInput *in)
{
    static int st, wait;
    WORD x, y;
    (void)u;
    if (wait-- > 0)
        return 0;
    wait = 10;
    if (phase != CS_PHASE_TOWN)
        return 0;
    in->x = 5 + 50, in->y = 361 + 46; /* SIGN_X, SIGN2_Y: the hero's portrait */
    switch (st) {
    case 0: in->kind = CS_IN_MOVE; st++; return 1;
    case 1: in->kind = CS_IN_DOWN; st++; return 1;
    case 2: in->kind = CS_IN_UP; st++; return 1;
    case 3:
        castlescreen_exit_pos(&x, &y);
        in->x = x, in->y = y, in->kind = CS_IN_MOVE;
        st++;
        return 1;
    case 4: in->kind = CS_IN_DOWN; castlescreen_exit_pos(&in->x, &in->y); st++; return 1;
    case 5: in->kind = CS_IN_UP; castlescreen_exit_pos(&in->x, &in->y); st++; return 1;
    }
    return 0;
}

static void hero_screen_test(LONG vx, LONG vy, int mode)
{
    static const UBYTE arts[] = { ART_MEDAL_VALOR, ART_RABBIT_FOOT, ART_ULTIMATE_SWORD, ART_TELESCOPE, ART_POWER_RING };
    static const UBYTE spells[] = { SPELL_FIREBALL, SPELL_BLESS, SPELL_CURE, SPELL_HASTE, SPELL_LIGHTNINGBOLT, SPELL_SLOW, SPELL_SHIELD,
                                    SPELL_VIEWMINES, SPELL_SUMMONBOAT, SPELL_DIMENSIONDOOR, SPELL_TOWNPORTAL, SPELL_VISIONS,
                                    SPELL_HAUNT, SPELL_IDENTIFYHERO };
    ULONG chip0 = AvailMem(MEMF_CHIP), fast0 = AvailMem(MEMF_FAST);
    int h0 = -1, h1 = -1, k, f, ci = -1;
    Hero *a, *b;
    LONG t;
    for (k = 0; k < world.nheroes && h0 < 0; k++)
        if (world.heroes[k].color == world.human && !world.heroes[k].gone)
            h0 = k;
    for (k = 0; k < world.nheroes && h1 < 0; k++)
        if (k != h0 && !world.heroes[k].gone)
            h1 = k;
    if (h0 < 0 || h1 < 0) {
        PutStr("hero screen test: needs two heroes on the map\n");
        return;
    }
    a = &world.heroes[h0], b = &world.heroes[h1];
    /* the first hero: a mixed army, artifacts, spells, skills */
    army_clear(&a->st.army);
    army_add(&a->st.army, 1, 30); /* peasants, archers, goblins (monster.h MON_*) */
    army_add(&a->st.army, 2, 12);
    army_add(&a->st.army, 12, 9);
    for (k = 0; k < (int)sizeof arts; k++)
        herostats_add_artifact(&a->st, arts[k]);
    herostats_add_artifact(&a->st, ART_MAGIC_BOOK);
    for (k = 0; k < (int)sizeof spells; k++)
        a->st.spells[spells[k] / 32] |= 1ul << (spells[k] % 32);
    herostats_add_skill(&a->st, SK_LEADERSHIP, SKL_ADVANCED);
    herostats_add_skill(&a->st, SK_WISDOM, SKL_BASIC);
    a->st.spell_points = 12;
    /* the second: the human player's too, next to the first, with the Anduran pieces */
    b->color = world.human;
    b->st.artifacts[0] = ART_HELMET_ANDURAN;
    b->st.artifacts[1] = ART_SWORD_ANDURAN;
    herostats_add_artifact(&a->st, ART_BREASTPLATE_ANDURAN);
    if ((t = test_free_tile(world_index(&world, a->x, a->y), 1, h0)) >= 0)
        test_place_hero(h1, t);
    update_mover((UWORD)h1);
    update_lists(TRUE);
    vx = a->x * TILE - SCREEN_W / 2;
    vy = a->y * TILE - band_px[mode] / 2;
    clamp(&vx, &vy, mode);
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    memset(&ht, 0, sizeof ht);
    hero_hook = ht_hook;
    /* as the player does it: the hero's portrait in the panel, twice */
    for (k = 0; k < nhero_list; k++)
        if (hero_list[k] == h0) {
            panel_click(M_PANEL, 176 + 28, (WORD)(32 + k * 32 + 16));
            for (f = 0; f < 3; f++)
                frame(vx, vy, mode);
            panel_click(M_PANEL, 176 + 28, (WORD)(32 + k * 32 + 16));
        }
    Printf("hero screen test: step %ld of %ld; army", (LONG)ht.step, (LONG)HT_EXIT);
    for (k = 0; k < ARMY_SLOTS; k++)
        Printf(" %ld:%ld", (LONG)a->st.army.t[k].monster, (LONG)a->st.army.t[k].count);
    Printf("; formation %s; artifacts", (ULONG)(a->st.modes & HM_GROUPED ? "grouped" : "spread"));
    for (k = 0; k < HERO_ARTIFACTS; k++)
        Printf(" %ld", (LONG)a->st.artifacts[k]);
    PutStr("\n");
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    ht_shot("map-after");
    /* the meeting */
    ht.step = HTM_START, ht.frames = 0;
    open_meeting(h0, h1);
    Printf("meeting test: step %ld of %ld; left army", (LONG)ht.step, (LONG)HTM_EXIT);
    for (k = 0; k < ARMY_SLOTS; k++)
        Printf(" %ld:%ld", (LONG)a->st.army.t[k].monster, (LONG)a->st.army.t[k].count);
    PutStr("; right army");
    for (k = 0; k < ARMY_SLOTS; k++)
        Printf(" %ld:%ld", (LONG)b->st.army.t[k].monster, (LONG)b->st.army.t[k].count);
    Printf("; left has the Garb: %ld\n", (LONG)herostats_has_artifact(&a->st, ART_BATTLE_GARB));
    /* a level-up: the dialog over the map (the first one photographed, the others answer themselves) */
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    dialog_shot = "levelup";
    auto_dialogs = TRUE;
    world_hero_add_experience(&world, h0, hero_exp_for_level(a->st.level + 2) - a->st.experience);
    /* the Arena */
    {
        static ActMessage m;
        memset(&m, 0, sizeof m);
        strcpy(m.title, "Arena");
        strcpy(m.text, "You enter the arena and face a pack of vicious lions. You handily defeat them, to the wild cheers of the crowd. "
                       "Impressed by your skill, the aged trainer of gladiators agrees to train you in a skill of your choice.");
        dialog_shot = "arena";
        Printf("arena test: chose %ld\n", (LONG)arena_choice(&m));
    }
    auto_dialogs = FALSE;
    /* a dwelling's recruit dialog */
    {
        static ActQuestion q;
        ULONG n;
        memset(&q, 0, sizeof q);
        q.monster = 2; /* archers */
        q.max = 7;
        monster_unit_cost(q.monster, q.cost);
        ht.step = HTR_START, ht.frames = 0;
        n = map_recruit(h0, &q);
        Printf("recruit test: %ld archers to buy\n", (LONG)n);
    }
    /* the castle screen's hero portrait */
    for (k = 0; k < world.ncastles && ci < 0; k++)
        if (world.castles[k].color == world.human)
            ci = k;
    if (ci >= 0) {
        CsHookFn hk = castle_ctx.hook;
        void *hu = castle_ctx.hook_user;
        ht.step = HTC_HERO, ht.frames = 0;
        castle_ctx.hook = ht_castle_hook;
        castle_ctx.hook_user = NULL;
        auto_dialogs = TRUE; /* a "not enough memory" message must not wait for a click */
        open_castle(ci, h0);
        auto_dialogs = FALSE;
        castle_ctx.hook = hk, castle_ctx.hook_user = hu;
        Printf("castle hero test: step %ld of %ld\n", (LONG)ht.step, (LONG)HTC_DONE);
    }
    hero_hook = NULL;
    for (f = 0; f < 4; f++)
        frame(vx, vy, mode);
    ht_shot("end");
    Printf("hero screen test: chip %ld bytes, fast %ld bytes less than before\n", (LONG)(chip0 - AvailMem(MEMF_CHIP)),
           (LONG)(fast0 - AvailMem(MEMF_FAST)));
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
    if (anim_frames == ANIM_FRAMES)
        cycle_colours(++cycle_step); /* (otherwise frame() cycles them) */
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
            if (comp_animated(tx, ty) && !comp_fogged(tx, ty)) { /* under the fog nothing moves */
                RClip box;
                /* only where its animation frames go: the rest is as the last tick put it */
                put_tile(tx, ty, comp_get(tx, ty), &win, comp_anim_box(tx, ty, &box) ? &box : NULL);
                stats.anim_tiles++;
            }
    us = us_since(t0);
    stats.ticks++;
    stats.anim_us += us;
    if (us > stats.anim_worst_us)
        stats.anim_worst_us = us;
}

/* Composing ahead: after a frame's work, while time is left, the tiles the next strips will
 * need are composed (they cost about a millisecond each, a strip needs up to 17 at once).
 * First those on the side the view moved to last, then the other sides. Animated tiles are
 * left out: their tick may move on before they are needed. */
#define MUSIC_LOAD_UNTIL_US 16500 /* then module chunks (2 KB each) that still fit */
static WORD pf_dx, pf_dy;     /* the view's last horizontal and vertical direction */
static LONG pf_vx, pf_vy;
static LONG pf_c0 = -1, pf_r0 = -1; /* the window and tick of the last scan that found all done */
static ULONG pf_tick = ~0UL;
static UWORD pf_layers; /* layers made since the window last moved: at most PF_LAYERS_MAX (mapcomp keeps 160) */
#define PF_LAYERS_MAX 80

static BOOL prefetch_tile(LONG tx, LONG ty, ULONG t0, ULONG before)
{
    if (comp_ready(tx, ty) || comp_animated(tx, ty))
        return TRUE;
    if (us_since(t0) >= PREFETCH_UNTIL_US || display_frames() != before)
        return FALSE;
    comp_get(tx, ty);
    stats.prefetched++;
    return TRUE;
}

/* The standing heroes on screen at the next tick (their flags wave: hero_mover by the tick),
 * the tiles their flag changes composed ahead with the next tick's animation frames; FALSE:
 * out of time. update_mover takes them only when the hero is then exactly as guessed. */
static BOOL prefetch_flags(ULONG t0, ULONG before)
{
    int i;
    for (i = 0; i < world.nheroes && i < MAX_HEROES; i++) {
        Hero *h = &world.heroes[i];
        Mover next;
        LONG a0, b0, a1, b1, t, u;
        BOOL ok = TRUE;
        if (h->moving || h->gone || !mover_near_view((UWORD)i))
            continue;
        if (step_on[i] && step_tick[i] == anim_tick + 1)
            next = step_pred[i];
        else {
            memset(&next, 0, sizeof next);
            hero_mover(&world, h, anim_tick + 1, &next);
            step_pred[i] = next;
            step_tick[i] = anim_tick + 1;
            step_on[i] = TRUE;
        }
        if (!comp_mover_changed_tiles(&movers[i], &next, &a0, &b0, &a1, &b1))
            continue;
        if (next.tx != movers[i].tx || next.ty != movers[i].ty)
            continue; /* (not a flag: left alone) */
        {
            Mover now_m = movers[i];
            RClip box;
            BOOL in_box = comp_mover_changed_box(&now_m, &next, &box);
            movers[i] = next;
            for (u = b0; u <= b1 && ok; u++)
                for (t = a0; t <= a1 && ok; t++) {
                    if ((t + 1) * TILE <= c0 || t * TILE >= c0 + RING_PX || (u + 1) * TILE <= r0 || u * TILE >= r0 + RING_ROWS)
                        continue;
                    if (us_since(t0) >= PREFETCH_UNTIL_US || display_frames() != before)
                        ok = FALSE;
                    else
                        comp_prepare_step_box(t, u, (UWORD)i, 1, in_box ? &box : NULL);
                }
            movers[i] = now_m;
        }
        if (!ok)
            return FALSE;
    }
    return TRUE;
}

/* The monsters near the view at the next tick (their idle frames: monster_mover by the tick),
 * the tiles their frame changes composed ahead; FALSE: out of time. update_mover takes them only
 * when the monster is then exactly as guessed. */
static BOOL prefetch_monsters(ULONG t0, ULONG before)
{
    UWORD i;
    if (!mon_pon)
        return TRUE;
    for (i = HERO_MOVERS; i < extra_base; i++) {
        UWORD k = (UWORD)(i - HERO_MOVERS);
        Mover next, now_m;
        RClip box;
        LONG a0, b0, a1, b1, t, u;
        BOOL ok = TRUE, in_box;
        if (!mover_near_view(i) || (mon_pon[k] && mon_ptick[k] == anim_tick + 1))
            continue;
        monster_mover(k, anim_tick + 1, &next);
        if (!comp_mover_changed_tiles(&movers[i], &next, &a0, &b0, &a1, &b1))
            continue; /* (the same frame: nothing to draw then) */
        now_m = movers[i];
        in_box = comp_mover_changed_box(&now_m, &next, &box);
        movers[i] = next;
        for (u = b0; u <= b1 && ok; u++)
            for (t = a0; t <= a1 && ok; t++) {
                if ((t + 1) * TILE <= c0 || t * TILE >= c0 + RING_PX || (u + 1) * TILE <= r0 || u * TILE >= r0 + RING_ROWS)
                    continue;
                if (us_since(t0) >= PREFETCH_UNTIL_US || display_frames() != before)
                    ok = FALSE;
                else
                    comp_prepare_step_box(t, u, i, 1, in_box ? &box : NULL);
            }
        movers[i] = now_m;
        mon_pred[k] = next;
        mon_ptick[k] = anim_tick + 1;
        mon_pon[k] = 1;
        if (!ok)
            return FALSE;
    }
    return TRUE;
}

/* The animation ticks frame() makes before the heroes' next step (the frames without a step
 * between: a tick due in the step's own frame waits for the one after; one put off for want of
 * room may come later than this guesses: then only the time is lost). */
static ULONG ticks_before_step(void)
{
    ULONG tf = hero_speed >= 1 && hero_speed <= 9 ? ai_tile_frames[hero_speed] : 1, c = hero_clock, f = frame_no, n = 0;
    int j;
    if (still || !anim_frames)
        return 0;
    for (j = 1; j < 64; j++) {
        c += 8;
        if (c >= tf)
            break; /* the step's frame */
        if (j == 1 && anim_pending)
            n++;
        if (++f % anim_frames == 0)
            n++;
    }
    return n;
}

/* The walking heroes' next frames (walk(): within a step sprite + 1; the last frame moves the
 * hero onto the next tile, back to the step's first frame, its second if it walks on), their
 * tiles composed ahead; FALSE: out of time. A wrong guess costs only the time: update_mover
 * takes them only when the hero turns out exactly as guessed. */
static BOOL prefetch_steps(ULONG t0, ULONG before)
{
    int i;
    ULONG at = anim_tick + ticks_before_step(); /* the animation tick the next step is drawn at */
    for (i = 0; i < world.nheroes && i < MAX_HEROES; i++) {
        Hero *h = &world.heroes[i];
        const Step *st;
        Mover next;
        LONG a0, b0, a1, b1, t, u;
        UBYTE sp;
        BOOL ok = TRUE;
        if (!h->moving || h->gone || h->path.done >= h->path.len)
            continue;
        st = &h->path.steps[h->path.done];
        if (h->color == world.human) { /* its next steps' sounds in the cache (spare time, not mid-step) */
            LONG nt = world_index(&world, h->x + tile_step_x(st->dir), h->y + tile_step_y(st->dir));
            sfx_preload(walk_sfx(world_index(&world, h->x, h->y)));
            if (nt >= 0 && nt < (LONG)map_w * map_h)
                sfx_preload(walk_sfx(nt));
        }
        if (h->dir == st->dir && (h->sprite >= 45 || dir_frame0(h->dir) != h->sprite / 9 * 9))
            continue; /* (walk() puts the sprite right first) */
        if (step_on[i] && step_tick[i] == at)
            next = step_pred[i];
        else if (h->dir != st->dir) { /* turning: turn_step changes the direction and the sprite only */
            UBYTE od = h->dir;
            sp = h->sprite;
            turn_step(h, st->dir);
            memset(&next, 0, sizeof next);
            hero_mover(&world, h, at, &next);
            h->sprite = sp, h->dir = od;
            step_pred[i] = next;
            step_tick[i] = at;
            step_on[i] = TRUE;
        } else {
            int16_t ox = h->x, oy = h->y;
            sp = h->sprite;
            if (sp % 9 == 8) { /* arriving */
                LONG nx = h->x + tile_step_x(st->dir), ny = h->y + tile_step_y(st->dir);
                h->x = (int16_t)nx, h->y = (int16_t)ny;
                h->sprite -= 8;
                if (h->path.done + 1 < h->path.len && h->path.steps[h->path.done + 1].dir == h->dir &&
                    h->move_points >= st->penalty + h->path.steps[h->path.done + 1].penalty &&
                    !action_stay_in_front(&world, i, (int)((ny + tile_step_y(h->dir)) * map_w + nx + tile_step_x(h->dir))))
                    h->sprite++;
            } else
                h->sprite++;
            memset(&next, 0, sizeof next);
            hero_mover(&world, h, at, &next);
            h->sprite = sp, h->x = ox, h->y = oy;
            step_pred[i] = next;
            step_tick[i] = at;
            step_on[i] = TRUE;
        }
        if (!comp_mover_changed_tiles(&movers[i], &next, &a0, &b0, &a1, &b1))
            continue;
        {
            Mover now_m = movers[i];
            BOOL moved = next.tx != now_m.tx || next.ty != now_m.ty;
            RClip box;
            BOOL in_box = comp_mover_changed_box(&now_m, &next, &box);
            movers[i] = next; /* the tiles as they will be */
            if (moved)
                comp_mover_moved((UWORD)i, now_m.tx, now_m.ty);
            for (u = b0; u <= b1 && ok; u++)
                for (t = a0; t <= a1 && ok; t++) {
                    if ((t + 1) * TILE <= c0 || t * TILE >= c0 + RING_PX || (u + 1) * TILE <= r0 || u * TILE >= r0 + RING_ROWS)
                        continue;
                    if (us_since(t0) >= PREFETCH_STEP_UNTIL_US || display_frames() != before)
                        ok = FALSE;
                    else
                        comp_prepare_step_box(t, u, (UWORD)i, (UWORD)(at - anim_tick), in_box ? &box : NULL);
                }
            movers[i] = now_m;
            if (moved)
                comp_mover_moved((UWORD)i, next.tx, next.ty);
        }
        if (!ok)
            return FALSE;
    }
    return TRUE;
}

/* The animated tiles on screen composed for the next tick; FALSE: out of time. */
static BOOL prefetch_anims(LONG vx, LONG vy, int mode, ULONG t0, ULONG before)
{
    LONG tx0 = floor_div(vx, TILE), tx1 = floor_div(vx + SCREEN_W - 1, TILE);
    LONG ty0 = floor_div(vy, TILE), ty1 = floor_div(vy + band_px[mode] - 1, TILE), t, u;
    for (u = ty0; u <= ty1; u++)
        for (t = tx0; t <= tx1; t++) {
            if (!comp_animated(t, u) || comp_prepared(t, u))
                continue;
            if (us_since(t0) >= PREFETCH_UNTIL_US || display_frames() != before)
                return FALSE;
            if (comp_prepare(t, u))
                stats.prepared++;
        }
    return TRUE;
}

/* The selected hero's route search (path.h), ahead of the player's click: over a sea it takes
 * seconds on a 68030. FALSE: out of time. */
static BOOL prefetch_route(ULONG t0, ULONG before)
{
    Hero *h;
    if (sel < 0 || in_ai_turn || (h = &world.heroes[sel])->moving || h->gone || h->color != world.human)
        return TRUE;
    while (path_update_step(&pf, &world, h, 32))
        if (us_since(t0) >= PREFETCH_UNTIL_US || display_frames() != before)
            return FALSE;
    return TRUE;
}

static void prefetch(LONG vx, LONG vy, int mode, ULONG t0, ULONG before)
{
    LONG tx0 = floor_div(c0, TILE), tx1 = floor_div(c0 + RING_PX - 1, TILE);
    LONG ty0 = floor_div(r0, TILE), ty1 = floor_div(r0 + RING_ROWS - 1, TILE), t, u;
    int pass, d;
    if (sel >= 0 && !world.heroes[sel].moving && world.heroes[sel].path.dest >= 0 && us_since(t0) < PREFETCH_UNTIL_US)
        sfx_preload(walk_sfx(world_index(&world, world.heroes[sel].x, world.heroes[sel].y))); /* its first step's */
    if (!prefetch_steps(t0, before))
        return;
    /* the tiles the fog has left, the next frames' (drain_fog_queue) */
    for (d = 0; d < 2 * FOG_PER_FRAME && d < fog_q_len; d++) {
        ULONG ft = fog_queue[(fog_q_head + d) % FOG_QUEUE];
        if (!prefetch_tile((LONG)(ft % map_w), (LONG)(ft / map_w), t0, before))
            return;
    }
    /* the next tick's animated tiles first when it is a few frames off (a hero walking leaves
     * little spare time) */
    if (anim_frames && anim_frames - frame_no % anim_frames <= 4 &&
        (!prefetch_monsters(t0, before) || !prefetch_flags(t0, before) || !prefetch_anims(vx, vy, mode, t0, before)))
        return;
    /* the rows a fill left for later (fill_step), after the walking heroes' and the fog's needs */
    fill_step(t0, before);
    if (fill_pending())
        return;
    if (vx != pf_vx)
        pf_dx = vx > pf_vx ? 1 : -1;
    if (vy != pf_vy)
        pf_dy = vy > pf_vy ? 1 : -1;
    pf_vx = vx, pf_vy = vy;
    if (c0 == pf_c0 && r0 == pf_r0 && anim_tick == pf_tick) {
        prefetch_route(t0, before);
        return; /* nothing new since everything was done */
    }
    if (c0 != pf_c0 || r0 != pf_r0)
        pf_layers = 0;
    /* pass 0: the sides the view moves to, two tiles deep; pass 1: the other sides, one deep */
    for (pass = 0; pass < 2; pass++)
        for (d = 1; d <= 2 - pass; d++) {
            LONG cx = (pass == 0) == (pf_dx >= 0) ? tx1 + d : tx0 - d;
            LONG ry = (pass == 0) == (pf_dy >= 0) ? ty1 + d : ty0 - d;
            for (t = ty0 - 1; t <= ty1 + 1; t++)
                if (!prefetch_tile(cx, t, t0, before))
                    return;
            for (t = tx0; t <= tx1; t++)
                if (!prefetch_tile(t, ry, t0, before))
                    return;
        }
    if (!prefetch_route(t0, before))
        return;
    /* Then the standing heroes' flags and the animated tiles on screen for the next tick
     * (animate() only copies them then; no ticks: none). */
    if (anim_frames && (!prefetch_flags(t0, before) || !prefetch_monsters(t0, before) || !prefetch_anims(vx, vy, mode, t0, before)))
        return;
    tx0 = floor_div(vx, TILE), tx1 = floor_div(vx + SCREEN_W - 1, TILE);
    ty0 = floor_div(vy, TILE), ty1 = floor_div(vy + band_px[mode] - 1, TILE);
    /* Then the layers of the tiles under the heroes on screen (their walk, their flags). */
    for (d = 0; d < world.nheroes; d++) {
        LONG a0, b0, a1, b1;
        if (world.heroes[d].gone)
            continue;
        comp_mover_tiles(&movers[d], &a0, &b0, &a1, &b1);
        if (a1 < tx0 - 1 || a0 > tx1 + 1 || b1 < ty0 - 1 || b0 > ty1 + 1)
            continue;
        for (u = b0 - 1; u <= b1 + 1; u++)
            for (t = a0 - 1; t <= a1 + 1; t++) {
                if (pf_layers >= PF_LAYERS_MAX)
                    goto done;
                if (us_since(t0) >= PREFETCH_UNTIL_US || display_frames() != before)
                    return;
                if (comp_layer_build(t, u))
                    pf_layers++;
            }
    }
done:
    pf_c0 = c0, pf_r0 = r0, pf_tick = anim_tick; /* all done */
}

static ULONG t_waited, frames_waited; /* when frame() last saw a display frame begin, and its number */

/* Is a hero of the player walking (walk() moves it on)? */
static BOOL heroes_walking(void)
{
    int i;
    for (i = 0; i < world.nheroes; i++)
        if (world.heroes[i].moving)
            return TRUE;
    return FALSE;
}

static void frame(LONG vx, LONG vy, int mode)
{
    view_x = vx;
    view_y = vy;
    view_mode = mode;
    ULONG t0 = now(), us, before = display_frames(), modal0 = modal_us, modal_n0 = modal_n;
    /* the spare time is counted from the display frame's start: other work may have come
     * between (the computer players' status box); a frame begun since then: none */
    BOOL spare = before == frames_waited;
    ULONG tv = spare ? t_waited : t0;
    prof_begin();
    audio_poll();
    ULONG b0 = ring.blits;
    if (mode == M_SPRITE)
        vx = floor_div(vx, 64) * 64; /* no fine horizontal scroll under the sprite panel */
    blit_begin(FALSE);
    follow(vx, vy, mode);
    blit_end();
    {
        ULONG tf = hero_speed >= 1 && hero_speed <= 9 ? ai_tile_frames[hero_speed] : 1;
        /* A frame with a hero's step has little room for anything else: the fog's tiles, the
         * animation tick and the panel go to the frame after (one without a step, at the speeds
         * that walk a tile in more than 8 frames). */
        BOOL stepping = hero_clock + 8 >= tf && !in_ai_turn && heroes_walking(), ticked = FALSE;
        if (still)
            ;
        else if (anim_frames == ANIM_FRAMES) {
            if (++frame_no % ANIM_FRAMES == 0) /* frames run, not frames passed: deterministic */
                anim_pending = TRUE;
        } else { /* less animation: the colours keep the original's pace on their own */
            if (++frame_no % ANIM_FRAMES == 0)
                cycle_colours(++cycle_step);
            if (anim_frames && frame_no % anim_frames == 0)
                anim_pending = TRUE;
        }
        /* the tick in a frame without a step and with room for it; at most ANIM_WAIT_MAX frames late */
        if (anim_pending && ((!stepping && us_since(tv) < ANIM_ROOM_US) || anim_waited >= ANIM_WAIT_MAX)) {
            anim_pending = FALSE;
            anim_waited = 0;
            animate(vx, vy, mode);
            ticked = TRUE;
        } else if (anim_pending)
            anim_waited++;
        /* The tiles the fog left, before the walk: what a step reveals waits for the next frame,
         * which has no step to draw (and its spare time has composed some of them ahead). */
        if ((!stepping && !ticked) || fog_q_len > FOG_QUEUE / 2)
            drain_fog_queue(tv);
        /* The heroes' walk: 8 animation frames per tile in ai_tile_frames[hero_speed] display
         * frames (speed 5: one every HERO_FRAMES frames; 10: a tile per frame). */
        hero_clock += 8;
        if (hero_clock >= tf) {
            int i, n = 0;
            for (; hero_clock >= tf && n < 8; n++) {
                hero_clock -= tf;
                for (i = 0; i < world.nheroes && !in_ai_turn; i++)
                    walk(i);
            }
            if (stepping)
                panel_pending = TRUE; /* (a dialog on the way draws it first: run_dialog) */
            else
                update_panel();
        }
        if (!stepping && !ticked && panel_pending && us_since(tv) < PANEL_ROOM_US) /* a field per frame (a text costs a few ms) */
            panel_pending = !update_panel_some(PANEL_FIELDS_PER_FRAME);
    }
    us = us_since(t0);
    us = us > modal_us - modal0 ? us - (modal_us - modal0) : 0; /* not the time a dialog waited for the player */
    prof_end();
    stats.us += us;
    stats.blits += ring.blits - b0;
    if (us > stats.worst_us)
        stats.worst_us = us;
    show(vx, vy, mode);
    if (!still && (!in_ai_turn || ai_walker >= 0)) { /* the AI's turn keeps its time, but for the frames
                                                     * that show its hero walking: they wait anyway */
        ULONG t1 = now();
        prof_begin();
        if (spare)
            prefetch(vx, vy, mode, tv, before);
        prof_end();
        stats.prefetch_us += us_since(t1);
    }
    if (spare)
        audio_load_step(tv, MUSIC_LOAD_UNTIL_US); /* a terrain theme being read (music_play_async) */
    if (display_frames() != before && modal_n != modal_n0)
        stats.modal_late++; /* a dialog waited for the player in it */
    else if (display_frames() != before)
        stats.late++; /* the work did not fit in the frame it started in */
    fps_tick(display_frames() != before);
    stats.frames++;
#ifdef RING_VERIFY
    { /* every tile in view whose composite is current and settled against the ring (the rows
       * the view shows: those around it may still be pending, see follow) */
        static UBYTE told[256];
        RClip win = { (WORD)c0, (WORD)vy, (WORD)(c0 + RING_PX), (WORD)(vy + band_px[mode]) };
        LONG tx, ty, n = 0;
        for (ty = floor_div(vy, TILE); ty <= floor_div(vy + band_px[mode] - 1, TILE); ty++)
            for (tx = floor_div(vx, TILE); tx <= floor_div(vx + SCREEN_W - 1, TILE); tx++) {
                ULONG bad;
                if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h || !comp_ready(tx, ty) || comp_animated(tx, ty) ||
                    comp_fogged(tx, ty) || fog_queued(tx, ty) || ring_shaded || n >= 4)
                    continue;
                {
                    const ULONG *cc = comp_get(tx, ty);
                    ULONG cb = comp_check_full(tx, ty, cc);
                    bad = ring_check_comp(&ring, tx, ty, cc, &win);
                    verify_bad += bad, verify_cbad += cb;
                    if ((bad || cb) && !told[(ty * 31 + tx) & 255]) {
                        told[(ty * 31 + tx) & 255] = 1;
                        Printf("ring check: frame %ld tile (%ld,%ld): %ld ring words, %ld composite longwords differ\n", stats.frames, tx, ty, bad, cb);
                        n++;
                    }
                }
            }
    }
#endif
    display_wait_frame();
    t_waited = now();
    frames_waited = display_frames();
}

/* ---------------------------------------------------------------- games: start, load, close */

static const char *maps_dir, *saves_dir;
static char map_path[256];   /* the map file of the game being played */
static int map_expansion;
static BOOL have_pol;        /* the Price of Loyalty's data are installed (menu.bin) */
static BOOL menu_test;
static BOOL hs_test;         /* HOTSEATTEST */
static const char *cr_test;  /* CREDITSTEST: ALL or CLICK */
static int cr_hook(void *user, int phase, FsInput *in);
static void apply_settings(void);
static BOOL fixed_seed;      /* the test rig: the same game every run */
static BOOL game_is_open;
static const char *front_msg; /* a message for the front end to show first */

enum { G_PLAY, G_QUIT, G_NEW_GAME, G_LOAD, G_PLAY_MAP, G_GAME_OVER, G_CAMPAIGN };
static int pending = G_PLAY;  /* what the adventure loop is to do next */

typedef struct UtStep {
    char op;          /* see ut_hook */
    BYTE arg;
    const char *label;
} UtStep;
static const UtStep *ut_steps; /* KINGDOMTEST / OPTIONSTEST / GAMEOVERTEST: the script (see ut_hook) */
static const char *ut_prefix = ""; /* LABEL: before the screenshot labels */
static int ut_hook(void *user, int phase, FsInput *in);

static struct {
    BOOL won;            /* a game was won: the high scores come first */
    HiscoreGame entry;
} game_result;
static char pending_save[256];

static void memory_report(const char *label)
{
    Printf("memory %s: chip %ld bytes, fast %ld bytes free\n", (ULONG)label, AvailMem(MEMF_CHIP), AvailMem(MEMF_FAST));
}

static ULONG start_world_us; /* start_world's time: part of the map load's */

/* A new game on map file path (fheroes2 LoadNewMap): setup NULL takes the map's defaults. */
static BOOL start_world(const char *path, const WorldSetup *setup)
{
    ULONG len, n = strlen(path), t0 = now(), t_read, f0 = AvailMem(MEMF_FAST);
    UBYTE *data = gf_read(path, &len);
    BOOL ok;
    t_read = us_since(t0);
    map_expansion = n > 2 && (path[n - 2] | 0x20) == 'x'; /* .MX2: Price of Loyalty */
    ok = data && world_load_setup(&world, data, len, map_expansion, 0x2F6B1D3u ^ (fixed_seed ? 0 : (ULONG)now()), setup) == 0;
    FreeVec(data);
    start_world_us = us_since(t0);
    Printf("map read %ld ms, world_load %ld ms; the world %ld KB of fast RAM\n", t_read / 1000, (start_world_us - t_read) / 1000,
           (LONG)(f0 - AvailMem(MEMF_FAST)) / 1024);
    if (!ok) {
        world_free(&world);
        Printf("scroll: cannot read the map %s\n", (ULONG)path);
        return FALSE;
    }
    strncpy(map_path, path, sizeof map_path - 1);
    return TRUE;
}

/* The map file a save was made on: in the maps drawer, else where the save says. */
static UBYTE *save_map_file(const SaveInfo *si, char *path, ULONG size, ULONG *len)
{
    UBYTE *mp2;
    gf_join(path, size, maps_dir, FilePart((STRPTR)si->name));
    if (gf_exists(path) && (mp2 = gf_read(path, len)))
        return mp2;
    strncpy(path, si->name, size - 1);
    path[size - 1] = 0;
    return gf_exists(path) ? gf_read(path, len) : NULL;
}

/* The save check_save found loadable, kept for load_world (read and checked once). */
static struct {
    char path[256], map[256];
    UBYTE *data, *mp2;
    ULONG len, mlen;
} checked;

static void checked_free(void)
{
    FreeVec(checked.data);
    FreeVec(checked.mp2);
    checked.data = checked.mp2 = NULL;
    checked.path[0] = 0;
}

/* Can the save at path be loaded? NULL if so, else why not (fheroes2's messages). */
static const char *check_save(const char *path)
{
    static SaveInfo si;
    char mp[256];
    ULONG len, mlen;
    UBYTE *data, *mp2 = NULL;
    const char *why = NULL;
    checked_free();
    data = gf_read(path, &len);
    if (!data || save_peek(data, len, &si) != SAVE_OK)
        why = "This file is not a valid saved game.";
    else if (!(mp2 = save_map_file(&si, mp, sizeof mp, &mlen)))
        why = "The map of this saved game is missing.";
    else if (mlen != si.map_len || save_crc32(0, mp2, mlen) != si.map_crc)
        why = "This saved game belongs to another version of its map.";
    if (!why && strlen(path) < sizeof checked.path) {
        strcpy(checked.path, path);
        strcpy(checked.map, mp);
        checked.data = data, checked.len = len;
        checked.mp2 = mp2, checked.mlen = mlen;
        return NULL;
    }
    FreeVec(mp2);
    FreeVec(data);
    return why;
}

/* A saved game (fheroes2 Game::Load); SAVE_OK or SAVE_ERR_*. */
static int load_world(const char *path)
{
    static SaveInfo si;
    char mp[256];
    ULONG len, mlen;
    UBYTE *data, *mp2;
    int e, known = checked.data && !strcmp(checked.path, path);
    if (known) { /* just checked (check_save): no second reading, nor checksum of the map */
        data = checked.data, len = checked.len, mp2 = checked.mp2, mlen = checked.mlen;
        strcpy(mp, checked.map);
        checked.data = checked.mp2 = NULL;
        checked.path[0] = 0;
        if ((e = save_peek(data, len, &si)) != SAVE_OK) {
            FreeVec(mp2);
            FreeVec(data);
            return e;
        }
    } else {
        checked_free();
        if (!(data = gf_read(path, &len)))
            return SAVE_ERR_IO;
        if ((e = save_peek(data, len, &si)) != SAVE_OK || !(mp2 = save_map_file(&si, mp, sizeof mp, &mlen))) {
            FreeVec(data);
            return e != SAVE_OK ? e : SAVE_ERR_MAP;
        }
    }
    fog_free(&fog);
    e = save_read_ex(&world, &fog, data, len, mp2, mlen, known);
    FreeVec(mp2);
    FreeVec(data);
    if (e == SAVE_OK) {
        strncpy(map_path, mp, sizeof map_path - 1);
        map_expansion = si.expansion;
    }
    return e;
}

/* Everything per map for the world loaded (fresh: a new game): the scene and its banks, the
 * composites, the movers, the fog, the ring filled at the view. */
static BOOL game_open(BOOL fresh, LONG *vx, LONG *vy, int mode)
{
    ULONG t_open = now(), t_comp, t_heroes, t_fill, t_panel, r_us = bank_read_us, r_n = bank_reads, r_b = bank_read_bytes; /* us after t_open */
    BOOL ok;
    ULONG f_open = AvailMem(MEMF_FAST), f_scene, f_comp;
    if (!load_scene(&world.map))
        return FALSE;
    f_scene = AvailMem(MEMF_FAST);
    Printf("map load scene: %ld banks read (%ld KB) in %ld ms\n", bank_reads - r_n, (bank_read_bytes - r_b) / 1024,
           (bank_read_us - r_us) / 1000);
    Printf("%ld heroes on the map\n", (LONG)world.nheroes);
    game_is_open = TRUE;
    t_comp = us_since(t_open);
    ok = comp_init();
    f_comp = AvailMem(MEMF_FAST);
    t_heroes = us_since(t_open);
    if (!ok || !heroes_init(fresh)) {
        PutStr("scroll: not enough fast memory for the map composites\n");
        return FALSE;
    }
    {
        /* the banks cut down to what the map uses: the monsters' idle frames (asked for as
         * they show) first, for every kind on the map */
        static UBYTE seen[256];
        ULONG k, saved;
        memset(seen, 0, sizeof seen);
        for (k = 0; mon_tile && k < (ULONG)(nmovers - HERO_MOVERS); k++)
            if (mon_id[k] != 0xFF && !seen[mon_id[k]]) {
                UWORD f;
                seen[mon_id[k]] = 1;
                for (f = 0; f < 7; f++)
                    sprite_id(ICN_MINIMON, (unsigned)mon_id[k] * 9 + f);
            }
        saved = banks_pack();
        if (load_log)
            Printf("map: the graphics banks cut down to the sprites in use, %ld KB of fast RAM saved\n", saved / 1024);
    }
    Printf("map memory: %ld KB fast free with the world loaded; the scene %ld KB, the composites %ld KB, the heroes and monsters %ld KB (less what the banks' cut saved)\n",
           f_open / 1024, (LONG)(f_open - f_scene) / 1024, (LONG)(f_scene - f_comp) / 1024, (LONG)(f_comp - AvailMem(MEMF_FAST)) / 1024);
    if (load_log)
        bank_usage_log();
    Printf("map %ldx%ld; chip free %ld KB after allocation (ring at $%08lx, panel $%08lx, mini $%08lx), fast free %ld KB (largest %ld KB)\n",
           (LONG)map_w, (LONG)map_h, AvailMem(MEMF_CHIP) / 1024, (ULONG)ring.plane[0], (ULONG)panel.plane[0], (ULONG)mini.plane[0],
           AvailMem(MEMF_FAST) / 1024, AvailMem(MEMF_FAST | MEMF_LARGEST) / 1024);
    clamp(vx, vy, mode);
    t_fill = us_since(t_open);
    {
        ULONG t0 = now();
        blit_begin(FALSE);
        fill(*vx, *vy, mode);
        blit_end();
        Printf("initial fill of the %ldx%ld ring (%s): %ld ms, %ld blits, %ld tiles composed\n", (LONG)RING_PX,
               (LONG)RING_ROWS, (ULONG)(blit_strips ? "blitter" : "cpu composites"), us_since(t0) / 1000, ring.blits,
               comp_composed());
    }
    view_x = *vx, view_y = *vy, view_mode = mode;
    game_over_done = FALSE;
    if (fresh)
        kingdom_overview_reset();
    t_panel = us_since(t_open);
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
    Printf("map load phases: scene %ld ms, composites %ld ms, heroes %ld ms, ring %ld ms, panel %ld ms\n", t_comp / 1000,
           (t_heroes - t_comp) / 1000, (t_fill - t_heroes) / 1000, (t_panel - t_fill) / 1000, (us_since(t_open) - t_panel) / 1000);
    return TRUE;
}

/* All of game_open's and the world's memory freed. */
static void game_close(void)
{
    if (!game_is_open)
        return;
    pend_y0 = pend_y1 = tpend_y0 = tpend_y1 = 0; /* no rows of this map left to draw */
    comp_free();
    comp_set_fog(NULL);
    comp_set_marks(NULL);
    path_free(&pf);
    FreeVec(marks);
    marks = NULL;
    nmarked = 0;
    fog_free(&fog);
    FreeVec(movers);
    FreeVec(mon_tile);
    FreeVec(mon_id);
    FreeVec(mon_ptick);
    mon_ptick = NULL, mon_pred = NULL, mon_pon = NULL;
    movers = NULL;
    mon_tile = NULL;
    mon_id = NULL;
    nmovers = 0;
    world_free(&world);
    ai_release();
    scene_free();
    castlescreen_flush(); /* the town banks kept from the last visit */
    sel = sel_castle = -1;
    hero_clock = 0;
    fog_q_head = fog_q_len = 0;
    want_vx = want_vy = -1;
    list_key = 0;
    anim_tick = frame_no = cycle_step = 0;
    nhero_list = ncastle_list = 0;
    memset(&stats, 0, sizeof stats);
    cycle_colours(0);
    map_path[0] = 0;
    game_is_open = FALSE;
}

/* fheroes2 Game::StartGame / Interface::AdventureMap::SetFocus: the human player's first hero,
 * else first castle, in the middle of the view. */
static void game_focus(LONG *vx, LONG *vy, int mode)
{
    int k;
    for (k = 0; k < world.nheroes; k++)
        if (world.heroes[k].color == world.human && !world.heroes[k].gone) {
            sel = k;
            *vx = world.heroes[k].x * TILE + TILE / 2 - SCREEN_W / 2;
            *vy = world.heroes[k].y * TILE + TILE / 2 - band_px[mode] / 2;
            return;
        }
    for (k = 0; k < world.ncastles; k++)
        if (world.castles[k].color == world.human) {
            sel_castle = k;
            *vx = world.castles[k].x * TILE + TILE / 2 - SCREEN_W / 2;
            *vy = world.castles[k].y * TILE + TILE / 2 - band_px[mode] / 2;
            return;
        }
}

/* What the adventure screen shows, into fs_back(): the map band from the ring, the panel. */
static void map_snapshot(void)
{
    FsSurf *b = fs_back();
    UBYTE *pl[8];
    UWORD band = band_px[view_mode], y;
    int p;
#ifdef H2_RTG /* chunky */
    for (p = 0; p < 8; p++)
        pl[p] = b->base;
    fs_fill(b, 0, 0, FS_W, FS_H, 0);
    ring_copy_rect(&ring, view_x, view_y, FS_W, band, pl, (UWORD)(b->prow * 8), FALSE);
    if (view_mode == M_PANEL || view_mode == M_MINI) {
        const Panel *pn = view_mode == M_PANEL ? &panel : &mini;
        for (y = (UWORD)(band + 1); y < FS_H && y - band < pn->h; y++)
            CopyMem(pn->plane[0] + (ULONG)(y - band) * RING_PX + UI_PANEL_PLANE_X, b->base + (ULONG)y * b->prow * 8, FS_W);
    }
#else
    for (p = 0; p < 8; p++)
        pl[p] = b->base + p * b->prow;
    fs_fill(b, 0, 0, FS_W, FS_H, 0);
    ring_copy_rect(&ring, floor_div(view_x, 8) * 8, view_y, FS_W / 8, band, pl, (UWORD)(b->prow * 8), FALSE);
    if (view_mode == M_PANEL || view_mode == M_MINI) {
        const Panel *pn = view_mode == M_PANEL ? &panel : &mini;
        /* the display shows panel row y - band at screen row y, from band + 2 on */
        for (y = (UWORD)(band + 2); y < FS_H && y - band < pn->h; y++)
            for (p = 0; p < 8; p++)
                CopyMem(pn->plane[p] + (ULONG)(y - band) * RING_W + UI_PANEL_PLANE_X / 8, pl[p] + (ULONG)y * b->prow * 8, FS_W / 8);
    }
#endif
}

/* ---------------------------------------------------------------- the menu test (MENUTEST) */

static int mt_hook(void *user, int phase, FsInput *in);
static const MapListEntry *mt_maps;
static int mt_nmaps;
static const SaveListEntry *mt_saves;
static int mt_nsaves;

/* ---------------------------------------------------------------- the loading screen */

static ULONG t_start;          /* the program's start (E-clock) */
static BOOL first_menu = TRUE;

static ULONG ms_since_start(void) { return us_since(t_start) / 1000; }

/* "Loading... please wait." in the game's message box over what the full screen shows (black
 * at the start, the menu before a game), shown at once; it stays up while the caller loads. */
static void loading_show(void)
{
    static DlgSpec s;
    ULONG t0 = now();
    if (!fs_is_open()) {
        if (!fs_open(data_dir, pal, FALSE))
            return;
        fs_mark_all(); /* the buffers are not cleared: all of the (black) composite goes out */
    }
    memset(&s, 0, sizeof s);
    s.body = "Loading... please wait.";
    s.buttons = DLG_NO_BUTTONS;
    fs_message(&s);
    Printf("loading screen: %ld ms to show\n", us_since(t0) / 1000);
}

/* ---- the startup's loading picture */

#define LAUNCH_PORT "HoMM2.loading" /* the launcher's (launch.c) */
static UBYTE *loading_pic;          /* loading.bin */
static ULONG loading_len, t_launch; /* t_launch: the launcher's start (E-clock), 0 if none */
static BOOL fonts_loaded;

/* The message box as dialog.c draws it over black, to data/loading.bin: "H2LD", u16 x, y,
 * w (a multiple of 8), h, then 8 planes of w / 8 x h bytes (RTG: "H2LC", then h rows of w bytes,
 * chunky). The launcher shows the same file
 * before this program is even loaded, and the startup shows it before anything else. Needs
 * load_install_early and text_load. */
static BOOL write_loading_pic(void)
{
    static Dialog d;
    static DlgSpec sp;
    char fn[256];
    UBYTE hdr[12];
    BPTR fh;
    BOOL ok;
    int p;
    memset(&sp, 0, sizeof sp);
    sp.body = "Loading... please wait.";
    sp.buttons = DLG_NO_BUTTONS;
    if (!dialog_layout(&d, &sp, FS_H))
        return FALSE;
    dialog_render(&d);
    gf_join(fn, sizeof fn, data_dir, "loading.bin");
#ifdef H2_RTG
    memcpy(hdr, "H2LC", 4); /* chunky: the launcher opens an RTG screen for it */
#else
    memcpy(hdr, "H2LD", 4);
#endif
    hdr[4] = (UBYTE)(d.x >> 8), hdr[5] = (UBYTE)d.x, hdr[6] = (UBYTE)(d.y >> 8), hdr[7] = (UBYTE)d.y;
    hdr[8] = (UBYTE)(d.cv.w >> 8), hdr[9] = (UBYTE)d.cv.w, hdr[10] = (UBYTE)(d.cv.h >> 8), hdr[11] = (UBYTE)d.cv.h;
    ok = (fh = Open(fn, MODE_NEWFILE)) != 0;
    if (ok) {
        ok = Write(fh, hdr, 12) == 12;
#ifdef H2_RTG /* chunky: w bytes per row */
        (void)p;
        ok = ok && Write(fh, d.cv.plane[0], (LONG)d.cv.bpr * d.cv.h) == (LONG)d.cv.bpr * d.cv.h;
#else
        for (p = 0; p < 8 && ok; p++)
            ok = Write(fh, d.cv.plane[p], (LONG)d.cv.bpr * d.cv.h) == (LONG)d.cv.bpr * d.cv.h;
#endif
        Close(fh);
    }
    dialog_free(&d);
    Printf("loading picture %s: %s\n", (ULONG)fn, (ULONG)(ok ? "written" : "cannot be written"));
    return ok;
}

/* The loading picture on the full screen, shown from the display's first frame on (call it
 * before display_open). */
static BOOL present_loading_pic(void)
{
    const UBYTE *f = loading_pic;
    UWORD x, y, w, h, row, bpr;
    FsSurf *c;
    int p;
#ifdef H2_RTG
    if (!f || loading_len < 12 || memcmp(f, "H2LC", 4))
        return FALSE;
#else
    if (!f || loading_len < 12 || memcmp(f, "H2LD", 4))
        return FALSE;
#endif
    x = (UWORD)(f[4] << 8 | f[5]), y = (UWORD)(f[6] << 8 | f[7]), w = (UWORD)(f[8] << 8 | f[9]), h = (UWORD)(f[10] << 8 | f[11]);
#ifdef H2_RTG /* chunky: w bytes per row */
    (void)p;
    bpr = w;
    if (loading_len < 12UL + (ULONG)bpr * h || !fs_open(data_dir, pal, FALSE))
        return FALSE;
    c = fs_comp();
    for (row = 0; row < h && y + row < FS_H; row++)
        CopyMem((APTR)(f + 12 + (ULONG)row * bpr), c->base + (ULONG)(y + row) * FS_LINE + x, x + bpr > FS_W ? FS_W - x : bpr);
#else
    bpr = (UWORD)(w / 8);
    if ((x & 7) || loading_len < 12 + 8UL * bpr * h || !fs_open(data_dir, pal, FALSE))
        return FALSE;
    c = fs_comp();
    for (row = 0; row < h && y + row < FS_H; row++)
        for (p = 0; p < 8; p++)
            CopyMem((APTR)(f + 12 + ((ULONG)p * h + row) * bpr), c->base + (ULONG)(y + row) * FS_LINE + p * FS_PROW + x / 8,
                    x / 8 + bpr > FS_W / 8 ? FS_W / 8 - x / 8 : bpr);
#endif
    fs_present_rows((WORD)y, (WORD)(y + h > FS_H ? FS_H - y : h));
    return TRUE;
}

/* The launcher can close its screen: this program's display shows the same picture now. Its
 * screen closing makes Intuition load its View again: once the port is gone, the View goes
 * away again. */
static void signal_launcher(void)
{
    struct MsgPort *mp;
    int t;
    Forbid();
    if ((mp = FindPort((STRPTR)LAUNCH_PORT)))
        Signal(mp->mp_SigTask, 1UL << mp->mp_SigBit);
    Permit();
    if (!mp)
        return;
    for (t = 0; t < 100; t++) { /* 2 s at most */
        display_wait_frame();
        Forbid();
        mp = FindPort((STRPTR)LAUNCH_PORT);
        Permit();
        if (!mp)
            break;
    }
    display_retake();
}

static void launch_times(const char *what)
{
    if (t_launch)
        Printf("startup: %s %ld ms after the start (%ld ms after the launcher started)\n", (ULONG)what, ms_since_start(),
               us_since(t_launch) / 1000);
    else
        Printf("startup: %s %ld ms after the start\n", (ULONG)what, ms_since_start());
}

static void loading_done(void)
{
    if (fs_is_open())
        fs_close(NULL, NULL);
}

/* STARTTEST: the main menu's picture, then Quit (Esc, Yes). */
static BOOL start_test;

static int start_hook(void *user, int phase, FsInput *in)
{
    static int n, step;
    WORD x, y;
    (void)user;
    if (++n < 25)
        return 0;
    n = 0;
    memset(in, 0, sizeof *in);
    if (phase == MS_PHASE_MAIN && step == 0) {
        shot("menu");
        step = 1;
        in->kind = FS_IN_KEY, in->code = FS_K_ESC;
        return 1;
    }
    if (phase == MS_PHASE_DIALOG && fs_dialog_button_pos(DLG_BUTTON_YES, &x, &y)) {
        static int k;
        in->x = x, in->y = y;
        in->kind = (UBYTE)(k == 0 ? FS_IN_DOWN : FS_IN_UP);
        k ^= 1;
        n = 24;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- campaigns */

enum { F_QUIT, F_START, F_LOAD }; /* the front end's results */

/* fheroes2's campaign flow (game_newgame.cpp NewSuccessionWarsCampaign /
 * NewPriceOfLoyaltyCampaign, game_campaign.cpp SelectCampaignScenario / CompleteCampaignScenario,
 * game_over.cpp's campaign victory, game_io.cpp's campaign saves): the rules and the state are
 * campaign.h's, the screens campaignscreen.h's. A campaign scenario is an ordinary game with
 * campaign.active set; its victory leads to the next scenario's screen (G_CAMPAIGN) instead of
 * the WIN video and the high scores, which come at the end of the campaign. */
static int play_video(const char *name, int flags, const VideoSub *sub); /* below */
static BOOL camp_restart;    /* the scenario restarted from the game (allowToRestart) */
static BOOL camp_start_now;  /* G_CAMPAIGN: start the current scenario without the screen */
static int camp_won;         /* the game that ended won a campaign scenario: 1, 2: and the campaign */
static CampId camp_last;     /* the scenario won */
static const UtStep *camp_steps; /* CAMPAIGNTEST: the script (ut_hook) */
static BOOL camp_test_final;     /* CAMPAIGNTEST with LABEL c-: the chosen campaign's last scenario */
static void ut_start(const UtStep *steps);
static BOOL (*ut_pos)(int what, WORD *x, WORD *y);

static int camp_map_exists(const char *file, void *user)
{
    char p[256];
    (void)user;
    gf_join(p, sizeof p, maps_dir, file);
    return gf_exists(p);
}

static void camp_video(const char *name, void *user)
{
    (void)user;
    play_video(name, VIDEO_PLAIN, NULL);
}

/* The current scenario's map file and setup (campaign_setup); FALSE (with fheroes2's message)
 * if the map cannot be read. */
static BOOL camp_prepare(WorldSetup *setup, char *path, ULONG size)
{
    const CampScenario *sc = campaign_scenario(campaign.current);
    ULONG len;
    UBYTE *hdr;
    MapInfo mi;
    if (!sc)
        return FALSE;
    gf_join(path, size, maps_dir, sc->file);
    if (!(hdr = gf_read(path, &len)) || mapinfo_read(hdr, len, &mi) != 0) {
        FreeVec(hdr);
        menu_message("Campaign Scenario loading failure", "Please make sure that campaign files are correct and present.", DLG_OK);
        return FALSE;
    }
    campaign_setup(&campaign, hdr, setup);
    FreeVec(hdr);
    campaign.active = 1; /* before the map loads: the Ultimate Artifact, the alliances */
    Printf("campaign: %s scenario %ld \"%s\" (%s), bonus %ld, difficulty %ld (campaign %ld)\n", (ULONG)campaign_name(campaign.current.campaign),
           (LONG)campaign.current.scenario + 1, (ULONG)sc->name, (ULONG)sc->file, (LONG)campaign.bonus + 1, (LONG)setup->difficulty,
           (LONG)campaign.difficulty);
    return TRUE;
}

/* The scenario screen (fs open) until a scenario is to start (path, setup) or Cancel. */
static BOOL camp_scenarios(WorldSetup *setup, char *path, ULONG size)
{
    for (;;) {
        int r = campaign_screen(&campaign, camp_restart, camp_video, NULL);
        if (r == CS_RESELECT)
            continue;
        if (r == CS_CANCEL)
            return FALSE;
        if (camp_prepare(setup, path, size))
            return TRUE;
    }
}

/* Game::NewSuccessionWarsCampaign (the intro, CHOOSE.SMK with its two lords) or
 * NewPriceOfLoyaltyCampaign (X_IVY), then the first scenario's screen. */
static BOOL camp_new(BOOL expansion, WorldSetup *setup, char *path, ULONG size)
{
    int c;
    campaign_reset(&campaign);
    camp_restart = FALSE;
    if (!expansion) {
        /* the lords' places on CHOOSE.SMK: Roland on the right, Archibald on the left (keys 1, 2) */
        static const WORD lords[8] = { 382, 58, 222, 298, 30, 59, 224, 297 };
        music_stop();
        play_video("INTRO", VIDEO_PLAIN, NULL);
        video_set_areas(lords, 2, have_pointer);
        if (play_video("CHOOSEW", VIDEO_LOOP, NULL) == VIDEO_MISSING) {
            video_set_areas(NULL, 0, FALSE);
            fs_mark_all();
            menu_message("Warning", "The required video files for the campaign selection window are missing. Please make sure that all "
                                    "necessary files are present in the system.",
                         DLG_OK);
            c = CAMP_ROLAND;
        } else
            c = video_area() == 1 ? CAMP_ARCHIBALD : CAMP_ROLAND;
        fs_mark_all();
    } else if ((c = campaign_choose_expansion()) < 0)
        return FALSE;
    Printf("campaign: %s chosen\n", (ULONG)campaign_name(c));
    campaign_set_current(&campaign, camp_id(c, 0), -1);
    if (camp_test_final) { /* the test: every scenario before the last one won, 10 days each */
        static World w0;
        w0.day = 10;
        while (!campaign_is_last(campaign.current) && campaign.nfinished < CAMP_MAX_FINISHED)
            campaign_complete(&campaign, &w0);
    }
    return camp_scenarios(setup, path, size);
}

/* G_CAMPAIGN: the screen of the current scenario (after a victory, or the scenario information
 * of a game: restart), its map loaded next. F_START, or F_QUIT for the main menu. */
static int camp_front(WorldSetup *setup, char *path, ULONG size)
{
    if (camp_start_now) { /* restarted from the game's screen */
        camp_start_now = FALSE;
        if (camp_prepare(setup, path, size)) {
            loading_show();
            return F_START;
        }
        camp_restart = FALSE;
        return F_QUIT;
    }
    if (!fs_open(data_dir, pal, have_pointer)) {
        PutStr("scroll: not enough memory for the campaign screen\n");
        return F_QUIT;
    }
    fs_set_pointer(have_pointer);
    if (ut_steps)
        fs_set_hook(ut_hook, NULL);
    memory_report("campaign screen");
    if (camp_scenarios(setup, path, size)) {
        loading_show();
        return F_START;
    }
    camp_restart = FALSE;
    campaign.active = 0;
    return F_QUIT; /* fheroes2: back to the main menu */
}

/* fheroes2 Game::SaveCompletedCampaignScenario: the won scenario's game with the state that
 * says so, <map name>_Complete in the saves drawer; loading it continues with the next screen. */
static void camp_save_complete(void)
{
    static char name[48], path[256];
    static MapInfo mi;
    ULONG mlen;
    UBYTE *mp2;
    SaveMapFile mf;
    int e = SAVE_ERR_MAP;
    if (mapinfo_read(world.map.info, sizeof world.map.info, &mi) != 0)
        strcpy(mi.name, "campaign");
    gf_default_save_name(name, 32, mi.name, 0); /* GetSaveFileBaseName + "_Complete" */
    if (strrchr(name, '_'))
        *strrchr(name, '_') = 0;
    strcat(name, "_Complete" GF_SAVE_EXT);
    gf_make_dir(saves_dir);
    gf_join(path, sizeof path, saves_dir, name);
    if ((mp2 = gf_read(map_path, &mlen))) {
        mf.name = FilePart(map_path);
        mf.mp2 = mp2;
        mf.len = mlen;
        mf.expansion = map_expansion;
        focus_save();
        e = gf_write_save(path, &world, fog.bits ? &fog : NULL, &mf);
        FreeVec(mp2);
    }
    Printf("campaign: %s saved: %ld\n", (ULONG)path, (LONG)e);
}

/* CompleteCampaignScenario's state part at the victory (the game still loaded). */
static void camp_victory(void)
{
    camp_last = campaign.current;
    campaign_mark_finished(&campaign, &world);
    if (!campaign_is_last(campaign.current))
        camp_save_complete();
    camp_won = campaign_complete_awards(&campaign, &world) ? 2 : 1;
    Printf("campaign: scenario %ld won on day %ld; %ld days in all, %ld awards%s\n", (LONG)camp_last.scenario + 1, (LONG)world.day,
           (LONG)campaign_days(&campaign), (LONG)campaign.nawards, (ULONG)(camp_won == 2 ? "; the campaign is won" : ""));
}

/* After the won scenario's game is closed: its end videos, then the next scenario's screen, or
 * at the end of the campaign WIN.SMK with the campaign's results and the campaigns' high scores.
 * (fheroes2 also shows its credits first: not in this version.) */
static int camp_after_victory(void)
{
    int won = camp_won;
    camp_won = 0;
    camp_restart = FALSE;
    campaign_play_end_videos(&campaign, camp_last, camp_video, NULL);
    if (won == 1)
        return G_CAMPAIGN;
    {
        static VideoSub sub;
        static char days[24], diff[32], score[24];
        static HiscoreGame e;
        unsigned sc = campaign_score(&campaign);
        int i;
        static const char *lines[10];
        snprintf(days, sizeof days, "Days: %u", campaign_days(&campaign));
        snprintf(diff, sizeof diff, "Difficulty: %s", campaign_difficulty_name(campaign.min_difficulty));
        snprintf(score, sizeof score, "Score: %u", sc);
        lines[0] = "Congratulations!", lines[1] = "", lines[2] = days, lines[3] = "", lines[4] = diff, lines[5] = "";
        lines[6] = score, lines[7] = "", lines[8] = "Rating:", lines[9] = campaign_day_monster_name(sc);
        memset(&sub, 0, sizeof sub);
        for (i = 0; i < 10; i++) {
            sub.text[i] = lines[i];
            sub.font[i] = UI_FONT_SMALL;
        }
        sub.lines = 10;
        sub.x = 475 / 2, sub.y = 110 / 2, sub.start_ms = 5000;
        Printf("campaign: %s won in %ld days, score %ld (%s)\n", (ULONG)campaign_name(campaign.current.campaign), (LONG)campaign_days(&campaign),
               (LONG)sc, (ULONG)lines[9]);
        play_video("WIN", VIDEO_WAIT, &sub);
        music_play(MUS_VICTORY);
        memset(&e, 0, sizeof e);
        strncpy(e.scenario, campaign_name(campaign.current.campaign), sizeof e.scenario - 1);
        e.days = campaign_days(&campaign);
        e.rating = sc;
        campaign.active = 0;
        if (fs_open(data_dir, pal, have_pointer)) {
            fs_set_pointer(have_pointer);
            if (ut_steps)
                fs_set_hook(ut_hook, NULL);
            hiscore_show_campaign(&e);
        }
    }
    return G_NEW_GAME;
}

/* The game's scenario information (Interface::AdventureMap::EventScenarioInformation): the
 * campaign screen with Restart. TRUE: restart (pending G_CAMPAIGN). */
static BOOL camp_info(void)
{
    BOOL stopped, restart;
    if (!hero_fs_open(&stopped))
        return FALSE;
    restart = campaign_screen(&campaign, TRUE, camp_video, NULL) == CS_START;
    if (restart) {
        camp_restart = camp_start_now = TRUE;
        pending = G_CAMPAIGN;
        return TRUE;
    }
    fs_back_to_map(TRUE);
    return FALSE;
}

/* ---------------------------------------------------------------- the front end */


/* Game::MainMenu and what follows it, up to a game to start (path, *setup) or load (path). */
static int front_end(WorldSetup *setup, char *path, ULONG size)
{
    static char last_map[32]; /* fheroes2 Settings::getCurrentMapInfo: the setup shows it again */
    static char name[40];
    MapListEntry *maps;
    SaveListEntry *saves;
    int result = -1, n, k;
    if (hs_test && !last_map[0])
        strcpy(last_map, "BROKENA.MP2"); /* HOTSEATTEST's map */
    if (!fs_open(data_dir, pal, have_pointer)) {
        PutStr("scroll: not enough memory for the menus\n");
        return F_QUIT;
    }
    fs_set_pointer(have_pointer); /* the loading screen before had none */
    if (menu_test)
        fs_set_hook(mt_hook, NULL);
    else if (start_test)
        fs_set_hook(start_hook, NULL);
    else if (cr_test)
        fs_set_hook(cr_hook, NULL);
    else if (ut_steps)
        fs_set_hook(ut_hook, NULL);
    campaign.active = 0; /* the main menu: no campaign scenario is being played */
    menu_set_campaigns(campaign_sw_present(camp_map_exists, NULL), have_pol && campaign_pol_present(camp_map_exists, NULL));
    if (game_result.won) { /* fheroes2 HIGHSCORES_STANDARD after a victory, to its music */
        music_play(MUS_VICTORY);
        hiscore_show(&game_result.entry);
        game_result.won = FALSE;
    }
    music_play(MUS_MAINMENU);
    menu_background_main();
    if (first_menu) {
        launch_times("main menu ready");
        Printf("input: %s\n", (ULONG)display_input_state());
        first_menu = FALSE;
    }
    memory_report("menu");
    if (front_msg) {
        fs_copy(fs_comp(), fs_back(), 0, 0, FS_W, FS_H);
        fs_mark_all();
        menu_message("Load Game", front_msg, DLG_OK);
        front_msg = NULL;
    }
    while (result < 0) {
        int r = menu_main(), players;
        if (r == MM_QUIT)
            result = F_QUIT;
        else if (r == MM_SETTINGS) { /* fheroes2::openGameSettings: the Amiga settings */
            if (options_amiga(apply_settings))
                Printf("settings written: %s\n", (ULONG)(settings_save() ? "ok" : "FAILED"));
        } else if (r == MM_CREDITS) { /* Game::ShowCredits( true ), then the main menu's music */
            credits_show(data_dir, maps_dir, have_pol);
            memory_report("credits");
            music_play(MUS_MAINMENU);
        } else if (r == MM_NEW_GAME) {
            if (!(players = menu_game_type(FALSE)))
                continue;
            if (players >= MENU_CAMPAIGN_ORIGINAL) { /* a campaign: its videos and screens */
                if (camp_new(players == MENU_CAMPAIGN_EXPANSION, setup, path, size))
                    result = F_START;
                else {
                    music_play(MUS_MAINMENU);
                    menu_background_main();
                }
                continue;
            }
            n = gf_scan_maps(maps_dir, have_pol, &maps);
            if (n && players >= 2) { /* Maps::getAllMapFileInfos(humanPlayerCount) */
                int m = 0;
                for (k = 0; k < n; k++)
                    if (mapinfo_hot_seat_ok(&maps[k].mi, players))
                        maps[m++] = maps[k];
                if (!(n = m))
                    gf_free(maps);
            }
            if (!n) {
                menu_message("Warning", "No maps available!", DLG_OK);
                continue;
            }
            for (k = 0; k < n && gf_stricmp(maps[k].file, last_map); k++)
                ;
            mt_maps = maps, mt_nmaps = n;
            if (menu_setup(maps, n, &k, players, setup)) {
                strcpy(last_map, maps[k].file);
                gf_join(path, size, maps_dir, maps[k].file);
                result = F_START;
            }
            mt_maps = NULL;
            gf_free(maps);
        } else {
            if (!(players = menu_game_type(TRUE)))
                continue;
            n = gf_scan_saves(saves_dir, maps_dir, &saves);
            if (n) { /* the standard, campaign or hot seat saves (fheroes2's extensions per game type) */
                int m = 0;
                for (k = 0; k < n; k++)
                    if (players >= MENU_CAMPAIGN_ORIGINAL ? saves[k].campaign
                                                          : !saves[k].campaign && saves[k].hot_seat == (players >= 2 && players < MENU_CAMPAIGN_ORIGINAL))
                        saves[m++] = saves[k];
                if (!(n = m))
                    gf_free(saves);
            }
            if (!n) {
                menu_message("Load Game", "No save files to load.", DLG_OK);
                continue;
            }
            mt_saves = saves, mt_nsaves = n;
            if (menu_select_file(saves, n, FALSE, name, sizeof name)) {
                const char *why;
                strcpy(name + strlen(name), GF_SAVE_EXT);
                gf_join(path, size, saves_dir, name);
                if ((why = check_save(path)))
                    menu_message("Load Game", why, DLG_OK);
                else
                    result = F_LOAD;
            }
            mt_saves = NULL;
            gf_free(saves);
        }
    }
    if (result == F_QUIT)
        fs_close(NULL, NULL);
    else
        loading_show(); /* up until the map is shown */
    return result;
}

/* ---------------------------------------------------------------- File Options in the game */

static char mt_saved_path[256]; /* the menu test: the last save written */

/* Interface::AdventureMap::EventSaveGame: the save list, then the save. TRUE: saved. */
static BOOL save_game(void)
{
    static SaveListEntry *saves;
    static char name[40], path[256];
    static MapInfo mi;
    int n;
    BOOL ok;
    if (mapinfo_read(world.map.info, sizeof world.map.info, &mi) != 0)
        strcpy(mi.name, "newgame");
    gf_default_save_name(name, 32, mi.name, world.day);
    n = gf_scan_saves(saves_dir, maps_dir, &saves);
    mt_saves = saves, mt_nsaves = n;
    ok = menu_select_file(saves, n, TRUE, name, sizeof name);
    mt_saves = NULL;
    gf_free(saves);
    if (ok) {
        ULONG mlen;
        UBYTE *mp2;
        SaveMapFile mf;
        int e = SAVE_ERR_MAP;
        strcat(name, GF_SAVE_EXT);
        gf_make_dir(saves_dir);
        gf_join(path, sizeof path, saves_dir, name);
        if ((mp2 = gf_read(map_path, &mlen))) {
            mf.name = FilePart(map_path);
            mf.mp2 = mp2;
            mf.len = mlen;
            mf.expansion = map_expansion;
            focus_save(); /* Player::Focus is saved */
            e = gf_write_save(path, &world, fog.bits ? &fog : NULL, &mf);
            FreeVec(mp2);
        }
        Printf("save %s: %ld\n", (ULONG)path, (LONG)e);
        strcpy(mt_saved_path, path);
        menu_message(NULL, e == SAVE_OK ? "Game saved successfully." : "There was an issue during saving.", DLG_OK);
        return e == SAVE_OK;
    }
    return FALSE;
}

/* Dialog::FileOptions over the adventure map; what it chose waits in pending. */
static void file_menu(void)
{
    static SaveListEntry *saves;
    static char name[40];
    BOOL stopped = FALSE;
    int n;
    if (!fs_chip_ok()) {
        music_stop(); /* its module may be what is in the way */
        stopped = TRUE;
    }
    if (!fs_open(data_dir, pal, have_pointer)) {
        if (stopped)
            focus_music();
        if (menu_test) { /* a script cannot get past this: end the test */
            Printf("menu test: FAILED: no memory for the file options (chip %ld KB free, largest %ld KB)\n", AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024);
            pending = G_QUIT;
            return;
        }
        message("File Options", "There is not enough memory for the file options.");
        return;
    }
    if (menu_test)
        fs_set_hook(mt_hook, NULL);
    map_snapshot();
    for (;;) {
        int r = menu_file_options();
        if (r == FO_CANCEL)
            break;
        if (r == FO_QUIT) { /* Game::processExitEvent */
            if (menu_message(NULL, "Are you sure you want to quit?", DLG_YES_NO) == DLG_BUTTON_YES) {
                pending = G_QUIT;
                break;
            }
        } else if (r == FO_NEW_GAME) { /* AdventureMap::EventNewGame */
            if (menu_message(NULL, "Are you sure you want to restart? (Your current game will be lost.)", DLG_YES_NO) ==
                DLG_BUTTON_YES) {
                pending = G_NEW_GAME;
                break;
            }
        } else if (r == FO_LOAD_GAME) { /* AdventureMap::EventLoadGame */
            if (!(n = gf_scan_saves(saves_dir, maps_dir, &saves))) {
                menu_message("Load Game", "No save files to load.", DLG_OK);
                continue;
            }
            mt_saves = saves, mt_nsaves = n;
            if (menu_message(NULL, "Are you sure you want to load a new game? (Your current game will be lost.)", DLG_YES_NO) ==
                    DLG_BUTTON_YES &&
                menu_select_file(saves, n, FALSE, name, sizeof name)) {
                const char *why;
                strcat(name, GF_SAVE_EXT);
                gf_join(pending_save, sizeof pending_save, saves_dir, name);
                if ((why = check_save(pending_save)))
                    menu_message("Load Game", why, DLG_OK);
                else
                    pending = G_LOAD;
            }
            mt_saves = NULL;
            gf_free(saves);
            if (pending == G_LOAD)
                break;
        } else if (r == FO_SAVE_GAME && save_game())
            break;
    }
    if (pending == G_NEW_GAME)
        return; /* the front end takes the screen over as it is */
    if (pending == G_LOAD) {
        loading_show(); /* up until the loaded map is shown */
        return;
    }
    fs_close(battle_restore, NULL);
    if (stopped)
        focus_music();
    panelinfo_invalidate();
    update_panel();
}

/* ---------------------------------------------------------------- the kingdom overview, System Options */

static int ut_castle_hook(void *u, int phase, CsInput *in);
static BOOL (*ut_pos)(int what, WORD *x, WORD *y);
static BOOL opt_any_pos(int what, WORD *x, WORD *y);

/* fs_open over the adventure map (as file_menu does it): the module that may block its chip
 * RAM is stopped first. FALSE (with a message) if the memory is not there. */
static BOOL fs_over_map(const char *what, BOOL *stopped)
{
    *stopped = FALSE;
    if (!fs_chip_ok()) {
        music_stop();
        *stopped = TRUE;
    }
    if (!fs_open(data_dir, pal, have_pointer)) {
        static char body[80];
        if (*stopped)
            focus_music();
        snprintf(body, sizeof body, "There is not enough memory for the %s.", what);
        message(NULL, body);
        return FALSE;
    }
    if (menu_test)
        fs_set_hook(mt_hook, NULL);
    else if (ut_steps)
        fs_set_hook(ut_hook, NULL);
    return TRUE;
}

static void fs_back_to_map(BOOL stopped)
{
    fs_close(battle_restore, NULL);
    fps_reset();
    if (stopped == TRUE)
        focus_music();
    panelinfo_invalidate();
    update_lists(TRUE);
    update_panel();
}

/* Kingdom::openOverviewDialog; a castle clicked in it opens, then the overview comes back
 * (fheroes2 Game::OpenCastleDialog from the list). */
static void kingdom_menu(void)
{
    for (;;) {
        BOOL stopped;
        KoResult r;
        if (!fs_over_map("kingdom overview", &stopped))
            return;
        ut_pos = kingdom_overview_pos;
        r = kingdom_overview(&world, world.human);
        /* a castle to open: its own music, no terrain module loaded in between (chip RAM) */
        fs_back_to_map(r.what == KO_OPEN_CASTLE ? 2 : stopped);
        if (r.what == KO_OPEN_CASTLE) {
            const Castle *c = &world.castles[r.arg];
            open_castle(r.arg, world.hero_at[world_index(&world, c->x, c->y)] - 1);
        } else if (r.what == KO_OPEN_HERO) /* Game::OpenHeroesDialog */
            open_hero_screen(r.arg);
        else
            break;
    }
}

/* The settings into the game (settings.h): the volumes, the speeds, the FPS counter. */
static void apply_settings(void)
{
    audio_set_music_source(settings_get(SET_MUSIC_SOURCE)); /* MUSIC_SRC_* are audio.h's MUSIC_FROM_* */
    music_volume(settings_get(SET_MUSIC) * 64 / 10);
    sfx_volume(settings_get(SET_EFFECTS) * 64 / 10);
    hero_speed = settings_get(SET_HERO_SPEED);
    ai_move_speed = settings_get(SET_ENEMY_SPEED);
    scroll_step = scroll_px[settings_get(SET_SCROLL_SPEED)];
    fps_enable(settings_get(SET_FPS));
    anim_frames = (UWORD)(settings_get(SET_ANIMATION) == ANIMD_LOW ? 0 : settings_get(SET_ANIMATION) == ANIMD_REDUCED ? 2 * ANIM_FRAMES : ANIM_FRAMES);
    if (!anim_frames)
        anim_pending = FALSE;
}

/* The battle options (battlescreen.h) of the settings, for a battle; after it, the changes the
 * options dialog made go back and into the file. */
static BattleOpts battle_opts;

static BattleOpts *battle_opts_get(void)
{
    battle_opts.speed = (UBYTE)settings_get(SET_BATTLE_SPEED);
    battle_opts.auto_spells = (UBYTE)settings_get(SET_BATTLE_AUTO_SPELLS);
    battle_opts.grid = (UBYTE)settings_get(SET_BATTLE_GRID);
    battle_opts.shadow_move = (UBYTE)settings_get(SET_BATTLE_SHADOW_MOVE);
    battle_opts.shadow_cursor = (UBYTE)settings_get(SET_BATTLE_SHADOW_CURSOR);
    battle_opts.detail = (UBYTE)settings_get(SET_ANIMATION); /* ANIMD_* are battlegfx.h's BGFX_DETAIL_* */
    return &battle_opts;
}

static void battle_opts_put(const BattleScreenCtx *c)
{
    if (!c->opts_changed)
        return;
    settings_set(SET_BATTLE_SPEED, battle_opts.speed);
    settings_set(SET_BATTLE_AUTO_SPELLS, battle_opts.auto_spells);
    settings_set(SET_BATTLE_GRID, battle_opts.grid);
    settings_set(SET_BATTLE_SHADOW_MOVE, battle_opts.shadow_move);
    settings_set(SET_BATTLE_SHADOW_CURSOR, battle_opts.shadow_cursor);
    Printf("battle options written: %s\n", (ULONG)(settings_save() ? "ok" : "FAILED"));
}

/* fheroes2::showSystemOptionsDialog over the adventure map; written when changed. */
static void system_menu(void)
{
    BOOL stopped;
    if (!fs_over_map("system options", &stopped))
        return;
    map_snapshot();
    if (ut_pos != opt_any_pos)
        ut_pos = options_pos;
    if (options_system(apply_settings)) {
        BOOL ok = settings_save();
        Printf("settings written: %s\n", (ULONG)(ok ? "ok" : "FAILED"));
    }
    fs_back_to_map(stopped);
}

/* ---------------------------------------------------------------- videos */

static int end_video; /* the video after the game: 1 WIN.SMK, 2 LOSE.SMK (play_end_video) */
static char end_sub[4][40];
static BOOL video_limited; /* GAMEOVERTEST: the videos end by themselves */

/* HOMM2VIDEOTEST=<ms> (a shell variable, tests): every video ends after ms, with screenshots;
 * the intro also plays with the test switches. */
static ULONG video_test_ms(void)
{
    char v[16];
    LONG n = 0;
    if (GetVar((STRPTR)"HOMM2VIDEOTEST", (STRPTR)v, sizeof v, 0) > 0)
        StrToLong((STRPTR)v, &n);
    return n > 0 ? (ULONG)n : 0;
}

/* Video::ShowVideo (video.h): the music stops (AudioManager::ResetAudio), the palette is the
 * game's again afterwards. Tests (HOMM2VIDEOTEST, GAMEOVERTEST): time-limited, screenshots. */
static int play_video(const char *name, int flags, const VideoSub *sub)
{
    static const UWORD shot_frames[] = { 2, 45, 70 };
    static char prefix[32];
    const VideoStats *v;
    ULONG tm = video_test_ms();
    int r;
    static char vdir[128];
    if (GetVar((STRPTR)"HOMM2VIDEODIR", (STRPTR)vdir, sizeof vdir, 0) <= 0) /* tests: the videos from another disk */
        strcpy(vdir, data_dir);
    if (!video_available(vdir, name))
        return VIDEO_MISSING;
    music_stop();
    if (tm && sub && tm < sub->start_ms + 3000)
        tm = sub->start_ms + 3000; /* tests: long enough for the results to be seen */
    if (tm || video_limited) {
        snprintf(prefix, sizeof prefix, "%svid-%s-", ut_prefix ? ut_prefix : "", name);
        video_test(tm ? tm : (flags & VIDEO_LOOP) ? 3000 : 12000, prefix, shot_frames, 3);
    } else
        video_test(0, NULL, NULL, 0);
    r = video_play(vdir, name, flags, sub);
    v = video_stats();
    Printf("video %s: %s; %ld of %ld frames shown, %ld late, %ld dropped, %ld loops, %ld.%ld fps in %ld ms\n", (ULONG)name,
           (ULONG)(r == VIDEO_DONE ? "played" : r == VIDEO_SKIPPED ? "skipped" : r == VIDEO_NOMEM ? "no memory" : "bad file"),
           v->shown, v->shown + v->dropped, v->late, v->dropped, v->loops, v->fps10 / 10, v->fps10 % 10, v->ms);
    Printf("  read %ld KB in %ld ms (%ld KB/s), worst frame %ld ms; chip %ld KB, %ld buffers, sound %s\n", v->read_bytes / 1024,
           v->read_us / 1000, v->read_us ? (ULONG)((unsigned long long)v->read_bytes * 1000000ULL / v->read_us / 1024) : 0,
           v->read_worst_us / 1000, v->chip / 1024, (LONG)v->buffers, (ULONG)(v->sound ? "on" : "off"));
    display_palette(pal);
    return r;
}

/* fheroes2 Game::runMainGameLoop: the logos and the intro (each skipped by a click). */
static void play_intro(void)
{
    static const char *const names[] = { "NWCLOGO", "CYLOGO", "H2XINTRO" };
    int i;
    for (i = 0; i < 3; i++)
        play_video(names[i], VIDEO_PLAIN, NULL);
    memory_report("intro");
}

/* GameOver::Result::checkGameOver's videos: LOSE.SMK looped until a click, WIN.SMK with the
 * results over its burnt picture from the fifth second (standardGameResults: at 475, 110 of
 * the 640 x 480 video, here halved; all lines in the small font). */
static void play_end_video(void)
{
    static VideoSub s;
    static const char *const lines[] = { "Congratulations!", "", NULL, "", NULL, NULL, "", NULL, "", "Rating:", NULL };
    int i, k = 0;
    if (end_video == 2)
        play_video("LOSE", VIDEO_LOOP, NULL);
    else if (end_video == 1) {
        memset(&s, 0, sizeof s);
        for (i = 0; i < (int)(sizeof lines / sizeof *lines); i++) {
            s.text[i] = lines[i] ? lines[i] : i == 10 ? gameover_score_monster_name(game_result.entry.rating) : end_sub[k++];
            s.font[i] = UI_FONT_SMALL;
        }
        s.lines = i;
        s.x = 475 / 2, s.y = 110 / 2, s.start_ms = 5000;
        play_video("WIN", VIDEO_WAIT, &s);
    }
    end_video = 0;
}

/* ---------------------------------------------------------------- the end of the game */

/* GameOver::Result::checkGameOver: DialogLoss / DialogWins with their music, the WIN.SMK
 * results (as a message: no videos here), then the game ends. loss_dialog: show DialogLoss. */

static void game_end(uint32_t res, BOOL loss_dialog)
{
    static char body[300];
    MapInfo mi;
    end_video = 0;
    Printf("game over: day %ld, condition %lx, score %ld\n", (LONG)world.day, (ULONG)res, (LONG)gameover_score(&world));
    game_over_done = TRUE;
    pending = G_GAME_OVER;
    memset(&game_result, 0, sizeof game_result);
    if (res & GO_LOSS) {
        if (loss_dialog) {
            gameover_loss_message(&world, res, body, sizeof body);
            music_play_once(MUS_LOSTGAME);
            frame(view_x, view_y, view_mode);
            message("Defeat!", body);
        }
        if (video_available(data_dir, "LOSE"))
            end_video = 2;
        return; /* fheroes2: LOSE.SMK, then the main menu */
    }
    gameover_win_message(&world, res, body, sizeof body);
    music_play_once(MUS_VICTORY);
    if (body[0]) {
        frame(view_x, view_y, view_mode);
        message("Victory!", body);
    }
    if (campaign.active) { /* checkGameOver: COMPLETE_CAMPAIGN_SCENARIO, no WIN.SMK here */
        camp_victory();
        return;
    }
    /* standardGameResults: WIN.SMK's subtitles */
    {
        unsigned score = gameover_score(&world);
        snprintf(body, sizeof body, "Days: %u\nBase score: %u\nDifficulty: %u\n\nScore: %u\n\nRating:\n%s", world.day,
                 gameover_score_factor(&world), gameover_rating(&world), score, gameover_score_monster_name(score));
        if (video_available(data_dir, "WIN")) { /* the results in the video */
            end_video = 1;
            snprintf(end_sub[0], sizeof end_sub[0], "Days: %u", world.day);
            snprintf(end_sub[1], sizeof end_sub[1], "Base score: %u", gameover_score_factor(&world));
            snprintf(end_sub[2], sizeof end_sub[2], "Difficulty: %u", gameover_rating(&world));
            snprintf(end_sub[3], sizeof end_sub[3], "Score: %u", score);
        } else
            message("Congratulations!", body);
        game_result.won = TRUE;
        game_result.entry.days = world.day;
        game_result.entry.rating = score;
        if (mapinfo_read(world.map.info, sizeof world.map.info, &mi) == 0)
            strcpy(game_result.entry.scenario, mi.name);
    }
}

static BOOL game_over_check(void)
{
    uint8_t van = 0;
    uint32_t res;
    int c;
    if (game_over_done)
        return TRUE;
    if (!game_is_open || world.human >= 6)
        return FALSE;
    if (world_hot_seat(&world)) {
        /* the multiplayer half of checkGameOver: who loses is out, the others play on */
        GoCheck g;
        int cur = in_ai_turn ? ai_colour : go_current >= 0 ? go_current : world.human;
        gameover_check_hot_seat(&world, cur, &g, &go_hooks);
        for (c = 0; c < 6; c++)
            if (g.vanquished & (1u << c)) {
                Printf("game over check: colour %ld vanquished on day %ld\n", (LONG)c, (LONG)world.day);
                player_message(c, "Major Event!", "%s player has been vanquished!");
            }
        if (g.vanquished || g.cond != GO_NONE) {
            update_lists(TRUE);
            update_panel();
        }
        if (g.cond == GO_NONE)
            return FALSE;
        Printf("game over check (hot seat): colour %ld, condition %lx, %s\n", (LONG)cur, (ULONG)g.cond,
               (ULONG)(g.end ? "the game is over" : "the others play on"));
        if ((g.cond & GO_LOSS) && !g.end) {
            if (g.dialog) { /* DialogLoss for that player alone */
                static char body[300];
                gameover_loss_message(&world, g.cond, body, sizeof body);
                music_play_once(MUS_LOSTGAME);
                frame(view_x, view_y, view_mode);
                message("Defeat!", body);
                focus_music();
            }
            return FALSE; /* its turn ends (the adventure loop) */
        }
        game_end(g.cond, g.dialog);
        return TRUE;
    }
    res = gameover_check(&world, &van, &go_hooks);
    for (c = 0; c < 6; c++)
        if (van & (1u << c)) {
            Printf("game over check: colour %ld vanquished on day %ld\n", (LONG)c, (LONG)world.day);
            player_message(c, "Major Event!", "%s player has been vanquished!");
        }
    if (van) {
        update_lists(TRUE);
        update_panel();
    }
    if (res == GO_NONE)
        return FALSE;
    game_end(res, gameover_show_loss_dialog(&world, res));
    return TRUE;
}

/* ---------------------------------------------------------------- the adventure screen */

static void mt_adventure(LONG *vx, LONG *vy, int mode);
static void hs_adventure(LONG *vx, LONG *vy, int mode);
static void ut_shot(const char *label);

/* The adventure map, played until File Options (or Esc) ends it: G_QUIT, G_NEW_GAME, G_LOAD. */
static int adventure(LONG *pvx, LONG *pvy, int *pmode)
{
    struct Window *w = display_window();
    LONG vx = *pvx, vy = *pvy;
    int mode = *pmode;
    BYTE kx = 0, ky = 0, mx = 0, my = 0;
    pending = game_over_done ? G_GAME_OVER : G_PLAY;
    game_over_check(); /* the beginning of the human player's turn */
    while (pending == G_PLAY) {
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
                } else if (cls == IDCMP_MOUSEBUTTONS && code == MENUDOWN) {
                    view_x = vx, view_y = vy, view_mode = mode;
                    right_click(mode, px, py); /* the right-click information */
                }
            } else if (cls == IDCMP_RAWKEY) {
                BOOL up = (code & IECODE_UP_PREFIX) != 0;
                switch (code & 0x7F) {
                case 0x45: /* Esc: Game::processExitEvent */
                    if (!up) {
                        static DlgSpec q;
                        memset(&q, 0, sizeof q);
                        q.body = "Are you sure you want to quit?";
                        q.buttons = DLG_YES_NO;
                        if (run_dialog(&q) == DLG_BUTTON_YES)
                            pending = G_QUIT;
                    }
                    break;
                case 0x12: /* E: end the turn */
                    if (!up)
                        end_turn();
                    break;
                case 0x33: /* C, A, P, D, V: fheroes2's hotkeys for the spell book, the adventure
                            * options, the puzzle, digging and the view world */
                case 0x20:
                case 0x19:
                case 0x22:
                case 0x34:
                    if (!up)
                        adv_hotkey(code & 0x7F);
                    break;
                case 0x4C: ky = up ? 0 : -1; break;
                case 0x4D: ky = up ? 0 : 1; break;
                case 0x4F: kx = up ? 0 : -1; break;
                case 0x4E: kx = up ? 0 : 1; break;
                case 0x40:
                    if (!up)
                        mode = sprite_layout ? (mode == M_SPRITE ? M_FULL : M_SPRITE) : (mode == M_PANEL ? M_MINI : M_PANEL);
                    break;
                case 0x23:
                    if (!up)
                        mode = mode == M_FULL ? state_mode(S_ON) : M_FULL;
                    break;
                }
            }
        }
        if (pending != G_PLAY)
            break; /* the file menu's screen stays: no map frame in between */
        vx += (kx ? kx : mx) * scroll_step;
        vy += (ky ? ky : my) * scroll_step;
        follow_hero(&vx, &vy, mode);
        if (want_vx >= 0) {
            vx = want_vx, vy = want_vy;
            want_vx = -1;
        }
        clamp(&vx, &vy, mode);
        frame(vx, vy, mode);
        if (pending == G_PLAY && !game_over_done && world_hot_seat(&world) && !gameover_in_game(&world, world.human))
            end_turn(); /* HumanTurn: the kingdom is vanquished, the turn is over */
        if (menu_test && pending == G_PLAY)
            mt_adventure(&vx, &vy, mode);
        if (hs_test && pending == G_PLAY)
            hs_adventure(&vx, &vy, mode);
    }
    *pvx = vx, *pvy = vy, *pmode = mode;
    return pending;
}

/* ---------------------------------------------------------------- HOTSEATTEST */

/* The front end's steps: New Game, Multi-Player, Hot Seat, 2 Players, the setup on BROKENA
 * (Green clicked, then Orange: swapped, Blue and Orange play), Okay. Arguments of 'C': what *
 * 8 + arg of menu_pos. */
#define HS_POS(what, arg) ((BYTE)((what) * 8 + (arg)))
static const UtStep hs_steps[] = {
    { 'S', 0, "menu" }, { 'C', HS_POS(MP_MAIN_BUTTON, MM_NEW_GAME), NULL }, { 'S', 0, "type" },
    { 'C', HS_POS(MP_TYPE_BUTTON, 2), NULL }, { 'S', 0, "multi" }, { 'C', HS_POS(MP_TYPE_BUTTON, 0), NULL },
    { 'S', 0, "players" }, { 'C', HS_POS(MP_TYPE_BUTTON, 0), NULL }, { 'S', 0, "setup" },
    { 'C', HS_POS(MP_SETUP_OPPONENT, C_GREEN), NULL }, { 'S', 0, "setup-selected" },
    { 'C', HS_POS(MP_SETUP_OPPONENT, C_ORANGE), NULL }, { 'S', 0, "setup-swapped" },
    { 'C', HS_POS(MP_SETUP_OK, 0), NULL }, { 0, 0, NULL }
};

static BOOL hs_pos(int a, WORD *x, WORD *y)
{
    return menu_pos(a >> 3, a & 7, x, y);
}

static struct {
    int step, frames;
    char save[64];
} hs;

/* The state a check needs: who plays, the humans, the day. */
static void hs_report(const char *what)
{
    int c;
    Printf("hot seat test %s: day %ld, World.human %ld, humans %lx, hot seat %ld, sel %ld, castle %ld; focus", (ULONG)what,
           (LONG)world.day, (LONG)world.human, (ULONG)world_human_colors(&world), (LONG)world_hot_seat(&world), (LONG)sel,
           (LONG)sel_castle);
    for (c = 0; c < 6; c++)
        Printf(" %ld", (LONG)world.kingdoms[c].focus);
    Printf("; gold %ld; chip %ld KB fast %ld KB free\n", world.human < 6 ? world.kingdoms[world.human].res[RS_GOLD] : 0L,
           AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_FAST) / 1024);
}

/* A save of the game as it is, without the file dialogs. */
static BOOL hs_save(void)
{
    ULONG mlen;
    UBYTE *mp2 = gf_read(map_path, &mlen);
    SaveMapFile mf;
    int e = SAVE_ERR_MAP;
    gf_make_dir(saves_dir);
    gf_join(hs.save, sizeof hs.save, saves_dir, "HotSeat_Test.sav");
    if (mp2) {
        mf.name = FilePart(map_path), mf.mp2 = mp2, mf.len = mlen, mf.expansion = map_expansion;
        focus_save();
        e = gf_write_save(hs.save, &world, fog.bits ? &fog : NULL, &mf);
        FreeVec(mp2);
    }
    Printf("hot seat test: save %s: %ld\n", (ULONG)hs.save, (LONG)e);
    return e == SAVE_OK;
}

/* The adventure part, once per frame: the first player's map, its turn ended (the hidden map
 * and the next player's dialog are screenshots of run_dialog), the second player's map, a
 * save, the second turn ended (the computer players, the next day: the first player again),
 * the save loaded (that player's dialog again), quit. */
static void hs_adventure(LONG *vx, LONG *vy, int mode)
{
    (void)vx, (void)vy, (void)mode;
    if (++hs.frames < 40)
        return;
    hs.frames = 0;
    switch (hs.step++) {
    case 0:
        hs_report("first player");
        ut_shot("first");
        end_turn();
        break;
    case 1:
        hs_report("second player");
        ut_shot("second");
        hs_save();
        end_turn(); /* the computer players, the next day, the first player */
        break;
    case 2:
        hs_report("next day");
        ut_shot("nextday");
        strcpy(pending_save, hs.save);
        pending = G_LOAD; /* the second player's turn of day 1 again */
        break;
    case 3:
        hs_report("loaded");
        ut_shot("loaded");
        pending = G_QUIT;
        break;
    }
}

/* ---------------------------------------------------------------- CREDITSTEST */

/* The main menu (a screenshot, Credits clicked); the first page halfway faded in and each page
 * held (screenshots); with ALL after the last page a key, with CLICK after the first a click;
 * the main menu again (a screenshot), Esc, Yes. */
static struct {
    int step, frames, shot_page;
} cr = { 0, 0, -1 };

static int cr_hook(void *user, int phase, FsInput *in)
{
    enum { CR_MENU, CR_CLICKED, CR_CREDITS, CR_RELEASE, CR_MENU_AFTER, CR_QUIT };
    char l[16];
    BOOL all = !gf_stricmp(cr_test, "ALL");
    (void)user;
    memset(in, 0, sizeof *in);
    if (++cr.frames > 30000) { /* stuck: leave */
        in->kind = FS_IN_KEY, in->code = FS_K_ESC;
        return 1;
    }
    switch (cr.step) {
    case CR_MENU:
    case CR_MENU_AFTER:
        if (phase != MS_PHASE_MAIN || cr.frames < 50) /* after the fade in */
            return 0;
        ut_shot(cr.step == CR_MENU ? "menu" : "menu-after");
        if (cr.step == CR_MENU_AFTER) {
            cr.step = CR_QUIT;
            in->kind = FS_IN_KEY, in->code = FS_K_ESC;
            return 1;
        }
        if (!menu_pos(MP_MAIN_BUTTON, 3, &in->x, &in->y))
            return 0;
        cr.step = CR_CLICKED;
        in->kind = FS_IN_DOWN; /* one input a frame: the release follows */
        return 1;
    case CR_CLICKED:
        if (phase == MS_PHASE_MAIN) {
            in->kind = FS_IN_UP, in->x = fs_mouse_x(), in->y = fs_mouse_y();
            return 1;
        }
        cr.frames = 0;
        cr.step = CR_CREDITS;
        return 0;
    case CR_CREDITS:
        if (phase == CR_PHASE_FADE && credits_page() == 0 && cr.shot_page < 0 && cr.frames == 60) {
            ut_shot("fade"); /* the first page at about a third of its brightness */
            return 0;
        }
        if (phase != CR_PHASE_PAGE)
            return 0;
        if (credits_page() != cr.shot_page) {
            snprintf(l, sizeof l, "page-%02d", credits_page() + 1);
            ut_shot(l);
            cr.shot_page = credits_page();
            Printf("credits test: page %ld of %ld\n", (LONG)cr.shot_page + 1, (LONG)credits_pages());
            return 0;
        }
        if (all && cr.shot_page < credits_pages() - 1)
            return 0;
        cr.frames = 0;
        if (all) {
            cr.step = CR_MENU_AFTER;
            in->kind = FS_IN_KEY, in->code = 0x40; /* Space */
            return 1;
        }
        cr.step = CR_RELEASE;
        in->kind = FS_IN_DOWN, in->x = 320, in->y = 240;
        return 1;
    case CR_RELEASE:
        cr.step = CR_MENU_AFTER;
        cr.frames = 0;
        in->kind = FS_IN_UP, in->x = 320, in->y = 240;
        return 1;
    case CR_QUIT:
        if (phase != MS_PHASE_DIALOG || !fs_dialog_button_pos(DLG_BUTTON_YES, &in->x, &in->y))
            return 0;
        in->kind = cr.frames & 1 ? FS_IN_UP : FS_IN_DOWN;
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------- the menu test's script */

/* The steps: the front end to a game on BROKENA (difficulty Hard, the last human colour, its
 * class Knight where it is random), a turn, a save; New Game from File Options to another map; Load of the save, checked against
 * the bytes saved, three times over (memory before and after each); Quit. */
enum {
    MT_MAIN, MT_TYPE, MT_SETUP_SELECT, MT_LIST, MT_SETUP, MT_GAME1, MT_WALKING, MT_TURN, MT_FO_SAVE, MT_SAVE, MT_SAVED,
    MT_FO_NEW, MT_MAIN2, MT_TYPE2, MT_SETUP2_SELECT, MT_LIST2, MT_SETUP2, MT_GAME2, MT_FO_LOAD, MT_LOAD, MT_LOADED,
    MT_FO_QUIT, MT_DONE
};

#define MT_LOADS 3

static struct {
    int step, wait, frames;
    FsInput ev[4];
    int nev, iev;
    int loads, list_moves, human;
    BOOL shot_taken;
    UBYTE *saved;
    ULONG saved_len;
    char save_stem[40];
    ULONG chip[MT_LOADS + 1], fast[MT_LOADS + 1];
} mt;

static void mt_click(WORD x, WORD y)
{
    mt.ev[0].kind = FS_IN_MOVE, mt.ev[0].x = x, mt.ev[0].y = y;
    mt.ev[1].kind = FS_IN_DOWN, mt.ev[1].x = x, mt.ev[1].y = y;
    mt.ev[2].kind = FS_IN_UP, mt.ev[2].x = x, mt.ev[2].y = y;
    mt.nev = 3;
    mt.iev = 0;
}

static void mt_click_at(int what, int arg)
{
    WORD x, y;
    if (menu_pos(what, arg, &x, &y))
        mt_click(x, y);
    else
        Printf("menu test: no position for %ld/%ld\n", (LONG)what, (LONG)arg);
}

static void mt_key(UWORD code)
{
    memset(&mt.ev[0], 0, sizeof mt.ev[0]);
    mt.ev[0].kind = FS_IN_KEY, mt.ev[0].code = code;
    mt.nev = 1;
    mt.iev = 0;
}

static void mt_shot(const char *label)
{
    display_wait_frame();
    shot(label);
}

static void mt_next(int step, int wait)
{
    Printf("menu test: step %ld at %ld ms\n", (LONG)step, (LONG)(us_since(t_start) / 1000));
    mt.step = step;
    mt.wait = wait;
    mt.shot_taken = FALSE;
}

/* The list's current entry is the map file wanted: else a key towards it. */
static BOOL mt_list_to(const char *file)
{
    int k, cur = menu_current();
    for (k = 0; k < mt_nmaps && gf_stricmp(mt_maps[k].file, file); k++)
        ;
    if (k >= mt_nmaps || cur == k)
        return TRUE;
    mt_key(cur < k ? FS_K_DOWN : FS_K_UP);
    return FALSE;
}

static int mt_hook(void *user, int phase, FsInput *in)
{
    (void)user;
    if (mt.iev < mt.nev) {
        *in = mt.ev[mt.iev++];
        return 1;
    }
    if (++mt.frames > 20000) { /* stuck: leave */
        memset(in, 0, sizeof *in);
        in->kind = FS_IN_KEY, in->code = FS_K_ESC;
        return 1;
    }
    if (mt.wait > 0) {
        mt.wait--;
        return 0;
    }
    if (phase == MS_PHASE_DIALOG) { /* every question: Yes / OK */
        if (!mt.shot_taken && mt.step == MT_SAVED)
            mt_shot("saved");
        mt.shot_taken = TRUE;
        if (fs_dialog_button_pos(DLG_BUTTON_YES, &in->x, &in->y))
            mt_click(in->x, in->y);
        mt.wait = 10;
        return 0;
    }
    switch (mt.step) {
    case MT_MAIN:
    case MT_MAIN2:
        if (phase != MS_PHASE_MAIN)
            break;
        if (mt.step == MT_MAIN)
            mt_shot("main");
        mt_click_at(MP_MAIN_BUTTON, MM_NEW_GAME);
        mt_next(mt.step == MT_MAIN ? MT_TYPE : MT_TYPE2, 10);
        break;
    case MT_TYPE:
    case MT_TYPE2:
        if (phase != MS_PHASE_GAME_TYPE)
            break;
        if (mt.step == MT_TYPE)
            mt_shot("newgame");
        mt_click_at(MP_TYPE_BUTTON, 0);
        mt_next(mt.step == MT_TYPE ? MT_SETUP_SELECT : MT_SETUP2_SELECT, 10);
        break;
    case MT_SETUP_SELECT:
    case MT_SETUP2_SELECT:
        if (phase != MS_PHASE_SETUP)
            break;
        mt_click_at(MP_SETUP_SELECT, 0);
        mt_next(mt.step == MT_SETUP_SELECT ? MT_LIST : MT_LIST2, 10);
        mt.list_moves = 0;
        break;
    case MT_LIST:
        if (phase != MS_PHASE_SCENARIOS)
            break;
        if (!mt.shot_taken)
            mt_shot("scenarios"), mt.shot_taken = TRUE;
        if (mt_list_to("BROKENA.MP2")) {
            mt_shot("scenario");
            mt_click_at(MP_LIST_OK, 0);
            mt_next(MT_SETUP, 10);
        } else
            mt.wait = 2;
        break;
    case MT_LIST2: /* another map: a few rows further down */
        if (phase != MS_PHASE_SCENARIOS)
            break;
        if (mt.list_moves < 5) {
            mt_key(FS_K_DOWN);
            mt.list_moves++;
            mt.wait = 2;
        } else {
            mt_click_at(MP_LIST_OK, 0);
            mt_next(MT_SETUP2, 10);
        }
        break;
    case MT_SETUP:
    case MT_SETUP2:
        if (phase != MS_PHASE_SETUP)
            break;
        if (mt.step == MT_SETUP && mt.list_moves == 0) {
            mt_click_at(MP_SETUP_DIFFICULTY, DIFF_HARD);
            mt.list_moves = 1;
            mt.wait = 8;
            break;
        }
        if (mt.step == MT_SETUP && mt.list_moves == 1 && mt_maps) {
            /* the last colour a human may play */
            const MapInfo *mi = &mt_maps[menu_current()].mi;
            int c, last = -1;
            for (c = 0; c < 6; c++)
                if (mi->humans & (1u << c))
                    last = c;
            Printf("menu test: map %s, human colour %ld\n", (ULONG)mi->name, (LONG)last);
            if (last >= 0)
                mt_click_at(MP_SETUP_OPPONENT, last);
            mt.human = last;
            mt.list_moves = 2;
            mt.wait = 8;
            break;
        }
        if (mt.step == MT_SETUP && mt.list_moves == 2 && mt_maps) {
            /* its class, where the map leaves it random: one click, Random -> Knight */
            if (mt.human >= 0 && mapinfo_race_choosable(&mt_maps[menu_current()].mi, (unsigned)mt.human))
                mt_click_at(MP_SETUP_CLASS, mt.human);
            mt.list_moves = 3;
            mt.wait = 8;
            break;
        }
        mt_shot(mt.step == MT_SETUP ? "setup" : "setup2");
        mt_click_at(MP_SETUP_OK, 0);
        mt_next(mt.step == MT_SETUP ? MT_GAME1 : MT_GAME2, 10);
        break;
    case MT_FO_SAVE:
        if (phase != MS_PHASE_FILE_OPTIONS)
            break;
        mt_shot("fileopt");
        mt_click_at(MP_FO_BUTTON, FO_SAVE_GAME);
        mt_next(MT_SAVE, 10);
        break;
    case MT_SAVE:
        if (phase != MS_PHASE_FILES)
            break;
        if (!mt.shot_taken) {
            /* the default name stays: one character off and typed again */
            const char *nm = menu_file_name();
            char last = nm[0] ? nm[strlen(nm) - 1] : '0';
            mt_shot("save");
            mt.ev[0].kind = FS_IN_KEY, mt.ev[0].code = FS_K_BACKSPACE, mt.ev[0].qual = 0;
            mt.ev[1].kind = FS_IN_KEY, mt.ev[1].code = (UWORD)(last == '0' ? 0x0A : last - '0'), mt.ev[1].qual = 0;
            mt.nev = 2, mt.iev = 0;
            mt.shot_taken = TRUE;
            mt.wait = 6;
            break;
        }
        strcpy(mt.save_stem, menu_file_name());
        Printf("menu test: saving as \"%s\"\n", (ULONG)mt.save_stem);
        mt_click_at(MP_FILE_OK, 0);
        mt_next(MT_SAVED, 10);
        break;
    case MT_FO_NEW:
        if (phase != MS_PHASE_FILE_OPTIONS)
            break;
        mt_click_at(MP_FO_BUTTON, FO_NEW_GAME);
        mt_next(MT_MAIN2, 10);
        break;
    case MT_FO_LOAD:
        if (phase != MS_PHASE_FILE_OPTIONS)
            break;
        mt_click_at(MP_FO_BUTTON, FO_LOAD_GAME);
        mt_next(MT_LOAD, 10);
        break;
    case MT_LOAD:
        if (phase != MS_PHASE_FILES)
            break;
        if (!mt.shot_taken && mt.loads == 0)
            mt_shot("load");
        mt.shot_taken = TRUE;
        {
            int k, cur = menu_current();
            for (k = 0; k < mt_nsaves && gf_stricmp(mt_saves[k].stem, mt.save_stem); k++)
                ;
            if (k < mt_nsaves && cur != k) {
                mt_key(cur < k ? FS_K_DOWN : FS_K_UP);
                mt.wait = 2;
                break;
            }
        }
        mt_click_at(MP_FILE_OK, 0);
        mt_next(MT_LOADED, 10);
        break;
    case MT_FO_QUIT:
        if (phase != MS_PHASE_FILE_OPTIONS)
            break;
        mt_click_at(MP_FO_BUTTON, FO_QUIT);
        mt_next(MT_DONE, 10);
        break;
    default:
        if (phase == MS_PHASE_FILE_OPTIONS) {
            Printf("menu test: unexpected file options at step %ld\n", (LONG)mt.step);
            mt_click_at(MP_FO_BUTTON, FO_CANCEL);
        }
        break;
    }
    return 0;
}

/* The save the game would write now equals the bytes saved before it was loaded. */
static void mt_verify(void)
{
    static SaveMapFile mf;
    uint8_t *now_bytes = NULL;
    uint32_t n = 0;
    ULONG mlen;
    UBYTE *mp2 = gf_read(map_path, &mlen);
    int e = SAVE_ERR_MAP;
    if (mp2) {
        mf.name = FilePart(map_path);
        mf.mp2 = mp2;
        mf.len = mlen;
        mf.expansion = map_expansion;
        e = save_write_mem(&world, fog.bits ? &fog : NULL, &mf, &now_bytes, &n);
        FreeVec(mp2);
    }
    Printf("menu test: load %ld: %s (save %ld bytes, after loading %ld bytes, %ld)\n", (LONG)mt.loads,
           (ULONG)(e == SAVE_OK && n == mt.saved_len && !memcmp(now_bytes, mt.saved, n) ? "the loaded game equals the saved one"
                                                                                     : "MISMATCH"),
           mt.saved_len, (LONG)n, (LONG)e);
    free(now_bytes);
}

/* A route for the selected hero to the dearest free tile it reaches today (HEROTEST's way). */
static BOOL mt_walk(void)
{
    Hero *h;
    LONG x, y, best = -1;
    ULONG best_cost = 0;
    if (sel < 0)
        return FALSE;
    h = &world.heroes[sel];
    path_update(&pf, &world, h);
    for (y = h->y - 6; y <= h->y + 6; y++)
        for (x = h->x - 6; x <= h->x + 6; x++) {
            LONG t = y * map_w + x;
            ULONG c;
            if (x < 0 || y < 0 || x >= map_w || y >= map_h || world.hero_at[t] || obj_need_stay_front(world.types[t]) ||
                obj_is_pickup(world.types[t]) || (fog.bits && fog_is(&fog, (int)t, world.human)))
                continue;
            c = path_cost(&pf, (int32_t)t);
            if (c && c <= h->move_points && c > best_cost && pf.nodes[t].from >= 0)
                best = t, best_cost = c;
        }
    if (best < 0)
        return FALSE;
    Printf("menu test: hero %s walks from (%ld,%ld) to (%ld,%ld), cost %ld of %ld\n", (ULONG)h->name, (LONG)h->x, (LONG)h->y,
           best % map_w, best / map_w, best_cost, h->move_points);
    map_click(best % map_w, best / map_w);
    map_click(best % map_w, best / map_w);
    return h->moving;
}

static void mt_adventure(LONG *vx, LONG *vy, int mode)
{
    (void)vx, (void)vy, (void)mode;
    if (mt.wait > 0) {
        mt.wait--;
        return;
    }
    switch (mt.step) {
    case MT_GAME1:
        shot("game");
        memory_report("game 1");
        Printf("menu test: game 1: human colour %ld, race %s, difficulty %s\n", (LONG)world.human,
               (ULONG)race_name(world.human < 6 ? world.race[world.human] : R_NONE), (ULONG)difficulty_name(world.difficulty));
        auto_dialogs = TRUE; /* visits and battles answer themselves */
        mt_next(mt_walk() ? MT_WALKING : MT_TURN, 4);
        break;
    case MT_WALKING:
        if (sel >= 0 && world.heroes[sel].moving)
            break;
        shot("walked");
        mt_next(MT_TURN, 2);
        break;
    case MT_TURN:
        end_turn();
        Printf("menu test: turn ended, day %ld\n", (LONG)world.day);
        mt_next(MT_FO_SAVE, 25);
        break;
    case MT_FO_SAVE:
        shot("turn");
        file_menu(); /* the hook: Save, the name, OK */
        if (mt.step == MT_SAVED) {
            FreeVec(mt.saved);
            mt.saved = gf_read(mt_saved_path, &mt.saved_len);
            Printf("menu test: saved %s, %ld bytes\n", (ULONG)mt_saved_path, mt.saved_len);
        }
        mt_next(MT_FO_NEW, 10);
        break;
    case MT_FO_NEW:
        file_menu(); /* New Game, Yes: back to the front end */
        break;
    case MT_GAME2:
        shot("game2");
        memory_report("game 2");
        auto_dialogs = TRUE;
        mt_next(MT_FO_LOAD, 10);
        break;
    case MT_FO_LOAD:
        file_menu(); /* Load, Yes, the save, OK */
        break;
    case MT_LOADED:
        if (mt.loads < MT_LOADS) {
            mt.chip[mt.loads] = AvailMem(MEMF_CHIP), mt.fast[mt.loads] = AvailMem(MEMF_FAST);
            if (++mt.loads == 1)
                shot("loaded");
            memory_report(mt.loads == 1 ? "loaded 1" : mt.loads == 2 ? "loaded 2" : "loaded 3");
            mt_verify();
            auto_dialogs = TRUE;
            mt_next(mt.loads < MT_LOADS ? MT_FO_LOAD : MT_FO_QUIT, 10);
        }
        break;
    case MT_FO_QUIT:
        if (mt.loads >= 2)
            Printf("menu test: between loads 1 and %ld: chip %ld bytes, fast %ld bytes\n", (LONG)mt.loads,
                   (LONG)(mt.chip[mt.loads - 1] - mt.chip[0]), (LONG)(mt.fast[mt.loads - 1] - mt.fast[0]));
        file_menu(); /* Quit, Yes */
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------- main */

/* ---------------------------------------------------------------- KINGDOMTEST, OPTIONSTEST, GAMEOVERTEST */

static int ut_i, ut_wait, ut_idle;
static FsInput ut_ev[48];
static int ut_nev, ut_iev;

static void ut_start(const UtStep *steps)
{
    ut_steps = steps;
    ut_i = ut_wait = ut_idle = ut_nev = ut_iev = 0;
}

static void ut_shot(const char *label)
{
    char l[40];
    snprintf(l, sizeof l, "%s%s", ut_prefix, label);
    display_wait_frame();
    shot(l);
}

static void ut_push(UBYTE kind, WORD x, WORD y, UWORD code, UWORD qual)
{
    if (ut_nev >= 48)
        return;
    memset(&ut_ev[ut_nev], 0, sizeof ut_ev[0]);
    ut_ev[ut_nev].kind = kind, ut_ev[ut_nev].x = x, ut_ev[ut_nev].y = y;
    ut_ev[ut_nev].code = code, ut_ev[ut_nev].qual = qual;
    ut_nev++;
}

/* The raw key of a character on the US keymap (letters, digits, space); 0 if none. */
static UWORD ut_rawkey(char ch, UWORD *qual)
{
    static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm";
    const char *p;
    char c = ch >= 'A' && ch <= 'Z' ? (char)(ch - 'A' + 'a') : ch;
    *qual = ch >= 'A' && ch <= 'Z' ? IEQUALIFIER_LSHIFT : 0;
    if (c == ' ')
        return 0x40;
    if (c >= '1' && c <= '9')
        return (UWORD)(0x01 + c - '1');
    if (c == '0')
        return 0x0A;
    if ((p = strchr(row1, c)) && c)
        return (UWORD)(0x10 + (p - row1));
    if ((p = strchr(row2, c)) && c)
        return (UWORD)(0x20 + (p - row2));
    if ((p = strchr(row3, c)) && c)
        return (UWORD)(0x31 + (p - row3));
    return 0;
}

/* FsHookFn for the scripts: one step every half second. Steps: 'S' screenshot (label), 'C' click
 * on ut_pos(arg), 'R' right button on ut_pos(arg), 'U' left button released (ends a right-click's
 * information), 'K' raw key arg, 'T' the label typed, 'Y' the open dialog's Yes button. */
static int ut_hook(void *user, int phase, FsInput *in)
{
    const UtStep *st;
    WORD x = 0, y = 0;
    (void)user, (void)phase;
    if (ut_iev < ut_nev) {
        *in = ut_ev[ut_iev++];
        return 1;
    }
    ut_nev = ut_iev = 0;
    if (!ut_steps || !ut_steps[ut_i].op) {
        if (++ut_idle > 1500) { /* stuck: out */
            memset(in, 0, sizeof *in);
            in->kind = FS_IN_KEY, in->code = FS_K_ESC;
            ut_idle = 0;
            return 1;
        }
        return 0;
    }
    if (++ut_wait < 25)
        return 0;
    ut_wait = 0;
    st = &ut_steps[ut_i++];
    switch (st->op) {
    case 'S':
        ut_shot(st->label);
        break;
    case 'C':
    case 'R':
        if (!ut_pos || !ut_pos(st->arg, &x, &y)) {
            Printf("ui test: no position %ld\n", (LONG)st->arg);
            break;
        }
        if (have_pointer)
            pointer_move(x, y);
        ut_push(FS_IN_MOVE, x, y, 0, 0);
        if (st->op == 'R')
            ut_push(FS_IN_RIGHT, x, y, 0, 0);
        else
            ut_push(FS_IN_DOWN, x, y, 0, 0), ut_push(FS_IN_UP, x, y, 0, 0);
        break;
    case 'U':
        ut_push(FS_IN_UP, 0, 0, 0, 0);
        break;
    case 'K':
        ut_push(FS_IN_KEY, 0, 0, (UWORD)(UBYTE)st->arg, 0);
        break;
    case 'T': {
        const char *t;
        for (t = st->label; *t; t++) {
            UWORD q, k = ut_rawkey(*t, &q);
            if (k)
                ut_push(FS_IN_KEY, 0, 0, k, q);
        }
        break;
    }
    case 'Y':
        if (fs_dialog_button_pos(DLG_BUTTON_YES, &x, &y))
            ut_push(FS_IN_DOWN, x, y, 0, 0), ut_push(FS_IN_UP, x, y, 0, 0);
        break;
    }
    if (ut_iev < ut_nev) {
        *in = ut_ev[ut_iev++];
        return 1;
    }
    return 0;
}

/* The castle screen opened from the kingdom overview: a screenshot, then Esc. */
static int ut_castle_hook(void *u, int phase, CsInput *in)
{
    static int n;
    (void)u, (void)phase;
    if (++n == 40)
        ut_shot("castle");
    if (n < 50)
        return 0;
    n = 0;
    memset(in, 0, sizeof *in);
    in->kind = CS_IN_KEY, in->code = 0x45;
    return 1;
}

/* Colour c's heroes off the map and castles to `to` (tests). */
static void test_strip(int c, UBYTE to)
{
    static ActionResult r;
    int i;
    for (i = 0; i < world.nheroes; i++)
        if (!world.heroes[i].gone && world.heroes[i].color == c) {
            world_remove_hero(&world, i);
            go_hero(i, NULL);
        }
    for (i = 0; i < world.ncastles; i++)
        if (world.castles[i].color == c) {
            r.nchanged = 0;
            action_capture(&world, world_index(&world, world.castles[i].x, world.castles[i].y), to, &r);
            map_tiles_changed(r.changed, r.nchanged);
        }
}

/* The view on the human player's first hero or castle (MAP starts at the map's corner). */
static void test_view(void)
{
    LONG vx = view_x, vy = view_y;
    sel = sel_castle = -1;
    game_focus(&vx, &vy, view_mode);
    clamp(&vx, &vy, view_mode);
    frame(vx, vy, view_mode);
}

static int test_first_ai(void)
{
    int c;
    for (c = 0; c < 6; c++)
        if (c != world.human && gameover_in_game(&world, c))
            return c;
    return -1;
}

/* GAMEOVERTEST: WIN, LOSE or BANISH (see the usage); every dialog of it is a screenshot. */
static void gameover_test(const char *kind)
{
    static const UtStep win_steps[] = { { 'S', 0, "hiscore-new" }, { 'T', 0, "Amiga Tester" }, { 'K', FS_K_RETURN, NULL },
                                        { 'S', 0, "hiscore" }, { 'K', FS_K_ESC, NULL }, { 'S', 0, "menu" }, { 'K', FS_K_ESC, NULL },
                                        { 'Y', 0, NULL }, { 0, 0, NULL } };
    static const UtStep lose_steps[] = { { 'S', 0, "menu" }, { 'K', FS_K_ESC, NULL }, { 'Y', 0, NULL }, { 0, 0, NULL } };
    static char prefix[24];
    int h = world.human, ai = test_first_ai(), d;
    uint32_t wins = gameover_wins(&world);
    static char v[200];
    test_view();
    snprintf(prefix, sizeof prefix, "%sdlg", ut_prefix);
    dialog_shot_prefix = prefix;
    dialog_shot_n = 0;
    gameover_victory_text(&world, v, sizeof v);
    Printf("game over test %s: victory \"%s\", wins %lx loss %lx\n", (ULONG)kind, (ULONG)v, wins, gameover_loss(&world));
    frame(view_x, view_y, view_mode);
    if (!gf_stricmp(kind, "WIN")) {
        if (wins & GO_WINS_TOWN) {
            int k;
            for (k = 0; k < world.ncastles; k++)
                if (world.castles[k].x == world.cond.vparam[0] && world.castles[k].y == world.cond.vparam[1]) {
                    static ActionResult r;
                    r.nchanged = 0;
                    action_capture(&world, world_index(&world, world.castles[k].x, world.castles[k].y), (UBYTE)h, &r);
                    map_tiles_changed(r.changed, r.nchanged);
                }
        } else if (wins & GO_WINS_GOLD)
            world.kingdoms[h].res[RS_GOLD] = (LONG)world.cond.vparam[0] * 1000;
        else
            for (d = 0; d < 6; d++)
                if (d != h && gameover_in_game(&world, d) && !(world.cond.friends[h] & (1u << d)))
                    test_strip(d, C_NONE);
        ut_start(win_steps);
    } else if (!gf_stricmp(kind, "LOSE")) {
        if (ai >= 0)
            test_strip(ai, C_NONE);
        test_strip(h, C_NONE);
        ut_start(lose_steps);
    } else { /* BANISH */
        int k;
        for (k = 0; k < world.ncastles; k++)
            if (world.castles[k].color == h) {
                static ActionResult r;
                r.nchanged = 0;
                action_capture(&world, world_index(&world, world.castles[k].x, world.castles[k].y), ai >= 0 ? (UBYTE)ai : C_NONE, &r);
                map_tiles_changed(r.changed, r.nchanged);
            }
        go_test_no_ai = TRUE;
        for (d = 0; d < 10 && !game_over_done; d++) {
            Printf("game over test: end of day %ld, %ld days without a town left\n", (LONG)world.day, (LONG)world.kingdoms[h].lost_town_days);
            end_turn();
        }
        go_test_no_ai = FALSE;
        ut_start(lose_steps);
    }
    /* the rest: adventure() checks at once, then the front end runs ut_steps */
}

/* ---------------------------------------------------------------- CAMPAIGNTEST */

/* 'C' / 'R' arguments: menu_pos(what, arg) as what * 8 + arg; campaign_pos(what, arg) as
 * -(1 + what * 8 + arg + 1) (arg from -1: CDIFF_DECREASED). */
#define CT_MENU(what, arg) ((BYTE)((what) * 8 + (arg)))
#define CT_CAMP(what, arg) ((BYTE)(-(1 + (what) * 8 + (arg) + 1)))

static BOOL ct_pos(int a, WORD *x, WORD *y)
{
    if (a < 0) {
        int b = -a - 1;
        return campaign_pos(b >> 3, (b & 7) - 1, x, y);
    }
    return menu_pos(a >> 3, a & 7, x, y);
}

static void camp_test_init(const char *label)
{
    static const UtStep steps[] = {
        { 'S', 0, "menu" }, { 'C', CT_MENU(MP_MAIN_BUTTON, MM_NEW_GAME), NULL }, { 'S', 0, "type" },
        { 'C', CT_MENU(MP_TYPE_BUTTON, 1), NULL }, { 'S', 0, "camptype" }, { 'R', CT_MENU(MP_TYPE_BUTTON, 1), NULL },
        { 'S', 0, "camptype-tip" }, { 'U', 0, NULL }, { 'C', CT_MENU(MP_TYPE_BUTTON, 0), NULL },
        /* the intro and the lords' choice (time-limited: Roland), then the first scenario */
        { 'S', 0, "scenario" }, { 'R', CT_CAMP(CP_BONUS, 1), NULL }, { 'S', 0, "bonus-tip" }, { 'U', 0, NULL },
        { 'C', CT_CAMP(CP_BONUS, 1), NULL }, { 'C', CT_CAMP(CP_DIFFICULTY, 0), NULL }, { 'S', 0, "difficulty" },
        { 'C', CT_CAMP(CP_DIFF_CHOICE, CDIFF_DECREASED), NULL }, { 'S', 0, "difficulty-set" }, { 'C', CT_CAMP(CP_DIFF_OK, 0), NULL },
        { 'S', 0, "scenario-set" }, { 'C', CT_CAMP(CP_OKAY, 0), NULL },
        /* the scenario won (camp_test_play), the second scenario's screen */
        { 'S', 0, "next" }, { 'C', CT_CAMP(CP_CANCEL, 0), NULL }, { 'S', 0, "menu2" },
        { 'C', CT_MENU(MP_MAIN_BUTTON, MM_LOAD_GAME), NULL }, { 'C', CT_MENU(MP_TYPE_BUTTON, 1), NULL }, { 'S', 0, "load-list" },
        { 'C', CT_MENU(MP_FILE_OK, 0), NULL }, { 'S', 0, "loaded" }, { 'C', CT_CAMP(CP_OKAY, 0), NULL }, { 0, 0, NULL }
    };
    /* LABEL c-...: the expansion's choice and the end of a campaign (the Price of Loyalty's last
     * scenario after the others, camp_test_final), WIN.SMK with the results, the high scores */
    static const UtStep final_steps[] = {
        { 'C', CT_MENU(MP_MAIN_BUTTON, MM_NEW_GAME), NULL }, { 'C', CT_MENU(MP_TYPE_BUTTON, 1), NULL },
        { 'C', CT_MENU(MP_TYPE_BUTTON, 1), NULL }, { 'S', 0, "expansion" }, { 'C', CT_CAMP(CP_EXPANSION, 0), NULL },
        { 'S', 0, "last" }, { 'R', CT_CAMP(CP_BONUS, 0), NULL }, { 'S', 0, "last-tip" }, { 'U', 0, NULL },
        { 'C', CT_CAMP(CP_OKAY, 0), NULL },
        /* won: the videos, then the campaigns' high scores with the name typed */
        { 'S', 0, "hiscore-new" }, { 'T', 0, "Amiga Tester" }, { 'K', FS_K_RETURN, NULL }, { 'S', 0, "hiscore" },
        { 'K', FS_K_ESC, NULL }, { 'S', 0, "menu" }, { 'K', FS_K_ESC, NULL }, { 'Y', 0, NULL }, { 0, 0, NULL }
    };
    static char prefix[24];
    ut_prefix = label;
    camp_test_final = label[0] == 'c';
    snprintf(prefix, sizeof prefix, "%sdlg", label);
    dialog_shot_prefix = prefix; /* every dialog on the map a screenshot, answered */
    ai_move_speed = 0;
    fixed_seed = TRUE;
    camp_steps = camp_test_final ? final_steps : steps;
    ut_pos = ct_pos;
    ut_start(camp_steps);
}

/* The scenario's map: the first one won (every computer player out), the second one reported. */
static void camp_test_play(void)
{
    int c, i, n = 0;
    test_view();
    frame(view_x, view_y, view_mode);
    for (i = 0; i < world.nheroes; i++)
        if (!world.heroes[i].gone && world.heroes[i].color == world.human) {
            const HeroStats *st = &world.heroes[i].st;
            int k;
            Printf("campaign test: hero %s, attack %ld defense %ld power %ld knowledge %ld, exp %ld, artifacts", (ULONG)world.heroes[i].name,
                   (LONG)st->attack, (LONG)st->defense, (LONG)st->power, (LONG)st->knowledge, (LONG)st->experience);
            for (k = 0; k < HERO_ARTIFACTS; k++)
                if (st->artifacts[k])
                    Printf(" %ld", (LONG)st->artifacts[k]);
            PutStr("\n");
            n++;
        }
    Printf("campaign test: %s scenario %ld, day %ld, difficulty %ld, %ld heroes, gold %ld, race %ld\n",
           (ULONG)campaign_name(campaign.current.campaign), (LONG)campaign.current.scenario + 1, (LONG)world.day, (LONG)world.difficulty,
           (LONG)n, (LONG)world.kingdoms[world.human].res[RS_GOLD], (LONG)world.race[world.human]);
    if (campaign.current.scenario == 0 || camp_test_final) {
        ut_shot("map");
        for (c = 0; c < 6; c++)
            if (c != world.human && gameover_in_game(&world, c))
                test_strip(c, C_NONE);
        memory_report("campaign scenario");
    } else {
        ut_shot("map2");
        pending = G_QUIT;
    }
}

/* KINGDOMTEST: the human player gets the first computer player's heroes and castles (more
 * rows), then the overview by script. */
static void kingdom_test(void)
{
    static const UtStep steps[] = { { 'S', 0, "heroes" }, { 'R', 0, NULL }, { 'S', 0, "tip" }, { 'U', 0, NULL }, { 'C', 1, NULL },
                                    { 'S', 0, "towns" }, { 'C', 4, NULL }, { 'S', 0, "scrolled" }, { 'C', 5, NULL },
                                    { 'S', 0, "back" }, { 'C', 0, NULL }, { 'S', 0, "heroes2" }, { 'C', 2, NULL }, { 0, 0, NULL } };
    int ai = test_first_ai(), i, n = 0;
    ULONG t0;
    test_view();
    if (ai >= 0) {
        for (i = 0; i < world.nheroes; i++)
            if (!world.heroes[i].gone && world.heroes[i].color == ai) {
                world.heroes[i].color = world.human;
                if (n++ == 0) {
                    herostats_add_artifact(&world.heroes[i].st, ART_GOLDEN_GOOSE);
                    herostats_add_artifact(&world.heroes[i].st, ART_MEDAL_VALOR);
                }
                update_hero(i);
            }
        test_strip(ai, (UBYTE)world.human);
    }
    world.kingdoms[world.human].res[RS_GOLD] += 12345;
    ut_start(steps);
    castle_ctx.hook = ut_castle_hook;
    auto_dialogs = TRUE; /* a message on the map (no chip RAM for the castle screen) closes itself */
    t0 = now();
    kingdom_menu();
    castle_ctx.hook = NULL;
    auto_dialogs = FALSE;
    Printf("kingdom test: done in %ld ms\n", us_since(t0) / 1000);
    frame(view_x, view_y, view_mode);
    ut_shot("map");
}

/* OPTIONSTEST positions: System Options' slots, or the Amiga settings' rows when they are open. */
static BOOL opt_any_pos(int what, WORD *x, WORD *y)
{
    return fs_phase() == OPT_AMIGA_PHASE ? options_amiga_pos(what, x, y) : options_pos(what, x, y);
}

/* OPTIONSTEST: every option clicked once, a right-click, then the Amiga settings (every entry
 * clicked: the FPS counter on, the mini panel, the music source's message, the screen mode (DblPAL;
 * without the DblPAL monitor its message), the effects' memory;
 * a right-click; the animation through its three values, with its tip; Okay), Okay; the file is printed by the autorun script; the map with the FPS
 * counter after two seconds. */
static void options_test(void)
{
    static const UtStep steps[] = { { 'S', 0, "options" }, { 'C', 0, NULL }, { 'C', 1, NULL }, { 'C', 2, NULL }, { 'C', 3, NULL },
                                    { 'C', 4, NULL }, { 'C', 5, NULL }, { 'C', 7, NULL }, { 'C', 8, NULL },
                                    { 'S', 0, "changed" }, { 'R', 4, NULL }, { 'S', 0, "tip" }, { 'U', 0, NULL },
                                    { 'C', 6, NULL }, { 'S', 0, "amiga" }, { 'C', 0, NULL }, { 'C', 1, NULL }, { 'C', 2, NULL },
                                    { 'S', 0, "amiga-only" }, { 'Y', 0, NULL }, { 'C', 3, NULL }, { 'S', 0, "amiga-screen" }, { 'Y', 0, NULL },
                                    { 'C', 4, NULL }, { 'C', 4, NULL }, { 'S', 0, "amiga-changed" }, { 'R', 0, NULL },
                                    { 'S', 0, "amiga-tip" }, { 'U', 0, NULL }, { 'C', 6, NULL }, { 'S', 0, "amiga-anim" },
                                    { 'R', 6, NULL }, { 'S', 0, "amiga-anim-tip" }, { 'U', 0, NULL }, { 'C', 6, NULL },
                                    { 'C', 6, NULL }, { 'C', OPT_AMIGA_OK, NULL },
                                    { 'S', 0, "options-back" }, { 'C', 9, NULL }, { 0, 0, NULL } };
    int k;
    test_view();
    ut_start(steps);
    ut_pos = opt_any_pos;
    system_menu();
    Printf("options test: settings now");
    for (k = 0; k < SET_COUNT; k++)
        Printf(" %s=%ld", (ULONG)settings_key(k), (LONG)settings_get(k));
    PutStr("\n");
    for (k = 0; k < 130; k++) /* two seconds: the counter has figures */
        frame(view_x, view_y, view_mode);
    Printf("options test: fps counter %s: %ld fps, %ld late, drawn in %ld us\n", (ULONG)(fps_enabled() ? "on" : "off"),
           (LONG)fps_value(), (LONG)fps_late(), fps_render_us());
    ut_shot("map");
}

int main(void)
{
    static const char tmpl[] = "DIR,X/N,Y/N,MODE/K,BENCH/S,WAIT/N,TRACE/K,BLITSTRIPS/S,SPRITES/S,STILL/S,ANIMTEST/S,MAP/K,LABEL/K,"
                               "HEROTEST/S,FIGHTTEST/S,CASTLETEST/S,MENUTEST/S,MAPS/K,SAVES/K,STARTTEST/S,LOADINGPIC/S,AITEST/K,AISPEED/N,"
                               "SETTINGS/K,GAMEOVERTEST/K,KINGDOMTEST/S,OPTIONSTEST/S,HISCORES/K,HEROSCREENTEST/S,HOTSEAT/N,HOTSEATTEST/S,"
                               "ADVTEST/K,CAMPAIGNTEST/S,CREDITSTEST/K";
    LONG args[40] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    LONG vx = 0, vy = 0;
    ULONG chip0 = AvailMem(MEMF_CHIP), fast0 = AvailMem(MEMF_FAST);
    int mode = M_PANEL, rc = RETURN_FAIL, b, f, next, games = 0;
    static WorldSetup setup;
    static char path[256];

    if (!rda) {
        PrintFault(IoErr(), "scroll");
        return RETURN_FAIL;
    }
    stack_paint(); /* the high-water mark in the log (battles, the exit) */
    prof_init();
    if (args[6])
        trace_open((const char *)args[6]);
    blit_strips = args[7] != 0;
    sprite_layout = args[8] != 0;
    still = args[9] != 0;
    menu_test = args[16] != 0;
    start_test = args[19] != 0;
    fixed_seed = args[21] != 0;
    /* the settings first: the arguments below may override them */
    {
        BOOL got = settings_load(args[23] ? (const char *)args[23] : SETTINGS_FILE);
        int k;
        apply_settings();
        load_log = settings_get(SET_LOG) != 0; /* the files read, with times, to the log */
        if (load_log && !atexit(memtrace_stop)) /* who owned chip RAM that gets damaged (mem_check) */
            memtrace_start();
        if (load_log)
            chip_alias_test();
        if (settings_get(SET_PANEL) == PANEL_MINI)
            mode = M_MINI;
        Printf("settings%s:", (ULONG)(got ? "" : " (defaults)"));
        for (k = 0; k < SET_COUNT; k++)
            Printf(" %s=%ld", (ULONG)settings_key(k), (LONG)settings_get(k));
        PutStr("\n");
    }
    hiscore_set_file((const char *)args[27]);
    hs_test = args[30] != 0;
    fixed_seed = fixed_seed || args[24] || args[25] || args[26] || hs_test || args[31];
    {
        char v[4]; /* the test rig: HOMM2FIXEDSEED set, the same game every run (screenshots to compare) */
        if (GetVar((STRPTR)"HOMM2FIXEDSEED", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0)
            fixed_seed = TRUE;
    }
    cr_test = (const char *)args[33];
    if (args[24] || args[25] || args[26] || hs_test || cr_test)
        ut_prefix = args[12] ? (const char *)args[12] : "";
    if (args[32]) /* CAMPAIGNTEST */
        camp_test_init(args[12] ? (const char *)args[12] : "");
    if (hs_test) {
        static char prefix[24];
        snprintf(prefix, sizeof prefix, "%sdlg", ut_prefix);
        dialog_shot_prefix = prefix; /* every dialog a screenshot (and answered) */
        ai_move_speed = 0;           /* the computer players' turns at once */
        ut_pos = hs_pos;
        ut_start(hs_steps);
    }
    if (args[22])
        ai_move_speed = (int)*(LONG *)args[22];
    if (args[1])
        vx = *(LONG *)args[1] * TILE;
    if (args[2])
        vy = *(LONG *)args[2] * TILE;
    if (args[3]) {
        const char *m = (const char *)args[3];
        mode = (m[0] | 0x20) == 'm' ? M_MINI : (m[0] | 0x20) == 'f' ? M_FULL : M_PANEL;
    }
    /* The display mode (Amiga settings' screen mode; the sprites and copper lists follow it). */
    if (display_select(settings_get(SET_SCREEN) == SCREEN_DBLPAL ? DISP_MODE_DBLPAL : DISP_MODE_PAL) != DISP_MODE_PAL)
        sprite_layout = FALSE; /* the sprite panel is for the interlaced display */
    if (sprite_layout && mode != M_FULL)
        mode = M_SPRITE;
#ifdef H2_RTG
    data_dir = args[0] ? (const char *)args[0] : "PROGDIR:data-rtg";
    if (!args[0] && !gf_exists("PROGDIR:data-rtg/pal.bin") && gf_exists("PROGDIR:data/RTG"))
        data_dir = "PROGDIR:data"; /* an RTG-only install of before */
#else
    data_dir = args[0] ? (const char *)args[0] : "PROGDIR:data";
#endif
    maps_dir = args[17] ? (const char *)args[17] : "PROGDIR:maps";
    saves_dir = args[18] ? (const char *)args[18] : "PROGDIR:saves";
    if (!timer_open())
        goto out;
    t_start = now();
    {
        char v[16];
        if (GetVar((STRPTR)"HOMM2T0", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0) /* set by the launcher */
            StrToLong((STRPTR)v, (LONG *)&t_launch);
    }
    launch_times("main()");
    /* The loading picture first (pal.bin, pointer.bin, loading.bin: a few KB), on the screen
     * from the display's first frame on; the big loads behind it. */
    if (!load_install_early(data_dir))
        goto out;
    if (args[20]) { /* LOADINGPIC: the installer's step */
        rc = text_load(data_dir) && write_loading_pic() ? RETURN_OK : RETURN_ERROR;
        goto out;
    }
    have_pointer = !sprite_layout && pointer_load(data_dir, pal);
    if (have_pointer) { /* the hourglass while files load, the arrow again at the next frame */
        load_wait_hook = pointer_busy;
        display_frame_hook = pointer_idle;
    }
    if (!(loading_pic = load_data(data_dir, "loading.bin", &loading_len, MEMF_ANY))) {
        /* the first start: made now, for the next one and the launcher */
        if (!(fonts_loaded = text_load(data_dir)))
            goto out;
        if (write_loading_pic())
            loading_pic = load_data(data_dir, "loading.bin", &loading_len, MEMF_ANY);
    }
    launch_times("loading picture read");
    present_loading_pic();
    FreeVec(loading_pic); /* in the composite now */
    loading_pic = NULL;
    launch_times("loading picture composed");
    if (!display_open()) {
        PutStr("scroll: cannot take over the display\n");
        goto out;
    }
    trace("display");
    display_palette(pal);
#ifdef H2_RTG
    if (fs_is_open()) /* the loading picture, composed before the screen was there */
        fs_present();
#endif
    launch_times("display open");
    display_wait_frame();
    signal_launcher();
    launch_times("loading screen up");
    if (start_test)
        shot("loading"); /* to compare with the launcher's */
    if (!fonts_loaded && !text_load(data_dir))
        goto out;
    if (!fs_is_open())
        loading_show(); /* no loading.bin: the message box itself */
    if (!load_install(data_dir))
        goto out;
    /* The chip pools only feed the blitter strips; the composites need none, and the battle
     * screen needs the chip RAM. The ring (576 KB in one piece) before the effect cache: the
     * cache then takes what is left, up to the Amiga settings' effects memory. */
#ifdef H2_RTG
    blit_strips = FALSE; /* (no blitter strips: the ring is in fast RAM) */
#endif
    if ((blit_strips && !pools_init(512 * 1024, 192 * 1024)) || !ring_alloc(&ring)) {
        PutStr("scroll: not enough chip memory\n");
        goto out;
    }
    audio_set_sfx_budget((ULONG)settings_get(SET_SFX_CACHE) * SFX_CACHE_STEP); /* the Amiga settings' effects memory */
    audio_set_music_source(settings_get(SET_MUSIC_SOURCE));
    {
        /* the sound and music: the data's own, else the AGA version's next to it (one drawer) */
        static char sfx[256];
        const char *adir = data_dir;
        gf_join(sfx, sizeof sfx, data_dir, "sfx.bin");
        if (!gf_exists(sfx))
            adir = "PROGDIR:data";
        audio_open(adir); /* no sound if it fails */
    }
    if (audio_stats()->chip_cache < (ULONG)settings_get(SET_SFX_CACHE) * SFX_CACHE_STEP)
        Printf("audio: effects memory %ld KB of the %ld KB set (the chip RAM left)\n", audio_stats()->chip_cache / 1024,
               (LONG)settings_get(SET_SFX_CACHE) * SFX_CACHE_STEP / 1024);
#ifndef H2_RTG
    if (fps_init(pal))
        fps_enable(settings_get(SET_FPS));
#endif
    {
        ULONG len;
        UBYTE *mb = load_data(data_dir, "menu.bin", &len, MEMF_ANY);
        have_pol = mb && len >= 7 && !memcmp(mb, "H2MN", 4) && (mb[6] & 1);
        if (!mb && !args[11])
            PutStr("scroll: menu.bin missing (run the converter's menu step)\n");
        FreeVec(mb);
    }
    trace("assets");
    if (!load_panel(data_dir, "panel.bin", &panel) || !load_panel(data_dir, "mini.bin", &mini))
        goto out;
#ifdef H2_RTG /* (chunky panels: a byte per pixel) */
    if (!panellist_init(panel.plane, RING_PX, panel.h) || !fogdraw_load(data_dir) || !panelinfo_init(panel.plane, RING_PX, mini.plane, RING_PX))
        goto out;
#else
    if (!panellist_init(panel.plane, RING_W, panel.h) || !fogdraw_load(data_dir) || !panelinfo_init(panel.plane, RING_W, mini.plane, RING_W))
        goto out;

    if (sprite_layout && !sprpanel_load(data_dir))
        goto out;
    for (b = 0; b < 2; b++)
        for (f = 0; f < 2; f++)
            if (!(lists[b][f] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                goto out;
    if (!(null_sprite_mem = AllocVec(64, MEMF_CHIP | MEMF_CLEAR)))
        goto out;
    null_sprite = (UWORD *)(((ULONG)null_sprite_mem + 7) & ~7UL); /* 64-bit sprite fetch: 8-byte aligned */
#endif
    trace("memory");
    color0_hi = (UWORD)(((pal[0] & 0xF0) << 4) | (pal[1] & 0xF0) | (pal[2] >> 4));
    color0_lo = (UWORD)(((pal[0] & 0x0F) << 8) | ((pal[1] & 0x0F) << 4) | (pal[2] & 0x0F));
    CopyMem(pal, cycle_rgb, sizeof cycle_rgb);
    cycle_colours(0);
    memory_report("start");
    world_set_level_up_hook(level_up_choice, NULL); /* the human player's heroes choose their skills */
    launch_times("banks loaded");

    /* Without MAP: the videos (unless the settings say no, or a test runs) and the front end
     * (fheroes2 Game::runMainGameLoop). */
    if (!args[11] && settings_get(SET_INTRO) && (!(menu_test || start_test || hs_test || cr_test) || video_test_ms()) && !camp_steps)
        play_intro();
    next = args[11] ? G_PLAY_MAP : G_NEW_GAME;
    while (next != G_QUIT) {
        BOOL fresh = TRUE, ok = FALSE, from_args = next == G_PLAY_MAP;
        ULONG t_load;
        start_world_us = 0;
        if (next == G_CAMPAIGN) { /* the next campaign scenario's screen, or a restart */
            if (camp_front(&setup, path, sizeof path) != F_START) {
                next = G_NEW_GAME;
                continue;
            }
            ok = start_world(path, &setup);
        }
        if (next == G_NEW_GAME) {
            int fe = front_end(&setup, path, sizeof path);
            if (fe == F_QUIT)
                break;
            if (fe == F_LOAD) {
                strcpy(pending_save, path);
                next = G_LOAD;
            } else
                ok = start_world(path, &setup);
        }
        if (ok && next != G_LOAD && campaign.active) /* SetScenarioBonus, applyObtainedCampaignAwards */
            Printf("campaign: the bonus went to hero %ld\n", (LONG)campaign_start_scenario(&campaign, &world, camp_restart));
        t_load = now();
        if (next == G_LOAD) {
            int e;
            loading_show();
            t_load = now();
            e = load_world(pending_save);
            fresh = FALSE;
            ok = e == SAVE_OK;
            Printf("load %s: %ld\n", (ULONG)pending_save, (LONG)e);
            if (!ok)
                front_msg = "The saved game could not be loaded.";
            if (ok && campaign.active && campaign_completed_save(&campaign)) {
                /* a won scenario's save (COMPLETE_CAMPAIGN_SCENARIO_FROM_LOAD_FILE): its
                 * awards, then the next scenario's screen */
                camp_last = campaign.current;
                camp_won = campaign_complete_awards(&campaign, &world) ? 2 : 1;
                world_free(&world);
                fog_free(&fog);
                next = camp_after_victory();
                continue;
            }
        }
        if (from_args) {
            /* HOTSEAT n: the map's first n human colours play (a hot seat game) */
            static WorldSetup hs_setup;
            ULONG len;
            UBYTE *hdr = args[29] ? gf_read((const char *)args[11], &len) : NULL;
            MapInfo mi;
            const WorldSetup *su = NULL;
            if (hdr && mapinfo_read(hdr, len, &mi) == 0 && mapinfo_hot_seat_ok(&mi, (int)*(LONG *)args[29])) {
                menu_setup_default(&mi, &hs_setup);
                hs_setup.humans = mapinfo_hot_seat_humans(&mi, (int)*(LONG *)args[29]);
                su = &hs_setup;
            }
            FreeVec(hdr);
            if (!(ok = start_world((const char *)args[11], su)))
                goto out;
        }
        if (!ok) {
            next = G_NEW_GAME;
            continue;
        }
        if (!from_args) {
            vx = vy = 0;
            if (!focus_restore(&vx, &vy, mode)) /* a saved game: the player's focus */
                game_focus(&vx, &vy, mode);
        }
        if (!game_open(fresh, &vx, &vy, mode))
            goto out;
        /* from the front end the map was read before t_load (from_args: after it) */
        Printf("map load: %ld ms (%s)\n", (us_since(t_load) + (from_args ? 0 : start_world_us)) / 1000,
               (ULONG)(fresh ? "new game" : "saved game"));
        loading_done();
        games++;
        display_palette(pal);
        show(vx, vy, mode);
        display_wait_frame();
        memset(&stats, 0, sizeof stats);
        ring.chip_writes = 0;
        if (!from_args) {
            if (sel >= 0)
                set_marks(sel);
            music_stop(); /* Game::StartGame: the focus's theme */
            focus_music();
            update_panel();
        }
        if (world_hot_seat(&world) && !args[21] && !args[24] && !args[25] && !args[26]) {
            view_x = vx, view_y = vy, view_mode = mode;
            hot_seat_turn(world.human); /* a new or loaded game: that player's dialog first */
            if (fresh)
                day_events_start(from_args);
            vx = view_x, vy = view_y;
            want_vx = -1;
            turn_start_warnings();
        } else if (fresh && !args[21] && !args[24] && !args[25] && !args[26]) {
            view_x = vx, view_y = vy, view_mode = mode;
            day_events_start(from_args); /* the first day's events */
        }

        if (from_args && args[21]) {
            ai_test((const char *)args[21], vx, vy, mode);
            next = G_QUIT;
        } else if (from_args && args[31]) { /* ADVTEST */
            view_x = vx, view_y = vy, view_mode = mode;
            at_label_arg = args[12] ? (const char *)args[12] : "";
            adv_test((const char *)args[31]);
            next = G_QUIT;
        } else if (from_args && args[28]) {
            hero_screen_test(vx, vy, mode);
            next = G_QUIT;
        } else if (from_args && args[15]) {
            castle_test(vx, vy, mode);
            next = G_QUIT;
        } else if (from_args && (args[13] || args[14])) {
            fight_test = args[14] != 0;
            hero_test(vx, vy, mode);
            next = G_QUIT;
        } else if (from_args && (args[4] || args[10])) {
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
                {
                    ULONG late0 = stats.late, worst0 = stats.worst_us;
                    stats.worst_us = 0;
                    for (f = 0; f < s->frames; f++) {
                        vx += s->dx;
                        vy += s->dy;
                        clamp(&vx, &vy, mode);
                        frame(vx, vy, mode);
                    }
                    if (s->frames > 1)
                        Printf("  segment %ld x (%ld,%ld) px per frame: %ld late, worst %ld.%ld ms\n", (LONG)s->frames, (LONG)s->dx,
                               (LONG)s->dy, stats.late - late0, stats.worst_us / 1000, (stats.worst_us / 100) % 10);
                    if (worst0 > stats.worst_us)
                        stats.worst_us = worst0;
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
            Printf("  composed ahead: %ld tiles, %ld animated ones for their next tick, in %ld ms (spare time after the frames' work)\n",
                   stats.prefetched, stats.prepared, stats.prefetch_us / 1000);
            Printf("  chip RAM writes to the ring: %ld (%s)\n", ring.chip_writes,
                   (ULONG)(ring.mirror ? "through the fast RAM mirror" : "no mirror"));
            Printf("  animation: %ld ticks, %ld tiles, avg %ld.%ld ms, worst %ld.%ld ms per tick\n", stats.ticks,
                   stats.anim_tiles, stats.ticks ? stats.anim_us / stats.ticks / 1000 : 0,
                   stats.ticks ? (stats.anim_us / stats.ticks / 100) % 10 : 0, stats.anim_worst_us / 1000,
                   (stats.anim_worst_us / 100) % 10);
            Printf("  frames %ld, of which arrived long %ld\n", display_frames(), display_long_frames_seen());
            Printf("  fps counter %s: %ld fps, %ld late in the last second, drawn in %ld us\n",
                   (ULONG)(fps_enabled() ? "on" : "off"), (LONG)fps_value(), (LONG)fps_late(), fps_render_us());
            for (f = 0; f < (args[5] ? *(LONG *)args[5] : 0) * 50; f++)
                display_wait_frame();
            next = G_QUIT;
        } else {
            if (from_args && args[24]) { /* GAMEOVERTEST */
                video_limited = TRUE;
                gameover_test((const char *)args[24]);
            }
            else if (from_args && args[25]) { /* KINGDOMTEST */
                kingdom_test();
                pending = G_QUIT;
            } else if (from_args && args[26]) { /* OPTIONSTEST */
                options_test();
                pending = G_QUIT;
            }
            if (camp_steps && campaign.active && fresh)
                camp_test_play();
            next = pending == G_QUIT ? G_QUIT : adventure(&vx, &vy, &mode);
            if (next == G_GAME_OVER)
                next = G_NEW_GAME; /* the main menu (after the high scores of a victory) */
        }
        game_close();
        play_end_video(); /* WIN.SMK / LOSE.SMK, before the high scores or the main menu */
        if (camp_won) /* a campaign scenario won: its videos, the next one's screen */
            next = camp_after_victory();
        {
            char label[24];
            strcpy(label, "closed ");
            label[7] = (char)('0' + games % 10);
            label[8] = 0;
            memory_report(label);
        }
    }
    trace("exit");
    rc = RETURN_OK;

out:
    loading_done();
    game_close();
    checked_free();
    display_blank(); /* display_close comes last, once the chip RAM is free */
    video_free();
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
    fs_free();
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
    FreeVec(mon_ptick);
    mon_ptick = NULL, mon_pred = NULL, mon_pon = NULL;
    world_free(&world);
    sprpanel_free();
    pointer_free();
    fps_free();
    assets_free();
    FreeVec(mt.saved);
    {
        const AudioStats *as = audio_stats();
        Printf("audio: player %ld sfx %ld music %ld; %ld modules loaded (last %ld KB chip, %ld ms), %ld effects loaded, %ld hits, %ld refused\n",
               (LONG)as->player, (LONG)as->sfx, (LONG)as->music, as->mod_loads, as->mod_chip / 1024, as->mod_load_us / 1000, as->loads,
               as->hits, as->refused);
        if (cdm_stats()->plays)
            Printf("audio: the CD's music (source %ld): %ld tracks started, %ld frames of gaps, %ld KB read, %ld drive commands\n",
                   (LONG)audio_music_source(), cdm_stats()->plays, cdm_stats()->underruns, cdm_stats()->read_bytes / 1024,
                   cdm_stats()->drive_cmds);
    }
    audio_close();
    display_close();
    Printf("file cache: %ld files from memory, %ld from disk; %ld KB kept at the end\n", fc_hits, fc_misses,
           file_cache_bytes() / 1024);
    file_cache_free(); /* after every screen has given its files back */
    timer_close();
    trace_close();
    FreeArgs(rda);
    prof_exit();
#ifdef RING_VERIFY
    Printf("ring verify: %ld tiles put within a box; at the frames' ends %ld ring words differed from their composites, %ld composite longwords from full composes\n", verify_tiles, verify_bad, verify_cbad);
#endif
    {
        ULONG ss, su = stack_used(&ss);
        UWORD wl;
        ULONG lf = display_late_frames(&wl);
        Printf("stack: %ld of %ld bytes used at most\n", su, ss);
        Printf("display: %ld vertical blank servers ran below the picture's top, the latest at line %ld\n", lf, (LONG)wl);
    }
    Printf("memory at exit: chip %ld bytes, fast %ld bytes less than at the start\n", (LONG)(chip0 - AvailMem(MEMF_CHIP)),
           (LONG)(fast0 - AvailMem(MEMF_FAST)));
    return rc;
}
