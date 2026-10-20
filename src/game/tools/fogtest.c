/* fogtest: fog of war on an original map (host test tool).
 *
 *   fogtest MAPFILE [CONVDIR OUT.ppm] [seed]
 *
 * Loads the map, clears the fog of every playing kingdom as a new game does (fog_game_start)
 * and prints the human player's fog as ASCII: '#' fully fogged (CLOF32 tile), '+' fog edge
 * (CLOP32 cloud sprite), '.' clear, 'H' / 'C' the human's heroes and castles.
 *
 * Self-checks: the incrementally kept fog direction cache equals a full recomputation, also
 * after a hero walks a few steps (fog cleared per step, as Heroes::Move does).
 *
 * With CONVDIR (h2conv output for the same map: pal.bin, fog.bin, ref-quant.ppm) it also
 * writes OUT.ppm: the quantised reference render with the fog drawn over it the way the
 * Amiga does (src/amiga/fogdraw.c, same algorithm on the planar composite layout).
 *
 * Build: cc -std=c99 -Wall -Wextra -o fogtest src/game/tools/fogtest.c src/game/ *.c
 *        src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "../fog.h"
#include "../fogtile.h"
#include "../pass.h"
#include "../world.h"

static int check_cache(const Fog *f, const char *when)
{
    Fog g = *f;
    int i, n = f->w * f->h, bad = 0;
    g.dir = malloc((size_t)n * sizeof(uint16_t));
    fog_update_all_dirs(&g);
    for (i = 0; i < n; i++)
        if (g.dir[i] != f->dir[i]) {
            if (bad < 5)
                printf("  cache mismatch at %d,%d: %03x vs %03x\n", i % f->w, i / f->w, f->dir[i], g.dir[i]);
            bad++;
        }
    printf("direction cache %s: %s (%d mismatches)\n", when, bad ? "BAD" : "ok", bad);
    free(g.dir);
    return bad;
}

/* ---- the Amiga's fogdraw_tile on host types ---- */

#define CELL_LONGS 320
static uint32_t *cells, *flipped;

static uint32_t reverse32(uint32_t v)
{
    v = ((v >> 1) & 0x55555555u) | ((v & 0x55555555u) << 1);
    v = ((v >> 2) & 0x33333333u) | ((v & 0x33333333u) << 2);
    v = ((v >> 4) & 0x0F0F0F0Fu) | ((v & 0x0F0F0F0Fu) << 4);
    v = ((v >> 8) & 0x00FF00FFu) | ((v & 0x00FF00FFu) << 8);
    return (v >> 16) | (v << 16);
}

static void load_fog(const char *dir)
{
    char path[1024];
    size_t len, i;
    uint8_t *d;
    unsigned n;
    snprintf(path, sizeof path, "%s/fog.bin", dir);
    d = load_file(path, &len);
    n = (unsigned)((d[4] << 8) | d[5]);
    if (memcmp(d, "H2FG", 4) || n < FOG_ENTRIES || len < 8 + n * (size_t)CELL_LONGS * 4)
        die("fog.bin is bad");
    cells = xmalloc((size_t)n * CELL_LONGS * 4);
    for (i = 0; i < (size_t)n * CELL_LONGS; i++)
        cells[i] = ((uint32_t)d[8 + i * 4] << 24) | ((uint32_t)d[9 + i * 4] << 16) | ((uint32_t)d[10 + i * 4] << 8) | d[11 + i * 4];
    flipped = xmalloc((size_t)FOG_CLOP_COUNT * CELL_LONGS * 4);
    for (i = 0; i < (size_t)FOG_CLOP_COUNT * CELL_LONGS; i++)
        flipped[i] = reverse32(cells[FOG_CLOP_BASE * CELL_LONGS + i]);
    free(d);
}

static void fogdraw_tile(uint32_t *comp, int index, int flip)
{
    const uint32_t *c, *img, *mask, *shadow;
    int y, p;
    if (index < FOG_CLOP_BASE) {
        c = cells + index * CELL_LONGS;
        for (y = 0; y < 32; y++)
            for (p = 0; p < 8; p++)
                comp[p * 32 + y] = c[y * 8 + p];
        return;
    }
    c = flip ? flipped + (index - FOG_CLOP_BASE) * CELL_LONGS : cells + index * CELL_LONGS;
    img = c;
    mask = c + 256;
    shadow = c + 288;
    for (y = 0; y < 32; y++) {
        uint32_t k = ~mask[y];
        for (p = 0; p < 8; p++)
            comp[p * 32 + y] = (comp[p * 32 + y] & k) | img[y * 8 + p];
        comp[7 * 32 + y] |= shadow[y];
    }
}

/* ---- the reference render as palette indices ---- */

static uint8_t pal[256][3];

static int rgb_index(const uint8_t *rgb)
{
    static int last = 0;
    int i;
    if (!memcmp(pal[last], rgb, 3))
        return last;
    for (i = 0; i < 256; i++)
        if (!memcmp(pal[i], rgb, 3))
            return last = i;
    return 0;
}

static void render(const Fog *f, const char *dir, const char *out)
{
    char path[1024];
    size_t len, off;
    uint8_t *d, *ppm;
    int pw, ph, mx, tx, ty, x, y, p, counts[FOG_ENTRIES] = { 0 };
    FILE *o;
    snprintf(path, sizeof path, "%s/pal.bin", dir);
    d = load_file(path, &len);
    if (len != 768)
        die("pal.bin is bad");
    memcpy(pal, d, 768);
    free(d);
    load_fog(dir);
    snprintf(path, sizeof path, "%s/ref-quant.ppm", dir);
    ppm = load_file(path, &len);
    if (sscanf((char *)ppm, "P6 %d %d %d", &pw, &ph, &mx) != 3 || pw != f->w * 32 || ph != f->h * 32)
        die("ref-quant.ppm is not a render of this map");
    off = len - (size_t)pw * ph * 3;
    for (ty = 0; ty < f->h; ty++)
        for (tx = 0; tx < f->w; tx++) {
            uint32_t comp[256];
            int flip, idx = fog_tile_for(f->dir[ty * f->w + tx], tx, ty, &flip);
            if (idx < 0)
                continue;
            counts[idx]++;
            memset(comp, 0, sizeof comp);
            for (y = 0; y < 32; y++)
                for (x = 0; x < 32; x++) {
                    int c = rgb_index(ppm + off + ((size_t)(ty * 32 + y) * pw + tx * 32 + x) * 3);
                    for (p = 0; p < 8; p++)
                        if ((c >> p) & 1)
                            comp[p * 32 + y] |= 0x80000000u >> x;
                }
            fogdraw_tile(comp, idx, flip);
            for (y = 0; y < 32; y++)
                for (x = 0; x < 32; x++) {
                    int c = 0;
                    for (p = 0; p < 8; p++)
                        if (comp[p * 32 + y] & (0x80000000u >> x))
                            c |= 1 << p;
                    memcpy(ppm + off + ((size_t)(ty * 32 + y) * pw + tx * 32 + x) * 3, pal[c], 3);
                }
        }
    if (!(o = fopen(out, "wb")))
        die("cannot create %s", out);
    fwrite(ppm, 1, len, o);
    fclose(o);
    printf("wrote %s; fog cells used:", out);
    for (x = 0; x < FOG_ENTRIES; x++)
        if (counts[x])
            printf(" %d:%d", x, counts[x]);
    printf("\n");
    free(ppm);
}

int main(int argc, char **argv)
{
    size_t len;
    uint8_t *data;
    World *w;
    Fog f;
    int i, x, y, bad = 0;
    uint32_t seed = 1;
    if (argc != 2 && argc != 3 && argc != 4 && argc != 5) {
        fprintf(stderr, "usage: fogtest MAPFILE [CONVDIR OUT.ppm] [seed]\n");
        return 10;
    }
    if (argc == 3 || argc == 5)
        seed = (uint32_t)strtoul(argv[argc - 1], NULL, 0);
    data = load_file(argv[1], &len);
    w = xcalloc(1, sizeof *w);
    if (world_load(w, data, len, 0, seed) != 0)
        die("%s: cannot load", argv[1]);
    if (fog_init(&f, w->map.w, w->map.h, w->human) != 0)
        die("out of memory");
    fog_game_start(&f, w);
    printf("map %dx%d, human colour %d\n", f.w, f.h, w->human);
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].color == w->human)
            printf("hero %s at %d,%d: scouting radius %u\n", w->heroes[i].name, w->heroes[i].x, w->heroes[i].y,
                   fog_hero_scout_radius(&w->heroes[i].st));
    for (i = 0; i < w->ncastles; i++)
        if (w->castles[i].color == w->human)
            printf("castle %s at %d,%d: radius %d\n", w->castles[i].name, w->castles[i].x, w->castles[i].y, FOG_DIST_CASTLE);

    for (y = 0; y < f.h; y++) {
        for (x = 0; x < f.w; x++) {
            int k = y * f.w + x, ch;
            uint16_t d = f.dir[k];
            ch = d == DIRECTION_ALL ? '#' : d ? '+' : '.';
            for (i = 0; i < w->ncastles; i++)
                if (w->castles[i].color == w->human && w->castles[i].x == x && w->castles[i].y == y)
                    ch = 'C';
            if (w->hero_at[k] && w->heroes[w->hero_at[k] - 1].color == w->human)
                ch = 'H';
            putchar(ch);
        }
        putchar('\n');
    }
    bad += check_cache(&f, "after game start");

    /* Radius shapes for the record (fheroes2 getSquaredScoutingRadiusLimit). */
    for (i = 1; i <= 8; i++) {
        Fog g;
        int n;
        fog_init(&g, 40, 40, C_BLUE);
        n = fog_clear_radius(&g, 20, 20, i, C_BLUE);
        printf("radius %d clears %d tiles%s", i, n, i == 4 || i == 5 ? ":\n" : "\n");
        if (i == 4 || i == 5)
            for (y = 20 - i - 1; y <= 20 + i + 1; y++) {
                printf("  ");
                for (x = 20 - i - 1; x <= 20 + i + 1; x++)
                    putchar(fog_is(&g, y * 40 + x, C_BLUE) ? '#' : '.');
                putchar('\n');
            }
        fog_free(&g);
    }

    /* A human hero walks 6 tiles east (or wherever the map allows), Scout per step. */
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].color == w->human) {
            int s, hx = w->heroes[i].x, hy = w->heroes[i].y, r = (int)fog_hero_scout_radius(&w->heroes[i].st);
            for (s = 0; s < 6 && hx + 1 < f.w; s++) {
                int n = fog_clear_radius(&f, ++hx, hy, r, w->human);
                printf("step to %d,%d reveals %d\n", hx, hy, n);
            }
            bad += check_cache(&f, "after the walk");
            break;
        }
    /* A corner and the map border. */
    fog_clear_radius(&f, 0, 0, 3, w->human);
    fog_clear_radius(&f, f.w - 1, f.h / 2, 2, w->human);
    bad += check_cache(&f, "after border clears");

    /* Ragged shapes: small clears scattered to the south east, then the second picture. */
    {
        uint32_t r = 12345;
        for (i = 0; i < 40; i++) {
            int rx, ry;
            r = r * 1103515245u + 12345u;
            rx = 30 + (int)((r >> 16) % 14);
            r = r * 1103515245u + 12345u;
            ry = 30 + (int)((r >> 16) % 14);
            fog_clear_radius(&f, rx, ry, 1 + (int)(i % 2), w->human);
        }
        bad += check_cache(&f, "after scattered clears");
    }
    if (argc >= 4) {
        char walk[1024];
        snprintf(walk, sizeof walk, "%s.walk.ppm", argv[3]);
        render(&f, argv[2], walk);
        /* Render the start position again for the picture. */
        fog_free(&f);
        fog_init(&f, w->map.w, w->map.h, w->human);
        fog_game_start(&f, w);
        render(&f, argv[2], argv[3]);
    }
    fog_free(&f);
    world_free(w);
    free(w);
    free(data);
    return bad ? 1 : 0;
}
