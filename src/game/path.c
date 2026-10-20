#include "path.h"

#include <stdlib.h>
#include <string.h>

#include "ground.h"
#include "objinfo.h"
#include "pass.h"

#define ROAD_PENALTY 75

/* fheroes2 Direction::allNeighboringDirections, in its order (it decides ties). */
static const uint8_t neighbours[8] = { D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_RIGHT, D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT };

static int dx_of(unsigned d) { return (d & (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT)) ? -1 : 0; }
static int dy_of(unsigned d) { return (d & (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_TOP | D_TOP_RIGHT)) ? -1 : 0; }
static int is_diagonal(unsigned d) { return (d & (D_TOP_LEFT | D_TOP_RIGHT | D_BOTTOM_RIGHT | D_BOTTOM_LEFT)) != 0; }

/* Direction from tile a to the neighbouring tile b, 0 if not neighbours. */
static unsigned dir_between(const World *w, int32_t a, int32_t b)
{
    int dx = b % w->map.w - a % w->map.w, dy = b / w->map.w - a / w->map.w, i;
    for (i = 0; i < 8; i++)
        if (dx_of(neighbours[i]) == dx && dy_of(neighbours[i]) == dy)
            return neighbours[i];
    return 0;
}

/* The tile one step from index in direction d, -1 off the map. */
static int32_t step_to(const World *w, int32_t index, unsigned d)
{
    int x = index % w->map.w + dx_of(d), y = index / w->map.w + dy_of(d);
    if (x < 0 || y < 0 || x >= w->map.w || y >= w->map.h)
        return -1;
    return y * w->map.w + x;
}

/* The tile's main object type, heroes included (fheroes2 Tile::getMainObjectType()). */
static unsigned tile_type(const World *w, int32_t i)
{
    return w->types[i];
}

static int can_move(const World *w, int32_t from, unsigned d)
{
    return pass_can_move_ex(&w->map, w->pass, w->types, from, d, C_NONE);
}

static uint32_t tile_penalty(const World *w, int32_t i, unsigned skill)
{
    return tile_has_road(&w->map, i) ? ROAD_PENALTY : ground_tile_penalty(&w->map, i, skill);
}

static int walk_through(const World *w, int32_t i, int from_water)
{
    unsigned t = tile_type(w, i);
    if (t == OBJ_HERO || t == OBJ_MONSTER || t == OBJ_BOAT)
        return 0;
    if (obj_is_pickup(t) || obj_is_ingame_action(t, from_water))
        return 0;
    return from_water == tile_is_water(&w->map, i);
}

/* Monsters next to tile i that attack a hero stepping on it (fheroes2
 * getMonstersProtectingTile). Returns how many, their tiles in out. */
static int protecting_monsters(const World *w, int32_t i, int32_t out[9])
{
    unsigned t = tile_type(w, i);
    uint16_t pass_here = w->pass[i];
    int n = 0, k;
    if (obj_need_stay_front(t)) {
        if (t == OBJ_MONSTER)
            out[n++] = i;
        return n;
    }
    for (k = 0; k < 8; k++) {
        unsigned to = neighbours[k], from = 0;
        int32_t m = step_to(w, i, to);
        uint16_t pm;
        if (m < 0 || tile_type(w, m) != OBJ_MONSTER || tile_is_water(&w->map, i) != tile_is_water(&w->map, m))
            continue;
        pm = w->pass[m];
        from = dir_between(w, m, i);
        if ((pass_here & to) && (pm & from))
            out[n++] = m;
        else if ((from == D_TOP_LEFT && (pass_here & D_BOTTOM) && (pm & D_LEFT)) ||
                 (from == D_TOP_RIGHT && (pass_here & D_BOTTOM) && (pm & D_RIGHT)) ||
                 (from == D_BOTTOM_RIGHT && (pass_here & D_TOP) && (pm & D_RIGHT)) ||
                 (from == D_BOTTOM_LEFT && (pass_here & D_TOP) && (pm & D_LEFT)))
            out[n++] = m;
    }
    /* The tile itself holds a monster too (fheroes2 checks it last). */
    if (t == OBJ_MONSTER)
        out[n++] = i;
    return n;
}

static uint32_t subtract_points(uint32_t points, uint32_t used, uint32_t max)
{
    if (!max)
        return 0;
    if (points < used)
        return max - used; /* the move happens at the start of a new turn */
    return points - used;
}

/* fheroes2 WorldPathfinder::getMovementPenalty. */
static uint32_t move_penalty(const Pathfinder *pf, const World *w, int32_t from, int32_t to, unsigned d)
{
    uint32_t p = tile_has_road(&w->map, from) && tile_has_road(&w->map, to) ? ROAD_PENALTY : ground_tile_penalty(&w->map, from, pf->skill);
    if (is_diagonal(d))
        p = p * 3 / 2;
    if (pf->max_points) {
        uint32_t left = pf->nodes[from].remaining, straight = tile_penalty(w, from, pf->skill);
        if (left >= straight && left < p)
            return left; /* the last move of the turn */
    }
    return p;
}

static void push(Pathfinder *pf, size_t *n, int32_t i)
{
    if (*n == pf->queue_cap) {
        size_t cap = pf->queue_cap * 2;
        int32_t *q = realloc(pf->queue, cap * sizeof *q);
        if (!q)
            return; /* out of memory: the search ends early */
        pf->queue = q;
        pf->queue_cap = cap;
    }
    pf->queue[(*n)++] = i;
}

static void relax(Pathfinder *pf, const World *w, size_t *n, int32_t cur, int32_t to, unsigned d, int enqueue)
{
    uint32_t pen = move_penalty(pf, w, cur, to, d), cost = pf->nodes[cur].cost + pen;
    PathNode *nn = &pf->nodes[to];
    if (nn->from == -1 || nn->cost > cost) {
        nn->from = cur;
        nn->cost = cost;
        nn->remaining = subtract_points(pf->nodes[cur].remaining, pen, pf->max_points);
        if (enqueue)
            push(pf, n, to);
    }
}

static void search(Pathfinder *pf, const World *w)
{
    size_t n = 0, done;
    int32_t size = w->map.w * w->map.h, i;
    int from_water = tile_is_water(&w->map, pf->start);

    for (i = 0; i < size; i++)
        pf->nodes[i].from = -1, pf->nodes[i].cost = 0, pf->nodes[i].remaining = 0;
    pf->nodes[pf->start].remaining = pf->start_points;
    push(pf, &n, pf->start);

    for (done = 0; done < n; done++) {
        int32_t cur = pf->queue[done], monsters[9];
        int first = cur == pf->start, nm, k;
        if (!first && !walk_through(w, cur, from_water))
            continue;
        nm = first ? 0 : protecting_monsters(w, cur, monsters);
        if (nm) {
            /* A guarded tile: the only way on is to attack one of the monsters. */
            for (k = 0; k < nm; k++) {
                unsigned d = dir_between(w, cur, monsters[k]);
                if (!d || !can_move(w, cur, d))
                    continue;
                relax(pf, w, &n, cur, monsters[k], d, 0);
            }
            continue;
        }
        for (k = 0; k < 8; k++) {
            int32_t to = step_to(w, cur, neighbours[k]);
            if (to < 0 || !can_move(w, cur, neighbours[k]) || to == pf->start)
                continue;
            relax(pf, w, &n, cur, to, neighbours[k], 1);
        }
    }
}

int path_init(Pathfinder *pf, const World *w)
{
    memset(pf, 0, sizeof *pf);
    pf->start = -1;
    pf->nodes = calloc((size_t)w->map.w * w->map.h, sizeof *pf->nodes);
    pf->queue_cap = (size_t)w->map.w * w->map.h;
    pf->queue = malloc(pf->queue_cap * sizeof *pf->queue);
    return pf->nodes && pf->queue ? 0 : -1;
}

void path_free(Pathfinder *pf)
{
    free(pf->nodes);
    free(pf->queue);
    memset(pf, 0, sizeof *pf);
}

void path_update(Pathfinder *pf, const World *w, const Hero *h)
{
    int32_t start = world_index(w, h->x, h->y);
    uint32_t max = h->move_points; /* TODO: GetMaxMovePoints once armies and skills exist */
    uint8_t skill = 0;             /* TODO: the hero's Pathfinding level */
    if (pf->start == start && pf->start_points == h->move_points && pf->max_points == max && pf->color == h->color &&
        pf->skill == skill)
        return;
    pf->start = start;
    pf->start_points = h->move_points;
    pf->max_points = max;
    pf->color = h->color;
    pf->skill = skill;
    search(pf, w);
}

uint32_t path_cost(const Pathfinder *pf, int32_t target)
{
    return pf->nodes[target].cost;
}

int path_build(const Pathfinder *pf, const World *w, int32_t target, Path *out)
{
    int32_t cur = target, chain[MAX_PATH];
    int n = 0, i;

    out->len = out->done = 0;
    out->dest = -1;
    if (target < 0 || pf->start < 0 || pf->nodes[target].cost == 0)
        return 0;
    while (cur != pf->start) {
        if (cur < 0 || n == MAX_PATH)
            return 0; /* broken chain, or longer than a Path holds */
        chain[n++] = cur;
        cur = pf->nodes[cur].from;
    }
    for (i = 0; i < n; i++) {
        int32_t to = chain[n - 1 - i], from = pf->nodes[to].from;
        out->steps[i].dir = (uint8_t)dir_between(w, from, to);
        out->steps[i].penalty = (uint16_t)(pf->nodes[to].cost - pf->nodes[from].cost);
    }
    out->len = (int16_t)n;
    out->dest = target;
    return n;
}
