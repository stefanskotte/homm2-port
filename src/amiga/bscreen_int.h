/* The battle screen's modules among themselves: battlescreen.c (the turn loop, input,
 * dialogs), battlespell.c (the spell, morale and luck animations) and battlebook.c (the spell
 * book, the hero and surrender dialogs). Not for other callers. */
#ifndef H2_BSCREEN_INT_H
#define H2_BSCREEN_INT_H

#include <exec/types.h>

#include "../game/battle.h"
#include "battlescreen.h"
#include "dialog.h"

#define BS_FRAME_MS 40 /* 25 fps: two vertical blanks per frame */

/* raw key codes */
#define BS_K_Q 0x10
#define BS_K_R 0x13
#define BS_K_O 0x18
#define BS_K_A 0x20
#define BS_K_S 0x21
#define BS_K_C 0x33
#define BS_K_SPACE 0x40
#define BS_K_ENTER 0x43
#define BS_K_RETURN 0x44
#define BS_K_ESC 0x45
#define BS_K_RIGHT 0x4E
#define BS_K_LEFT 0x4F

/* battlescreen.c */
extern Battle *bs_bt;
extern BattleScreenCtx *bs_ctx;

/* What bgfx shows of each unit (it lags behind the rules while events are animated). */
typedef struct {
    BYTE head;
    UBYTE reflect, dead, present;
    ULONG count;
} BsVis;
extern BsVis bs_vis[BATTLE_MAX_UNITS];
extern int bs_nvis;

void bs_frame(void);                 /* one displayed frame, the input read, the test hook */
BOOL bs_pop(BsInput *in);
void bs_flush(void);                 /* what was clicked so far does not count */
int bs_set_phase(int phase);         /* returns the previous one */
WORD bs_mouse_x(void);
WORD bs_mouse_y(void);
BOOL bs_rmb(void);                   /* the right button is held */
void bs_frames(int n);               /* n frames of animation (A still turns auto combat off) */
void bs_wait_idle(void);             /* until bgfx is idle */
void bs_status_top(const char *s);
void bs_status_bottom(const char *s); /* only when it changed */
void bs_status_reset(void);          /* the turn loop writes its bottom text again */
void bs_fmt(char *out, int n, const char *f, ...); /* %s, %ld; first letter upper case */
const char *bs_mname(int unit, ULONG count); /* the unit's name for count, lower case */
const char *bs_force_name(int side);
ULONG bs_snd(int id, int pri);       /* sfx_play, 0 if none */
void bs_blow_add(int id);            /* played once with the next blow (each sound once) */
void bs_blow_play(void);
int bs_mon_sound(int unit, int kind); /* kind: BS_SND_* */
enum { BS_SND_ATTK, BS_SND_KILL, BS_SND_MOVE, BS_SND_WNCE, BS_SND_SHOT, BS_SND_TKOF, BS_SND_LAND, BS_SND_EXPL };
int bs_spell_sound(int spell);       /* M82::FromSpell */
void bs_vis_set(int unit);           /* bs_vis[unit] from the rules */
void bs_unit_desc(int unit, void *bgfx_desc); /* a BgfxUnitDesc of the rules' unit */

/* A dialog over the battlefield (dialog.h) until a button is clicked, Return or Esc; with
 * DLG_NO_BUTTONS (right-click information) until the right button is let go. decorate (may
 * be NULL) draws more into the canvas after dialog_render. The overlay shown before (the
 * spell book) comes back afterwards. Returns DLG_BUTTON_*. */
int bs_dialog(const DlgSpec *spec, int phase, void (*decorate)(Dialog *d, void *user), void *user);
int bs_ask(const char *title, const char *body, int buttons);

/* battlebook.c: the battle options (Battle::DialogBattleSettings) over the battlefield; the
 * changes take effect at once (speed, grid, auto spells). TRUE if anything changed. */
BOOL bs_options_dialog(BattleOpts *o);

/* What is being animated, for tests (battlescreen_anim). */
void bs_anim_begin(const char *tag);
void bs_anim_end(void);

/* The overlay the screen shows (bgfx_overlay), remembered so dialogs can come and go over it. */
void bs_overlay(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h);
void bs_overlay_off(void);

/* The castle as the screen shows it (lags behind BattleSiege while events are animated). */
#include "battlegfx.h"
extern BgfxSiege bs_vsiege;
void bs_siege_destroyed(int part); /* BE_DESTROYED: what goes with the part */

/* battlespell.c */
/* The spell group of events from ev->ev[i] (a BE_SPELL) on: the hero's casting, the spell's
 * animation (redrawActionSpellCastPart1), the resisting targets, the damage
 * (redrawActionSpellCastPart2); bs_vis brought up to date. Returns the last event used. */
int bs_animate_spell(const BattleEvents *ev, int i);
void bs_animate_morale(int unit, BOOL good); /* RedrawActionMorale */
void bs_animate_luck(int unit, BOOL good);   /* RedrawActionLuck */
/* The Lich's cloud over the target when its shot lands (_redrawActionWincesKills). */
void bs_lich_cloud(int target);
/* The troop count colours (GetIndexIndicator) and the grey of petrified units, from the
 * rules' unit modes. */
void bs_update_magic(void);
void bs_spell_end(void); /* effect banks freed after a battle */
/* Sieges: one catapult shot (BE_CATAPULT, RedrawActionCatapultPart1/2), a tower's shot
 * (BE_TOWER, RedrawActionTowerPart1/2), the drawbridge (BE_BRIDGE, RedrawBridgeAnimation). */
void bs_animate_catapult(const BattleEvent *e);
void bs_animate_tower(const BattleEvent *e);
void bs_animate_bridge(BOOL down);

/* battlebook.c */
/* ProcessingHeroDialogResult(1): the checks, the spell book (combat spells), the chosen
 * spell's checks. Returns the spell to cast (its target still to be chosen unless it has no
 * focus), SPELL_NONE if none. */
int bs_choose_spell(void);
/* Arena::DialogBattleHero for side's hero: buttons FALSE for the right-click view (until the
 * right button is let go). Returns 0 cancel, 1 cast, 2 retreat, 3 surrender. */
int bs_hero_dialog(int side, BOOL buttons);
/* Dialog::ArmyInfo for battle unit u (alive or in the graveyard): buttons TRUE for the window
 * with its Exit button (a left click on an own unit), FALSE for the right-click view (until
 * the right button is let go). */
void bs_army_info(int u, BOOL buttons);
/* DialogBattleSurrender: the enemy hero's offer; TRUE if accepted. */
BOOL bs_surrender_dialog(int side, ULONG cost);
/* Spell::GetDescription with the hero's figures (getSpellDescription). */
void bs_spell_description(int spell, int side, char *out, int n);
void bs_book_free(void); /* the dialog banks (after a battle) */
void bs_book_reset(void); /* a new battle: the books open on their first page */

#endif
