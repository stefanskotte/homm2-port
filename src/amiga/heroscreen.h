/* The hero screen and the heroes' meeting: ports of fheroes2's Heroes::OpenDialog
 * (heroes/heroes_dialog.cpp) with Game::OpenHeroesDialog's previous / next / dismiss handling
 * (game/game_startgame.cpp), the indicators (heroes/heroes_indicator.cpp), the skill and
 * artifact bars (gui/skill_bar.cpp, resource/artifact.cpp ArtifactsBar), the army bar
 * (army/army_bar.cpp) with Dialog::ArmySplitTroop (dialog/dialog_selectcount.cpp) and
 * Dialog::ArmyInfo (dialog/dialog_armyinfo.cpp), the adventure spell book (spell/spell_book.cpp
 * SpellBook::Open, read only) and Heroes::MeetingDialog (heroes/heroes_meeting.cpp); all
 * GPL-2.0-or-later. The rules are src/game/heroinfo.h's.
 *
 * Drawn with the original art (the hero step's banks: HEROBKG, HEROEXTG, HSICONS, HSBTNS,
 * SWAPWIN, SWAPBTN, MINISS, ARTFX, VIEWARMY; with PORT*, CREST, PRIMSKIL, SECSKILL, ARTIFACT,
 * STRIP, MONH*, MONS32, BOOK, SPELLS of the other steps) on the fscreen.h full screen.
 *
 * What the caller must provide: as fscreen.h (display_open, text_load, load_install), and the
 * fscreen not open: the screens open it themselves (two chip buffers of 338 KB, fs_chip_ok)
 * and close it with ctx->restore. -1 and nothing changed without the memory. */
#ifndef H2_HEROSCREEN_H
#define H2_HEROSCREEN_H

#include <exec/types.h>

#include "../game/fog.h"
#include "../game/world.h"
#include "fscreen.h"

/* Where the screens are when they call the hook (fscreen.h FsHookFn phases). */
enum {
    HS_PHASE_HERO = 20, /* the hero screen */
    HS_PHASE_MEETING,   /* the meeting screen */
    HS_PHASE_DIALOG,    /* a message or question over either */
    HS_PHASE_ARMYINFO,  /* the monster info window */
    HS_PHASE_SPLIT,     /* the split dialog */
    HS_PHASE_BOOK       /* the spell book */
};

typedef struct {
    /* in */
    const char *dir;      /* the installed data */
    const UBYTE *palette; /* 256 x RGB8 incl. the pointer colours */
    UBYTE pointer;        /* the pointer sprite is loaded (pointer_load) and shown */
    World *world;
    int hero;             /* the hero shown first (out: the one shown last) */
    UBYTE readonly;       /* no changes, no previous / next, no dismiss (fheroes2 readonly) */
    UBYTE no_dismiss;     /* disableDismiss (opened from the meeting) */
    void (*restore)(void *user); /* as fs_close: the caller's display again */
    void *restore_user;
    FsHookFn hook;        /* NULL normally */
    void *hook_user;
    /* out */
    UBYTE dismissed;      /* hero (out) was dismissed: off the map, the caller redraws */
    UBYTE changed;        /* armies, artifacts or the formation changed */
    ULONG open_us, frames;
    ULONG chip_free_before, chip_used, fast_used; /* AvailMem before; held at the peak */
} HeroScreenCtx;

/* The hero screen (Game::OpenHeroesDialog: previous / next through the kingdom's heroes). */
int heroscreen_run(HeroScreenCtx *ctx);
/* Interface::AdventureMap::EventCastSpell's book: SpellBook::Open(hero, Filter::ADVN,
 * canCastSpell = true) for ctx->hero over what the screen shows (the caller opens the fscreen
 * with its picture first, or it starts black). The spells the hero cannot cast now are grey; a
 * click on one says why (advspell_can_cast, fog for Visions). The screen is closed again
 * (ctx->restore). Returns the spell picked (SPELL_*), 0 if none, -1 without the memory. */
int heroscreen_cast_book(HeroScreenCtx *ctx, const Fog *fog);
/* Heroes::MeetingDialog of ctx->hero and other (both the human player's). */
int heroscreen_meeting(HeroScreenCtx *ctx, int other);

/* For test scripts: the centre of what can be clicked on the screen open now. */
enum {
    HP_EXIT, HP_DISMISS, HP_PREV, HP_NEXT,
    HP_PRIMARY,   /* arg: 0..3 */
    HP_MORALE, HP_LUCK, HP_EXPERIENCE, HP_SPELL_POINTS, HP_SPREAD, HP_GROUPED,
    HP_SECONDARY, /* arg: 0..7 */
    HP_ARMY,      /* arg: 0..4; the meeting: 0..4 left, 5..9 right */
    HP_ARTIFACT,  /* arg: 0..13; the meeting: 0..13 left, 14..27 right */
    HP_PORTRAIT,  /* the meeting: arg 0 left, 1 right */
    HP_MOVE_ARMY, /* the meeting's arrows: arg 0 to the right hero, 1 to the left */
    HP_MOVE_ARTIFACTS,
    HP_INFO_EXIT, HP_INFO_DISMISS, HP_INFO_UPGRADE, /* the monster info window */
    HP_SPLIT_OK, HP_SPLIT_CANCEL, HP_SPLIT_UP, HP_SPLIT_DOWN, HP_SPLIT_SLOTS, /* arg: 2..6 */
    HP_BOOK_CLOSE, HP_BOOK_SPELL /* arg: 0..11 on the two pages */
};
BOOL heroscreen_pos(int what, int arg, WORD *x, WORD *y);

#endif
