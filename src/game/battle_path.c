/* Positions of units and the battle pathfinder, ported from fheroes2 (GPL-2.0-or-later)
 * battle/battle_cell.cpp (Position::GetPosition, GetReachable, Cell::isPassableFromAdjacent),
 * battle_pathfinding.cpp (BattlePathfinder) and battle_board.cpp (CanAttackFromCell,
 * CanAttackTargetFromPosition).
 *
 * A node is a position: head cell and, for wide units, which side the tail is on (node =
 * head * 2 + 1 when the tail is right of the head, i.e. the unit faces left). The results for
 * the last two units asked about are cached in the Battle and rebuilt when the unit, its
 * position, speed or the board (Battle.gen) change. In a siege with a moat a step out of a moat
 * cell costs MOAT_PENALTY (unless the unit started its move in that cell), so a walking unit
 * stops in the moat; the bridge and the walls are board objects (Battle.obj). */
#include "battle_int.h"

#include <string.h>

#define MOAT_PENALTY 65535u /* UINT16_MAX */

static int passable(const Battle *b, int c)
{
    return b->obj[c] == 0 && b->at[c] < 0;
}

static int contains(const BattleUnit *u, int c)
{
    return c >= 0 && (u->head == c || u->tail == c);
}

static int node_of(int h, int t)
{
    return h * 2 + (t > h);
}

static int node_tail(int n)
{
    return (n & 1) ? n / 2 + 1 : n / 2 - 1;
}

int pos_get(const Battle *b, int ui, int dst, int *head, int *tail)
{
    const BattleUnit *u = &b->u[ui];

    if (!bd_valid(dst))
        return 0;
    if (u_wide(u)) {
        unsigned tdir = u->reflect ? BD_RIGHT : BD_LEFT, hdir = u->reflect ? BD_LEFT : BD_RIGHT;
        int h, t;
        if (bd_dir_valid(dst, tdir)) {
            h = dst;
            t = bd_neighbour(dst, tdir);
            if ((contains(u, h) || passable(b, h)) && (contains(u, t) || passable(b, t))) {
                *head = h;
                *tail = t;
                return 1;
            }
        }
        if (bd_dir_valid(dst, hdir)) {
            h = bd_neighbour(dst, hdir);
            t = dst;
            if ((contains(u, h) || passable(b, h)) && (contains(u, t) || passable(b, t))) {
                *head = h;
                *tail = t;
                return 1;
            }
        }
        return 0;
    }
    if (contains(u, dst) || passable(b, dst)) {
        *head = dst;
        *tail = -1;
        return 1;
    }
    return 0;
}

/* Cell::isPassableFromAdjacent */
static int passable_from(const Battle *b, const BattleUnit *u, int c, int adj)
{
    unsigned dir;
    int t;

    if (!u_wide(u))
        return passable(b, c);
    dir = bd_direction(adj, c);
    if (dir == BD_LEFT || dir == BD_RIGHT)
        return passable(b, c) || c == u->tail;
    /* moving diagonally left the tail is on the right, and vice versa */
    t = bd_neighbour(c, (dir == BD_TOP_LEFT || dir == BD_BOTTOM_LEFT) ? BD_RIGHT : BD_LEFT);
    return t >= 0 && passable(b, t) && passable(b, c);
}

static void evaluate(const Battle *b, int ui, BattlePathCache *c)
{
    const BattleUnit *u = &b->u[ui];
    static int16_t q[4096]; /* not on the stack (no recursion); nodes are queued again when improved */
    int qn = 0, qi, start = node_of(u->head, u->tail), wide = u_wide(u), moat = b->siege.active && b->siege.moat;
    int start_moat = -1; /* the cell of the start position that is in the moat */

    if (!bd_tab_ok)
        bd_tab_init();
    memset(c->cost, 0xFF, sizeof c->cost);
    memset(c->dist, 0, sizeof c->dist);
    memset(c->from, 0xFF, sizeof c->from); /* -1 */
    c->cost[start] = 0;
    c->from[start] = -2;
    if (u_flying(u)) {
        /* flying units can land wherever they fit */
        int cell, h, t;
        for (cell = 0; cell < BATTLE_CELLS; cell++) {
            int n;
            unsigned d;
            if (!pos_get(b, ui, cell, &h, &t))
                continue;
            n = node_of(h, t);
            if (c->from[n] != -1)
                continue;
            d = pos_distance(u->head, u->tail, h, t);
            c->from[n] = (int16_t)start;
            c->cost[n] = 1;
            c->dist[n] = (uint8_t)(d > 1 ? d : 1);
        }
        return;
    }
    if (moat) {
        if (siege_moat(b, u->head, u))
            start_moat = u->head;
        else if (wide && siege_moat(b, u->tail, u))
            start_moat = u->tail;
    }
    q[qn++] = (int16_t)start;
    for (qi = 0; qi < qn; qi++) {
        int cur = q[qi], ch = cur / 2, i, n;
        unsigned step = 1;
        int8_t idx[6];
        if (wide) {
            int ct = node_tail(cur), flipped = node_of(ct, ch);
            /* the moat restrictions do not apply while the unit still covers its start moat cell */
            if (moat && ch != start_moat && ct != start_moat && (siege_moat(b, ch, u) || siege_moat(b, ct, u)))
                step = MOAT_PENALTY;
            n = bd_move_wide_indexes(ch, bd_left_side(bd_direction(ct, ch)), idx);
            for (i = 0; i < n; i++) {
                int nh = idx[i], nt, nn, rev;
                unsigned ncost, ndist;
                if (!passable_from(b, u, nh, ch))
                    continue;
                nt = bd_left_side(bd_direction(ch, nh)) ? nh + 1 : nh - 1;
                nn = node_of(nh, nt);
                if (nn == start)
                    continue;
                rev = nn == flipped; /* turning around is not a movement */
                ncost = c->cost[cur] + (rev ? 0u : step);
                ndist = c->dist[cur] + (rev ? 0u : 1u);
                if (c->from[nn] == -1 || c->cost[nn] > ncost) {
                    c->from[nn] = (int16_t)cur;
                    c->cost[nn] = ncost;
                    c->dist[nn] = (uint8_t)(ndist > 255 ? 255 : ndist);
                    if (qn < (int)(sizeof q / sizeof q[0]))
                        q[qn++] = (int16_t)nn;
                }
            }
        } else {
            /* bd_around (the board's neighbour table) and passable, inline */
            const int8_t *nb;
            unsigned ccost, ndist;
            if (moat && ch != start_moat && siege_moat(b, ch, u))
                step = MOAT_PENALTY;
            if (!bd_valid(ch))
                continue;
            nb = bd_nb_tab[ch];
            ccost = c->cost[cur] + step;
            ndist = c->dist[cur] + 1 > 255 ? 255 : c->dist[cur] + 1u;
            for (i = 0; i < 6; i++) {
                int cell = nb[i], nn;
                if (cell < 0 || b->obj[cell] != 0 || b->at[cell] >= 0)
                    continue;
                nn = cell * 2;
                if (nn == start)
                    continue;
                if (c->from[nn] == -1 || c->cost[nn] > ccost) {
                    c->from[nn] = (int16_t)cur;
                    c->cost[nn] = ccost;
                    c->dist[nn] = (uint8_t)ndist;
                    if (qn < (int)(sizeof q / sizeof q[0]))
                        q[qn++] = (int16_t)nn;
                }
            }
        }
    }
}

static BattlePathCache *cache(const Battle *cb, int ui)
{
    Battle *b = (Battle *)cb; /* the cache is mutable state, also for const queries */
    const BattleUnit *u = &b->u[ui];
    unsigned speed = 0;
    int wide = 0, flying = 0, k, known = 0;
    BattlePathCache *c;

    for (k = 0; k < 2; k++) {
        c = &b->pc[k];
        if (c->unit == ui && c->head == u->head && c->tail == u->tail && c->gen == b->gen) {
            if (!known) { /* the unit's speed and kind only when the position matches */
                speed = u_speed(u), wide = u_wide(u), flying = u_flying(u);
                known = 1;
            }
            if (c->speed == speed && c->wide == wide && c->flying == flying)
                return c;
        }
    }
    if (!known)
        speed = u_speed(u), wide = u_wide(u), flying = u_flying(u);
    c = &b->pc[b->pc_next];
    b->pc_next ^= 1;
    c->unit = (int8_t)ui;
    c->head = u->head;
    c->tail = u->tail;
    c->speed = (uint8_t)speed;
    c->wide = (uint8_t)wide;
    c->flying = (uint8_t)flying;
    c->gen = b->gen;
    evaluate(b, ui, c);
    return c;
}

int bpath_reachable(const Battle *b, int ui, int head, int tail, int on_turn)
{
    const BattlePathCache *c;
    int n;

    if (!bd_valid(head))
        return 0;
    c = cache(b, ui);
    n = node_of(head, tail);
    if (c->from[n] == -1)
        return 0;
    if (u_wide(&b->u[ui]) ? tail < 0 : tail >= 0)
        return 0;
    return !on_turn || c->cost[n] <= c->speed;
}

unsigned bpath_cost(const Battle *b, int ui, int head, int tail)
{
    return cache(b, ui)->cost[node_of(head, tail)];
}

unsigned path_dist(const Battle *b, int ui, int head, int tail)
{
    return cache(b, ui)->dist[node_of(head, tail)];
}

int pos_reachable(const Battle *b, int ui, int dst, int speed, int *head, int *tail)
{
    const BattleUnit *u = &b->u[ui];
    int h, t;

#define REACH(hh, tt) \
    (speed >= 0 ? (bpath_reachable(b, ui, hh, tt, 0) && bpath_cost(b, ui, hh, tt) <= (unsigned)speed) \
                : bpath_reachable(b, ui, hh, tt, 1))
    if (!bd_valid(dst))
        return 0;
    if (u_wide(u)) {
        unsigned tdir = u->reflect ? BD_RIGHT : BD_LEFT, hdir = u->reflect ? BD_LEFT : BD_RIGHT;
        if (bd_dir_valid(dst, tdir)) {
            h = dst;
            t = bd_neighbour(dst, tdir);
            if (REACH(h, t)) {
                *head = h;
                *tail = t;
                return 1;
            }
        }
        if (bd_dir_valid(dst, hdir)) {
            h = bd_neighbour(dst, hdir);
            t = dst;
            if (REACH(h, t)) {
                *head = h;
                *tail = t;
                return 1;
            }
        }
        return 0;
    }
    if (REACH(dst, -1)) {
        *head = dst;
        *tail = -1;
        return 1;
    }
    return 0;
#undef REACH
}

int bpath_build(const Battle *b, int ui, int head, int tail, int8_t *out)
{
    const BattlePathCache *c = cache(b, ui);
    int8_t tmp[2 * BATTLE_CELLS];
    int n = node_of(head, tail), len = 0, last = -1, i, wide = u_wide(&b->u[ui]), start;

    start = node_of(b->u[ui].head, b->u[ui].tail);
    while (c->from[n] != -1 && len < (int)sizeof tmp) {
        int from;
        if (n == start)
            break;
        from = c->from[n];
        if (c->cost[n] > c->speed) { /* reachable in principle, not on this turn */
            n = from;
            continue;
        }
        if (wide && last < 0)
            last = n;
        tmp[len++] = (int8_t)(n / 2);
        n = from;
    }
    for (i = 0; i < len / 2; i++) {
        int8_t t = tmp[i];
        tmp[i] = tmp[len - 1 - i];
        tmp[len - 1 - i] = t;
    }
    /* the last reachable position of a wide unit may face the other way: add a U-turn */
    if (wide && len > 0 && len < (int)sizeof tmp) {
        int lh = last / 2, lt = node_tail(last);
        if ((lh < lt) != (head < tail))
            tmp[len++] = (int8_t)lt;
    }
    if (len > BATTLE_MAX_PATH) { /* cannot happen with speeds up to Instant + Haste */
        memmove(tmp, tmp + len - BATTLE_MAX_PATH, BATTLE_MAX_PATH);
        len = BATTLE_MAX_PATH;
    }
    memcpy(out, tmp, (size_t)len);
    return len;
}

int bpath_closest(const Battle *b, int ui, int head, int tail, int *oh, int *ot)
{
    const BattlePathCache *c = cache(b, ui);
    int n = node_of(head, tail), start = node_of(b->u[ui].head, b->u[ui].tail), guard = 0;

    while (c->from[n] != -1 && guard++ < 2 * BATTLE_CELLS) {
        int from;
        if (n == start)
            break;
        from = c->from[n];
        if (c->cost[n] > c->speed) {
            n = from;
            continue;
        }
        if (u_wide(&b->u[ui])) {
            int rh = n / 2, rt = node_tail(n);
            if ((rh < rt) != (head < tail)) { /* turn it over */
                int t = rh;
                rh = rt;
                rt = t;
            }
            *oh = rh;
            *ot = rt;
        } else {
            *oh = n / 2;
            *ot = -1;
        }
        return 1;
    }
    return 0;
}

int bpath_all_moves(const Battle *b, int ui, uint8_t mask[BATTLE_CELLS])
{
    const BattlePathCache *c = cache(b, ui);
    int n, cnt = 0, start = node_of(b->u[ui].head, b->u[ui].tail);

    memset(mask, 0, BATTLE_CELLS);
    for (n = 0; n < 2 * BATTLE_CELLS; n++) {
        if (n == start || c->from[n] == -1 || c->cost[n] > c->speed)
            continue;
        if (!mask[n / 2])
            cnt++;
        mask[n / 2] = 1;
    }
    return cnt;
}

int can_attack_from_cell(const Battle *b, int ui, int from)
{
    const BattleUnit *u = &b->u[ui];
    int h, t;

    if (!pos_reachable(b, ui, from, -1, &h, &t))
        return 0;
    /* Board::CanAttackFromCell: from a moat cell only where the unit already stands (flyers are
     * not stopped by the moat) */
    if (!siege_moat(b, from, u) || u_flying(u))
        return 1;
    return from == u->head || (u_wide(u) && from == u->tail);
}

int can_attack_target_from(const Battle *b, int ai, int ti, int dst)
{
    const BattleUnit *tg = &b->u[ti];
    int h, t, k, cells[2];

    if (!pos_reachable(b, ai, dst, -1, &h, &t))
        return 0;
    cells[0] = h;
    cells[1] = t;
    for (k = 0; k < 2; k++) {
        if (cells[k] < 0)
            continue;
        if (pos_cell_distance(tg->head, tg->tail, cells[k]) > 1)
            continue;
        if (!can_attack_from_cell(b, ai, cells[k]))
            continue;
        return 1;
    }
    return 0;
}
