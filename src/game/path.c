#include "path.h"

#include <stdlib.h>
#include <string.h>

#include "ground.h"
#include "objinfo.h"
#include "pass.h"

#define ROAD_PENALTY 75

/* fheroes2 Direction::allNeighboringDirections, in its order (it decides ties). */
static const uint8_t neighbours[8] = { D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_RIGHT, D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT };

/* The same directions from the other side (neighbours[(k + 4) % 8]), and the steps. */
static const uint8_t reflected[8] = { D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT, D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_RIGHT };
static const int8_t ndx[8] = { -1, 0, 1, 1, 1, 0, -1, -1 };
static const int8_t ndy[8] = { -1, -1, -1, 0, 1, 1, 1, 0 };

/* Pathfinder.tile: not made yet, and the road flag next to the penalty. */
#define TILE_UNKNOWN 0xFFFFu
#define TILE_ROAD 0x8000u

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

/* The tile's main object type, heroes included (fheroes2 Tile::getMainObjectType()). */
static unsigned tile_type(const World *w, int32_t i)
{
    return w->types[i];
}

/* Tile i's ground penalty and road flag, made the first time the search needs them (the road
 * test looks through the tile's parts). Out of line, as is can_step: the search's loop must stay
 * small for the 68020/030's 256-byte instruction cache. */
static __attribute__((noinline)) unsigned tile_info_make(Pathfinder *pf, const World *w, int32_t i)
{
    return pf->tile[i] = (uint16_t)(ground_tile_penalty(&w->map, i, pf->skill) | (tile_has_road(&w->map, i) ? TILE_ROAD : 0));
}

static inline unsigned tile_info(Pathfinder *pf, const World *w, int32_t i)
{
    unsigned t = pf->tile[i];
    return t != TILE_UNKNOWN ? t : tile_info_make(pf, w, i);
}

/* Tile::isPassableFrom(.., heroColor): an ally's hero and its castle entrance are closed */
static int allied_tile(const Pathfinder *pf, const World *w, int32_t to)
{
    unsigned t = w->types[to];
    if (t == OBJ_HERO && w->hero_at[to])
        return pf->allies >> w->heroes[w->hero_at[to] - 1].color & 1;
    if (t == OBJ_CASTLE) {
        int k = castle_find_entrance(w->castles, w->ncastles, OBJ_CASTLE, to % w->map.w, to / w->map.w);
        return k >= 0 && w->castles[k].color < 6 && (pf->allies >> w->castles[k].color & 1);
    }
    return 0;
}

static __attribute__((noinline)) int can_step(const Pathfinder *pf, const World *w, int32_t from, int32_t to, unsigned d)
{
    if (pf->allies && allied_tile(pf, w, to))
        return 0;
    return pass_can_move_to(&w->map, w->pass, w->types, from, to, d);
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

/* Monsters next to tile i (at x, y) that attack a hero stepping on it (fheroes2
 * getMonstersProtectingTile); off: the neighbours' index steps. Returns how many, their tiles
 * in out, the directions from i to them in dir (0: i itself). */
static int protecting_monsters(const World *w, int32_t i, int x, int y, const int32_t off[8], int32_t out[9], uint8_t dir[9])
{
    unsigned t = tile_type(w, i);
    uint16_t pass_here = w->pass[i];
    int n = 0, k, water = tile_is_water(&w->map, i);
    if (obj_need_stay_front(t)) {
        if (t == OBJ_MONSTER)
            out[n] = i, dir[n++] = 0;
        return n;
    }
    for (k = 0; k < 8; k++) {
        unsigned to = neighbours[k], from = reflected[k];
        int mx = x + ndx[k], my = y + ndy[k];
        int32_t m;
        uint16_t pm;
        if (mx < 0 || my < 0 || mx >= w->map.w || my >= w->map.h)
            continue;
        m = i + off[k];
        if (tile_type(w, m) != OBJ_MONSTER || water != tile_is_water(&w->map, m))
            continue;
        pm = w->pass[m];
        if ((pass_here & to) && (pm & from))
            out[n] = m, dir[n++] = (uint8_t)to;
        else if ((from == D_TOP_LEFT && (pass_here & D_BOTTOM) && (pm & D_LEFT)) ||
                 (from == D_TOP_RIGHT && (pass_here & D_BOTTOM) && (pm & D_RIGHT)) ||
                 (from == D_BOTTOM_RIGHT && (pass_here & D_TOP) && (pm & D_RIGHT)) ||
                 (from == D_BOTTOM_LEFT && (pass_here & D_TOP) && (pm & D_LEFT)))
            out[n] = m, dir[n++] = (uint8_t)to;
    }
    /* The tile itself holds a monster too (fheroes2 checks it last). */
    if (t == OBJ_MONSTER)
        out[n] = i, dir[n++] = 0;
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
static inline uint32_t move_penalty(Pathfinder *pf, const World *w, int32_t from, int32_t to, unsigned d)
{
    unsigned fi = tile_info(pf, w, from);
    uint32_t straight = fi & ~TILE_ROAD, p = (fi & TILE_ROAD) && (tile_info(pf, w, to) & TILE_ROAD) ? ROAD_PENALTY : straight;
    if (is_diagonal(d))
        p = p * 3 / 2;
    if (pf->max_points) {
        uint32_t left = pf->nodes[from].remaining;
        if (fi & TILE_ROAD)
            straight = ROAD_PENALTY;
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

static inline void relax(Pathfinder *pf, const World *w, size_t *n, int32_t cur, int32_t to, unsigned d, int enqueue)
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

/* The search, from pf->start: begun by search_begin, carried on by search_run. */
static void search_begin(Pathfinder *pf, const World *w)
{
    int32_t size = w->map.w * w->map.h, i;
    for (i = 0; i < size; i++)
        pf->nodes[i].from = -1, pf->nodes[i].cost = 0, pf->nodes[i].remaining = 0, pf->tile[i] = TILE_UNKNOWN;
    pf->nodes[pf->start].remaining = pf->start_points;
    pf->qn = pf->qdone = 0;
    push(pf, &pf->qn, pf->start);
    pf->pending = 1;
}

/* Explores up to limit more tiles of the queue (0: all); returns whether some are left. */
static int search_run(Pathfinder *pf, const World *w, size_t limit)
{
    size_t n = pf->qn, done = pf->qdone, end = limit ? done + limit : (size_t)-1;
    int from_water = tile_is_water(&w->map, pf->start), mw = w->map.w, mh = w->map.h, k;
    int32_t off[8];

    for (k = 0; k < 8; k++)
        off[k] = ndy[k] * mw + ndx[k];
    for (; done < n && done < end; done++) {
        int32_t cur = pf->queue[done], monsters[9];
        uint8_t mdir[9];
        int first = cur == pf->start, nm, x = cur % mw, y = cur / mw, edge = x == 0 || y == 0 || x == mw - 1 || y == mh - 1;
        if (!first && !walk_through(w, cur, from_water))
            continue;
        nm = first ? 0 : protecting_monsters(w, cur, x, y, off, monsters, mdir);
        if (nm) {
            /* A guarded tile: the only way on is to attack one of the monsters. */
            for (k = 0; k < nm; k++) {
                unsigned d = mdir[k];
                if (!d || !pass_can_move_to(&w->map, w->pass, w->types, cur, monsters[k], d))
                    continue;
                relax(pf, w, &n, cur, monsters[k], d, 0);
            }
            continue;
        }
        {
            /* relax() for the eight neighbours, the movement penalty's tile half (move_penalty)
             * once; a step that would not lower the neighbour's cost changes nothing, so the
             * passability is only asked for the others */
            unsigned fi = tile_info(pf, w, cur);
            uint32_t straight = fi & ~TILE_ROAD, last = fi & TILE_ROAD ? ROAD_PENALTY : straight;
            uint32_t ccost = pf->nodes[cur].cost, left = pf->nodes[cur].remaining, max = pf->max_points;
            for (k = 0; k < 8; k++) {
                int32_t to = cur + off[k];
                uint32_t p;
                PathNode *nn;
                if (edge && (x + ndx[k] < 0 || y + ndy[k] < 0 || x + ndx[k] >= mw || y + ndy[k] >= mh))
                    continue;
                if (to == pf->start)
                    continue;
                p = (fi & TILE_ROAD) && (tile_info(pf, w, to) & TILE_ROAD) ? ROAD_PENALTY : straight;
                if (!(k & 1)) /* the corners: even k (neighbours[]) */
                    p = p * 3 / 2;
                if (max && left >= last && left < p)
                    p = left; /* the last move of the turn */
                nn = &pf->nodes[to];
                if (nn->from != -1 && nn->cost <= ccost + p)
                    continue;
                if (!can_step(pf, w, cur, to, neighbours[k]))
                    continue;
                nn->from = cur;
                nn->cost = ccost + p;
                nn->remaining = subtract_points(left, p, max);
                push(pf, &n, to);
            }
        }
    }
    pf->qn = n, pf->qdone = done;
    pf->pending = done < n;
    return pf->pending;
}

int path_init(Pathfinder *pf, const World *w)
{
    memset(pf, 0, sizeof *pf);
    pf->start = -1;
    pf->nodes = calloc((size_t)w->map.w * w->map.h, sizeof *pf->nodes);
    pf->tile = malloc((size_t)w->map.w * w->map.h * sizeof *pf->tile);
    pf->queue_cap = (size_t)w->map.w * w->map.h;
    pf->queue = malloc(pf->queue_cap * sizeof *pf->queue);
    return pf->nodes && pf->tile && pf->queue ? 0 : -1;
}

void path_free(Pathfinder *pf)
{
    free(pf->nodes);
    free(pf->tile);
    free(pf->queue);
    memset(pf, 0, sizeof *pf);
}

/* Is the search pf has (finished or not) the one for h? If not, it begins h's. */
static void search_for(Pathfinder *pf, const World *w, const Hero *h)
{
    int32_t start = world_index(w, h->x, h->y);
    uint32_t max = world_max_move_points(w, h); /* GetMaxMovePoints: a whole day's on this ground */
    uint8_t skill = (uint8_t)herostats_skill_level(&h->st, SK_PATHFINDING);
    if (pf->start == start && pf->start_points == h->move_points && pf->max_points == max && pf->color == h->color &&
        pf->skill == skill)
        return;
    pf->start = start;
    pf->start_points = h->move_points;
    pf->max_points = max;
    pf->color = h->color;
    pf->allies = (uint8_t)(h->color < 6 ? w->cond.friends[h->color] & ~(1u << h->color) : 0);
    pf->skill = skill;
    search_begin(pf, w);
}

void path_update(Pathfinder *pf, const World *w, const Hero *h)
{
    search_for(pf, w, h);
    if (pf->pending)
        search_run(pf, w, 0);
}

int path_update_step(Pathfinder *pf, const World *w, const Hero *h, unsigned tiles)
{
    search_for(pf, w, h);
    return pf->pending && search_run(pf, w, tiles ? tiles : 1);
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
