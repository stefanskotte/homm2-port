/* Hero pathfinding on the adventure map: fheroes2's PlayerWorldPathfinder, which finds the
 * cheapest route the way the original does, including its "last move" rule (a hero with
 * points left for one straight step over its tile may always make one more step).
 *
 * The search runs over the whole map from the hero and is kept until the hero, its
 * movement points or the map change, so routes to many targets cost one search. On a 68030 a
 * big one (a sea) takes seconds: the map screen runs it ahead in the frames' spare time
 * (path_update_step), and a click before it is done searches only as far as its target when
 * the hero gets there today (path_update_to: the same cost, path.c day_run). */
#ifndef H2_PATH_H
#define H2_PATH_H

#include "world.h"

typedef struct {
    int32_t from;       /* tile the cheapest route comes from, -1 if not reached */
    uint32_t cost;      /* movement points from the start */
    uint32_t remaining; /* points left on arrival (in the turn of arrival) */
} PathNode;

typedef struct {
    uint32_t cost;
    int32_t tile;
} PathEntry;

/* Today's search's tile (path_update_to): its route's last step and cost. */
typedef struct {
    uint16_t from;      /* DAY_NONE: not reached */
    uint16_t cost;
} PathDay;
#define DAY_NONE 0xFFFFu

typedef struct {
    PathNode *nodes;   /* per map tile */
    uint16_t *tile;    /* per map tile, made as the search reaches it: its ground penalty, TILE_ROAD */
    int32_t *queue;    /* tiles to explore, first in first out, duplicates allowed */
    size_t queue_cap;
    size_t qn, qdone;  /* the queue's length, the tiles explored (path_update_step) */
    uint8_t pending;   /* the search is begun but not finished */
    /* today's search (path_update_to), beside the whole one: */
    PathDay *day;      /* per map tile */
    PathEntry *heap;   /* tiles to explore, cheapest first */
    size_t heap_n, heap_cap;
    size_t day_n;      /* tiles reached so far */
    uint8_t day_begun;
    uint8_t use_day;   /* path_build and path_cost answer from it (the last path_update_to did) */
    int32_t start;
    uint32_t start_points, max_points;
    uint8_t color, skill;
    uint8_t allies;    /* the colour's allies (their heroes and castle entrances are closed) */
} Pathfinder;

int path_init(Pathfinder *pf, const World *w);
void path_free(Pathfinder *pf);
/* Search from the hero (again only if something it depends on changed). */
void path_update(Pathfinder *pf, const World *w, const Hero *h);
/* The route to target only (for path_build of target; path_cost of other tiles may be wrong
 * after it): if the search is not done, and the hero gets there today, today's search as far as
 * the tiles cheaper than target (carried on by the next path_update_to); else all of it. */
void path_update_to(Pathfinder *pf, const World *w, const Hero *h, int32_t target);
/* The same a part at a time, for spare time: explores up to tiles more of the search's queue;
 * returns whether some are left (path_update then does them). The routes are the same. */
int path_update_step(Pathfinder *pf, const World *w, const Hero *h, unsigned tiles);
/* Route to target into out; returns its length, 0 if unreachable. */
int path_build(const Pathfinder *pf, const World *w, int32_t target, Path *out);
/* Movement points needed to get to target, 0 if unreachable. */
uint32_t path_cost(const Pathfinder *pf, int32_t target);

/* Invalidate the search (the map or a hero moved). */
static inline void path_reset(Pathfinder *pf) { pf->start = -1; }

#endif
