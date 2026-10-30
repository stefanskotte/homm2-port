/* The battle screen: plays a battle of the rules engine (src/game/battle.h) on the AGA
 * display with battlegfx.h, the human side by mouse and keyboard, the others by the battle
 * AI, and shows the result. A port of the interaction of fheroes2's Battle::Interface
 * (battle/battle_interface.cpp: HumanBattleTurn, GetBattleCursor, the status texts, the
 * AUTO / SETTINGS / SKIP buttons, the hot keys) and Battle::Arena::DialogBattleSummary
 * (battle_dialogs.cpp; GPL-2.0-or-later).
 *
 * battlescreen_fight() is a FightFn (src/game/fight.h): pass it to fight() with a
 * BattleScreenCtx as ctx.
 *
 * What the caller must provide:
 *   - display_open() done (the engine's display is taken over), and load_install(dir) (the
 *     dialog frame and button sprites come from the asset banks through sprite_id);
 *   - chip RAM: battlescreen_need_chip() bytes, as two blocks of 338 KB (the double
 *     buffered 640x480x8 screen). If it is not there, the battle is resolved by the AI
 *     without the screen (battle_auto) and the function still returns 0 with r filled;
 *     ctx->shown tells which happened;
 *   - fast RAM: ~680 KB for the composites plus the monster banks (~100..400 KB).
 *
 * Display state on return:
 *   - if ctx->restore is set, it is called once the battle is over and the result dialog
 *     closed, while the battle screen is still on: it must hand the display back to the
 *     caller (display_show() with its copper lists, display_palette() with its palette).
 *     Two frames later the battle's chip and fast RAM is freed and the function returns;
 *   - without restore the display is left on a blank copper list (no bitplanes, colour 0
 *     black, no sprites) owned by this module (freed by battlescreen_free()), and the
 *     colour registers hold the battle palette (the palette passed in, as loaded by
 *     bgfx_show). The caller then shows its own lists and palette when ready.
 *   - the pointer sprite (pointer.c) stays where the mouse is (pointer_move was called
 *     with every mouse move); its data is unchanged.
 *   - the window's IDCMP port is drained, the mouse buttons are up.
 *   - text_load() was called again (bgfx_open loads font.bin; same font).
 */
#ifndef H2_BATTLESCREEN_H
#define H2_BATTLESCREEN_H

#include <exec/types.h>

#include "../game/battle.h"

/* Input, as the screen sees it (also what a test hook feeds in). */
enum {
    BS_IN_NONE,
    BS_IN_MOVE,  /* the mouse is at x, y */
    BS_IN_DOWN,  /* left button pressed at x, y */
    BS_IN_UP,    /* left button released at x, y: a click (fheroes2 MouseClickLeft) */
    BS_IN_RIGHT, /* right button pressed at x, y */
    BS_IN_KEY,   /* raw key code (key down) */
    BS_IN_RIGHT_UP /* right button released (ends a right-click information) */
};
typedef struct {
    UBYTE kind;
    UWORD code;
    WORD x, y;
} BsInput;

/* Where the screen is when it calls the hook (once per displayed frame). */
enum {
    BS_PHASE_ANIM,   /* animating a command's events */
    BS_PHASE_TURN,   /* a human unit's turn: waiting for input */
    BS_PHASE_DIALOG, /* a question or message is open */
    BS_PHASE_RESULT, /* the battle result dialog is open */
    BS_PHASE_BOOK,   /* the spell book is open */
    BS_PHASE_HERO,   /* the hero dialog (or the surrender offer) is open */
    BS_PHASE_SPELL,  /* a human turn, choosing the target of a spell */
    BS_PHASE_OPTIONS,/* the battle options dialog is open */
    BS_PHASE_INFO    /* a troop's info window is open */
};

/* Test hook: called every frame; may fill *in with one input event and return 1 (it is
 * handled as if it came from the mouse or keyboard). The hook may also take screenshots
 * (bgfx_freeze stops the battle clock meanwhile). */
typedef int (*BsHookFn)(void *user, const Battle *b, int phase, BsInput *in);

/* The battle options (fheroes2 Dialog::BattleOptions / Battle::DialogBattleSettings: speed,
 * auto spell casting, grid, shadow movement, shadow cursor), changed by the options dialog
 * (the SETTINGS button, O). */
typedef struct {
    UBYTE speed;         /* 1..10, 4 normal (bgfx_set_speed) */
    UBYTE auto_spells;   /* auto combat casts the human heroes' spells (battle_set_auto_spellcast) */
    UBYTE grid;          /* the hex grid */
    UBYTE shadow_move;   /* the cells the current unit can reach shaded */
    UBYTE shadow_cursor; /* the cell under the pointer shaded */
    UBYTE detail;        /* the units' and heroes' idle animations and the flags (bgfx_set_detail);
                          * not in the dialog: the Amiga settings' animation */
} BattleOpts;

typedef struct {
    /* in */
    const char *dir;        /* the installed data (banks, pal.bin, remap.bin, font.bin) */
    const UBYTE *palette;   /* 256 x RGB8 incl. the pointer colours; NULL: pal.bin */
    UBYTE pointer;          /* the pointer sprite is loaded (pointer_load) and shown */
    UBYTE trees;            /* trees near the battle tile (fheroes2: the "trees" backgrounds) */
    UBYTE grid;             /* draw the hex grid (fheroes2 option, on by default) */
    UBYTE auto_combat;      /* human sides are played by the AI from the start */
    UBYTE no_result_dialog; /* do not show the result dialog (the caller shows its own) */
    BYTE castle_race;       /* a siege: R_* of the castle (its pictures); -1: the defender's race */
    void (*restore)(void *user); /* see above; NULL: blank display on return */
    void *restore_user;
    BsHookFn hook;          /* NULL normally */
    void *hook_user;
    BattleOpts *opts;       /* in and out: the options (grid then replaces .grid); NULL: the
                             * defaults (speed 4, everything on but .grid's), not kept */
    /* out */
    UBYTE opts_changed;     /* the options dialog changed *opts */
    UBYTE shown;            /* the battle was shown (else resolved by battle_auto) */
    ULONG commands;         /* commands applied */
    ULONG frames, late;     /* bgfx frames drawn, frames over the 40 ms budget */
    ULONG draw_us, worst_us;/* drawing time of all frames, worst frame */
    ULONG chip_free_before; /* AvailMem(MEMF_CHIP) when called */
    ULONG chip_free_open;   /* ... after bgfx_open */
} BattleScreenCtx;

/* FightFn: fight b to the end, fill r; returns 0 (also when it had to fall back on
 * battle_auto). ctx: a BattleScreenCtx. */
int battlescreen_fight(Battle *b, BattleResult *r, void *ctx);

/* Chip RAM the battle screen allocates (bytes): two 337936-byte screen buffers, copper
 * lists, a null sprite. */
ULONG battlescreen_need_chip(void);
/* Whether that much is free now (two blocks of the size of a screen buffer). */
BOOL battlescreen_chip_ok(void);

/* Free the blank copper list (at program exit). */
void battlescreen_free(void);

/* For tests: the animation running now ("Fireball", "morale+", "luck-", "lichcloud"...) and
 * the battle clock's ms since it began; NULL when none. */
const char *battlescreen_anim(ULONG *ms);
/* For tests, while the options dialog is open: the centre of option slot 0..5 (rows of three:
 * speed, info, auto spells; grid, shadow movement, shadow cursor) or of Okay (6). */
BOOL battlescreen_options_point(int what, WORD *x, WORD *y);
/* For tests, while the spell book is open: where to click for spell. 1: its picture on the
 * pages shown, 2: the page button towards it, 0: it is not in the book. */
int battlescreen_book_point(int spell, WORD *x, WORD *y);

#endif
