/* savetest: saved games restore a game exactly (host test tool for src/game/save.c).
 *
 *   savetest [-n days] [-m days] [-s seed] [-b] [-v] [-w file | -c file] MAPFILE...
 *
 * For each map: loads it (world_load), makes every kingdom a computer player and starts the fog
 * as aitest does, plays `n` days (default 10; every playing kingdom takes its AI turn, then
 * world_new_day), saves (save_write_mem, which loads the map again to compare with), then:
 *  - save_write_ref with a reference World the test keeps gives the same bytes;
 *  - the original game continues `m` more days (default 10); after each day the test records a
 *    hash of the whole state (map tiles and parts, pass / types / hero_at, fog bits and
 *    directions, tile metadata and visit lists, the save bytes) and the serialized state;
 *  - the save is loaded into a fresh World and Fog (save_read; the AI's caches are dropped);
 *    right after loading its state hash must equal the original's at the moment of the save, and
 *    saving it again must give the same bytes (save -> load -> save);
 *  - the loaded game plays the same `m` days: after each day its hash and serialized state must
 *    equal the original's of that day.
 * Also checks that the save is rejected with another map file (SAVE_ERR_MAP), that a damaged
 * byte is caught (SAVE_ERR_CRC) and that save_peek reads the header. Prints the save sizes.
 * -b: battles by the battle engine (ai_battle_engine) instead of the stand-in.
 * -w file: also write the (first) save to file; -c file: the save must equal file's bytes
 * (a save written by the host build must come out the same from the Amiga build under vamos:
 * same play, same bytes on both endiannesses).
 * The sizes of the saved structures are checked against the ones save.c was written for, so a
 * new field in World, Hero, HeroStats, Castle, Kingdom, TileMeta or Fog shows up here.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -o build/host/savetest src/game/tools/savetest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c
 * With the sanitizers:
 *   cc -std=c99 -Wall -Wextra -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined \
 *      -o build/host/savetest-asan src/game/tools/savetest.c src/game/ *.c src/conv/mp2.c src/conv/io.c
 * Run:
 *   find orig -iname '*.mp2' -print0 | xargs -0 build/host/savetest
 * The Amiga build, compared with the host's save under vamos:
 *   tools/m68k-gcc m68k-amigaos-gcc -noixemul -m68030 -msoft-float -O2 -Wall -o build/hd/savetest \
 *      src/game/tools/savetest.c src/game/ *.c src/conv/mp2.c src/conv/io.c
 *   build/host/savetest -n 5 -m 3 -w build/host/save.bin orig/gog/MAPS/BELTWAY.MP2
 *   vamos -s 256 build/hd/savetest -n 5 -m 3 -c build/host/save.bin orig/gog/MAPS/BELTWAY.MP2 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ai.h"
#include "../fog.h"
#include "../save.h"
#include "../tilestate.h"
#include "../world.h"

static int engine, verbose;
static const char *write_path, *compare_path; /* -w / -c */
static unsigned long fails;
static unsigned long total_saves, total_bytes, max_bytes;
static const char *max_map;

static void fail(const char *map, const char *what, long a, long b)
{
    fails++;
    printf("FAIL %s: %s (%ld, %ld)\n", map, what, a, b);
}

static uint8_t *read_file(const char *path, size_t *len)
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

/* ---- state hash: everything per tile, independent of save.c ---- */

typedef struct {
    uint32_t h;
} Hash;

static void hb(Hash *h, const void *p, size_t n)
{
    const uint8_t *b = p;
    size_t i;
    for (i = 0; i < n; i++)
        h->h = (h->h ^ b[i]) * 16777619u;
}

static void hu(Hash *h, uint32_t v)
{
    uint8_t b[4];
    b[0] = (uint8_t)(v >> 24), b[1] = (uint8_t)(v >> 16), b[2] = (uint8_t)(v >> 8), b[3] = (uint8_t)v;
    hb(h, b, 4);
}

static uint32_t state_hash(const World *w, const Fog *f, const uint8_t *save, uint32_t save_len)
{
    Hash h;
    int n = w->map.w * w->map.h, i, k;
    const TileState *s = tilestate_of(w);
    h.h = 2166136261u;
    for (i = 0; i < n; i++) {
        const MapTile *t = &w->map.tiles[i];
        hu(&h, t->terrain), hu(&h, t->terrain_flags), hu(&h, t->object_type), hu(&h, t->quantity), hu(&h, t->num_parts);
        for (k = 0; k < t->num_parts; k++) {
            const MapPart *p = &w->map.parts[t->first_part + k];
            hu(&h, p->icn_type), hu(&h, p->index), hu(&h, p->layer), hu(&h, p->animated), hu(&h, p->uid);
        }
        hu(&h, w->pass[i]), hu(&h, w->types[i]), hu(&h, (uint32_t)w->hero_at[i]);
        hu(&h, f->bits[i]), hu(&h, f->dir[i]);
    }
    hu(&h, f->view);
    if (s) {
        hu(&h, (uint32_t)s->n);
        for (k = 0; k < s->n; k++) {
            const TileMeta *t = &s->meta[k];
            hu(&h, (uint32_t)t->tile), hu(&h, t->type), hu(&h, t->color), hu(&h, t->m2), hu(&h, t->m0), hu(&h, t->m1);
        }
        for (k = 0; k < HERO_COUNT + 6; k++) {
            const VisitList *l = k < HERO_COUNT ? &s->hero_visits[k] : &s->kingdom_visits[k - HERO_COUNT];
            hu(&h, (uint32_t)l->n);
            for (i = 0; i < l->n; i++)
                hu(&h, (uint32_t)l->v[i].tile), hu(&h, l->v[i].type);
        }
        hb(&h, s->art_status, sizeof s->art_status);
        hu(&h, s->pol);
    }
    /* Heroes beyond nheroes must stay empty. */
    for (i = w->nheroes; i < MAX_HEROES; i++)
        hu(&h, w->heroes[i].st.id | (uint32_t)w->heroes[i].x << 8);
    hb(&h, save, save_len);
    return h.h;
}

/* ---- the game ---- */

typedef struct {
    World *w;
    Fog fog;
    AiHooks hk;
} Game;

static void play_day(Game *g)
{
    int c;
    for (c = 0; c < 6; c++)
        if (g->w->kingdoms[c].playing)
            ai_kingdom_turn(g->w, (uint8_t)c, &g->hk);
    world_new_day(g->w);
}

static void hooks(Game *g)
{
    memset(&g->hk, 0, sizeof g->hk);
    g->hk.fog = &g->fog;
    if (engine)
        g->hk.battle = ai_battle_engine;
}

typedef struct {
    uint8_t *d;
    uint32_t n, cap;
} Buf;

static int buf_write(void *user, const uint8_t *data, uint32_t len)
{
    Buf *b = user;
    if (len > 512)
        return 1; /* the interface promises chunks of at most 512 bytes */
    if (b->n + len > b->cap) {
        uint32_t cap = b->cap ? b->cap * 2 : 65536;
        uint8_t *d;
        while (cap < b->n + len)
            cap *= 2;
        d = realloc(b->d, cap);
        if (!d)
            return 1;
        b->d = d, b->cap = cap;
    }
    memcpy(b->d + b->n, data, len);
    b->n += len;
    return 0;
}

static int save_ref(const Game *g, const SaveMapFile *mf, const World *ref, Buf *out)
{
    out->n = 0;
    return save_write_ref(g->w, &g->fog, mf, ref, buf_write, out);
}

/* The structures save.c writes field by field: a size change means a field was added or removed. */
static void check_sizes(void)
{
#if defined(__x86_64__) || defined(__aarch64__)
    static const struct {
        const char *name;
        size_t now, known;
    } t[] = {
        { "World", sizeof(World), 0 }, { "Hero", sizeof(Hero), 0 }, { "HeroStats", sizeof(HeroStats), 0 },
        { "Castle", sizeof(Castle), 0 }, { "Kingdom", sizeof(Kingdom), 0 }, { "TileMeta", sizeof(TileMeta), 0 },
        { "TileState", sizeof(TileState), 0 }, { "Fog", sizeof(Fog), 0 }, { "Path", sizeof(Path), 0 },
        { "MapTile", sizeof(MapTile), 0 }, { "MapPart", sizeof(MapPart), 0 }, { "Army", sizeof(Army), 0 },
    };
    size_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++)
        if (t[i].known && t[i].now != t[i].known)
            fail("(structures)", t[i].name, (long)t[i].now, (long)t[i].known);
        else if (verbose)
            printf("sizeof(%s) = %lu\n", t[i].name, (unsigned long)t[i].now);
#endif
}

static int run(const char *path, uint32_t seed, unsigned ndays, unsigned mdays, const uint8_t *other_map, size_t other_len)
{
    size_t len;
    uint8_t *d = read_file(path, &len);
    Game a, b;
    World *ref = malloc(sizeof *ref);
    SaveMapFile mf;
    uint8_t *s1 = NULL;
    uint32_t s1len = 0, h0, *hashes = NULL;
    Buf buf, *states = NULL;
    SaveInfo info;
    unsigned day;
    int c, e, rc = 0;
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;

    memset(&buf, 0, sizeof buf);
    a.w = malloc(sizeof *a.w);
    b.w = malloc(sizeof *b.w);
    if (!d || !ref || !a.w || !b.w || world_load(a.w, d, len, is_pol(path), seed) != 0) {
        fprintf(stderr, "%s: cannot load\n", path);
        free(d), free(ref), free(a.w), free(b.w);
        return 1;
    }
    for (c = 0; c < 6; c++)
        if (a.w->kingdoms[c].playing)
            a.w->kingdoms[c].control = CONTROL_AI;
    if (fog_init(&a.fog, a.w->map.w, a.w->map.h, a.w->human) != 0)
        return 1;
    fog_game_start(&a.fog, a.w);
    hooks(&a);
    mf.name = name;
    mf.mp2 = d;
    mf.len = (uint32_t)len;
    mf.expansion = is_pol(path);

    if (save_load_seed(a.w) != (seed ? seed : 1))
        fail(name, "save_load_seed", (long)save_load_seed(a.w), (long)seed);
    if (world_load(ref, d, len, mf.expansion, save_load_seed(a.w)) != 0) {
        fail(name, "reference load", 0, 0);
        return 1;
    }

    for (day = 0; day < ndays; day++)
        play_day(&a);

    /* Save. */
    e = save_write_mem(a.w, &a.fog, &mf, &s1, &s1len);
    if (e != SAVE_OK) {
        fail(name, "save_write_mem", e, 0);
        rc = 1;
        goto out;
    }
    total_saves++;
    total_bytes += s1len;
    if (s1len > max_bytes)
        max_bytes = s1len, max_map = name;
    e = save_ref(&a, &mf, ref, &buf);
    if (e != SAVE_OK || buf.n != s1len || memcmp(buf.d, s1, s1len))
        fail(name, "save_write_ref differs from save_write", e, (long)buf.n);
    if (write_path) {
        FILE *f = fopen(write_path, "wb");
        if (!f || fwrite(s1, 1, s1len, f) != s1len)
            fail(name, "cannot write the save", 0, 0);
        if (f)
            fclose(f);
    }
    if (compare_path) {
        size_t clen;
        uint8_t *cd = read_file(compare_path, &clen);
        if (!cd || clen != s1len || memcmp(cd, s1, s1len))
            fail(name, "the save differs from the -c file", (long)clen, (long)s1len);
        free(cd);
    }
    h0 = state_hash(a.w, &a.fog, s1, s1len);
    if (save_peek(s1, s1len, &info) != SAVE_OK || strcmp(info.name, name) || info.day != a.w->day || info.w != (unsigned)a.w->map.w ||
        !info.has_fog || info.expansion != mf.expansion)
        fail(name, "save_peek", (long)info.day, (long)a.w->day);

    /* The original game goes on. */
    hashes = calloc(mdays + 1, sizeof *hashes);
    states = calloc(mdays + 1, sizeof *states);
    if (!hashes || !states)
        return 1;
    for (day = 1; day <= mdays; day++) {
        play_day(&a);
        if (save_ref(&a, &mf, ref, &states[day]) != SAVE_OK)
            fail(name, "save during the game", (long)day, 0);
        hashes[day] = state_hash(a.w, &a.fog, states[day].d, states[day].n);
    }

    /* Rejections. */
    if (other_map && !(other_len == len && !memcmp(other_map, d, len))) {
        World *x = malloc(sizeof *x);
        Fog xf;
        e = save_read(x, &xf, s1, s1len, other_map, (uint32_t)other_len);
        if (e != SAVE_ERR_MAP)
            fail(name, "load with another map not rejected", e, 0);
        if (e == SAVE_OK)
            world_free(x), fog_free(&xf);
        free(x);
    }
    {
        World *x = malloc(sizeof *x);
        Fog xf;
        uint32_t at = s1len / 2;
        s1[at] ^= 0x10;
        e = save_read(x, &xf, s1, s1len, d, (uint32_t)len);
        s1[at] ^= 0x10;
        if (e != SAVE_ERR_CRC)
            fail(name, "damaged save not rejected", e, 0);
        if (e == SAVE_OK)
            world_free(x), fog_free(&xf);
        free(x);
    }

    /* Load it. */
    e = save_read(b.w, &b.fog, s1, s1len, d, (uint32_t)len);
    if (e != SAVE_OK) {
        fail(name, "save_read", e, 0);
        rc = 1;
        goto out;
    }
    hooks(&b);
    e = save_ref(&b, &mf, ref, &buf);
    if (e != SAVE_OK || buf.n != s1len || memcmp(buf.d, s1, s1len))
        fail(name, "save -> load -> save differs", e, (long)buf.n);
    if (state_hash(b.w, &b.fog, buf.d, buf.n) != h0)
        fail(name, "state after loading differs", 0, 0);
    for (day = 1; day <= mdays; day++) {
        play_day(&b);
        e = save_ref(&b, &mf, ref, &buf);
        if (e != SAVE_OK || buf.n != states[day].n || memcmp(buf.d, states[day].d, buf.n)) {
            fail(name, "serialized state differs on day", (long)day, (long)buf.n - (long)states[day].n);
            break;
        }
        if (state_hash(b.w, &b.fog, buf.d, buf.n) != hashes[day]) {
            fail(name, "state hash differs on day", (long)day, 0);
            break;
        }
    }
    {
        int alive = 0, i;
        for (i = 0; i < a.w->nheroes; i++)
            alive += !a.w->heroes[i].gone;
        printf("%-14s %3dx%-3d day %3u: save %6lu bytes (day %u: %lu bytes), %d heroes (%d on the map), %s\n", name,
               a.w->map.w, a.w->map.h, info.day, (unsigned long)s1len, ndays + mdays + 1, (unsigned long)states[mdays].n,
               a.w->nheroes, alive, day > mdays ? "identical" : "DIFFERENT");
    }
    world_free(b.w);
    fog_free(&b.fog);
out:
    ai_release();
    if (states)
        for (day = 0; day <= mdays; day++)
            free(states[day].d);
    free(states);
    free(hashes);
    free(buf.d);
    free(s1);
    fog_free(&a.fog);
    world_free(a.w);
    world_free(ref);
    free(a.w), free(b.w), free(ref);
    free(d);
    return rc;
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    unsigned n = 10, m = 10;
    int i, rc = 0, first = 0;
    uint8_t *prev = NULL;
    size_t prev_len = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-n") && i + 1 < argc)
            n = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-m") && i + 1 < argc)
            m = (unsigned)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-b"))
            engine = 1;
        else if (!strcmp(argv[i], "-w") && i + 1 < argc)
            write_path = argv[++i];
        else if (!strcmp(argv[i], "-c") && i + 1 < argc)
            compare_path = argv[++i];
        else if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else {
            if (!first)
                check_sizes();
            /* The previous map file serves as the "wrong map" for this one. */
            rc |= run(argv[i], seed, n, m, prev, prev_len);
            free(prev);
            prev = read_file(argv[i], &prev_len);
            first = 1;
        }
    }
    free(prev);
    (void)first;
    if (total_saves)
        printf("%lu saves after %u days: %lu bytes on average, largest %lu (%s)\n", total_saves, n, total_bytes / total_saves, max_bytes,
               max_map);
    if (fails)
        printf("%lu failures\n", fails);
    else
        printf("all identical\n");
    return rc || fails ? 1 : 0;
}
