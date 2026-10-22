/* qinfotest: the right-click information of the adventure map (src/game/qinfo.c) on original
 * maps (host test tool).
 *
 *   qinfotest [-s seed] [-v] MAPFILE...
 *
 * For each map, as the first playing colour (its kingdom human, fog as at the start of a game):
 *  - every tile's information (qinfo_map): fogged tiles say "Uncharted Territory", castles give
 *    their castle, heroes their hero, every other text is non-empty, has no unfilled
 *    "%{...}", fits its buffer and wraps into at most 9 lines; the main tile of an object
 *    (qinfo_main_tile) has the object's type;
 *  - Identify Hero: an enemy hero is shown limited, fully once KM_IDENTIFYHERO is set, limited
 *    again the next day (world_new_day); allied and neutral ones always fully;
 *  - Visions: a monster's count is an estimate ("A few\n..."), the exact number once it is
 *    under the viewer's Visions (advspell_visions_mark from a hero next to it), an estimate
 *    again the next day;
 *  - the Crystal Ball: a hero with one sees a monster within 8 tiles exactly, and the right-click
 *    puts the monster under Visions (Kingdom::addMonsterUnderVisionSpell);
 *  - the count texts (formatMonsterCount, SizeString, a garrison with one or more Thieves'
 *    Guilds).
 * Prints a line per map (counts by kind, sample texts with -v) and "FAIL ..." for each failed
 * check; exit status 1 if any failed. The output does not depend on timing.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -Isrc/game -o build/host/qinfotest src/game/tools/qinfotest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "advmap.h"
#include "advspell.h"
#include "fog.h"
#include "herodata.h"
#include "monster.h"
#include "objinfo.h"
#include "qinfo.h"
#include "tilestate.h"

static int fails, verbose;
static const char *map_name;

#define CHECK(c, ...)                                                                                                            \
    do {                                                                                                                         \
        if (!(c)) {                                                                                                              \
            fails++;                                                                                                             \
            printf("FAIL %s: ", map_name);                                                                                       \
            printf(__VA_ARGS__);                                                                                                 \
            printf("\n");                                                                                                        \
        }                                                                                                                        \
    } while (0)

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n > 3 && (path[n - 2] == 'x' || path[n - 2] == 'X');
}

static void oneline(const char *s, char *out, size_t n) /* for printing */
{
    size_t k = 0;
    for (; *s && k + 3 < n; s++)
        if (*s == '\n')
            out[k++] = '|';
        else
            out[k++] = *s;
    out[k] = 0;
}

static void test_texts(void)
{
    char b[32];
    qinfo_count_text(4, 0, 0, 0, 0, b, sizeof b);
    CHECK(!strcmp(b, "Few"), "count text: %s", b);
    qinfo_count_text(1000, 0, 0, 0, 0, b, sizeof b);
    CHECK(!strcmp(b, "Legion"), "count text: %s", b);
    qinfo_count_text(1234, 1, 1, 0, 0, b, sizeof b);
    CHECK(!strcmp(b, "1K"), "count text: %s", b);
    qinfo_count_text(1234, 1, 0, 0, 0, b, sizeof b);
    CHECK(!strcmp(b, "1234"), "count text: %s", b);
    qinfo_count_text(60, 0, 0, 1, 1, b, sizeof b);
    CHECK(!strcmp(b, "???"), "count text: %s", b);
    qinfo_count_text(60, 0, 0, 1, 2, b, sizeof b);
    CHECK(!strcmp(b, "Horde"), "count text: %s", b);
}

static int run(const char *path, uint32_t seed)
{
    static World w;
    Fog fog;
    size_t len;
    uint8_t *d = load_file(path, &len);
    int c, i, t, n, f0 = fails, focus = -1, enemy = -1, ally_ok = 1, kinds[3] = { 0, 0, 0 }, fogged = 0;
    uint8_t viewer;
    QInfo q;
    map_name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    if (world_load(&w, d, len, is_pol(path), seed) != 0) {
        printf("%s: cannot load\n", map_name);
        free(d);
        return 1;
    }
    for (c = 0; c < 6 && !w.kingdoms[c].playing; c++)
        ;
    if (c == 6) {
        printf("== %s: no player\n", map_name);
        world_free(&w);
        free(d);
        return 0;
    }
    viewer = (uint8_t)c;
    w.human = viewer;
    w.kingdoms[viewer].control = CONTROL_HUMAN;
    memset(&fog, 0, sizeof fog);
    if (fog_init(&fog, w.map.w, w.map.h, viewer) != 0) {
        world_free(&w);
        free(d);
        return 1;
    }
    fog_game_start(&fog, &w);
    for (i = 0; i < w.nheroes; i++) {
        if (w.heroes[i].gone)
            continue;
        if (w.heroes[i].color == viewer && focus < 0)
            focus = i;
        else if (w.heroes[i].color < 6 && w.heroes[i].color != viewer && enemy < 0 && !(w.cond.friends[viewer] & (1u << w.heroes[i].color)))
            enemy = i;
        else if (w.heroes[i].color >= 6 || w.heroes[i].color == viewer)
            ally_ok &= qinfo_hero_full(&w, viewer, i);
    }
    CHECK(ally_ok, "own / neutral heroes not fully shown");

    /* every tile */
    n = w.map.w * w.map.h;
    for (t = 0; t < n; t++) {
        int lines = 1;
        const char *s;
        qinfo_map(&w, &fog, viewer, focus, t, &q);
        kinds[q.kind]++;
        if (fog_is(&fog, t, viewer)) {
            fogged++;
            CHECK(q.kind == QI_TILE && !strcmp(q.text, "Uncharted Territory"), "fogged tile %d: %s", t, q.text);
            continue;
        }
        if (q.kind == QI_CASTLE) {
            CHECK(q.index >= 0 && q.index < w.ncastles, "tile %d: castle %d", t, q.index);
            continue;
        }
        if (q.kind == QI_HERO) {
            CHECK(q.index >= 0 && q.index < w.nheroes && w.hero_at[t] == q.index + 1, "tile %d: hero %d", t, q.index);
            continue;
        }
        CHECK(q.text[0] && !strstr(q.text, "%{") && !strstr(q.text, "(null)") && strlen(q.text) < QINFO_TEXT - 1, "tile %d (type %u): '%s'", t,
              w.types[t], q.text);
        for (s = q.text; *s; s++)
            lines += *s == '\n';
        CHECK(lines <= 9, "tile %d: %d lines", t, lines);
        {
            int mt = qinfo_main_tile(&w, t);
            unsigned ty = w.types[t] == OBJ_HERO ? w.heroes[w.hero_at[t] - 1].under : w.types[t];
            CHECK(mt < 0 || mt == t || obj_base_action_type(ty) == (w.types[mt] == OBJ_HERO ? w.heroes[w.hero_at[mt] - 1].under : w.types[mt]),
                  "tile %d: main tile %d", t, mt);
        }
    }
    printf("== %s %dx%d: colour %u, %d tiles: %d fogged, %d castle, %d hero, %d text\n", map_name, w.map.w, w.map.h, viewer, n, fogged,
           kinds[QI_CASTLE], kinds[QI_HERO], kinds[QI_TILE] - fogged);
    if (verbose) { /* one text per object type seen */
        static uint8_t seen[OBJTAB_NTYPES];
        memset(seen, 0, sizeof seen);
        for (t = 0; t < n; t++) {
            char b[QINFO_TEXT + 8];
            unsigned ty = w.types[t];
            if (fog_is(&fog, t, viewer) || ty >= OBJTAB_NTYPES || seen[ty])
                continue;
            seen[ty] = 1;
            qinfo_map(&w, &fog, viewer, focus, t, &q);
            if (q.kind != QI_TILE)
                continue;
            oneline(q.text, b, sizeof b);
            printf("    (%d,%d) %u: %s\n", t % w.map.w, t / w.map.w, ty, b);
        }
    }

    /* Identify Hero */
    if (enemy >= 0) {
        AdvState *a = advmap_of(&w);
        int was = qinfo_hero_full(&w, viewer, enemy);
        a->modes[viewer] |= KM_IDENTIFYHERO;
        CHECK(qinfo_hero_full(&w, viewer, enemy), "identify hero: not fully shown");
        world_new_day(&w);
        CHECK(qinfo_hero_full(&w, viewer, enemy) == was, "identify hero: still on the next day");
        printf("  identify hero: %s (colour %u) %s, then full\n", w.heroes[enemy].name, w.heroes[enemy].color, was ? "full (crystal ball)" : "limited");
    }

    /* Visions and the Crystal Ball */
    if (focus >= 0) {
        Hero *h = &w.heroes[focus];
        int mon = -1, ht = world_index(&w, h->x, h->y);
        for (t = 0; t < n && mon < 0; t++)
            if (w.types[t] == OBJ_MONSTER && !fog_is(&fog, t, viewer) && !qinfo_crystal_ball(&w, viewer, t)) {
                int dx = t % w.map.w - h->x, dy = t / w.map.w - h->y;
                if (dx >= -VISIONS_DISTANCE && dx <= VISIONS_DISTANCE && dy >= -VISIONS_DISTANCE && dy <= VISIONS_DISTANCE)
                    mon = t;
            }
        if (mon >= 0) {
            const TileMeta *m = tilestate_get(&w, mon);
            char want[64], b1[QINFO_TEXT + 8], b2[QINFO_TEXT + 8];
            unsigned id = tilestate_monster(&w, mon, OBJ_MONSTER);
            qinfo_map(&w, &fog, viewer, focus, mon, &q);
            CHECK(strchr(q.text, '\n') != NULL, "visions: the estimate '%s'", q.text);
            oneline(q.text, b1, sizeof b1);
            CHECK(advspell_visions_mark(&w, &fog, focus) > 0 && advmap_vision_has(&w, viewer, mon), "visions: not marked");
            snprintf(want, sizeof want, "%lu ", (unsigned long)(m ? m->m0 : 0));
            qinfo_map(&w, &fog, viewer, focus, mon, &q);
            CHECK(!strncmp(q.text, want, strlen(want)) && !strchr(q.text, '\n'), "visions: '%s'", q.text);
            oneline(q.text, b2, sizeof b2);
            world_new_day(&w);
            qinfo_map(&w, &fog, viewer, focus, mon, &q);
            CHECK(strchr(q.text, '\n') != NULL, "visions: still exact the next day");
            /* the Crystal Ball */
            herostats_add_artifact(&h->st, ART_CRYSTAL_BALL);
            CHECK(qinfo_crystal_ball(&w, viewer, mon), "crystal ball: monster at %d not seen from %d", mon, ht);
            qinfo_map(&w, &fog, viewer, focus, mon, &q);
            CHECK(!strncmp(q.text, want, strlen(want)) && advmap_vision_has(&w, viewer, mon), "crystal ball: '%s'", q.text);
            printf("  visions: %s (%s) -> %s; crystal ball the same\n", monster_info(id)->name, b1, b2);
        } else
            printf("  visions: no monster in sight of %s\n", h->name);
    }
    fog_free(&fog);
    world_free(&w);
    free(d);
    return fails != f0;
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    int i, rc = 0;
    test_texts();
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else
            rc |= run(argv[i], seed);
    }
    printf("%d failed checks\n", fails);
    return rc || fails;
}
