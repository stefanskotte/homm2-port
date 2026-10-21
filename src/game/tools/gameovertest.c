/* gameovertest: the end of the game on the original maps (host test tool for gameover.c).
 *
 *   gameovertest [-d days] [-s seed] [-b] [-v] MAPFILE...
 *
 * For each map:
 *  1. Its conditions as gameover_init read them (victory / loss type, parameters, alliances,
 *     the heroes named) with fheroes2's descriptions; the town or hero a condition names must
 *     exist, and a fresh game must not be over (gameover_check == GO_NONE).
 *  2. Each condition forced on a fresh load of the map, with what gameover_check must return:
 *     the human player loses everything (LOSS_ALL, the kingdom out, its castles and mines
 *     neutral, its heroes gone); loses its towns and is banished after seven days
 *     (world_new_day; LOSS_ALL without the defeat dialog); a computer player loses everything
 *     (announced as vanquished once, also not again after a save and load); everyone else is
 *     out (WINS_ALL or WINS_SIDE); and as the map has them: the town taken by the human player
 *     (WINS_TOWN) or by a computer player (LOSS_ENEMY_WINS_TOWN if the computer may win so),
 *     the hero defeated (WINS_HERO), the artifact found by either side, the gold gathered by
 *     either side, the town lost (LOSS_TOWN), the hero lost (LOSS_HERO), the time run out.
 *  3. A game played by the computer for every kingdom (the human player's too, as fheroes2's
 *     auto playtest), checked after every hero's move (the AI's stop hook), after every turn and
 *     at the beginning of every day as fheroes2 does, up to `days` days (default 84) or the end:
 *     prints the vanquished kingdoms as they go and the end (day, condition, score).
 * The run is deterministic (fixed seed, -s to change it). Exit status 1 on any FAIL.
 * -b: battles by the battle engine instead of the stand-in; -v: the per-day progress.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -Isrc/game -o build/host/gameovertest src/game/tools/gameovertest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c
 * Run:
 *   find orig -iname '*.mp2' -o -iname '*.mx2' | xargs build/host/gameovertest */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../action.h"
#include "../ai.h"
#include "../fog.h"
#include "../gameover.h"
#include "../mapinfo.h"
#include "../save.h"
#include "../tilestate.h"
#include "../townrules.h"
#include "../world.h"

static int engine, verbose;
static unsigned long fails, checks;
static const char *cur_map;
static const char *const colour_names[6] = { "blue", "green", "red", "yellow", "orange", "purple" };

static void fail(const char *what, long a, long b)
{
    fails++;
    printf("FAIL %s: %s (%ld, %ld)\n", cur_map, what, a, b);
}

static void expect(const char *what, uint32_t got, uint32_t want)
{
    checks++;
    if (got != want)
        fail(what, (long)got, (long)want);
}

static uint8_t *read_map(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d = NULL;
    size_t cap = 0, n = 0, got;
    if (!f)
        return NULL;
    do {
        if (n + 4096 > cap) {
            uint8_t *nd = realloc(d, cap = cap * 2 + 8192);
            if (!nd) {
                free(d);
                fclose(f);
                return NULL;
            }
            d = nd;
        }
        got = fread(d + n, 1, 4096, f);
        n += got;
    } while (got == 4096);
    fclose(f);
    *len = n;
    return d;
}

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n > 4 && toupper((unsigned char)path[n - 2]) == 'X';
}

static const char *cond_name(uint32_t c)
{
    switch (c) {
    case GO_NONE: return "none";
    case GO_WINS_ALL: return "WINS_ALL";
    case GO_WINS_TOWN: return "WINS_TOWN";
    case GO_WINS_HERO: return "WINS_HERO";
    case GO_WINS_ARTIFACT: return "WINS_ARTIFACT";
    case GO_WINS_SIDE: return "WINS_SIDE";
    case GO_WINS_GOLD: return "WINS_GOLD";
    case GO_LOSS_ALL: return "LOSS_ALL";
    case GO_LOSS_TOWN: return "LOSS_TOWN";
    case GO_LOSS_HERO: return "LOSS_HERO";
    case GO_LOSS_TIME: return "LOSS_TIME";
    case GO_LOSS_ENEMY_WINS_TOWN: return "LOSS_ENEMY_WINS_TOWN";
    case GO_LOSS_ENEMY_WINS_ARTIFACT: return "LOSS_ENEMY_WINS_ARTIFACT";
    case GO_LOSS_ENEMY_WINS_GOLD: return "LOSS_ENEMY_WINS_GOLD";
    default: return "?";
    }
}

static const uint8_t *g_map;
static size_t g_len;
static uint32_t g_seed;

static World *fresh(void)
{
    World *w = malloc(sizeof *w);
    if (!w || world_load(w, g_map, g_len, is_pol(cur_map), g_seed) != 0) {
        fail("cannot load", 0, 0);
        free(w);
        return NULL;
    }
    return w;
}

static void done(World *w)
{
    world_free(w);
    free(w);
}

static int castle_at(const World *w, unsigned x, unsigned y)
{
    int k;
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].x == (int)x && w->castles[k].y == (int)y)
            return k;
    return -1;
}

static int hero_by_id(const World *w, unsigned id)
{
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].st.id == id)
            return i;
    return -1;
}

static void give_castle(World *w, int k, uint8_t color)
{
    action_capture(w, world_index(w, w->castles[k].x, w->castles[k].y), color, NULL);
}

/* Everything colour c has gone: its heroes off the map, its castles to `to`. */
static void strip(World *w, int c, uint8_t to)
{
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].color == c)
            world_remove_hero(w, i);
    for (i = 0; i < w->ncastles; i++)
        if (w->castles[i].color == c)
            give_castle(w, i, to);
}

static int first_ai(const World *w)
{
    int c;
    for (c = 0; c < 6; c++)
        if (c != w->human && gameover_in_game(w, c))
            return c;
    return -1;
}

static int first_hero(const World *w, int c)
{
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].color == c)
            return i;
    return -1;
}

/* 1: the map's conditions */
static void describe(void)
{
    World *w = fresh();
    char v[300], l[300];
    uint8_t van = 0xFF;
    int c;
    if (!w)
        return;
    gameover_victory_text(w, v, sizeof v);
    gameover_defeat_text(w, l, sizeof l);
    printf("   victory %u (%s) param %u,%u%s%s; loss %u (%s) param %u,%u\n", w->cond.victory, cond_name(gameover_wins(w) & ~GO_WINS_ALL ? gameover_wins(w) & ~GO_WINS_ALL : GO_WINS_ALL),
           w->cond.vparam[0], w->cond.vparam[1], w->cond.comp_also_wins ? ", the computer too" : "", w->cond.allow_normal ? ", or everyone defeated" : "",
           w->cond.loss, cond_name(gameover_loss(w)), w->cond.lparam[0], w->cond.lparam[1]);
    printf("   \"%s\" / \"%s\"\n", v, l);
    if (gameover_wins(w) & GO_WINS_SIDE) {
        printf("   sides:");
        for (c = 0; c < 6; c++)
            if (w->kingdoms[c].control != CONTROL_NONE)
                printf(" %s=%02x", colour_names[c], w->cond.friends[c]);
        printf("\n");
    }
    if ((gameover_wins(w) & GO_WINS_TOWN) && castle_at(w, w->cond.vparam[0], w->cond.vparam[1]) < 0)
        fail("no castle for WINS_TOWN", w->cond.vparam[0], w->cond.vparam[1]);
    if ((gameover_loss(w) & GO_LOSS_TOWN) && castle_at(w, w->cond.lparam[0], w->cond.lparam[1]) < 0)
        fail("no castle for LOSS_TOWN", w->cond.lparam[0], w->cond.lparam[1]);
    if ((gameover_wins(w) & GO_WINS_HERO) && w->cond.win_hero == HERO_UNKNOWN)
        fail("no hero for WINS_HERO", w->cond.vparam[0], w->cond.vparam[1]);
    if ((gameover_loss(w) & GO_LOSS_HERO) && w->cond.loss_hero == HERO_UNKNOWN)
        fail("no hero for LOSS_HERO", w->cond.lparam[0], w->cond.lparam[1]);
    if (!v[0] || !l[0])
        fail("no description", (long)strlen(v), (long)strlen(l));
    expect("fresh game over", gameover_check(w, &van, NULL), GO_NONE);
    expect("fresh game vanquished", van, 0);
    done(w);
}

static unsigned hk_tiles, hk_heroes;
static void count_tiles(const int32_t *t, int n, void *u) { (void)t, (void)u, hk_tiles += (unsigned)n; }
static void count_hero(int h, void *u) { (void)h, (void)u, hk_heroes++; }

/* 2: each condition forced */
static void forced(void)
{
    GoHooks hk = { count_tiles, count_hero, NULL };
    World *w;
    uint8_t van;
    uint32_t wins, loss;
    char msg[300];
    int h, ai, k, i, d;

    /* the human player loses everything */
    if (!(w = fresh()))
        return;
    h = w->human;
    wins = gameover_wins(w), loss = gameover_loss(w);
    hk_tiles = hk_heroes = 0;
    {
        int nh = kingdom_hero_count(w, (uint8_t)h), owned = 0;
        TileState *s = tilestate_of(w);
        for (i = 0; s && i < s->n; i++)
            owned += s->meta[i].color == h;
        for (i = 0; i < w->nheroes; i++) /* the heroes go; the castles to nobody */
            if (!w->heroes[i].gone && w->heroes[i].color == h)
                world_remove_hero(w, i);
        for (i = 0; i < w->ncastles; i++)
            if (w->castles[i].color == h)
                give_castle(w, i, C_NONE);
        expect("LOSS_ALL", gameover_check(w, &van, &hk), GO_LOSS_ALL);
        expect("LOSS_ALL: still in the game", (uint32_t)gameover_in_game(w, h), 0);
        expect("LOSS_ALL: the human is not announced", van, 0);
        expect("LOSS_ALL: dialog shown", (uint32_t)gameover_show_loss_dialog(w, GO_LOSS_ALL), 1);
        for (i = 0; s && i < s->n; i++)
            if (s->meta[i].color == h)
                fail("LOSS_ALL: an object keeps the colour", s->meta[i].tile, h);
        if (verbose)
            printf("   loss all: %d heroes, %d objects owned before\n", nh, owned);
    }
    done(w);

    /* the towns lost: seven days, then banished */
    if (!(w = fresh()))
        return;
    h = w->human;
    ai = first_ai(w);
    for (i = 0; i < w->ncastles; i++)
        if (w->castles[i].color == h)
            give_castle(w, i, ai >= 0 ? (uint8_t)ai : C_NONE);
    if (first_hero(w, h) < 0 && ai >= 0 && (i = first_hero(w, ai)) >= 0)
        w->heroes[i].color = (uint8_t)h; /* no hero to go on with: one changes sides */
    if (loss & GO_LOSS_TOWN) {
        if (verbose)
            printf("   banishment: a town to keep\n");
    } else if (first_hero(w, h) >= 0) {
        gameover_set_hooks(&hk);
        for (d = 0; d < 9 && gameover_in_game(w, h); d++) {
            expect("banishment: early end", gameover_check(w, &van, &hk), (gameover_loss(w) & GO_LOSS_TIME) && w->day > w->cond.lparam[0] ? GO_LOSS_TIME : GO_NONE);
            world_new_day(w);
        }
        gameover_set_hooks(NULL);
        expect("banished after 8 new days", (uint32_t)d, 8);
        expect("banished: LOSS_ALL", gameover_check(w, &van, &hk), GO_LOSS_ALL);
        expect("banished: no dialog", (uint32_t)gameover_show_loss_dialog(w, GO_LOSS_ALL), 0);
        expect("banished: heroes left", (uint32_t)kingdom_hero_count(w, (uint8_t)h), 0);
    } else if (verbose)
        printf("   banishment: no hero to test with\n");
    done(w);

    /* a computer player is out, announced once, not again after a save and load */
    if (!(w = fresh()))
        return;
    h = w->human;
    if ((ai = first_ai(w)) >= 0) {
        uint8_t *buf = NULL;
        uint32_t blen = 0;
        SaveMapFile mf;
        World *x = malloc(sizeof *x);
        strip(w, ai, C_NONE);
        gameover_check(w, &van, &hk);
        expect("AI out: vanquished", van, 1u << ai);
        gameover_check(w, &van, &hk);
        expect("AI out: announced again", van, 0);
        mf.name = cur_map, mf.mp2 = g_map, mf.len = (uint32_t)g_len, mf.expansion = is_pol(cur_map);
        if (x && save_write_mem(w, NULL, &mf, &buf, &blen) == SAVE_OK && save_read(x, NULL, buf, blen, g_map, (uint32_t)g_len) == SAVE_OK) {
            gameover_check(x, &van, NULL);
            expect("AI out: announced after load", van, 0);
            expect("AI out: colours after load", x->cond.colors, w->cond.colors);
            world_free(x);
        } else
            fail("save / load", 0, 0);
        free(x);
        free(buf);
    }
    done(w);

    /* everyone else is out */
    if (!(w = fresh()))
        return;
    h = w->human;
    for (i = 0; i < 6; i++)
        if (i != h && gameover_in_game(w, i) && !(w->cond.friends[h] & (1u << i)))
            strip(w, i, C_NONE);
    if (wins & GO_WINS_SIDE)
        expect("everyone out: WINS_SIDE", gameover_check(w, &van, NULL), GO_WINS_SIDE);
    else if (wins & GO_WINS_ALL)
        expect("everyone out: WINS_ALL", gameover_check(w, &van, NULL), GO_WINS_ALL);
    else { /* other conditions may be met on the way (the hero to defeat is gone) */
        uint32_t got = gameover_check(w, &van, NULL);
        expect("everyone out: not a defeat", got & GO_LOSS, 0);
    }
    done(w);

    /* the town */
    if ((wins & GO_WINS_TOWN) && (w = fresh())) {
        h = w->human;
        k = castle_at(w, w->cond.vparam[0], w->cond.vparam[1]);
        if (k >= 0) {
            give_castle(w, k, (uint8_t)h);
            expect("WINS_TOWN", gameover_check(w, &van, NULL), GO_WINS_TOWN);
            gameover_win_message(w, GO_WINS_TOWN, msg, sizeof msg);
            if (verbose)
                printf("   \"%s\"\n", msg);
            if ((ai = first_ai(w)) >= 0) {
                give_castle(w, k, (uint8_t)ai);
                expect("town to the computer", gameover_check(w, &van, NULL), w->cond.comp_also_wins ? GO_LOSS_ENEMY_WINS_TOWN : GO_NONE);
            }
        }
        done(w);
    }
    /* the hero */
    if ((wins & GO_WINS_HERO) && (w = fresh())) {
        if ((i = hero_by_id(w, w->cond.win_hero)) >= 0) {
            world_remove_hero(w, i);
            expect("WINS_HERO", gameover_check(w, &van, NULL), GO_WINS_HERO);
        }
        done(w);
    }
    /* the artifact */
    if ((wins & GO_WINS_ARTIFACT) && (w = fresh())) {
        unsigned art = w->cond.vparam[0] ? w->cond.vparam[0] : ART_ULTIMATE_CROWN;
        h = w->human;
        if ((i = first_hero(w, h)) >= 0) {
            herostats_add_artifact(&w->heroes[i].st, art);
            expect("WINS_ARTIFACT", gameover_check(w, &van, NULL), GO_WINS_ARTIFACT);
            gameover_win_message(w, GO_WINS_ARTIFACT, msg, sizeof msg);
            if (verbose)
                printf("   \"%s\"\n", msg);
        }
        done(w);
        if ((w = fresh())) {
            if ((ai = first_ai(w)) >= 0 && (i = first_hero(w, ai)) >= 0) {
                herostats_add_artifact(&w->heroes[i].st, art);
                expect("artifact to the computer", gameover_check(w, &van, NULL), GO_LOSS_ENEMY_WINS_ARTIFACT);
            }
            done(w);
        }
    }
    /* the gold */
    if ((wins & GO_WINS_GOLD) && (w = fresh())) {
        h = w->human;
        w->kingdoms[h].res[RS_GOLD] = (int32_t)w->cond.vparam[0] * 1000;
        expect("WINS_GOLD", gameover_check(w, &van, NULL), GO_WINS_GOLD);
        w->kingdoms[h].res[RS_GOLD] = 0;
        if ((ai = first_ai(w)) >= 0) {
            w->kingdoms[ai].res[RS_GOLD] = (int32_t)w->cond.vparam[0] * 1000;
            expect("gold of the computer", gameover_check(w, &van, NULL), w->cond.comp_also_wins ? GO_LOSS_ENEMY_WINS_GOLD : GO_NONE);
        }
        done(w);
    }
    /* the town to keep */
    if ((loss & GO_LOSS_TOWN) && (w = fresh())) {
        k = castle_at(w, w->cond.lparam[0], w->cond.lparam[1]);
        if (k >= 0) {
            if (w->castles[k].color != w->human)
                fail("LOSS_TOWN: not the human player's town", w->castles[k].color, w->human);
            give_castle(w, k, (ai = first_ai(w)) >= 0 ? (uint8_t)ai : C_NONE);
            /* with nothing else left the kingdom is out first */
            expect("LOSS_TOWN", gameover_check(w, &van, NULL), gameover_in_game(w, w->human) ? GO_LOSS_TOWN : GO_LOSS_ALL);
        }
        done(w);
    }
    /* the hero to keep */
    if ((loss & GO_LOSS_HERO) && (w = fresh())) {
        if ((i = hero_by_id(w, w->cond.loss_hero)) >= 0) {
            if (!(w->cond.friends[w->human] & (1u << w->heroes[i].color)))
                fail("LOSS_HERO: not the human side's hero", w->heroes[i].color, w->human);
            world_remove_hero(w, i);
            expect("LOSS_HERO", gameover_check(w, &van, NULL), gameover_in_game(w, w->human) ? GO_LOSS_HERO : GO_LOSS_ALL);
        }
        done(w);
    }
    /* the time */
    if ((loss & GO_LOSS_TIME) && (w = fresh())) {
        w->day = w->cond.lparam[0];
        expect("LOSS_TIME on the last day", gameover_check(w, &van, NULL), GO_NONE);
        w->day++;
        expect("LOSS_TIME", gameover_check(w, &van, NULL), GO_LOSS_TIME);
        done(w);
    }
}

/* 3: the computer plays every kingdom */
static World *pw;
static uint32_t play_result;
static uint8_t play_vanquished;
static unsigned stop_calls;

static int stop_hook(World *w, void *user)
{
    uint8_t van;
    (void)user;
    stop_calls++;
    play_result = gameover_check(w, &van, NULL);
    play_vanquished |= van;
    return play_result != GO_NONE;
}

static void report_vanquished(unsigned day)
{
    int c;
    for (c = 0; c < 6; c++)
        if (play_vanquished & (1u << c))
            printf("   day %u: %s player has been vanquished!\n", day, colour_names[c]);
    play_vanquished = 0;
}

static void play(unsigned days)
{
    Fog fog;
    AiHooks hk;
    unsigned day = 0;
    int c;
    char msg[300];
    if (!(pw = fresh()))
        return;
    for (c = 0; c < 6; c++)
        if (pw->kingdoms[c].control != CONTROL_NONE)
            pw->kingdoms[c].control = CONTROL_AI; /* the human player under AI control */
    if (fog_init(&fog, pw->map.w, pw->map.h, pw->human) != 0) {
        done(pw);
        return;
    }
    fog_game_start(&fog, pw);
    memset(&hk, 0, sizeof hk);
    hk.fog = &fog;
    hk.stop = stop_hook;
    if (engine)
        hk.battle = ai_battle_engine;
    play_result = GO_NONE;
    play_vanquished = 0;
    stop_calls = 0;
    while (play_result == GO_NONE && pw->day <= days) {
        uint8_t van;
        day = pw->day;
        /* the beginning of the day */
        play_result = gameover_check(pw, &van, NULL);
        play_vanquished |= van;
        report_vanquished(day);
        for (c = 0; c < 6 && play_result == GO_NONE; c++) {
            if (!gameover_in_game(pw, c))
                continue;
            ai_kingdom_turn(pw, (uint8_t)c, &hk);
            if (play_result == GO_NONE) { /* after each player's turn */
                play_result = gameover_check(pw, &van, NULL);
                play_vanquished |= van;
            }
            report_vanquished(day);
        }
        if (verbose && play_result == GO_NONE)
            printf("   day %u: %d kingdoms in the game\n", day, mapinfo_count(pw->cond.colors));
        if (play_result == GO_NONE)
            world_new_day(pw);
    }
    if (play_result & GO_WINS)
        gameover_win_message(pw, play_result, msg, sizeof msg);
    else
        gameover_loss_message(pw, play_result, msg, sizeof msg);
    {
        char *p;
        for (p = msg; *p; p++)
            if (*p == '\n')
                *p = ' ';
    }
    if (play_result == GO_NONE)
        printf("   played %u days: not over (%d kingdoms left), %u checks by the AI\n", days, mapinfo_count(pw->cond.colors), stop_calls);
    else
        printf("   played: over on day %u: %s%s%s%s; score %u (rating %u%%, factor %u), %u checks by the AI\n", day, cond_name(play_result),
               msg[0] ? " \"" : "", msg, msg[0] ? "\"" : "", gameover_score(pw), gameover_rating(pw), gameover_score_factor(pw), stop_calls);
    ai_release();
    fog_free(&fog);
    done(pw);
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    unsigned days = 84;
    int i, n = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-d") && i + 1 < argc)
            days = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-b"))
            engine = 1;
        else if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else {
            size_t len;
            uint8_t *d = read_map(argv[i], &len);
            MapInfo mi;
            cur_map = argv[i];
            if (!d || mapinfo_read(d, len, &mi) != 0) {
                printf("== %s: not a playable map\n", argv[i]);
                free(d);
                continue;
            }
            g_map = d, g_len = len, g_seed = seed;
            printf("== %s \"%s\"\n", argv[i], mi.name);
            describe();
            forced();
            play(days);
            free(d);
            n++;
        }
    }
    printf("%d maps, %lu checks, %lu failures\n", n, checks, fails);
    return fails ? 1 : 0;
}
