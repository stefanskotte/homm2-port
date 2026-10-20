/* Battle screen test: a scene of 5 + 5 units on grass with obstacles and two heroes; idle
 * animation, then a scripted sequence (a walk, a diagonal walk, a melee hit, two shots,
 * a death, a flight), with screenshots through the test rig and timings.
 *
 * usage: battleview DIR/A [NOSHOTS/S] [IDLE/N seconds]
 * Prints the timings to stdout (the autorun sends them to HOMM2:out/bench.txt). */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../amiga/assets.h"
#include "../amiga/battlegfx.h"
#include "../amiga/display.h"
#include "../amiga/pointer.h"
#include "../game/monster.h"

unsigned long __stack = 65536;

static BOOL shots = TRUE, dump;

static BOOL exists(const char *path)
{
    BPTR l = Lock(path, ACCESS_READ);
    if (l)
        UnLock(l);
    return l != 0;
}

/* Ask emu/run.sh for a screenshot and wait until it is taken; the battle clock stands
 * still meanwhile, so the shot shows exactly this frame. */
static void request(const char *label)
{
    char path[64];
    BPTR fh;
    int t;
    strcpy(path, "HOMM2:out/shot.");
    strcat(path, label);
    if ((fh = Open(path, MODE_NEWFILE))) {
        FPuts(fh, "0.3");
        Close(fh);
    }
    strcpy(path, "HOMM2:out/taken.");
    strcat(path, label);
    for (t = 0; t < 600 && !exists(path); t++)
        display_wait_frame();
}

static void shot(const char *label)
{
    char path[64];
    BPTR fh;
    if (!shots)
        return;
    bgfx_freeze(TRUE);
    bgfx_verify(label);
    request(label);
    if (dump) {
        /* a second picture of the same frame, and the chip bitmap itself */
        strcpy(path, label);
        strcat(path, "-b");
        request(path);
        bgfx_verify(label);
        strcpy(path, "HOMM2:out/chip.");
        strcat(path, label);
        if ((fh = Open(path, MODE_NEWFILE))) {
            Write(fh, (APTR)bgfx_screen(), 704 * 480);
            Close(fh);
        }
    }
    bgfx_freeze(FALSE);
}

/* One displayed frame at 25 fps: draw, then wait for the second vertical blank. */
static void frame(void)
{
    bgfx_frame(40);
    display_wait_frame();
}

static void frames(int n)
{
    while (n-- > 0)
        frame();
}

/* Run until the scripted animations are over (at most max frames); shoot a picture
 * after `at` frames if label is set. */
static int until_idle(int max, int at, const char *label)
{
    int n = 0;
    while (n < max && (n == 0 || bgfx_busy())) {
        frame();
        if (label && ++n == at)
            shot(label);
        else if (!label)
            n++;
    }
    return n;
}

/* Run until the animations are over; a picture of the missile's third position. */
static void until_idle_missile(int max, const char *label)
{
    int n = 0, seen = 0;
    while (n++ < max && (n == 1 || bgfx_busy())) {
        frame();
        if (bgfx_missile_flying() && ++seen == 3)
            shot(label);
    }
}

static void report(const char *what)
{
    const BgfxStats *s = bgfx_stats();
    ULONG avg = s->frames ? s->us / s->frames : 0;
    Printf("%-28s frames %4ld, late %3ld; drawing avg %2ld.%ld ms, worst %2ld.%ld ms; rects %ld (%ld Kpx), chip %ld KB, mirrored %ld\n",
           (ULONG)what, s->frames, s->late, avg / 1000, (avg / 100) % 10, s->worst_us / 1000, (s->worst_us / 100) % 10,
           s->rects, s->pixels / 1000, s->chip_bytes / 1024, s->mirrored);
    bgfx_stats_reset();
}

/* Unit indices */
enum { U_PEASANT, U_ARCHER, U_SWORDSMAN, U_CAVALRY, U_PALADIN, U_ORC, U_DRAGON, U_GOBLIN, U_WOLF, U_TROLL, NU };

int main(void)
{
    static const char tmpl[] = "DIR/A,NOSHOTS/S,IDLE/N,DUMP/S";
    LONG args[4] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    static BgfxScene sc;
    static BgfxUnitDesc ud[NU];
    static UBYTE reach[BATTLE_CELLS];
    const char *dir;
    int rc = RETURN_FAIL, i, idle_s;
    ULONG len, t0;
    UBYTE *p;

    if (!rda) {
        PrintFault(IoErr(), "battleview");
        return RETURN_FAIL;
    }
    dir = (const char *)args[0];
    shots = !args[1];
    dump = args[3] != 0;
    idle_s = args[2] ? (int)*(LONG *)args[2] : 6;
    if (!timer_open())
        goto out;
    if (!(p = load_data(dir, "pal.bin", &len, MEMF_ANY)) || len != 768)
        goto out;
    CopyMem(p, pal, 768);
    FreeVec(p);
    pointer_load(dir, pal);
    Printf("chip free %ld KB, fast free %ld KB before\n", AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_FAST) / 1024);
    if (!bgfx_open(dir, pal, TRUE)) {
        PutStr("battleview: bgfx_open failed\n");
        goto out;
    }

    memset(&sc, 0, sizeof sc);
    sc.terrain = BTERRAIN_GRASS;
    sc.grid = 1;
    sc.cell_obj[27] = 0x82; /* COBJ0002 */
    sc.cell_obj[59] = 0x8C; /* COBJ0012 */
    sc.cell_obj[82] = 0x93; /* COBJ0019 */
    sc.cell_obj[17] = 0x88; /* COBJ0008 */
    sc.hero[0].race = 0; /* knight, blue */
    sc.hero[0].colour = 0;
    sc.hero[1].race = 1; /* barbarian, red */
    sc.hero[1].colour = 2;
    {
        static const struct { UWORD mon; BYTE head; UBYTE wide, side; ULONG count; } d[NU] = {
            { MON_PEASANT, 0, 0, 0, 120 },     { MON_ARCHER, 22, 0, 0, 25 },    { MON_SWORDSMAN, 44, 0, 0, 14 },
            { MON_CAVALRY, 67, 1, 0, 8 },      { MON_PALADIN, 88, 0, 0, 3 },    { MON_ORC, 10, 0, 1, 30 },
            { MON_GREEN_DRAGON, 31, 1, 1, 1 }, { MON_GOBLIN, 48, 0, 1, 1500 },  { MON_WOLF, 75, 1, 1, 12 },
            { MON_TROLL, 98, 0, 1, 6 },
        };
        for (i = 0; i < NU; i++) {
            ud[i].monster = d[i].mon;
            ud[i].head = d[i].head;
            ud[i].wide = d[i].wide;
            ud[i].side = d[i].side;
            ud[i].reflect = d[i].side; /* defenders face left */
            ud[i].count = d[i].count;
        }
    }
    t0 = now();
    if (!bgfx_set_scene(&sc, ud, NU))
        PutStr("battleview: some banks are missing\n");
    Printf("scene set up in %ld ms; banks %ld KB; chip free %ld KB, fast free %ld KB\n", us_since(t0) / 1000,
           bgfx_bank_bytes() / 1024, AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_FAST) / 1024);

    if (!display_open()) {
        PutStr("battleview: cannot take over the display\n");
        goto out;
    }
    bgfx_status("Knights vs. Barbarians", "Turn 1");
    bgfx_show();
    frames(3);
    report("first frames (full screen)");

    /* 1. idle */
    shot("idle");
    t0 = now();
    frames(idle_s * 25);
    report("idle");
    Printf("  idle phase: %ld frames in %ld ms\n", (LONG)idle_s * 25, us_since(t0) / 1000);

    /* 2. the swordsman's turn: reachable cells, cursor, contour */
    for (i = 0; i < BATTLE_CELLS; i++) {
        int r = i / BATTLE_COLS, c = i % BATTLE_COLS;
        reach[i] = (UBYTE)(c <= 3 + (r & 1 ? 0 : 0) && r >= 2 && r <= 6 && i != 44 && c >= 0);
    }
    bgfx_shade(reach);
    bgfx_cursor(47);
    bgfx_current(U_SWORDSMAN);
    bgfx_status("Swordsmen's turn", "Move Swordsmen here");
    frames(10);
    shot("select");
    report("select");

    /* 3. walk three cells, then hit the goblin */
    bgfx_shade(NULL);
    bgfx_cursor(-1);
    bgfx_current(-1);
    {
        static const BYTE path[3] = { 45, 46, 47 };
        bgfx_unit_move(U_SWORDSMAN, path, 3);
        until_idle(400, 12, "walk");
    }
    report("walk 3 cells");
    {
        BgfxHit h = { U_GOBLIN, BGFX_HIT_WINCE };
        bgfx_attack(U_SWORDSMAN, U_GOBLIN, FALSE, FALSE, &h, 1);
        bgfx_unit_count(U_GOBLIN, 1488);
        until_idle(400, 7, "melee");
    }
    bgfx_status("The swordsmen do 24 damage.", "");
    report("melee + wince");

    /* 4. the paladin steps diagonally */
    {
        static const BYTE path[2] = { 78, 79 };
        bgfx_unit_move(U_PALADIN, path, 2);
        until_idle(400, 6, "diagonal");
    }
    report("diagonal walk");

    /* 5. the archers shoot the orcs */
    {
        BgfxHit h = { U_ORC, BGFX_HIT_WINCE };
        bgfx_attack(U_ARCHER, U_ORC, TRUE, FALSE, &h, 1);
        bgfx_unit_count(U_ORC, 27);
        until_idle_missile(400, "shoot");
    }
    report("arrow + wince");

    /* 6. the orcs shoot back and kill the peasants */
    {
        BgfxHit h = { U_PEASANT, BGFX_HIT_KILL };
        bgfx_attack(U_ORC, U_PEASANT, TRUE, FALSE, &h, 1);
        until_idle_missile(400, "kill");
    }
    bgfx_status("The orcs do 160 damage.", "120 peasants perish.");
    frames(10);
    shot("dead");
    report("axe + death");

    /* 7. the dragon flies over */
    bgfx_unit_fly(U_DRAGON, 36);
    until_idle(600, 10, "fly");
    report("flight");

    /* 8. idle again with the changed scene */
    frames(idle_s * 25 / 2);
    shot("end");
    report("idle after");

    /* 9. stress: every unit animates at once (wince, then the first idle), twice */
    for (i = 0; i < 2; i++) {
        int u;
        for (u = 0; u < NU; u++)
            if (u != U_PEASANT)
                bgfx_unit_anim(u, i ? BSEQ_IDLE1 : BSEQ_WINCE);
        until_idle(300, 3, i ? NULL : "stress");
    }
    report("stress: 9 units animating");

    /* 10. another battlefield: snow with trees and a central obstacle, picking test */
    memset(&sc, 0, sizeof sc);
    sc.terrain = BTERRAIN_SNOW_TREES;
    sc.covr = 7;
    sc.grid = 1;
    sc.cell_obj[16] = 0x96; /* COBJ0022 */
    sc.cell_obj[83] = 0x9A; /* COBJ0026 */
    sc.hero[0].race = 5;
    sc.hero[0].colour = 1;
    sc.hero[1].race = -1;
    for (i = 0; i < NU; i++)
        ud[i].head = -1;
    ud[0].monster = MON_SKELETON, ud[0].head = 33, ud[0].side = 0, ud[0].reflect = 0, ud[0].count = 40;
    ud[1].monster = MON_GHOST, ud[1].head = 43, ud[1].side = 1, ud[1].reflect = 1, ud[1].count = 9;
    bgfx_set_scene(&sc, ud, 2);
    bgfx_status("Undead", "");
    {
        WORD x, y;
        UWORD dirv;
        int cell;
        bgfx_cell_pos(60, &x, &y);
        cell = bgfx_cell_at((WORD)(x + 22), (WORD)(y + 26), &dirv);
        Printf("picking: centre of cell 60 -> %ld (dir %lx); (%ld,%ld) -> ", (LONG)cell, (ULONG)dirv, (LONG)x, (LONG)y + 3);
        cell = bgfx_cell_at(x, (WORD)(y + 3), &dirv);
        Printf("%ld (dir %lx); (0,0) -> %ld\n", (LONG)cell, (ULONG)dirv, (LONG)bgfx_cell_at(0, 0, NULL));
        bgfx_cursor(60);
    }
    frames(20);
    shot("snow");
    report("second scene");
    rc = RETURN_OK;

out:
    display_show(NULL, NULL);
    display_close();
    bgfx_close();
    pointer_free();
    timer_close();
    FreeArgs(rda);
    return rc;
}
