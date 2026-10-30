/* Battle screen test (src/amiga/battlescreen.c): full battles through battlescreen_fight.
 *   1. "ai":      both sides played by the AI;
 *   2. "human":   the attacker is human, its clicks scripted from the AI's choices through the
 *                 test hook (mouse moves, presses, releases on the cells / the SKIP button),
 *                 so the cursor, status texts and click handling are exercised; on its second
 *                 turn the troop info window of the current unit (click) and of an enemy
 *                 (right-click held), with screenshots;
 *   3. "retreat": the human retreats with R and answers the question with Return.
 *   4. "spells":  (ONLY 4) a Wizard with a full spell book against a Warlock that casts too: the
 *                 hero dialog (and Cast from it), the spell book (its pages, a right-click
 *                 spell description), a spell per round from a list (damage, area, buffs,
 *                 Teleport, mass spells, summoning) with screenshots of the animations, the
 *                 morale and luck animations (+3 / -3 bonuses), the surrender offer (declined).
 *   7.    "spells2": (ONLY 7) the same, from the 9th spell of the list on (one spell a round: a
 *                 battle is too short for the whole list): Mirror Image (Death Ripple next destroys
 *                 the image), on a graveyard (its own obstacles).
 *   8.    "options": (ONLY 8) the human battle of 2 with the battle options dialog (O) on the second
 *                 turn: the speed, grid, shadow movement and shadow cursor clicked, a right-click
 *                 tip, Okay; screenshots of the dialog and of the battlefield after it.
 *   5, 6. "siege": (ONLY 5 / 6) both sides by the AI at a Knight castle (Fortifications, moat,
 *                 turrets, captain) and at a Warlock castle: the castle, the catapult, the towers,
 *                 the bridge, Earthquake, with screenshots; battle_auto's time for the same battle.
 * Screenshots through the test rig (HOMM2:out/shot.<label>), frame times, chip RAM.
 *
 * usage: battleplay DIR/A [NOSHOTS/S] [MAPCHIP/N KB: leave only that much chip RAM free,
 *        as the adventure map does] [ONLY/N battle 1..3] [DETAIL/N the animation: 0 full, 1 reduced,
 *        2 low (BattleOpts.detail, the Amiga settings')] [SYLVAN/S a Sorceress's army (phoenixes,
 *        unicorns, druids, elves, dwarves) against zombies, as on an A4000D]
 *        [FASTLEFT/N KB: leave only that much fast RAM free] [LOG/S the game's log = on] */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../amiga/assets.h"
#include "../amiga/audio.h"
#include "../amiga/battlegfx.h"
#include "../amiga/battlescreen.h"
#include "../amiga/display.h"
#include "../amiga/pointer.h"
#include "../game/battle.h"
#include "../game/herodata.h"
#include "../game/monster.h"
#include "../game/army.h"
#include "../amiga/profile.h"
#include "../game/castle.h"
#include "../game/gamedefs.h"
#include "../game/ground.h"

unsigned long __stack = 65536;

static BOOL shots = TRUE;
static UBYTE detail; /* DETAIL: BattleOpts.detail */
static BOOL sylvan;  /* SYLVAN */
static const char *prefix = "";

static BOOL exists(const char *path)
{
    BPTR l = Lock(path, ACCESS_READ);
    if (l)
        UnLock(l);
    return l != 0;
}

/* Ask emu/run.sh for a screenshot and wait until it is taken; the battle clock stands
 * still meanwhile. */
static void shot(const char *label)
{
    char path[64];
    BPTR fh;
    int t;
    if (!shots)
        return;
    bgfx_freeze(TRUE);
    strcpy(path, "HOMM2:out/shot.");
    strcat(path, prefix);
    strcat(path, label);
    if ((fh = Open(path, MODE_NEWFILE))) {
        FPuts(fh, "0.3");
        Close(fh);
    }
    strcpy(path, "HOMM2:out/taken.");
    strcat(path, prefix);
    strcat(path, label);
    for (t = 0; t < 600 && !exists(path); t++)
        display_wait_frame();
    bgfx_freeze(FALSE);
}

/* ---------------------------------------------------------------- the script */

typedef struct {
    int mode;            /* 1 ai, 2 human, 3 retreat, 4 spells */
    ULONG frame;         /* hook calls */
    int turn_frames;     /* frames into the current phase */
    int last_phase;
    int turns;           /* human turns seen */
    int step;            /* within a turn: 0 move there, 1 press, 2 release */
    WORD tx, ty;
    int dialogs, results;
    BOOL shot_attack, shot_shoot, shot_move;
    /* spells */
    int plan, casting, cstep, casts, popup_done, page_done, hero_done, surrender_done, target_done;
    int tele_src, last_cur, last_round;
    const char *tag;
    int tag_shots, anim_shots;
    char seen[16][16];
    int nseen;
    int ostep, oframes, after_shot; /* options */
    int istep;                      /* human: the troop info window */
} Script;

/* Mode 8: the battle options dialog by script: screenshot, speed, grid, shadow movement, shadow
 * cursor, screenshot, a right-click on auto spells, Okay. */
static int hook_options(Script *s, int phase, BsInput *in)
{
    static const signed char what[] = { -1, 0, 3, 4, 5, -2, -3, 6 };
    WORD x, y;
    if (phase != BS_PHASE_OPTIONS)
        return -1;
    if (++s->oframes < 12 || s->ostep >= (int)sizeof what)
        return 0;
    s->oframes = 0;
    switch (what[s->ostep]) {
    case -1: shot("dialog"); break;
    case -2: shot("changed"); break;
    case -3: /* the tip of auto spell casting (the dialog phase answers it) */
        if (battlescreen_options_point(2, &x, &y))
            in->kind = BS_IN_RIGHT, in->x = x, in->y = y;
        s->ostep++;
        return in->kind != BS_IN_NONE;
    default:
        if (!battlescreen_options_point(what[s->ostep], &x, &y))
            break;
        /* press and release on the slot: two inputs, one per call */
        if (!s->step) {
            in->kind = BS_IN_DOWN, in->x = x, in->y = y;
            s->step = 1;
            s->oframes = 11;
            return 1;
        }
        in->kind = BS_IN_UP, in->x = x, in->y = y;
        s->step = 0;
        s->ostep++;
        return 1;
    }
    s->ostep++;
    return 0;
}

static void cell_point(int cell, unsigned ba, WORD *x, WORD *y)
{
    /* a point inside the triangle of side ba (bgfx cell_dir geometry): 60 % of the way
     * from the centre to the middle of the triangle's outer edge */
    static const struct { UWORD d; WORD x10, y10; } mids[8] = {
        { BA_TOP_LEFT, 55, 75 },     { BA_TOP, 220, 50 },     { BA_TOP_RIGHT, 385, 75 }, { BA_RIGHT, 440, 260 },
        { BA_BOTTOM_RIGHT, 385, 445 }, { BA_BOTTOM, 220, 470 }, { BA_BOTTOM_LEFT, 55, 445 }, { BA_LEFT, 0, 260 },
    };
    WORD cx, cy;
    int i;
    bgfx_cell_pos(cell, &cx, &cy);
    *x = (WORD)(cx + 22);
    *y = (WORD)(cy + 26);
    for (i = 0; i < 8; i++)
        if (mids[i].d == ba) {
            *x = (WORD)(cx + 22 + (mids[i].x10 - 220) * 6 / 100);
            *y = (WORD)(cy + 26 + (mids[i].y10 - 260) * 6 / 100);
        }
}

static unsigned bd_to_ba(unsigned d)
{
    switch (d) {
    case BD_TOP_LEFT: return BA_TOP_LEFT;
    case BD_TOP_RIGHT: return BA_TOP_RIGHT;
    case BD_RIGHT: return BA_RIGHT;
    case BD_BOTTOM_RIGHT: return BA_BOTTOM_RIGHT;
    case BD_BOTTOM_LEFT: return BA_BOTTOM_LEFT;
    case BD_LEFT: return BA_LEFT;
    default: return BA_CENTER;
    }
}

static void skip_button(WORD *x, WORD *y)
{
    WORD bx, by;
    for (by = 479; by > 440; by -= 2)
        for (bx = 639; bx > 500; bx -= 2)
            if (bgfx_button_at(bx, by) == BGFX_BUTTON_SKIP) {
                *x = (WORD)(bx - 10);
                *y = (WORD)(by - 6);
                return;
            }
    *x = 620, *y = 465;
}

/* Where to click for the AI's choice for the current unit; 0: press a key instead (*key). */
static int plan_click(const Battle *b, WORD *x, WORD *y, UWORD *key, int *what)
{
    BattleCommand c;
    *key = 0;
    *what = 0;
    if (battle_ai_command(b, &c) != BATTLE_OK)
        return 0;
    switch (c.type) {
    case BC_MOVE:
        cell_point(c.cell, BA_CENTER, x, y);
        *what = 1;
        return 1;
    case BC_ATTACK:
        if (battle_unit_can_shoot(b, b->cur)) {
            cell_point(b->u[(int)c.target].head, BA_CENTER, x, y);
            *what = 3;
        } else {
            int tcell = c.tcell >= 0 ? c.tcell : b->u[(int)c.target].head;
            int from = c.cell >= 0 ? c.cell : b->u[b->cur].head;
            unsigned d = battle_cell_direction(tcell, from);
            if (battle_cell_distance(tcell, from) != 1 && b->u[b->cur].tail >= 0 && c.cell < 0)
                d = battle_cell_direction(tcell, b->u[b->cur].tail);
            cell_point(tcell, bd_to_ba(d), x, y);
            *what = 2;
        }
        return 1;
    case BC_RETREAT:
        *key = 0x13; /* R */
        return 0;
    default:
        skip_button(x, y);
        *what = 4;
        return 1;
    }
}

static int hook_spells(Script *s, const Battle *b, int phase, BsInput *in);

/* Mode 2, the second human turn: a click on the current unit opens its info window
 * (screenshot "info", Return), then a right-click on an enemy holds the view ("info-right",
 * the button let go). Mode 7 from the eighth turn: the same, the right-click on a unit with
 * spells on it (their icons). -1: the normal script. */
static int hook_info(Script *s, const Battle *b, int phase, BsInput *in)
{
    int i, from = s->mode == 7 ? 8 : 2;
    if (phase == BS_PHASE_INFO) {
        if (s->turn_frames == 8)
            shot(s->istep == 3 ? "info" : "info-right");
        if (s->turn_frames == 12) {
            if (s->istep == 3)
                in->kind = BS_IN_KEY, in->code = 0x44; /* Return: Exit */
            else
                in->kind = BS_IN_RIGHT_UP, in->x = s->tx, in->y = s->ty;
            s->istep++;
            return 1;
        }
        return 0;
    }
    if (phase != BS_PHASE_TURN || s->turns < from || s->istep >= 6)
        return -1;
    if (s->turn_frames < 4)
        return 0;
    s->turn_frames = 0;
    switch (s->istep) {
    case 0:
        cell_point(b->u[b->cur].head, BA_CENTER, &s->tx, &s->ty);
        in->kind = BS_IN_MOVE;
        break;
    case 1:
        in->kind = BS_IN_DOWN;
        break;
    case 2:
        in->kind = BS_IN_UP;
        break;
    case 4:
        for (i = 0; i < b->nunits; i++)
            if (b->u[i].count && b->u[i].head >= 0 &&
                (s->mode == 7 ? (b->u[i].modes & (BU_GOOD_MAGIC | BU_BAD_MAGIC)) != 0 : b->u[i].side == 1))
                break;
        if (i == b->nunits) {
            s->istep = 6;
            return -1;
        }
        cell_point(b->u[i].head, BA_CENTER, &s->tx, &s->ty);
        in->kind = BS_IN_RIGHT;
        break;
    default:
        return 0;
    }
    in->x = s->tx, in->y = s->ty;
    s->istep++;
    return 1;
}

static int hook(void *user, const Battle *b, int phase, BsInput *in)
{
    Script *s = (Script *)user;
    s->frame++;
    if (phase != s->last_phase || (phase == BS_PHASE_TURN && (b->cur != s->last_cur || b->round != s->last_round))) {
        s->last_phase = phase;
        s->last_cur = b->cur;
        s->last_round = b->round;
        s->turn_frames = 0;
        s->step = 0;
        if (phase == BS_PHASE_TURN)
            s->turns++;
    }
    s->turn_frames++;
    if (s->mode == 8) {
        int r = hook_options(s, phase, in);
        if (r >= 0)
            return r;
        if (phase == BS_PHASE_TURN && s->turns == 2 && !s->ostep && s->turn_frames == 2) {
            in->kind = BS_IN_KEY;
            in->code = 0x18; /* O: the battle options */
            return 1;
        }
        if (phase == BS_PHASE_TURN && s->ostep && !s->after_shot && s->turn_frames == 2) {
            s->after_shot = 1;
            shot("after"); /* no grid, no shading */
        }
    } else if (s->mode >= 4 && s->mode != 8) {
        int r = s->mode == 7 ? hook_info(s, b, phase, in) : -1;
        if (r >= 0)
            return r;
        r = hook_spells(s, b, phase, in);
        if (r >= 0)
            return r;
    } else if (s->mode == 2) {
        int r = hook_info(s, b, phase, in);
        if (r >= 0)
            return r;
    }
    switch (phase) {
    case BS_PHASE_ANIM:
        if (s->frame == 20)
            shot("start");
        if (s->mode == 1 && bgfx_missile_flying() && !s->shot_shoot) {
            s->shot_shoot = TRUE;
            shot("missile");
        }
        return 0;
    case BS_PHASE_DIALOG:
    case BS_PHASE_RESULT:
        if (s->turn_frames == 8) {
            if (phase == BS_PHASE_RESULT) {
                if (!s->results++)
                    shot("result");
            } else if (!s->dialogs++)
                shot("dialog");
        }
        if (s->turn_frames == 12) {
            in->kind = BS_IN_KEY;
            in->code = 0x44; /* Return: OK / Yes */
            return 1;
        }
        return 0;
    case BS_PHASE_TURN:
        if (s->mode == 3 && s->turns == 2) {
            if (s->turn_frames == 6) {
                in->kind = BS_IN_KEY;
                in->code = 0x13; /* R */
                return 1;
            }
            return 0;
        }
        if (s->step == 0 && s->turn_frames == 3) {
            UWORD key;
            int what;
            if (s->mode == 2 && s->turns == 3)
                skip_button(&s->tx, &s->ty), what = 4;
            else if (!plan_click(b, &s->tx, &s->ty, &key, &what)) {
                in->kind = BS_IN_KEY;
                in->code = key ? key : 0x40;
                return 1;
            }
            in->kind = BS_IN_MOVE;
            in->x = s->tx;
            in->y = s->ty;
            s->step = 1;
            s->turn_frames = 0;
            /* pictures of the cursor and the status text */
            if (what == 2 && !s->shot_attack)
                s->shot_attack = 2;
            else if (what == 3 && !s->shot_shoot)
                s->shot_shoot = 2;
            else if (what == 1 && !s->shot_move)
                s->shot_move = 2;
            return 1;
        }
        if (s->step == 1 && s->turn_frames == 4) {
            if (s->shot_attack == 2)
                shot("hover-attack"), s->shot_attack = 1;
            if (s->shot_shoot == 2)
                shot("hover-shoot"), s->shot_shoot = 1;
            if (s->shot_move == 2)
                shot("hover-move"), s->shot_move = 1;
            in->kind = BS_IN_DOWN;
            in->x = s->tx;
            in->y = s->ty;
            s->step = 2;
            s->turn_frames = 0;
            return 1;
        }
        if (s->step == 2 && s->turn_frames == 2) {
            in->kind = BS_IN_UP;
            in->x = s->tx;
            in->y = s->ty;
            s->step = 3;
            s->turn_frames = 0;
            return 1;
        }
        if (s->step == 3 && s->turn_frames == 25) { /* the click did nothing: start again */
            s->step = 0;
            s->turn_frames = 0;
        }
        return 0;
    }
    return 0;
}

/* ---------------------------------------------------------------- the spells */

static const int spell_plan[] = {
    SPELL_LIGHTNINGBOLT, SPELL_BLESS, SPELL_FIREBALL, SPELL_CHAINLIGHTNING, SPELL_COLDRAY, SPELL_HASTE,
    SPELL_DISRUPTINGRAY, SPELL_TELEPORT, SPELL_MIRRORIMAGE, SPELL_DEATHRIPPLE, SPELL_COLDRING, SPELL_METEORSHOWER, SPELL_HOLYWORD,
    SPELL_BLOODLUST, SPELL_ELEMENTALSTORM, SPELL_ARROW, SPELL_SHIELD, SPELL_SUMMONEELEMENT, SPELL_MASSHASTE,
    SPELL_ARMAGEDDON, SPELL_STONESKIN, SPELL_CURSE, SPELL_SLOW, SPELL_RESURRECT, SPELL_FIREBLAST,
};
#define NPLAN ((int)(sizeof spell_plan / sizeof *spell_plan))

/* a cell for spell: an enemy (damage, curses), an own unit (blessings), a free cell beside an
 * enemy (Cold Ring), a grave (Resurrect); -1 none */
static int spell_cell(const Battle *b, int sp)
{
    const SpellInfo *si = spell_info((unsigned)sp);
    int c, i, best = -1;
    BOOL friends = (si->flags & SPF_FRIENDS) != 0 || sp == SPELL_TELEPORT;
    if (sp == SPELL_COLDRING) {
        for (i = 0; i < b->nunits; i++) {
            const BattleUnit *u = &b->u[i];
            if (u->side != 1 || !u->count)
                continue;
            for (c = 0; c < BATTLE_CELLS; c++)
                if (b->at[c] < 0 && !b->obj[c] && battle_cell_distance(c, u->head) == 1 && battle_can_cast(b, (unsigned)sp, c))
                    return c;
        }
        return -1;
    }
    for (c = 0; c < BATTLE_CELLS; c++) {
        int o = b->at[c];
        if (!battle_can_cast(b, (unsigned)sp, c))
            continue;
        if (sp == SPELL_RESURRECT) {
            if (o < 0)
                return c;
            continue;
        }
        if (o < 0 || b->u[o].head != c || (b->u[o].side == 0) != friends || (b->u[o].modes & BU_SUMMONED))
            continue;
        if (best < 0 || b->u[o].count > b->u[b->at[best]].count)
            best = c; /* the biggest stack */
    }
    return best;
}

static BOOL seen_tag(Script *s, const char *t)
{
    int i;
    for (i = 0; i < s->nseen; i++)
        if (!strcmp(s->seen[i], t))
            return TRUE;
    if (s->nseen < 16) {
        strncpy(s->seen[s->nseen], t, 15);
        s->seen[s->nseen++][15] = 0;
    }
    return FALSE;
}

static void click(Script *s, BsInput *in, int kind, WORD x, WORD y)
{
    (void)s;
    in->kind = (UBYTE)kind;
    in->x = x;
    in->y = y;
}

static void hero_point(int side, WORD *x, WORD *y)
{
    WORD px, py;
    for (py = 100; py < 300; py += 4)
        for (px = side ? 639 : 0; side ? px > 500 : px < 140; px += side ? -4 : 4)
            if (bgfx_hero_at(px, py) == side) {
                *x = (WORD)(px + (side ? -10 : 10));
                *y = (WORD)(py + 20);
                return;
            }
    *x = side ? 600 : 40, *y = 200;
}

/* The spell scenario's moves; returns -1 to fall back on the normal script. */
static int hook_spells(Script *s, const Battle *b, int phase, BsInput *in)
{
    ULONG ms;
    const char *tag = battlescreen_anim(&ms);
    char label[48];
    /* screenshots of the animations: two per kind of animation */
    if (tag && tag != s->tag) {
        s->tag = tag;
        s->tag_shots = seen_tag(s, tag) ? 2 : 0;
    }
    if (tag && s->tag_shots < 2 && s->anim_shots < 60) {
        static const ULONG at[2] = { 350, 1100 };
        if (ms >= at[s->tag_shots]) {
            int i;
            strcpy(label, "anim-");
            strcat(label, tag);
            for (i = 0; label[i]; i++)
                if (label[i] == ' ' || label[i] == '+' || label[i] == '-')
                    label[i] = label[i] == '+' ? 'P' : label[i] == '-' && i > 4 ? 'M' : label[i] == ' ' ? '_' : label[i];
            strcat(label, s->tag_shots ? "-2" : "-1");
            shot(label);
            s->tag_shots++;
            s->anim_shots++;
        }
    }
    if (!tag)
        s->tag = NULL;
    if (s->mode != 4 && s->mode != 7)
        return -1;
    switch (phase) {
    case BS_PHASE_TURN:
        if (b->u[b->cur].side != 0)
            return -1;
        if (!s->surrender_done && b->round >= 4) {
            if (s->turn_frames == 4) {
                in->kind = BS_IN_KEY;
                in->code = 0x21; /* S */
                s->surrender_done = 1;
                return 1;
            }
            return 0;
        }
        if (b->f[0].cast_this_round || s->plan >= NPLAN) {
            /* a long battle: only the archers fight, the others wait */
            if (b->u[b->cur].monster == MON_ARCHER && s->mode == 4)
                return -1;
            if (s->turn_frames == 3) {
                in->kind = BS_IN_KEY;
                in->code = 0x40; /* Space: skip */
                return 1;
            }
            return 0;
        }
        while (s->plan < NPLAN && !battle_can_cast(b, (unsigned)spell_plan[s->plan], -1))
            s->plan++;
        if (s->plan >= NPLAN)
            return -1;
        if (!(spell_info((unsigned)spell_plan[s->plan])->flags & SPF_NOFOCUS) && spell_cell(b, spell_plan[s->plan]) < 0) {
            s->plan++;
            return 0;
        }
        if (!s->hero_done) {
            /* the first time through the hero dialog: click the hero, Cast Spell there */
            if (s->turn_frames == 4) {
                hero_point(0, &s->tx, &s->ty);
                click(s, in, BS_IN_MOVE, s->tx, s->ty);
                return 1;
            }
            if (s->turn_frames == 7 || s->turn_frames == 9) {
                click(s, in, s->turn_frames == 7 ? BS_IN_DOWN : BS_IN_UP, s->tx, s->ty);
                return 1;
            }
            if (s->turn_frames == 40) /* no dialog came: on with the key */
                s->hero_done = 1;
            return 0;
        }
        if (s->turn_frames == 4) {
            in->kind = BS_IN_KEY;
            in->code = 0x33; /* C */
            s->casting = 1;
            return 1;
        }
        return 0;
    case BS_PHASE_HERO:
        if (s->turn_frames == 6 && !s->hero_done) {
            shot("hero-dialog");
            return 0;
        }
        if (s->turn_frames == 6 && s->surrender_done == 1) {
            shot("surrender");
            s->surrender_done = 2;
            return 0;
        }
        if (s->turn_frames == 9) {
            in->kind = BS_IN_KEY;
            if (!s->hero_done) {
                in->code = 0x33; /* C: Cast Spell */
                s->hero_done = 1;
                s->casting = 1;
            } else
                in->code = 0x45; /* Esc */
            return 1;
        }
        return 0;
    case BS_PHASE_BOOK: {
        WORD x, y;
        int r, sp = s->plan < NPLAN ? spell_plan[s->plan] : SPELL_NONE;
        if (s->turn_frames < 6)
            return 0;
        if (!s->popup_done) {
            if (s->turn_frames == 6)
                shot("book");
            if (s->turn_frames == 8 && battlescreen_book_point(sp, &x, &y) == 1) {
                click(s, in, BS_IN_RIGHT, x, y);
                s->popup_done = 1;
                return 1;
            }
            return 0;
        }
        if (s->popup_done == 1) {
            s->popup_done = 2;
            s->turn_frames = 0;
            return 0;
        }
        if (!s->page_done && s->turn_frames == 8) {
            /* the next page and back */
            WORD bx, by;
            if (battlescreen_book_point(SPELL_SUMMONEELEMENT, &bx, &by) == 2) {
                click(s, in, BS_IN_UP, bx, by);
                s->page_done = 1;
                return 1;
            }
            s->page_done = 3;
        }
        if (s->page_done == 1 && s->turn_frames == 14) {
            shot("book-page2");
            s->page_done = 2;
        }
        if (s->turn_frames % 6 == 0 && (r = battlescreen_book_point(sp, &x, &y)) != 0) {
            click(s, in, s->cstep == 2 ? BS_IN_UP : BS_IN_DOWN, x, y);
            s->cstep = s->cstep == 2 ? 0 : 2;
            if (in->kind == BS_IN_UP && r == 1)
                s->casts++, s->plan++, s->tele_src = -1;
            return 1;
        }
        if (s->turn_frames > 60) { /* not there: close it */
            in->kind = BS_IN_KEY;
            in->code = 0x45;
            s->plan++;
            return 1;
        }
        return 0;
    }
    case BS_PHASE_SPELL: {
        int sp = spell_plan[s->plan - 1], c = -1;
        WORD x, y;
        if (sp == SPELL_TELEPORT && s->tele_src >= 0) {
            /* a free cell in the middle */
            int k;
            for (k = 49; k < 99 && c < 0; k++)
                if (b->at[k] < 0 && !b->obj[k] && b->at[k + 1 < 99 ? k + 1 : k] < 0)
                    c = k;
        } else
            c = spell_cell(b, sp);
        if (c < 0) {
            in->kind = BS_IN_KEY;
            in->code = 0x45; /* Esc: no target after all */
            return 1;
        }
        cell_point(c, BA_CENTER, &x, &y);
        if (s->turn_frames == 3) {
            click(s, in, BS_IN_MOVE, x, y);
            return 1;
        }
        if (s->turn_frames == 6 && !s->target_done) {
            shot("spell-target");
            s->target_done = 1;
        }
        if (s->turn_frames == 8) {
            click(s, in, BS_IN_DOWN, x, y);
            return 1;
        }
        if (s->turn_frames == 10) {
            click(s, in, BS_IN_UP, x, y);
            if (sp == SPELL_TELEPORT && s->tele_src < 0)
                s->tele_src = c, s->turn_frames = 0;
            return 1;
        }
        return 0;
    }
    case BS_PHASE_DIALOG:
        if (s->popup_done == 1 && s->turn_frames == 6) {
            shot("book-popup");
            click(s, in, BS_IN_RIGHT_UP, 0, 0);
            return 1;
        }
        return -1;
    default:
        return -1;
    }
}

/* ---------------------------------------------------------------- the battles */

static void add(Army *a, unsigned mon, unsigned n)
{
    army_add(a, mon, n);
}

static void report(const char *name, const BattleScreenCtx *c, const BattleResult *r, ULONG ms)
{
    ULONG avg = c->frames ? c->draw_us / c->frames : 0;
    Printf("%-8s shown %ld, commands %ld, %ld ms; frames %ld, late %ld; drawing avg %ld.%ld ms, worst %ld.%ld ms\n",
           (ULONG)name, (ULONG)c->shown, c->commands, ms, c->frames, c->late, avg / 1000, (avg / 100) % 10,
           c->worst_us / 1000, (c->worst_us / 100) % 10);
    Printf("         chip free %ld KB before, %ld KB with the battle screen open; winner %ld, res %lx/%lx, exp %ld/%ld\n",
           c->chip_free_before / 1024, c->chip_free_open / 1024, (LONG)(r->winner == 0xFF ? -1 : r->winner),
           (ULONG)r->res[0], (ULONG)r->res[1], r->exp[0], r->exp[1]);
}

static Battle battle;
static BattleResult result;
static BattleSetup setup;
static HeroStats hero[2];

static int run(int mode, const char *dir)
{
    static BattleScreenCtx c;
    static Script sc;
    uint32_t seed = 12345 + (uint32_t)mode * 7;
    ULONG t0;
    int rc;

    memset(&setup, 0, sizeof setup);
    herostats_new(&hero[0], mode == 4 || mode == 7 ? HERO_MYRA : HERO_LORDKILBURN, &seed);
    herostats_new(&hero[1], mode == 4 || mode == 7 ? HERO_ARIE : HERO_THUNDAX, &seed);
    if (mode == 4 || mode == 7) {
        /* a full spell book for the human Wizard, some spells for the Warlock */
        static const int enemy_spells[] = { SPELL_LIGHTNINGBOLT, SPELL_SLOW, SPELL_CURSE, SPELL_BLIND, SPELL_FIREBALL,
                                            SPELL_HASTE, SPELL_BLOODLUST };
        int k;
        herostats_add_artifact(&hero[0], ART_MAGIC_BOOK);
        herostats_add_artifact(&hero[1], ART_MAGIC_BOOK);
        for (k = 0; k < NPLAN; k++)
            hero[0].spells[spell_plan[k] / 32] |= 1u << (spell_plan[k] % 32);
        for (k = 0; k < (int)(sizeof enemy_spells / sizeof *enemy_spells); k++)
            hero[1].spells[enemy_spells[k] / 32] |= 1u << (enemy_spells[k] % 32);
        hero[0].knowledge = 50;
        hero[0].power = 2;
        hero[0].spell_points = 500;
        hero[1].knowledge = 10;
        hero[1].power = 3;
        hero[1].spell_points = 100;
    }
    setup.side[0].hero = &hero[0];
    setup.side[0].color = C_BLUE;
    setup.side[0].spread = 1;
    setup.side[0].human = mode != 1;
    if (mode == 8)
        mode = 2, sc.mode = 8; /* the human battle, with the options */
    setup.side[0].gold = 5000;
    setup.side[0].can_rehire = 1;
    army_clear(&setup.side[0].army);
    add(&setup.side[0].army, MON_ARCHER, 12);
    add(&setup.side[0].army, MON_SWORDSMAN, 10);
    add(&setup.side[0].army, MON_CAVALRY, 5);
    add(&setup.side[0].army, MON_PEASANT, 60);
    add(&setup.side[0].army, MON_PIKEMAN, 12);
    setup.side[1].hero = &hero[1];
    setup.side[1].color = C_RED;
    setup.side[1].spread = 1;
    setup.side[1].can_rehire = 1;
    army_clear(&setup.side[1].army);
    add(&setup.side[1].army, MON_GOBLIN, 40);
    add(&setup.side[1].army, MON_ORC, 12);
    add(&setup.side[1].army, MON_WOLF, 6);
    add(&setup.side[1].army, MON_OGRE, 4);
    if (sylvan) {
        army_clear(&setup.side[0].army);
        add(&setup.side[0].army, MON_DWARF, 8);
        add(&setup.side[0].army, MON_ELF, 6);
        add(&setup.side[0].army, MON_DRUID, 4);
        add(&setup.side[0].army, MON_UNICORN, 3);
        add(&setup.side[0].army, MON_PHOENIX, 2);
        army_clear(&setup.side[1].army);
        add(&setup.side[1].army, MON_ZOMBIE, 7);
        add(&setup.side[1].army, MON_ZOMBIE, 6);
        add(&setup.side[1].army, MON_MUTANT_ZOMBIE, 6);
        add(&setup.side[1].army, MON_ZOMBIE, 6);
    }
    if (mode == 4 || mode == 7) {
        /* bigger armies for a longer battle; undead for Holy Word; morale and luck both ways */
        army_clear(&setup.side[0].army);
        add(&setup.side[0].army, MON_ARCHER, 40);
        add(&setup.side[0].army, MON_TITAN, 15);
        add(&setup.side[0].army, MON_CRUSADER, 30);
        add(&setup.side[0].army, MON_PEASANT, 300);
        add(&setup.side[0].army, MON_VETERAN_PIKEMAN, 60);
        army_clear(&setup.side[1].army);
        add(&setup.side[1].army, MON_IRON_GOLEM, 25);
        add(&setup.side[1].army, MON_ORC, 20);
        add(&setup.side[1].army, MON_SKELETON, 80);
        add(&setup.side[1].army, MON_LICH, 5);
        add(&setup.side[1].army, MON_STEEL_GOLEM, 15);
        setup.side[1].in_castle = 1; /* the Warlock may not run away */
        setup.side[0].morale_bonus = 3;
        setup.side[0].luck_bonus = 3;
        setup.side[1].morale_bonus = -3;
        setup.side[1].luck_bonus = -3;
    }
    if (mode == 5 || mode == 6) {
        /* a siege, the AI on both sides */
        setup.side[0].human = 0;
        setup.siege = 1;
        setup.town = 1;
        setup.castle_race = mode == 5 ? R_KNIGHT : R_WARLOCK;
        setup.castle_buildings = BUILD_CASTLE | BUILD_LEFTTURRET | BUILD_RIGHTTURRET | BUILD_MAGEGUILD1 | BUILD_MAGEGUILD2 |
                                 (mode == 5 ? BUILD_MOAT | BUILD_SPEC | BUILD_CAPTAIN : 0);
        setup.castle_count = 14;
        herostats_add_artifact(&hero[0], ART_MAGIC_BOOK);
        hero[0].spells[SPELL_EARTHQUAKE / 32] |= 1u << (SPELL_EARTHQUAKE % 32);
        hero[0].knowledge = 10;
        hero[0].spell_points = 100;
        army_clear(&setup.side[1].army);
        add(&setup.side[1].army, MON_GOBLIN, 30);
        add(&setup.side[1].army, MON_ORC, 10);
        add(&setup.side[1].army, MON_WOLF, 5);
        if (mode == 6) {
            setup.side[1].hero = NULL; /* the garrison alone */
        }
    }
    setup.ground = mode == 2 ? 0x002 : mode == 4 || mode == 7 ? 0x001 : mode >= 5 ? 0x040 : 0x080; /* snow, desert, dirt, grass */
    if (sylvan)
        setup.ground = G_BEACH; /* the A4000D's battle: CBKGBEAC */
    setup.difficulty = 1;
    setup.obstacle_seed = 777u + (uint32_t)mode;
    setup.graveyard = mode == 7; /* COBJ0000, 0001, 0025 */
    if ((rc = battle_init(&battle, &setup, &seed, NULL)) != BATTLE_OK) {
        Printf("battle_init: %ld\n", (LONG)rc);
        return 0;
    }
    memset(&c, 0, sizeof c);
    {
        int was = sc.mode;
        memset(&sc, 0, sizeof sc);
        sc.mode = was == 8 ? 8 : mode;
    }
    sc.last_phase = -1;
    c.dir = dir;
    c.palette = pal;
    c.pointer = TRUE;
    c.grid = 1;
    c.trees = mode == 3;
    c.hook = hook;
    c.hook_user = &sc;
    if (sc.mode == 8) {
        static BattleOpts o;
        o.speed = 4, o.auto_spells = o.grid = o.shadow_move = o.shadow_cursor = 1;
        o.detail = detail;
        c.opts = &o;
        prefix = "options-";
    }
    else
        prefix = mode == 1 ? "ai-" : mode == 2 ? "human-" : mode == 3 ? "retreat-" : mode == 4 ? "spells-" : mode == 5 ? "siegek-"
                                                                              : mode == 6 ? "siegew-" : "spells2-";
    if (detail && !c.opts) { /* the defaults (battlescreen.c) with less animation */
        static BattleOpts d;
        d.speed = 4, d.auto_spells = d.shadow_move = d.shadow_cursor = 1, d.grid = c.grid;
        d.detail = detail;
        c.opts = &d;
    }
    c.castle_race = (BYTE)(mode == 5 || mode == 6 ? setup.castle_race : -1);
    if (mode == 7) {
        sc.plan = 8; /* Mirror Image on */
        sc.hero_done = 1, sc.popup_done = 2, sc.page_done = 3, sc.surrender_done = 2, sc.target_done = 1;
    }
    if (mode == 5 || mode == 6) {
        /* battle_auto on a copy: the AI's time for the whole siege */
        static Battle copy;
        static BattleResult cr;
        ULONG ta = now();
        int cmds;
        copy = battle;
        cmds = battle_auto(&copy, &cr, NULL, NULL);
        ta = us_since(ta);
        Printf("siege   battle_auto: %ld commands in %ld ms (%ld ms per command), winner %ld\n", (LONG)cmds, ta / 1000,
               cmds ? ta / 1000 / cmds : 0, (LONG)(cr.winner == 0xFF ? -1 : cr.winner));
    }
    t0 = now();
    battlescreen_fight(&battle, &result, &c);
    report(mode == 1 ? "ai" : mode == 2 ? "human" : mode == 3 ? "retreat" : mode == 4 || mode == 7 ? "spells" : "siege", &c, &result,
           us_since(t0) / 1000);
    Printf("         human turns %ld, dialogs %ld\n", (LONG)sc.turns, (LONG)sc.dialogs);
    if (sc.mode == 8)
        Printf("         options: changed %ld, speed %ld, auto spells %ld, grid %ld, shadow movement %ld, shadow cursor %ld; dialog steps %ld\n",
               (LONG)c.opts_changed, (LONG)c.opts->speed, (LONG)c.opts->auto_spells, (LONG)c.opts->grid, (LONG)c.opts->shadow_move,
               (LONG)c.opts->shadow_cursor, (LONG)sc.ostep);
    if (mode >= 4) {
        int k;
        Printf("         spells cast by the human: %ld, animations seen:", (LONG)sc.casts);
        for (k = 0; k < sc.nseen; k++)
            Printf(" %s,", (ULONG)sc.seen[k]);
        Printf("\n         spell points left %ld/%ld; chip free now %ld KB (largest %ld KB), fast free %ld KB\n",
               (LONG)result.spell_points[0], (LONG)result.spell_points[1], AvailMem(MEMF_CHIP) / 1024,
               AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024, AvailMem(MEMF_FAST) / 1024);
    }
    {
        const AudioStats *as = audio_stats();
        Printf("         sound: %ld effects loaded (%ld KB, avg %ld us, worst %ld us), %ld hits, %ld evictions, %ld refused; %ld modules loaded (last %ld ms)\n",
               as->loads, as->load_bytes / 1024, as->loads ? as->load_us / as->loads : 0, as->worst_load_us, as->hits,
               as->evictions, as->refused, as->mod_loads, as->mod_load_us / 1000);
    }
    /* the caller would show its own display now: a blank one is on */
    return 1;
}

int main(void)
{
    static const char tmpl[] = "DIR/A,NOSHOTS/S,MAPCHIP/N,ONLY/N,DETAIL/N,SYLVAN/S,FASTLEFT/N,LOG/S";
    LONG args[8] = { 0 };
    APTR fast_ballast = NULL;
    ULONG fast_ballast_len = 0;
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    const char *dir;
    int rc = RETURN_FAIL, m, only;
    APTR ballast = NULL;
    ULONG ballast_len = 0;

    if (!rda) {
        PrintFault(IoErr(), "battleplay");
        return RETURN_FAIL;
    }
    prof_init();
    stack_paint();
    dir = (const char *)args[0];
    shots = !args[1];
    only = args[3] ? (int)*(LONG *)args[3] : 0;
    detail = (UBYTE)(args[4] ? *(LONG *)args[4] : 0);
    sylvan = args[5] != 0;
    load_log = args[7] != 0; /* the game's log = on: loads, slow frames */
    if (detail)
        Printf("animation detail %ld\n", (LONG)detail);
    if (!timer_open())
        goto out;
    if (!load_install(dir))
        goto out;
    pointer_load(dir, pal);
    /* the sound as the game has it: the effect cache, the music when there is room */
    if (audio_open(dir))
        Printf("sound: effects %ld (cache %ld KB chip), music %ld; chip free %ld KB\n", (ULONG)audio_stats()->sfx,
               audio_stats()->chip_cache / 1024, (ULONG)audio_stats()->music, AvailMem(MEMF_CHIP) / 1024);
    Printf("chip free %ld KB (largest %ld KB), fast free %ld KB at the start; the battle screen needs %ld KB chip\n",
           AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024, AvailMem(MEMF_FAST) / 1024,
           battlescreen_need_chip() / 1024);
    if (args[2]) {
        /* what the adventure map leaves free */
        ULONG want = (ULONG)*(LONG *)args[2] * 1024, avail = AvailMem(MEMF_CHIP);
        if (avail > want && (ballast = AllocMem(ballast_len = avail - want, MEMF_CHIP)))
            Printf("ballast %ld KB: chip free now %ld KB (largest %ld KB), screen fits: %s\n", ballast_len / 1024,
                   AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024,
                   (ULONG)(battlescreen_chip_ok() ? "yes" : "no"));
    }
    if (args[6]) {
        /* what a big map leaves of the fast RAM */
        ULONG want = (ULONG)*(LONG *)args[6] * 1024, avail = AvailMem(MEMF_FAST);
        if (avail > want && (fast_ballast = AllocMem(fast_ballast_len = avail - want, MEMF_FAST)))
            Printf("fast ballast %ld KB: fast free now %ld KB\n", fast_ballast_len / 1024, AvailMem(MEMF_FAST) / 1024);
    }
    if (!display_open()) {
        PutStr("battleplay: cannot take over the display\n");
        goto out;
    }
    for (m = 1; m <= 8; m++)
        if ((!only && m <= 3) || only == m)
            run(m, dir);
    rc = RETURN_OK;

out:
    audio_close();
    display_show(NULL, NULL);
    display_wait_frame();
    display_close();
    battlescreen_free();
    if (ballast)
        FreeMem(ballast, ballast_len);
    if (fast_ballast)
        FreeMem(fast_ballast, fast_ballast_len);
    {
        ULONG ss, su = stack_used(&ss);
        Printf("stack: %ld of %ld bytes used at most\n", su, ss);
    }
    pointer_free();
    assets_free();
    timer_close();
    FreeArgs(rda);
    prof_exit();
    return rc;
}
