/* passdump: print the passability pass_compute() finds for an original map (host test tool).
 *
 *   passdump MAPFILE [x y w h]   ASCII map of the region (default: whole map) and a summary
 *   passdump -s MAPFILE...       summary line per map only (sanity / crash test over many maps)
 *   passdump -r MAPFILE          one line per tile "index pass type moves" in hex, the format of
 *                                tools/gen_objtab h2ref pass, for diffing against fheroes2
 *
 * ASCII legend: '#' impassable, '.' land passable from everywhere, 'o' land enterable from the
 * centre and bottom rows only (the bottom row of an object), 'x' other partial land, 'A' action
 * object, 'H' hero (stripped: shows what it stands on in the summary), '~' water, '-' partial
 * water. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "../../conv/mp2.h"
#include "../objinfo.h"
#include "../pass.h"

static char tile_char(const Map *m, const uint16_t *pass, const uint16_t *types, int i)
{
    unsigned d = PASS_DIRS(pass[i]);
    if (m->tiles[i].object_type == OBJ_HERO)
        return 'H';
    if (d == 0)
        return '#';
    if (obj_is_action(types[i]))
        return 'A';
    if (pass[i] & PF_WATER)
        return d == DIRECTION_ALL ? '~' : '-';
    if (d == DIRECTION_ALL)
        return '.';
    if (d == (DIRECTION_CENTER_ROW | DIRECTION_BOTTOM_ROW))
        return 'o';
    return 'x';
}

static int load(const char *path, Map *m)
{
    size_t len;
    uint8_t *d = load_file(path, &len);
    int r = mp2_load(d, len, m);
    free(d);
    if (r)
        fprintf(stderr, "%s: not a valid map\n", path);
    return r;
}

static void summary(const char *path, const Map *m, const uint16_t *pass, const uint16_t *types)
{
    int i, n = m->w * m->h, blocked = 0, water = 0, action = 0, full = 0, partial = 0, moves = 0;
    for (i = 0; i < n; i++) {
        unsigned d = PASS_DIRS(pass[i]), k;
        if (pass[i] & PF_WATER)
            water++;
        if (d == 0)
            blocked++;
        else if (obj_is_action(types[i]))
            action++;
        else if (d == DIRECTION_ALL)
            full++;
        else
            partial++;
        for (k = 0; k < 8; k++)
            moves += pass_can_move(m, pass, i, pass_dirs[k]);
    }
    printf("%s: %dx%d tiles %d impassable %d water %d action %d full %d partial %d moves %d\n", path, m->w, m->h, n, blocked, water,
           action, full, partial, moves);
}

int main(int argc, char **argv)
{
    Map m;
    uint16_t *pass, *types;
    int i, a;

    if (argc >= 3 && !strcmp(argv[1], "-s")) {
        for (a = 2; a < argc; a++) {
            if (load(argv[a], &m))
                return 1;
            pass = xcalloc((size_t)(m.w * m.h), 2);
            types = xcalloc((size_t)(m.w * m.h), 2);
            pass_compute_ex(&m, pass, types);
            summary(argv[a], &m, pass, types);
            free(pass);
            free(types);
            mp2_free(&m);
        }
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "-r")) {
        if (load(argv[2], &m))
            return 1;
        pass = xcalloc((size_t)(m.w * m.h), 2);
        types = xcalloc((size_t)(m.w * m.h), 2);
        pass_compute_ex(&m, pass, types);
        for (i = 0; i < m.w * m.h; i++) {
            /* Moves with the heroes standing on their tiles, as the fheroes2 harness has them. */
            unsigned moves = 0, k;
            for (k = 0; k < 8; k++) {
                int to = dir_neighbour(&m, i, pass_dirs[k]);
                uint16_t save = 0;
                if (to >= 0) {
                    save = types[to];
                    if (m.tiles[to].object_type == OBJ_HERO)
                        types[to] = OBJ_HERO;
                    if (pass_can_move_ex(&m, pass, types, i, pass_dirs[k], 0))
                        moves |= 1u << k;
                    types[to] = save;
                }
            }
            printf("%d %x %x %x\n", i, PASS_DIRS(pass[i]), types[i], moves);
        }
        return 0;
    }
    if (argc != 2 && argc != 6) {
        fprintf(stderr, "usage: passdump MAPFILE [x y w h] | passdump -s MAPFILE... | passdump -r MAPFILE\n");
        return 2;
    }
    if (load(argv[1], &m))
        return 1;
    pass = xcalloc((size_t)(m.w * m.h), 2);
    types = xcalloc((size_t)(m.w * m.h), 2);
    pass_compute_ex(&m, pass, types);
    {
        int x0 = 0, y0 = 0, w = m.w, h = m.h, x, y;
        if (argc == 6)
            x0 = atoi(argv[2]), y0 = atoi(argv[3]), w = atoi(argv[4]), h = atoi(argv[5]);
        if (x0 < 0 || y0 < 0 || w < 1 || h < 1 || x0 + w > m.w || y0 + h > m.h) {
            fprintf(stderr, "region outside the %dx%d map\n", m.w, m.h);
            return 2;
        }
        printf("    ");
        for (x = x0; x < x0 + w; x++)
            putchar('0' + x % 10);
        putchar('\n');
        for (y = y0; y < y0 + h; y++) {
            printf("%3d ", y);
            for (x = x0; x < x0 + w; x++)
                putchar(tile_char(&m, pass, types, y * m.w + x));
            putchar('\n');
        }
    }
    summary(argv[1], &m, pass, types);
    free(pass);
    free(types);
    mp2_free(&m);
    return 0;
}
