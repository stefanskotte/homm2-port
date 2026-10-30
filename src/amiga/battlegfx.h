/* The battle screen renderer: a port of fheroes2's Battle::Interface drawing
 * (battle/battle_interface.cpp, battle_cell.cpp, battle_animation.cpp; GPL-2.0-or-later)
 * to the 640x480x8 interlaced AGA display.
 *
 * Layout: the battlefield picture is 640 x 443 (fheroes2 _mainSurface), the status bar
 * and its buttons fill lines 443..479. Everything is composed by the CPU in fast RAM: a
 * background buffer (terrain, border objects, central obstacle, hex grid, ground
 * obstacles, status bar) and a composite of the whole frame. Each frame only the
 * rectangles whose content changed are restored from the background, redrawn in
 * fheroes2's order (dead units; then per cell row: high obstacles, units, troop counts;
 * the heroes after row 2; flying unit; missile) and copied to one of two chip RAM
 * bitmaps, which are swapped in the copper list (double buffering).
 *
 * The view knows nothing about the battle rules: the caller describes the scene and the
 * units (BgfxUnitDesc, indices into the array it passed) and starts animations; it then
 * calls bgfx_frame() once per displayed frame and waits for !bgfx_busy() before the next
 * rules step. All times follow fheroes2's default battle speed. */
#ifndef H2_BATTLEGFX_H
#define H2_BATTLEGFX_H

#include <exec/types.h>

#include "../conv/battledef.h"

#define BGFX_W 640
#define BGFX_H 480
#define BGFX_FIELD_H 443 /* the battlefield; the status bar below */
#define BGFX_MAX_UNITS 40

/* Battlefield description. Cell objects are fheroes2 Battle::Cell::GetObject() values:
 * 0 none, 0x80..0x9F the COBJ obstacles (0x90, 0x9E, 0x9F lie flat on the ground). */
typedef struct {
    UBYTE terrain; /* BTERRAIN_* (battle_terrain_of(ground, trees)) */
    UBYTE covr;    /* 0, or 1..24: the central obstacle COVR00xx (fheroes2 Arena::GetICNCovr) */
    UBYTE grid;    /* draw the hex grid (fheroes2 option "show grid") */
    UBYTE cell_obj[BATTLE_CELLS];
    struct {
        BYTE race;     /* gamedefs.h R_KNIGHT..R_NECROMANCER, -1: no commander */
        UBYTE captain; /* a castle captain instead of a hero */
        UBYTE colour;  /* C_BLUE..C_PURPLE, other: neutral flag */
    } hero[2];         /* [0] attacker (left), [1] defender (right) */
    /* a siege: the castle on the right (battle.h BattleSiege) */
    UBYTE siege;
    UBYTE castle_race; /* R_* */
    UBYTE fortified;   /* Knight Fortifications: the 3-hit wall pictures */
    UBYTE moat;
} BgfxScene;

/* The castle's state (battle.h: BattleSiege.cond by BS_*, tower by BT_*, bridge BRIDGE_*). */
#define BGFX_SIEGE_PARTS 12
typedef struct {
    UBYTE cond[BGFX_SIEGE_PARTS];
    UBYTE tower[3];
    UBYTE bridge;
} BgfxSiege;

/* A unit (fheroes2 Battle::Unit, as far as drawing goes). */
typedef struct {
    UWORD monster; /* monster.h MON_* (1..66) */
    BYTE head;     /* head cell 0..98; -1: not on the battlefield */
    UBYTE wide;    /* two cells: the tail is left of the head, right when reflected */
    UBYTE reflect; /* facing left (fheroes2 isReflect) */
    UBYTE side;    /* 0 attacker, 1 defender: its facing after a move (Unit::UpdateDirection) */
    UBYTE dead;    /* already a corpse */
    UBYTE mirror;  /* a mirror image (see bgfx_unit_mirror) */
    ULONG count;
} BgfxUnitDesc;

/* Result of an attack on one target (fheroes2 TargetInfo). */
enum { BGFX_HIT_NONE, BGFX_HIT_WINCE, BGFX_HIT_KILL };
typedef struct {
    BYTE unit;
    UBYTE result; /* BGFX_HIT_* */
} BgfxHit;

/* Hero animations (fheroes2 Battle::HeroAnimation). */
enum {
    BGFX_HERO_JOY, BGFX_HERO_CAST_MASS, BGFX_HERO_CAST_MASS_RETURN, BGFX_HERO_CAST_UP, BGFX_HERO_CAST_UP_RETURN,
    BGFX_HERO_CAST_DOWN, BGFX_HERO_CAST_DOWN_RETURN, BGFX_HERO_IDLE, BGFX_HERO_IDLE2, BGFX_HERO_STATIC,
    BGFX_HERO_SORROW
};

/* fheroes2 Battle::AttackDirection, from bgfx_cell_at(). */
enum {
    BGFX_DIR_NONE = 0x00, BGFX_DIR_TOP_LEFT = 0x01, BGFX_DIR_TOP = 0x02, BGFX_DIR_TOP_RIGHT = 0x04,
    BGFX_DIR_RIGHT = 0x08, BGFX_DIR_BOTTOM_RIGHT = 0x10, BGFX_DIR_BOTTOM = 0x20, BGFX_DIR_BOTTOM_LEFT = 0x40,
    BGFX_DIR_LEFT = 0x80, BGFX_DIR_CENTER = 0x100
};

typedef struct {
    ULONG frames, late;     /* bgfx_frame() calls; ones that took longer than their frame budget */
    ULONG us, worst_us;     /* drawing time in all frames, and the worst frame */
    ULONG rects, pixels;    /* recomposed rectangles and their area */
    ULONG chip_bytes;       /* copied to chip RAM */
    ULONG mirrored;         /* sprite images mirrored on demand */
    ULONG catch_ups, stolen, deferred; /* blitter copy lists started; their copies the CPU took
                                        * over; frames whose change waited for the blitter */
} BgfxStats;

/* dir: the installed data (pal.bin, remap.bin, font.bin and the battle banks).
 * palette: 256 x RGB8, or NULL to read pal.bin; pointer: show the pointer sprite
 * (pointer.c, loaded by the caller). Allocates ~690 KB chip (BGFX_CHIP_BYTES) and ~680 KB
 * fast RAM. */
#define BGFX_COP_WORDS 1300 /* per copper list: room for the whole palette (palette effects) */
#define BGFX_CHIP_BYTES (2 * (704UL * 480 + 16) + 4 * BGFX_COP_WORDS * 2 + 64)
BOOL bgfx_open(const char *dir, const UBYTE *palette, BOOL pointer);
void bgfx_close(void);

/* A new battle: draws the background and loads the banks of the units' monsters (only
 * those; the previous battle's are freed). units[i] is unit i from then on. */
BOOL bgfx_set_scene(const BgfxScene *scene, const BgfxUnitDesc *units, int n);

/* Hand the display over to the battle screen (palette and copper lists). Needs
 * display_open(); call after bgfx_set_scene. */
void bgfx_show(void);

/* Advance the animations to the current time, redraw what changed, show it from the next
 * vertical blank on. Waits first if the previous frame is not on screen yet. budget_ms:
 * the frame time aimed at, for the late count (40 for 25 fps). */
void bgfx_frame(UWORD budget_ms);
BOOL bgfx_busy(void); /* a scripted animation (not idling) is still running */
BOOL bgfx_missile_flying(void); /* a missile (or a mage's bolt) is on its way: e.g. for sounds */
ULONG bgfx_blows(void); /* attacks whose blow landed so far (the targets wince/die): for sounds */
/* Stop the battle clock (e.g. while a dialog is open over the battlefield), and go on. */
void bgfx_freeze(BOOL on);
const BgfxStats *bgfx_stats(void);
void bgfx_stats_reset(void);
ULONG bgfx_bank_bytes(void); /* fast RAM held by the loaded banks */

/* ---- units ---- */
void bgfx_unit_place(int u, int head, BOOL reflect); /* jump there, back to standing */
void bgfx_unit_count(int u, ULONG count);
void bgfx_unit_remove(int u);                        /* no longer drawn (not even as a corpse) */
/* A unit that appears during the battle (a summoned elemental): unit u (the next index, or
 * one already used) becomes desc; its monster's bank is loaded if needed. FALSE if out of
 * room or memory. */
BOOL bgfx_unit_add(int u, const BgfxUnitDesc *desc);
/* Walk along path (head cells, the start excluded; fheroes2 Arena::GetPath), as
 * RedrawActionMove: wide units turn round when the path steps onto their tail. Ends
 * facing the unit's side again. */
void bgfx_unit_move(int u, const BYTE *path, int n);
void bgfx_unit_fly(int u, int head);                 /* RedrawActionFly */
/* Melee (shoot FALSE) or ranged attack of attacker on defender; hits: what happens to each
 * target, played after the blow lands (RedrawActionAttackPart1/2). breath: the dragons'
 * two-cell attack, which uses the ranged animation in melee. */
void bgfx_attack(int attacker, int defender, BOOL shoot, BOOL breath, const BgfxHit *hits, int nhits);
void bgfx_unit_wince(int u);
void bgfx_unit_kill(int u); /* death animation, then a corpse */
void bgfx_unit_anim(int u, int bseq); /* play one BSEQ_* sequence, then stand */

/* ---- highlights ---- */
void bgfx_current(int u);                  /* the unit whose turn it is: animated contour; -1 none */
void bgfx_shade(const UBYTE *cells);       /* BATTLE_CELLS flags: shaded (reachable) cells; NULL none */
void bgfx_cursor(int cell);                /* the cell under the mouse: shaded too; -1 none */

/* ---- heroes, status bar ---- */
void bgfx_hero_anim(int side, int anim); /* BGFX_HERO_* */
void bgfx_status(const char *top, const char *bottom);

/* ---- controls ---- */
/* The status bar buttons (fheroes2 Interface _buttonAuto, _buttonSettings, _buttonSkip). */
enum { BGFX_BUTTON_AUTO, BGFX_BUTTON_SETTINGS, BGFX_BUTTON_SKIP, BGFX_BUTTONS };
int bgfx_button_at(WORD x, WORD y);  /* BGFX_BUTTON_* under the screen point, -1 none */
void bgfx_button_press(int which);   /* draw that button pressed (-1: all released) */
int bgfx_hero_at(WORD x, WORD y);    /* side of the hero picture under the point, -1 none */

/* ---- overlay: a dialog over the battle screen ----
 * bgfx_grab copies what the screen shows (the last composed frame) at (x, y), w x h, into
 * 8 separate planes of bpr bytes per row (a dialog.h Canvas): the dialog's background.
 * bgfx_overlay then draws those planes over everything from the next bgfx_frame() on, until
 * bgfx_overlay(NULL, ...). x is rounded down to a multiple of 8, w must be a multiple of 8.
 * After changing the planes (a pressed button) call bgfx_overlay again with the same
 * arguments to redraw them. The planes must stay valid while shown. */
void bgfx_grab(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h);
void bgfx_overlay(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h);

/* ---- spell effects (battle_interface.cpp: the spell, morale and luck animations) ----
 * The caller (battlescreen) runs the scripts with their fheroes2 timings and sets what is
 * shown; bgfx_frame() draws it. Effect banks are <ICN>.obj banks loaded into fast RAM on
 * demand, one per slot, and freed with bgfx_fx_free() (or at the next scene). */
#define BGFX_FX_SLOTS 6
#define BGFX_FX_RAINBOW BGFX_FX_SLOTS /* pseudo slot: the rainbow bgfx_rainbow() made */
#define BGFX_FX_SPRITES 120 /* Elemental Storm covers the battlefield with 108 */
BOOL bgfx_fx_load(int slot, const char *icn); /* kept if that bank is in the slot already */
void bgfx_fx_free(int slot);                  /* -1: all */
int bgfx_fx_count(int slot);                  /* images in the slot's bank (0: none) */
/* An image's offsets and size; FALSE if there is no such image. */
BOOL bgfx_fx_info(int slot, int frame, WORD *ox, WORD *oy, UWORD *w, UWORD *h);
/* Overlay sprite k: image frame of slot with its top left at (x, y) (the caller adds the
 * offsets, as fheroes2's Blit calls do), mirrored if flip; drawn over the battlefield and the
 * units. frame < 0 hides it. */
void bgfx_fx_sprite(int k, int slot, int frame, WORD x, WORD y, BOOL flip);
void bgfx_fx_clip(int k, WORD x0, WORD y0, WORD x1, WORD y1); /* only that part of it (after bgfx_fx_sprite) */
/* Everything of the effects off: overlay sprites, bolt, wave, palette, shake, unit effects
 * (the banks stay). */
void bgfx_fx_clear(void);

/* CalculateSpellPosition: where image frame of slot goes on unit u (top left). */
enum { BGFX_SPOS_CENTRE, BGFX_SPOS_SHIELD, BGFX_SPOS_BLIND, BGFX_SPOS_SKIN, BGFX_SPOS_REDDEATH, BGFX_SPOS_MAGIC08 };
void bgfx_spell_pos(int u, int kind, int slot, int frame, WORD *x, WORD *y);
void bgfx_unit_rect(int u, WORD *x, WORD *y, WORD *w, WORD *h); /* Unit::GetRectPosition */
void bgfx_unit_centre(int u, WORD *x, WORD *y);                 /* Unit::GetCenterPoint */
BOOL bgfx_unit_reflected(int u);
BOOL bgfx_unit_wide(int u);
/* OpponentSprite::GetCastPosition; FALSE if that side has no hero picture. */
BOOL bgfx_cast_pos(int side, WORD *x, WORD *y);
BOOL bgfx_hero_busy(int side); /* the hero animation has not reached its last frame */
ULONG bgfx_time(void);         /* the battle clock, ms */
/* The battle speed (fheroes2 Settings::BattleSpeed, 1..10, 4 the default: the times above):
 * the battle clock runs faster or slower from now on. */
void bgfx_set_speed(int speed);
/* How much moves while nothing happens (the Amiga settings' animation, settings.h ANIMD_*):
 * BGFX_DETAIL_FULL as the original; REDUCED the idle animations half as often and the flags at
 * half speed; LOW no idle animations, the flags still. */
enum { BGFX_DETAIL_FULL, BGFX_DETAIL_REDUCED, BGFX_DETAIL_LOW };
void bgfx_set_detail(int detail);
/* The hex grid on or off in the battle (BgfxScene.grid): the background is drawn again. */
void bgfx_set_grid(BOOL on);
int bgfx_random(int lo, int hi); /* lo..hi, the renderer's own generator (not the battle's) */
/* fheroes2 getLinePoints: points from (x0, y0) to (x1, y1) step pixels apart (both ends
 * included); returns how many (at most max). */
int bgfx_line_points(WORD x0, WORD y0, WORD x1, WORD y1, UWORD step, WORD (*out)[2], int max);
/* GetAngle: degrees * 100 of the line, 90 (up) .. -90 (down), leftward lines mirrored. */
LONG bgfx_angle(WORD x0, WORD y0, WORD x1, WORD y1);

/* Lightning (GenerateLightning / RedrawLightning): a bolt from (x0, y0) to (x1, y1), yellow,
 * shown inside the rectangle given (the bolt grows by widening it); bgfx_bolt_off. */
void bgfx_bolt(WORD x0, WORD y0, WORD x1, WORD y1);
void bgfx_bolt_roi(WORD x0, WORD y0, WORD x1, WORD y1);
void bgfx_bolt_off(void);

/* The good luck rainbow (DrawRainbow) for unit u, coming from the right if from_right; its
 * picture goes to BGFX_FX_RAINBOW. Returns its length in pixels (the animation reveals it in
 * 30 steps: bgfx_rainbow_show), 0 if it could not be made. */
int bgfx_rainbow(int u, BOOL from_right);
void bgfx_rainbow_show(int k, int width); /* overlay sprite k shows the first width pixels */

/* The Death Ripple / Death Wave distortion (CreateDeathWaveEffect): the battlefield picture
 * shifted up by a cosine hill strength pixels high, 38 pixels wide, its right edge at x
 * (0..678); strength 0 turns it off. */
void bgfx_wave(int x, int strength);

/* Palette effects, through the colour registers (fheroes2 ApplyPalette on the whole
 * battlefield): level is the strength. */
enum { BGFX_PAL_NONE, BGFX_PAL_FLASH, BGFX_PAL_WHITEN, BGFX_PAL_RED, BGFX_PAL_DARKRED };
void bgfx_palette_fx(int kind, int level); /* FLASH: table 7; WHITEN: level times table 9;
                                            * RED: PAL::RED; DARKRED: 0..255 towards dark red */
/* The battle screen moved by (dx, dy) (Armageddon's shaking); (0, 0) stops. */
void bgfx_shake(WORD dx, WORD dy);

/* Unit effects (the _spriteInsteadCurrentUnit sprites): the unit stands on its current frame
 * meanwhile. */
enum { BGFX_TINT_RED, BGFX_TINT_GRAY, BGFX_TINT_MIRROR };
void bgfx_unit_tint(int u, int tint, int level); /* Bloodlust, Petrify: tinted copy over it at 0..16 */
void bgfx_unit_fade(int u, int level);           /* the unit seen at 0..16 (summoning) */
/* createRippleEffect (Teleport, Disrupting Ray): rows shifted by amp * (sin + 1), phase in
 * 1/256 turns at the top row, a period of 60 rows; cut: the part hidden from the top, in
 * 1/256 of the picture's height (256: all). */
void bgfx_unit_ripple(int u, int amp, int phase, int cut);
void bgfx_unit_fx_off(int u);
void bgfx_unit_hide_count(int u, BOOL hide);
void bgfx_unit_stone(int u, BOOL on); /* petrified: drawn grey (RedrawTroopSprite SP_STONE) */
/* A mirror image (CAP_MIRRORIMAGE): drawn in PAL::MIRROR_IMAGE; it leaves no corpse, its death
 * sequence ends in a fade-out. */
void bgfx_unit_mirror(int u, BOOL on);
void bgfx_unit_vanish(int u); /* RedrawActionRemoveMirrorImage: fades out and is gone (busy meanwhile) */
void bgfx_unit_shift(int u, int dx, int dy); /* drawn (dx, dy) off its cell: the image sliding out */
/* The troop count bar's colour (GetIndexIndicator): 0 none, 1 good magic, 2 bad, 3 both. */
void bgfx_unit_magic(int u, int kind);
/* Play sequence bseq backwards, then stand (the resurrection: KILL reversed). */
void bgfx_unit_anim_back(int u, int bseq);

/* ---- sieges (RedrawCastle, RedrawCastleMainTower, RedrawCover's bridge) ---- */
void bgfx_siege(const BgfxSiege *st);   /* what the castle looks like now */
void bgfx_catapult_frame(int frame);    /* CATAPULT image 0..9 */
void bgfx_bridge_frame(int frame);      /* the bridge moving: castle image 21..23; -1: by the state */

/* ---- geometry (fheroes2 Battle::Cell / Board) ---- */
int bgfx_cell_at(WORD x, WORD y, UWORD *dir); /* cell under screen point, -1 if none; dir: BGFX_DIR_* */
void bgfx_cell_pos(int cell, WORD *x, WORD *y); /* top left of the cell's 44 x 52 rectangle */

/* Debugging: recompose the whole frame and compare (prints the differences). */
void bgfx_verify(const char *label);
const UBYTE *bgfx_screen(void); /* the chip bitmap on screen (480 lines of 8 x 88 bytes) */

#endif
