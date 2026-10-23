/* The battlefield: 11x9 hex cells, ported from fheroes2 (GPL-2.0-or-later)
 * battle/battle_board.cpp (Board::GetDistance, GetDirection, isValidDirection,
 * GetIndexDirection, GetAroundIndexes, GetDistanceIndexes, GetMoveWideIndexes,
 * SetCobjObjects, SetCovrObjects), battle_cell.cpp (Cell::SetArea) and battle_arena.cpp
 * (GetCovr). */
#include "battle_int.h"

#include <string.h>

#include "ground.h"
#include "rnd.h"

static int dir_valid_calc(int i, unsigned d)
{
    int x, y;

    if (!bd_valid(i))
        return 0;
    if (d == BD_CENTER)
        return 1;
    x = i % BATTLE_W;
    y = i / BATTLE_W;
    switch (d) {
    case BD_TOP_LEFT: return !(y == 0 || (x == 0 && (y & 1)));
    case BD_TOP_RIGHT: return !(y == 0 || (x == BATTLE_W - 1 && !(y & 1)));
    case BD_LEFT: return x != 0;
    case BD_RIGHT: return x != BATTLE_W - 1;
    case BD_BOTTOM_LEFT: return !(y == BATTLE_H - 1 || (x == 0 && (y & 1)));
    case BD_BOTTOM_RIGHT: return !(y == BATTLE_H - 1 || (x == BATTLE_W - 1 && !(y & 1)));
    default: return 0;
    }
}

static int neighbour_calc(int i, unsigned d)
{
    int odd;

    if (!dir_valid_calc(i, d))
        return -1;
    odd = (i / BATTLE_W) & 1;
    switch (d) {
    case BD_CENTER: return i;
    case BD_TOP_LEFT: return i - (odd ? BATTLE_W + 1 : BATTLE_W);
    case BD_TOP_RIGHT: return i - (odd ? BATTLE_W : BATTLE_W - 1);
    case BD_LEFT: return i - 1;
    case BD_RIGHT: return i + 1;
    case BD_BOTTOM_LEFT: return i + (odd ? BATTLE_W - 1 : BATTLE_W);
    case BD_BOTTOM_RIGHT: return i + (odd ? BATTLE_W : BATTLE_W + 1);
    default: return -1;
    }
}

/* The board's geometry as tables (battle_int.h), built once from the rules above: no
 * divisions by the width in the battle AI's inner loops (slow on the 68000 family). */
static unsigned distance_calc(int a, int b);
int8_t bd_nb_tab[BATTLE_CELLS][6];
uint8_t bd_valid_tab[BATTLE_CELLS];
uint8_t bd_dist_tab[BATTLE_CELLS][BATTLE_CELLS];
int8_t bd_dir_index[BD_CENTER];
int bd_tab_ok;

void bd_tab_init(void)
{
    int i, j, k;
    for (k = 0; k < BD_CENTER; k++)
        bd_dir_index[k] = -1;
    for (k = 0; k < 6; k++)
        bd_dir_index[1 << k] = (int8_t)k;
    for (i = 0; i < BATTLE_CELLS; i++) {
        bd_valid_tab[i] = 0;
        for (k = 0; k < 6; k++) {
            bd_nb_tab[i][k] = (int8_t)neighbour_calc(i, 1u << k);
            if (dir_valid_calc(i, 1u << k))
                bd_valid_tab[i] |= (uint8_t)(1u << k);
        }
        for (j = 0; j < i; j++) /* symmetric (distance_calc of the swapped pair is the same) */
            bd_dist_tab[i][j] = bd_dist_tab[j][i] = (uint8_t)distance_calc(i, j);
        bd_dist_tab[i][i] = 0;
    }
    bd_tab_ok = 1;
}

int bd_near(int a, int b)
{
    return a != b && bd_direction(a, b) != BD_UNKNOWN;
}

unsigned bd_reflect(unsigned d)
{
    switch (d) {
    case BD_TOP_LEFT: return BD_BOTTOM_RIGHT;
    case BD_TOP_RIGHT: return BD_BOTTOM_LEFT;
    case BD_LEFT: return BD_RIGHT;
    case BD_RIGHT: return BD_LEFT;
    case BD_BOTTOM_LEFT: return BD_TOP_RIGHT;
    case BD_BOTTOM_RIGHT: return BD_TOP_LEFT;
    default: return BD_UNKNOWN;
    }
}

static unsigned distance_calc(int a, int b)
{
    int x1, y1, x2, y2, du, dv;

    if (!bd_valid(a) || !bd_valid(b))
        return 0;
    x1 = a % BATTLE_W;
    y1 = a / BATTLE_W;
    x2 = b % BATTLE_W;
    y2 = b / BATTLE_W;
    du = y2 - y1;
    dv = (x2 + y2 / 2) - (x1 + y1 / 2);
    if ((du >= 0 && dv >= 0) || (du < 0 && dv < 0))
        return (unsigned)((du < 0 ? -du : du) > (dv < 0 ? -dv : dv) ? (du < 0 ? -du : du) : (dv < 0 ? -dv : dv));
    return (unsigned)((du < 0 ? -du : du) + (dv < 0 ? -dv : dv));
}

static unsigned umin(unsigned a, unsigned b)
{
    return a < b ? a : b;
}

unsigned pos_distance(int h1, int t1, int h2, int t2)
{
    unsigned d;

    if (h1 < 0 || h2 < 0)
        return 0;
    d = bd_distance(h1, h2);
    if (t2 >= 0)
        d = umin(d, bd_distance(h1, t2));
    if (t1 >= 0) {
        d = umin(d, bd_distance(t1, h2));
        if (t2 >= 0)
            d = umin(d, bd_distance(t1, t2));
    }
    return d;
}

unsigned pos_cell_distance(int h, int t, int c)
{
    unsigned d;

    if (h < 0 || !bd_valid(c))
        return 0;
    d = bd_distance(h, c);
    if (t >= 0)
        d = umin(d, bd_distance(t, c));
    return d;
}

static inline void push_dir(int8_t *out, int *n, int c, unsigned d)
{
    int8_t v;
    if (!bd_valid(c))
        return;
    if (!bd_tab_ok)
        bd_tab_init();
    if ((v = bd_nb_tab[c][bd_dir_index[d]]) >= 0) /* d: a single direction: valid iff a neighbour */
        out[(*n)++] = v;
}

int pos_around(int h, int t, int8_t out[8])
{
    int n = 0;

    if (h < 0)
        return 0;
    if (t < 0)
        return bd_around(h, out);
    /* clockwise, as Board::GetAroundIndexes( Position ) */
    if (h > t) {
        push_dir(out, &n, t, BD_TOP_LEFT);
        push_dir(out, &n, t, BD_TOP_RIGHT);
        push_dir(out, &n, h, BD_TOP_RIGHT);
        push_dir(out, &n, h, BD_RIGHT);
        push_dir(out, &n, h, BD_BOTTOM_RIGHT);
        push_dir(out, &n, t, BD_BOTTOM_RIGHT);
        push_dir(out, &n, t, BD_BOTTOM_LEFT);
        push_dir(out, &n, t, BD_LEFT);
    } else if (h < t) {
        push_dir(out, &n, h, BD_TOP_LEFT);
        push_dir(out, &n, h, BD_TOP_RIGHT);
        push_dir(out, &n, t, BD_TOP_RIGHT);
        push_dir(out, &n, t, BD_RIGHT);
        push_dir(out, &n, t, BD_BOTTOM_RIGHT);
        push_dir(out, &n, h, BD_BOTTOM_RIGHT);
        push_dir(out, &n, h, BD_BOTTOM_LEFT);
        push_dir(out, &n, h, BD_LEFT);
    }
    return n;
}

int bd_distance_indexes(int c, unsigned radius, int8_t *out)
{
    int cx, cy, cq, cr, dq, dr, r = (int)radius, n = 0;

    if (!bd_valid(c))
        return 0;
    cx = c % BATTLE_W;
    cy = c / BATTLE_W;
    /* axial coordinates */
    cq = cx - (cy + (cy % 2)) / 2;
    cr = cy;
    for (dq = -r; dq <= r; dq++) {
        int lo = -r > -r - dq ? -r : -r - dq, hi = r < r - dq ? r : r - dq;
        for (dr = lo; dr <= hi; dr++) {
            int q, rr, x, y;
            if (dq == 0 && dr == 0)
                continue;
            q = cq + dq;
            rr = cr + dr;
            x = q + (rr + (rr % 2)) / 2;
            y = rr;
            if (x < 0 || x >= BATTLE_W || y < 0 || y >= BATTLE_H)
                continue;
            out[n++] = (int8_t)(y * BATTLE_W + x);
        }
    }
    return n;
}

int pos_distance_indexes(int h, int t, unsigned radius, int8_t *out)
{
    uint8_t mark[BATTLE_CELLS];
    int8_t tmp[64];
    int i, k, n = 0, cells[2] = { h, t };

    memset(mark, 0, sizeof mark);
    for (k = 0; k < 2; k++) {
        int m;
        if (!bd_valid(cells[k]))
            continue;
        m = bd_distance_indexes(cells[k], radius, tmp);
        for (i = 0; i < m; i++)
            if (tmp[i] != h && tmp[i] != t)
                mark[(int)tmp[i]] = 1;
    }
    for (i = 0; i < BATTLE_CELLS; i++) /* std::set order */
        if (mark[i])
            out[n++] = (int8_t)i;
    return n;
}

int bd_move_wide_indexes(int head, int reflect, int8_t out[4])
{
    int n = 0;

    if (!bd_valid(head))
        return 0;
    push_dir(out, &n, head, BD_LEFT);
    push_dir(out, &n, head, BD_RIGHT);
    if (reflect) {
        push_dir(out, &n, head, BD_TOP_LEFT);
        push_dir(out, &n, head, BD_BOTTOM_LEFT);
    } else {
        push_dir(out, &n, head, BD_TOP_RIGHT);
        push_dir(out, &n, head, BD_BOTTOM_RIGHT);
    }
    return n;
}

unsigned bd_edge_distance(int i, int from_right)
{
    unsigned x = (unsigned)(i % BATTLE_W);

    return from_right ? BATTLE_W - x : x + 1;
}

int bd_px_x(int i)
{
    return 89 - (((i / BATTLE_W) % 2) ? 22 : 0) + 44 * (i % BATTLE_W);
}

/* --- public geometry --- */

int battle_cell_valid(int cell) { return bd_valid(cell); }
int battle_cell_dir_valid(int cell, unsigned dir) { return bd_dir_valid(cell, dir); }
int battle_cell_neighbour(int cell, unsigned dir) { return bd_neighbour(cell, dir); }
unsigned battle_cell_direction(int from, int to) { return bd_direction(from, to); }
unsigned battle_cell_distance(int a, int b) { return bd_distance(a, b); }
unsigned battle_reflect_dir(unsigned dir) { return bd_reflect(dir); }

void battle_cell_rect(int cell, int *x, int *y)
{
    *x = bd_px_x(cell);
    *y = 62 + (52 - (52 - 32) / 2) * (cell / BATTLE_W);
}

/* --- obstacles --- */

static int two_hex(int cobj)
{
    switch (cobj) {
    case 4: case 5: case 7: case 11: case 14: case 15: case 17: case 18: case 19: case 20:
    case 22: case 30: case 31:
        return 1;
    default:
        return 0;
    }
}

static int tall(int cobj)
{
    switch (cobj) {
    case 2: case 9: case 13: case 21: case 27: case 28: case 31:
        return 1;
    default:
        return 0;
    }
}

/* Board::SetCovrObjects: the cells a large cover sprite blocks. */
static void set_covr(Battle *b, int covr)
{
    static const int8_t c1[] = { 25, 26, 27, 28, 40, 51, -1 };
    static const int8_t c2[] = { 47, 48, 49, 50, 51, -1 };
    static const int8_t c3[] = { 35, 41, 46, 47, 48, 49, 50, 51, -1 };
    static const int8_t c9[] = { 35, 40, 46, 47, 48, 49, 50, -1 };
    static const int8_t c4[] = { 41, 51, 58, 59, 60, 61, 62, -1 };
    static const int8_t c5[] = { 24, 25, 26, 27, 28, 29, 30, 58, 59, 60, 61, 62, 63, 68, 74, -1 };
    static const int8_t c6[] = { 14, 15, 16, 17, 18, 24, 68, 80, 81, 82, 83, 84, -1 };
    static const int8_t c11[] = { 15, 25, 36, 51, 62, 71, 72, -1 };
    static const int8_t c12[] = { 18, 29, 41, 59, 70, 82, 83, -1 };
    const int8_t *p;

    switch (covr) {
    case 1: case 7: case 13: case 19: p = c1; break;
    case 2: case 8: case 14: case 20: p = c2; break;
    case 3: case 15: case 21: p = c3; break;
    case 9: p = c9; break;
    case 4: case 10: case 16: case 22: p = c4; break;
    case 5: case 17: p = c5; break;
    case 6: case 18: p = c6; break;
    case 11: case 23: p = c11; break;
    case 12: case 24: p = c12; break;
    default: return;
    }
    for (; *p >= 0; p++)
        b->obj[(int)*p] = 0x40;
}

void board_obstacles(Battle *b, unsigned ground, int graveyard, uint32_t *rng)
{
    /* first COVR00xx per ground bit: desert, snow, swamp, wasteland, beach, lava, dirt, grass, water */
    static const uint8_t covr_first[] = { 0, 7, 0, 19, 0, 0, 13, 1, 0 };
    uint8_t objs[16];
    int nobj = 0, i, large = 0, max_small, max_two, two = 0, n, place;
    int gbit;

    b->covr = 0;
    b->nobst = 0;
    /* GetCovr: 40% chance of a large cover object on grass, snow, dirt and wasteland */
    for (gbit = 0; gbit < 9 && !(ground & (1u << gbit)); gbit++)
        ;
    if (rnd_range(rng, 0, 99) < 40 && gbit < 9 && covr_first[gbit])
        b->covr = (uint8_t)(covr_first[gbit] + rnd_range(rng, 0, 5));
    if (b->covr)
        set_covr(b, b->covr);

    if (graveyard) {
        static const uint8_t g[] = { 0, 1, 25 };
        memcpy(objs, g, sizeof g);
        nobj = 3;
    } else {
        static const uint8_t desert[] = { 9, 24 }, snow[] = { 22, 26 },
            swamp[] = { 5, 6, 7, 8, 11, 12, 14, 15, 16, 17, 27 }, beach[] = { 5, 11, 17 },
            dirt[] = { 2, 5, 7, 11, 14, 19, 27 }, grass[] = { 2, 4, 5, 8, 11, 12, 14, 15, 19, 27, 28 },
            waste[] = { 9, 13, 18, 20, 21, 24 }, lava[] = { 7, 29, 31 }, water[] = { 3, 10, 23 };
        const uint8_t *src = NULL;
        switch (ground) {
        case G_DESERT: src = desert; nobj = sizeof desert; break;
        case G_SNOW: src = snow; nobj = sizeof snow; break;
        case G_SWAMP: src = swamp; nobj = sizeof swamp; break;
        case G_BEACH: src = beach; nobj = sizeof beach; break;
        case G_DIRT: src = dirt; nobj = sizeof dirt; break;
        case G_GRASS: src = grass; nobj = sizeof grass; break;
        case G_WASTELAND: src = waste; nobj = sizeof waste; break;
        case G_LAVA: src = lava; nobj = sizeof lava; break;
        case G_WATER: src = water; nobj = sizeof water; break;
        default: nobj = 0; break;
        }
        if (nobj)
            memcpy(objs, src, (size_t)nobj);
    }
    /* Rand::ShuffleWithGen: Fisher-Yates (the same distribution, not fheroes2's sequence) */
    for (i = nobj - 1; i > 0; i--) {
        int j = (int)rnd_range(rng, 0, (uint32_t)i);
        uint8_t t = objs[i];
        objs[i] = objs[j];
        objs[j] = t;
    }
    for (i = 0; i < BATTLE_CELLS; i++)
        large += b->obj[i] == 0x40;
    if (large == 0) {
        max_small = 6;
        max_two = 3;
    } else if (large <= 7) {
        max_small = 4;
        max_two = 2;
    } else if (large <= 13) {
        max_small = 3;
        max_two = 2;
    } else {
        max_small = 2;
        max_two = 1;
    }
    for (i = n = 0; i < nobj; i++) { /* at most max_two two-cell obstacles */
        if (two_hex(objs[i]) && ++two > max_two)
            continue;
        objs[n++] = objs[i];
    }
    nobj = n;
    place = (int)rnd_range(rng, 0, (uint32_t)max_small);
    if (place > nobj)
        place = nobj;
    for (i = 0; i < place && b->nobst < BATTLE_MAX_OBSTACLES; i++) {
        int dst, tries = 0, two_cells = two_hex(objs[i]), is_tall = tall(objs[i]);
        /* columns 2..8: columns 0, 1, 9 and 10 are for the armies */
        do {
            dst = (int)(rnd_range(rng, 2, 8) + 11 * rnd_range(rng, 0, 8));
            if (++tries > 1000) {
                dst = -1;
                break;
            }
        } while (b->obj[dst] != 0 || (two_cells && (b->obj[dst + 1] != 0 || dst % BATTLE_W == 8))
                 || (is_tall && dst < BATTLE_W * 2));
        if (dst < 0)
            break;
        b->obj[dst] = (uint8_t)(0x80 + objs[i]);
        if (two_cells)
            b->obj[dst + 1] = 0x40;
        b->obst[b->nobst].cell = (uint8_t)dst;
        b->obst[b->nobst].cobj = objs[i];
        b->nobst++;
    }
}
