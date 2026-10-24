/* The castle (town) screen: a port of fheroes2's Castle::OpenDialog (castle/castle_dialog.cpp,
 * castle_building.cpp: the town view, its animations, the bottom bar with the garrison and
 * the visiting hero's army, the kingdom's resources), the construction dialog with the heroes
 * for hire (castle_town.cpp Castle::_openConstructionDialog, DialogBuyHero, buildinginfo.cpp
 * BuildingInfo), Dialog::RecruitMonster (dialog/dialog_recruit.cpp), the mage guild
 * (castle_mageguild.cpp, gui/ui_mage_guild.cpp), the tavern (castle_tavern.cpp), the
 * marketplace (dialog/dialog_marketplace.cpp, without the gifts to other kingdoms), the
 * shipyard (dialog/dialog_buyboat.cpp) and the well (castle_well.cpp; all GPL-2.0-or-later),
 * on the 640x480x8 interlaced AGA display, played with the mouse. The visiting hero's portrait
 * opens the hero screen (heroscreen.h): the castle screen lends it its chip RAM meanwhile.
 *
 * Everything is composed by the CPU in fast RAM: the town background, the buildings in
 * fheroes2's drawing order and their animation frames, the bottom bar (kept in its own
 * buffer), dialogs as overlays. Only rectangles that changed are recomposed and copied to
 * one of two chip RAM bitmaps, which are swapped in the copper list.
 *
 * The rules are src/game's: castle_check_build / townrules.h world_castle_build (one building
 * per day, CF_BUILD_TODAY; a new castle's map sprite), castle_recruit, the kingdom's funds,
 * mageguild.h (the guild's spells, the spell book) and townrules.h (heroes for hire, rumours,
 * exchange rates, boats).
 *
 * What the caller must provide:
 *   - display_open() done, load_install(dir) and text_load(dir) done (the message dialogs
 *     use the BUYBUILD / SYSTEM / RESOURCE banks through sprite_id, and font.bin);
 *   - chip RAM: castlescreen_need_chip() bytes, as two blocks of 338 KB. If it is not there,
 *     castlescreen_run returns -1 at once and nothing changes;
 *   - fast RAM: ~0.5 MB for the composite and the bottom bar, plus the town's banks
 *     (~0.4..1 MB) and, while open, the build menu (0.3 MB + 0.25 MB of pictures).
 *
 * Display state on return: as battlescreen.h describes it (ctx->restore is called while the
 * castle screen is still on, then its memory is freed; without restore a blank list). The
 * pointer sprite stays where the mouse is; the IDCMP port is drained. */
#ifndef H2_CASTLESCREEN_H
#define H2_CASTLESCREEN_H

#include <exec/types.h>

#include "../game/world.h"
#include "fscreen.h"

/* Input, as the screen sees it (also what a test hook feeds in). */
enum {
    CS_IN_NONE,
    CS_IN_MOVE,  /* the mouse is at x, y */
    CS_IN_DOWN,  /* left button pressed at x, y */
    CS_IN_UP,    /* left button released at x, y: a click (fheroes2 MouseClickLeft) */
    CS_IN_RIGHT, /* right button pressed at x, y */
    CS_IN_KEY    /* raw key code (key down) */
};
typedef struct {
    UBYTE kind;
    UWORD code;
    WORD x, y;
} CsInput;

/* Where the screen is when it calls the hook (once per displayed frame). */
enum {
    CS_PHASE_TOWN,    /* the town view */
    CS_PHASE_MENU,    /* the construction dialog */
    CS_PHASE_INFO,    /* a building's info / buy dialog */
    CS_PHASE_RECRUIT, /* the recruit dialog */
    CS_PHASE_MESSAGE, /* a message */
    CS_PHASE_GUILD,   /* the mage guild */
    CS_PHASE_MARKET,  /* the marketplace */
    CS_PHASE_WELL     /* the well */
};

typedef int (*CsHookFn)(void *user, int phase, CsInput *in);

typedef struct {
    /* in */
    const char *dir;      /* the installed data */
    const UBYTE *palette; /* 256 x RGB8 incl. the pointer colours */
    UBYTE pointer;        /* the pointer sprite is loaded (pointer_load) and shown */
    World *world;
    int castle;           /* index into world->castles */
    int hero;             /* the visiting hero (world->heroes index), -1 none */
    void (*restore)(void *user);
    void *restore_user;
    CsHookFn hook;        /* NULL normally */
    void *hook_user;
    FsHookFn hero_hook;   /* the visiting hero's screen's (heroscreen.h), NULL normally */
    void *hero_hook_user;
    UBYTE anim_vbl;       /* the buildings' animation: a frame every anim_vbl vertical blanks (10 as
                           * the original), 0 none (nor in the dialogs' pictures) */
    /* out */
    UBYTE built;          /* something was built */
    ULONG recruited;      /* monsters recruited */
    int hired;            /* a hero hired here (world->heroes index; he is the visitor now), -1 none */
    UBYTE hero_changed;   /* the hero screen changed the visitor's army, artifacts or formation */
    int nchanged;         /* map tiles that changed (a new castle's sprite, a boat): redraw them */
    int32_t changed[40];
    ULONG frames, late;   /* frames drawn, frames over the 40 ms budget */
    ULONG draw_us, worst_us;
    ULONG open_us;        /* entry: loading and the first full picture */
    ULONG chip_free_before, chip_used, fast_used; /* AvailMem before; held by the screen at its peak */
} CastleScreenCtx;

/* Run the castle screen until EXIT (or Esc). 0, or -1 when there is not enough memory. */
int castlescreen_run(CastleScreenCtx *ctx);

ULONG castlescreen_need_chip(void);
BOOL castlescreen_chip_ok(void);
void castlescreen_free(void); /* the blank copper list and the banks kept (at program exit) */
/* The town's banks are kept from one visit to the next (until another town is visited): this
 * frees them (at the end of a game). */
void castlescreen_flush(void);

/* For test scripts: screen positions (centres) of what can be clicked. */
BOOL castlescreen_building_pos(int race, ULONG building, WORD *x, WORD *y); /* in the town view */
BOOL castlescreen_menu_pos(ULONG building, WORD *x, WORD *y);             /* in the build menu */
enum { CS_RB_UP, CS_RB_DOWN, CS_RB_MAX, CS_RB_OK, CS_RB_CANCEL };
void castlescreen_recruit_pos(int button, WORD *x, WORD *y);              /* in the recruit dialog */
void castlescreen_exit_pos(WORD *x, WORD *y);
/* The OK button of the open info dialog (valid in CS_PHASE_INFO). */
BOOL castlescreen_dialog_ok_pos(WORD *x, WORD *y);
/* The build menu's heroes for hire (0, 1). */
void castlescreen_hire_pos(int i, WORD *x, WORD *y);
/* The mage guild: a spell scroll (level 1..5, i from 0), its EXIT button. */
void castlescreen_guild_pos(int level, int i, WORD *x, WORD *y);
void castlescreen_guild_exit_pos(WORD *x, WORD *y);
/* The marketplace (valid in CS_PHASE_MARKET): the kingdom's resources (CS_MK_FROM + RS_*),
 * the ones to buy (CS_MK_TO + RS_*), the buttons. */
enum { CS_MK_FROM = 0, CS_MK_TO = 7, CS_MK_LEFT = 14, CS_MK_RIGHT, CS_MK_MAX, CS_MK_TRADE, CS_MK_EXIT };
BOOL castlescreen_market_pos(int what, WORD *x, WORD *y);
/* The well's EXIT button (valid in CS_PHASE_WELL). */
void castlescreen_well_exit_pos(WORD *x, WORD *y);

/* A scripted tour of the town's buildings for the test rig (CsHookFn; user: a CsTour, zeroed,
 * shot set): the mage guild (a spell, the spell book offer if the hero has none), the tavern,
 * the marketplace (a trade), the well, the shipyard, the thieves' guild, the build menu (a hero
 * hired if possible), the castle's other buildings, then EXIT. Every screen and dialog is
 * photographed through shot (label). The buildings must stand; those missing are skipped. */
typedef struct {
    void (*shot)(const char *label);
    int step, wait, frames, nev, iev, sub;
    CsInput ev[4];
} CsTour;
int castlescreen_tour(void *tour, int phase, CsInput *in);

#endif
