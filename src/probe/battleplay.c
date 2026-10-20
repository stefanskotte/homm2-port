/* Battle screen test (src/amiga/battlescreen.c): full battles through battlescreen_fight.
 *   1. "ai":      both sides played by the AI;
 *   2. "human":   the attacker is human, its clicks scripted from the AI's choices through the
 *                 test hook (mouse moves, presses, releases on the cells / the SKIP button),
 *                 so the cursor, status texts and click handling are exercised;
 *   3. "retreat": the human retreats with R and answers the question with Return.
 * Screenshots through the test rig (HOMM2:out/shot.<label>), frame times, chip RAM.
 *
 * usage: battleplay DIR/A [NOSHOTS/S] [MAPCHIP/N KB: leave only that much chip RAM free,
 *        as the adventure map does] [ONLY/N battle 1..3] */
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

unsigned long __stack = 65536;

static BOOL shots = TRUE;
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
    int mode;            /* 1 ai, 2 human, 3 retreat */
    ULONG frame;         /* hook calls */
    int turn_frames;     /* frames into the current phase */
    int last_phase;
    int turns;           /* human turns seen */
    int step;            /* within a turn: 0 move there, 1 press, 2 release */
    WORD tx, ty;
    int dialogs, results;
    BOOL shot_attack, shot_shoot, shot_move;
} Script;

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

static int hook(void *user, const Battle *b, int phase, BsInput *in)
{
    Script *s = (Script *)user;
    s->frame++;
    if (phase != s->last_phase) {
        s->last_phase = phase;
        s->turn_frames = 0;
        s->step = 0;
        if (phase == BS_PHASE_TURN)
            s->turns++;
    }
    s->turn_frames++;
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
    herostats_new(&hero[0], HERO_LORDKILBURN, &seed);
    herostats_new(&hero[1], HERO_THUNDAX, &seed);
    setup.side[0].hero = &hero[0];
    setup.side[0].color = C_BLUE;
    setup.side[0].spread = 1;
    setup.side[0].human = mode != 1;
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
    setup.ground = mode == 2 ? 0x002 : 0x080; /* snow, grass */
    setup.difficulty = 1;
    setup.obstacle_seed = 777u + (uint32_t)mode;
    if ((rc = battle_init(&battle, &setup, &seed, NULL)) != BATTLE_OK) {
        Printf("battle_init: %ld\n", (LONG)rc);
        return 0;
    }
    memset(&c, 0, sizeof c);
    memset(&sc, 0, sizeof sc);
    sc.mode = mode;
    sc.last_phase = -1;
    c.dir = dir;
    c.palette = pal;
    c.pointer = TRUE;
    c.grid = 1;
    c.trees = mode == 3;
    c.hook = hook;
    c.hook_user = &sc;
    prefix = mode == 1 ? "ai-" : mode == 2 ? "human-" : "retreat-";
    t0 = now();
    battlescreen_fight(&battle, &result, &c);
    report(mode == 1 ? "ai" : mode == 2 ? "human" : "retreat", &c, &result, us_since(t0) / 1000);
    Printf("         human turns %ld, dialogs %ld\n", (LONG)sc.turns, (LONG)sc.dialogs);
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
    static const char tmpl[] = "DIR/A,NOSHOTS/S,MAPCHIP/N,ONLY/N";
    LONG args[4] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    const char *dir;
    int rc = RETURN_FAIL, m, only;
    APTR ballast = NULL;
    ULONG ballast_len = 0;

    if (!rda) {
        PrintFault(IoErr(), "battleplay");
        return RETURN_FAIL;
    }
    dir = (const char *)args[0];
    shots = !args[1];
    only = args[3] ? (int)*(LONG *)args[3] : 0;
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
    if (!display_open()) {
        PutStr("battleplay: cannot take over the display\n");
        goto out;
    }
    for (m = 1; m <= 3; m++)
        if (!only || only == m)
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
    pointer_free();
    assets_free();
    timer_close();
    FreeArgs(rda);
    return rc;
}
