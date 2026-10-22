/* hotseattest: hot seat games (several human players) on the original maps (host test tool).
 *
 *   hotseattest [-s seed] [-o oldsave MAPFILE] MAPFILE...
 *
 * Per map that two or more humans can play (mapinfo_hot_seat_ok):
 *  - the setup: mapinfo_hot_seat_humans for 2..6 players, world_load_setup with them: the
 *    kingdoms' control (CONTROL_HUMAN for exactly those), World.human the first, the human
 *    starting funds, and the same random state as the single-player load (the hot seat setup
 *    draws nothing more: the AI's games stay as they were);
 *  - the turn order (world_next_human: the humans by colour, then the computer players);
 *  - a save and its load: the hot seat flag in the header, the kingdoms' control and focus,
 *    the current player (World.human) come back;
 *  - the end of the game (gameover_check_hot_seat): the first human player loses everything
 *    in its turn (LOSS_ALL, the loss dialog, the game goes on; not announced to the others),
 *    the second one then (every human out: the game ends); a computer player out is announced.
 * -o: an older save (version 1 or 2) of MAPFILE must load: one human player, focus 0.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -Isrc/game -o build/host/hotseattest src/game/tools/hotseattest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c
 * Run:
 *   build/host/hotseattest $(find orig -iname '*.mp2' -o -iname '*.mx2') */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../fog.h"
#include "../gameover.h"
#include "../mapinfo.h"
#include "../save.h"
#include "../world.h"

static unsigned long fails, checks;

#define CHECK(cond, ...)                                                                                                     \
    do {                                                                                                                     \
        checks++;                                                                                                            \
        if (!(cond)) {                                                                                                       \
            fails++;                                                                                                         \
            printf("FAIL %s: ", map);                                                                                        \
            printf(__VA_ARGS__);                                                                                             \
            printf("\n");                                                                                                    \
        }                                                                                                                    \
    } while (0)

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc(n > 0 ? (size_t)n : 1);
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) {
        free(d);
        d = NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return d;
}

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n > 4 && toupper((unsigned char)path[n - 2]) == 'X';
}

static void setup_for(const MapInfo *mi, uint8_t humans, WorldSetup *st)
{
    int c;
    memset(st, 0, sizeof *st);
    st->humans = humans;
    st->human = C_NONE;
    for (c = 0; c < 6; c++)
        st->race[c] = (uint8_t)(mapinfo_race(mi, (unsigned)c) < 6 ? mapinfo_race(mi, (unsigned)c) : R_RANDOM);
    st->difficulty = DIFF_HARD; /* humans 5000 gold, computers 10000 */
}

static int lowest(uint8_t m)
{
    int c;
    for (c = 0; c < 6; c++)
        if (m & (1u << c))
            return c;
    return C_NONE;
}

static World w, w1;
static Fog fog;

/* The game over checks of a two-human game: a and b human, one computer player if any. */
static void end_checks(const char *map, int a, int b)
{
    GoCheck g;
    int c, ai = C_NONE;
    for (c = 0; c < 6; c++)
        if (w.kingdoms[c].control == CONTROL_AI && w.kingdoms[c].playing && ai == C_NONE)
            ai = c;
    gameover_check_hot_seat(&w, a, &g, NULL);
    CHECK(!g.end && !g.vanquished, "at the start: cond %lx end %d vanquished %x", (unsigned long)g.cond, g.end, g.vanquished);
    if (ai != C_NONE) {
        gameover_kingdom_lost(&w, ai, NULL);
        gameover_check_hot_seat(&w, a, &g, NULL);
        CHECK(g.vanquished == (1u << ai) && (!g.end || (g.cond & GO_WINS)), "a computer player out: vanquished %x end %d", g.vanquished, g.end);
        if (g.cond & GO_WINS) /* that was the last enemy of the first human (an alliance map) */
            return;
    }
    gameover_kingdom_lost(&w, a, NULL);
    gameover_check_hot_seat(&w, a, &g, NULL);
    CHECK(g.cond == GO_LOSS_ALL && !g.end && g.dialog && !g.vanquished,
          "the first human out in its turn: cond %lx end %d dialog %d vanquished %x", (unsigned long)g.cond, g.end, g.dialog, g.vanquished);
    CHECK(world_next_human(&w, C_NONE) == b, "the turn order without the first human: %d", world_next_human(&w, C_NONE));
    gameover_check_hot_seat(&w, b, &g, NULL);
    if (g.cond & GO_WINS) { /* the last one in the game (or its side): the second human wins */
        CHECK(g.end && g.dialog, "the second human wins: end %d dialog %d", g.end, g.dialog);
        return;
    }
    CHECK(!g.end && !g.vanquished, "the second human's turn: cond %lx end %d vanquished %x", (unsigned long)g.cond, g.end, g.vanquished);
    gameover_kingdom_lost(&w, b, NULL);
    gameover_check_hot_seat(&w, C_NONE, &g, NULL);
    CHECK(g.cond == GO_LOSS_ALL && g.end && !g.dialog && g.vanquished == (1u << b),
          "every human out between the days: cond %lx end %d dialog %d vanquished %x", (unsigned long)g.cond, g.end, g.dialog, g.vanquished);
}

static void run(const char *path, uint32_t seed)
{
    size_t len;
    uint8_t *d = read_file(path, &len), *sv = NULL;
    const char *map = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    MapInfo mi;
    WorldSetup st;
    SaveMapFile mf;
    SaveInfo si;
    uint32_t svlen;
    int n, c, a, b, played = 0;
    if (!d || mapinfo_read(d, len, &mi) != 0) {
        free(d);
        return;
    }
    mi.expansion = (uint8_t)is_pol(path);
    for (n = 6; n >= 2; n--) {
        uint8_t humans;
        if (!mapinfo_hot_seat_ok(&mi, n))
            continue;
        humans = mapinfo_hot_seat_humans(&mi, n);
        CHECK(mapinfo_count(humans) == n, "%d players: %d human colours", n, mapinfo_count(humans));
        setup_for(&mi, humans, &st);
        if (world_load_setup(&w, d, len, mi.expansion, seed, &st) != 0) {
            CHECK(0, "the map does not load");
            break;
        }
        st.humans = 0, st.human = (uint8_t)lowest(humans);
        if (world_load_setup(&w1, d, len, mi.expansion, seed, &st) == 0) {
            CHECK(w1.seed == w.seed && w1.world_seed == w.world_seed && !memcmp(w1.race, w.race, 6),
                  "%d players: the random state differs from the single-player game's", n);
            CHECK(!world_hot_seat(&w1) && world_human_colors(&w1) == (1u << w1.human), "the single-player load: humans %x",
                  world_human_colors(&w1));
            world_free(&w1);
        }
        CHECK(world_human_colors(&w) == humans && world_hot_seat(&w), "%d players: humans %x, expected %x", n, world_human_colors(&w), humans);
        CHECK(w.human == lowest(humans), "%d players: World.human %d", n, w.human);
        for (c = 0; c < 6; c++)
            if (w.kingdoms[c].control != CONTROL_NONE)
                CHECK(w.kingdoms[c].res[RS_GOLD] == ((humans >> c) & 1 ? 5000 : 10000), "%d players: colour %d starts with %ld gold", n, c, (long)w.kingdoms[c].res[RS_GOLD]);
        /* the turn order: every human once, by colour */
        {
            int k = C_NONE, seen = 0;
            while ((k = world_next_human(&w, k)) != C_NONE && seen < 7) {
                CHECK(humans & (1u << k), "the turn order gives colour %d", k);
                seen++;
            }
            CHECK(seen == n, "the turn order has %d humans", seen);
        }
        if (n > 2) {
            world_free(&w);
            continue;
        }
        played = 1;
        a = lowest(humans);
        b = world_next_human(&w, a);
        /* a save in the second player's turn, with focus */
        w.human = (uint8_t)b;
        w.kingdoms[a].focus = 3;
        w.kingdoms[b].focus = -2;
        if (fog_init(&fog, w.map.w, w.map.h, w.human) == 0)
            fog_game_start(&fog, &w);
        mf.name = map, mf.mp2 = d, mf.len = (uint32_t)len, mf.expansion = mi.expansion;
        CHECK(save_write_mem(&w, fog.bits ? &fog : NULL, &mf, &sv, &svlen) == SAVE_OK, "the save");
        if (sv) {
            World *r = malloc(sizeof *r);
            Fog rf;
            CHECK(save_peek(sv, svlen, &si) == SAVE_OK && si.hot_seat, "the save's header: hot seat %d", si.hot_seat);
            if (r && save_read(r, &rf, sv, svlen, d, (uint32_t)len) == SAVE_OK) {
                CHECK(r->human == b && world_human_colors(r) == humans && r->kingdoms[a].focus == 3 && r->kingdoms[b].focus == -2,
                      "loaded: human %d humans %x focus %d %d", r->human, world_human_colors(r), r->kingdoms[a].focus, r->kingdoms[b].focus);
                CHECK(world_next_human(r, r->human) == C_NONE, "loaded in the last human's turn: next %d", world_next_human(r, r->human));
                world_free(r);
                fog_free(&rf);
            } else
                CHECK(0, "the save does not load");
            free(r);
            free(sv);
        }
        fog_free(&fog);
        w.human = (uint8_t)a;
        end_checks(map, a, b);
        world_free(&w);
    }
    if (played)
        printf("%-12s %dx%d: humans may play %x, computers %x: ok\n", map, mi.w, mi.h, mi.humans, mi.computers);
    free(d);
}

/* An older save must load: one human player, no focus. */
static void old_save(const char *save_path, const char *map_path)
{
    size_t len, mlen;
    uint8_t *s = read_file(save_path, &len), *m = read_file(map_path, &mlen);
    const char *map = save_path;
    SaveInfo si;
    World *r = malloc(sizeof *r);
    Fog rf;
    int c;
    if (!s || !m || !r) {
        CHECK(0, "cannot read %s or %s", save_path, map_path);
        return;
    }
    CHECK(save_peek(s, (uint32_t)len, &si) == SAVE_OK && !si.hot_seat, "the old save's header");
    CHECK(save_read(r, &rf, s, (uint32_t)len, m, (uint32_t)mlen) == SAVE_OK, "the old save does not load");
    CHECK(!world_hot_seat(r) && world_human_colors(r) == (1u << r->human), "old save: humans %x human %d", world_human_colors(r), r->human);
    for (c = 0; c < 6; c++)
        CHECK(r->kingdoms[c].focus == 0, "old save: focus %d", r->kingdoms[c].focus);
    printf("old save %s (version %u): day %u, loads\n", save_path, (unsigned)((s[4] << 8) | s[5]), si.day);
    world_free(r);
    fog_free(&rf);
    free(r);
    free(s);
    free(m);
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    int i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-o") && i + 2 < argc) {
            old_save(argv[i + 1], argv[i + 2]);
            i += 2;
        } else
            run(argv[i], seed);
    }
    printf("%lu checks, %lu failures\n", checks, fails);
    return fails ? 1 : 0;
}
