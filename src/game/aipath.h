/* Pathfinding for computer players: fheroes2's AIWorldPathfinder (world/world_pathfinding.cpp,
 * GPL-2.0-or-later), the variant of the player's pathfinder (path.h) that the AI planner uses.
 *
 * Differences to the player's search, as in fheroes2:
 *  - a tile guarded by wandering monsters is accessible (and walked over) when the army is
 *    strong enough: protector strength * advantage <= army strength (isTileAccessibleForAI);
 *    tiles behind monsters that are too strong are unreachable;
 *  - beatable monsters, enemy heroes (not in castles), pickups (resources, chests, artifacts
 *    without a purchase / skill condition...) are "walked through": the hero takes them on the
 *    way (isTileAvailableForWalkThroughForAIWithArmy); stepping off such a tile costs the step
 *    onto it again (the hero first acts on the object from in front);
 *  - aipath_build() with nearest_object cuts the route at the first object on it
 *    (buildPath(target, accountNearestObject)), so the hero visits that first;
 *  - the fog of war of the AI's colour blocks movement (Tile::isPassableFrom without
 *    ignoreFog): the AI only plans over what it has seen.
 *  - boats: a boat on the shore is walked through (boarding it is a step of the route), a hero
 *    on the water may step ashore; boarding and going ashore cost all the move points left that
 *    day (or a whole day's when they are not enough), as AIWorldPathfinder::getMovementPenalty;
 *    the move points of a day are the land's or the water's by the tile a step starts from;
 *  - with Summon Boat available (AiPath.summon), a step from the shore onto a water tile a boat
 *    can be summoned on is allowed (isMovementAllowedForColor) and counts as boarding;
 *  - Town Gate / Town Portal (AiPath.town): the castles they reach are entered from the start at
 *    the spell's move points (processWorldMap's processTownPortal); the route's first step is then
 *    not a neighbour (aipath_first_step);
 *  - aipath_dd_path: buildDimensionDoorPath.
 *  - Stone Liths / Whirlpools: a route that enters one goes on from its other ends (at no cost;
 *    which one the hero comes out of is chance), not past it; one that came out of one goes on
 *    around it (AIWorldPathfinder::processCurrentNode);
 *  - a barrier whose tent the kingdom visited is walked through (the hero speaks the word).
 * Not ported (TODO): patrol limits.
 *
 * Speed (68030 target): the passability of each step (pass_can_move_ex) is cached per tile as an
 * 8-bit direction mask, the straight ground penalty per Pathfinding level, "a monster is next to
 * this tile" and the strength of monster stacks are cached too. The caches live across turns
 * (aipath_sync refreshes what other players changed); within a turn the caller refreshes them
 * around tiles that change (aipath_refresh). Nodes carry a search generation, so a search only
 * touches the tiles it reaches. A search can be capped at a cost (aipath_search_*: cap): nodes
 * dearer than that are not entered, which bounds the work to the area a hero can reach in a few
 * days. The search itself is fheroes2's FIFO label-correcting one, so routes and their tie
 * breaks are the same as fheroes2's within the cap.
 *
 * Army strengths are army.h units (fheroes2 strength * 10); advantages are given * 10
 * (fheroes2 ARMY_ADVANTAGE_* doubles 0.8 / 1.3 / 1.5 / 1.8 -> 8 / 13 / 15 / 18). */
#ifndef H2_AIPATH_H
#define H2_AIPATH_H

#include <stddef.h>
#include <stdint.h>

#include "fog.h"
#include "world.h"

#define AI_ADV_DESPERATE 8 /* ARMY_ADVANTAGE_DESPERATE * 10 */
#define AI_ADV_SMALL 13
#define AI_ADV_MEDIUM 15
#define AI_ADV_LARGE 18

typedef struct {
    int32_t from;       /* -1 = not reached */
    uint32_t cost;      /* 0 = not reached (the start has cost 0 too) */
    uint16_t remaining; /* move points left on arrival in the turn of arrival */
    uint16_t gen;       /* search generation the node belongs to (else: not reached) */
    uint8_t flags;      /* per-search cache: AIN_* */
    uint8_t pad[3];     /* 16 bytes: indexing by shift */
} AiNode;

typedef struct {
    int w, h, n;
    uint8_t color;          /* whose fog limits movement */
    const Fog *fog;         /* NULL: no fog */
    uint8_t *mask;          /* per tile: bit k set = a step in pass_dirs[k] is allowed (fog not included) */
    uint8_t *smask;         /* per tile: bit k set = a step in pass_dirs[k] onto water a boat can be
                             * summoned on (only with Summon Boat; not in mask) */
    uint8_t *pen;           /* per tile, 4 entries: straight ground penalty by Pathfinding level */
    uint8_t *guard;         /* per tile: bit 0: a monster on it or next to it; AIP_KNOWN: mask,
                             * smask and guard computed (aipath_ensure) */
    uint8_t *xs, *ys;       /* per tile: its coordinates (maps are at most 144 wide) */
    uint8_t *fogblk;        /* per 8x8 block: how many of its tiles are fogged for color */
    int bw, bh;             /* blocks per row / column */
    int span_radius;        /* half widths of the scouting disc rows for this radius */
    uint8_t span[64];
    uint32_t *mstr;         /* per tile: army strength of the monster there (0 = not computed) */
    int32_t *mset;          /* the tiles whose mstr was computed since the last sync (msetn of
                             * them; more than AIP_MSET: all of mstr is cleared) */
    int msetn;
    uint16_t *snap_pass, *snap_types; /* World.pass / types when the caches were last synced */
    AiNode *nodes;
    int32_t *queue;
    size_t qcap, qn;        /* the last search's queue (every node it reached, duplicates allowed) */
    int32_t off[8];         /* index offset per pass_dirs[k] */
    uint16_t gen;
    /* the last search */
    int32_t start;
    uint32_t start_points, max_points, max_water, strength, cap; /* max_points: on land */
    uint8_t skill, adv10, bag_full, has_book;
    /* Set by the caller before aipath_search_hero (aipath_search_army clears them): */
    uint8_t summon;         /* Summon Boat may be cast on the way (_isSummonBoatSpellAvailable) */
    uint8_t ntown;          /* castles reached by Town Gate / Town Portal from the start */
    int32_t town[72];
    uint32_t town_cost;     /* their spell's move points */
    /* the map's stone liths and whirlpools (advmap_teleports), made by aipath_init */
    struct AdvTeleport *tp;
    int ntp;
    /* statistics */
    unsigned long searches, expanded, reached;
} AiPath;

/* Allocate for w's map. 0 on success, -1 if out of memory. The step masks of a tile are made the
 * first time something asks for them (aipath_ensure): a whole-map fill took seconds on the
 * 68030 on the larger maps, a search touches a few hundred tiles. */
int aipath_init(AiPath *p, const World *w);
#define AIP_KNOWN 0x80
#define AIP_MSET 1024
void aipath_ensure_tile(AiPath *p, const World *w, int32_t tile);
/* mask, smask and guard of tile are made */
static inline void aipath_ensure(AiPath *p, const World *w, int32_t tile)
{
    if (!(p->guard[tile] & AIP_KNOWN))
        aipath_ensure_tile(p, w, tile);
}
void aipath_free(AiPath *p);
/* Start of a turn: take the fog of colour, forget cached monster strengths and refresh the
 * caches wherever World.pass / World.types differ from the last sync (other players moved). */
void aipath_sync(AiPath *p, const World *w, const Fog *fog, uint8_t color);
/* Recompute the caches of every tile in [x0..x1] x [y0..y1] widened by margin (clipped). Call
 * after World.pass / World.types / a monster stack changed there. */
void aipath_refresh(AiPath *p, const World *w, int x0, int y0, int x1, int y1, int margin);
void aipath_refresh_tile(AiPath *p, const World *w, int tile); /* margin 2 around one tile */
/* The fog of p->color changed in [x0..x1] x [y0..y1] (fog_clear_radius): update the fogged-tile
 * counts per block that aipath_fog_count uses to skip fog-free areas. */
void aipath_fog_changed(AiPath *p, int x0, int y0, int x1, int y1);
/* A hero arrived on / left tile (World.types changed there between OBJ_HERO and the object under
 * it): on land the step masks do not depend on it, near water they do. */
void aipath_hero_moved(AiPath *p, const World *w, int32_t tile);
/* Forget the cached monster strength of tile (its stack changed). */
static inline void aipath_monster_changed(AiPath *p, int tile) { p->mstr[tile] = 0; }

/* Search for hero (reEvaluateIfNeeded(hero)): its position, move points, Pathfinding, army
 * strength with its attack/defense; adv10: minimal advantage over guards; cap: 0 = whole map;
 * max_land, max_water: the hero's move points of a day on land and on the water. */
void aipath_search_hero(AiPath *p, const World *w, int hero, unsigned adv10, uint32_t cap, uint32_t max_land, uint32_t max_water);
/* Search for a non-hero army or another player's hero seen by p->color (getDistance(start,
 * target, color, strength)): no move points (no "last move" rule), expert Pathfinding. */
void aipath_search_army(AiPath *p, const World *w, int32_t start, uint32_t strength, unsigned adv10, uint32_t cap);

static inline int aipath_reached(const AiPath *p, int32_t t) { return p->nodes[t].gen == p->gen; }
/* Cost of the route to target from the last search, 0 if unreachable (or the start). */
static inline uint32_t aipath_cost(const AiPath *p, int32_t target) { return aipath_reached(p, target) ? p->nodes[target].cost : 0; }
/* The tile the route to target comes from, -1 if none. */
static inline int32_t aipath_from(const AiPath *p, int32_t target) { return aipath_reached(p, target) ? p->nodes[target].from : -1; }
/* Route to target into out (Path of world.h). nearest_object: cut it at the first object on the
 * way (buildPath(target, true)). Returns the number of steps, 0 if unreachable or too long. */
int aipath_build(const AiPath *p, const World *w, int32_t target, int nearest_object, Path *out);
/* The first tile of the route to target after the start, -1 if unreachable. When it is not a
 * neighbour of the start the hero gets there by Town Gate / Town Portal (aipath_build then
 * returns 0). */
int32_t aipath_first_step(const AiPath *p, int32_t target);
/* A step from tile from in pass_dirs[k] is allowed (mask), or is a Summon Boat step (smask, if
 * the last search allowed them). */
static inline int aipath_step_ok(AiPath *p, const World *w, int32_t from, int k)
{
    aipath_ensure(p, w, from);
    return ((p->mask[from] | (p->summon ? p->smask[from] : 0)) >> k) & 1;
}
/* buildDimensionDoorPath(target) for the hero of the last aipath_search_hero: the tiles of the
 * jumps (at most max) into out, their number (0: no such route). sp: the spell points it may
 * spend, sp_cost: one cast's, uses: casts it may still make today, mp: its move points, dd_mp:
 * one cast's move points. */
int aipath_dd_path(AiPath *p, const World *w, int32_t target, uint32_t sp, uint32_t sp_cost, uint32_t uses, uint32_t mp, uint32_t dd_mp,
                   int32_t *out, int max);
/* Calls fn(tile, user) for each tile on the route to target (target excluded, start excluded)
 * (getObjectsOnTheWay's walk). */
void aipath_walk(const AiPath *p, int32_t target, void (*fn)(int32_t tile, void *user), void *user);

/* getFogDiscoveryTile: the reachable tile, safe for exploring, next to a fogged tile (or else
 * next to an unreachable one: *expansion = 0) that reveals something from the hero's scouting
 * radius, cheapest first. -1 if none (or no fog). */
int32_t aipath_fog_tile(AiPath *p, const World *w, unsigned scout_radius, int *expansion);

/* Maps::getFogTileCountToBeRevealed(tile, radius, p->color) (fog_count_to_reveal) by row spans;
 * at_most: stop counting there (1 = "is anything fogged"). 0 without fog. */
int aipath_fog_count(AiPath *p, int32_t tile, int radius, int at_most);

/* Maps::getMonstersProtectingTile(tile, check_object_on_tile): monster tiles whose stack attacks
 * a hero stepping on tile; returns their number (at most 9), tiles in out. */
int aipath_protecting_monsters(const World *w, int32_t tile, int check_tile, int32_t out[9]);
/* The army strength (army.h units) of the monster stack on tile (0 if none), cached. */
uint32_t aipath_monster_strength(AiPath *p, const World *w, int32_t tile);

/* isTileAvailableForWalkThrough (player rules): the hero would pass this tile without acting. */
int aipath_player_walk_through(const World *w, int32_t tile, int from_water);
/* GetApproximateDistance */
static inline int aipath_approx_dist(const World *w, int32_t a, int32_t b)
{
    int dx = a % w->map.w - b % w->map.w, dy = a / w->map.w - b / w->map.w;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx > dy ? dx + dy / 2 : dy + dx / 2;
}

#endif
