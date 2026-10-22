/* AI pathfinding: see aipath.h. Ported from fheroes2 (GPL-2.0-or-later)
 * world/world_pathfinding.cpp (AIWorldPathfinder, isTileAvailableForWalkThroughForAIWithArmy,
 * isTileAccessibleForAIWithArmy, getFogDiscoveryTile, buildPath, getObjectsOnTheWay) and
 * maps/maps.cpp (getMonstersProtectingTile, isTileProtectionStrongerThan). */
#include "aipath.h"

#include <stdlib.h>
#include <string.h>

#include "ground.h"
#include "herodata.h"
#include "monster.h"
#include "objinfo.h"
#include "pass.h"
#include "tilestate.h"

#define ROAD_PENALTY 75

/* Per-search node flags (AiNode.flags). */
enum {
    AIN_ACC_KNOWN = 0x01, AIN_ACC = 0x02,     /* isTileAccessibleForAI cached */
    AIN_WL_KNOWN = 0x04, AIN_WL = 0x08,       /* walk-through from land */
    AIN_WW_KNOWN = 0x10, AIN_WW = 0x20,       /* walk-through from water */
    AIN_SEEN = 0x40, AIN_SEEN1 = 0x80         /* aipath_fog_tile looked at it (first / second pass) */
};

static int dx_of(unsigned d) { return (d & (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT)) ? -1 : 0; }
static int dy_of(unsigned d) { return (d & (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT)) ? 1 : (d & (D_TOP_LEFT | D_TOP | D_TOP_RIGHT)) ? -1 : 0; }
static int is_diag(unsigned k) { return !(k & 1); } /* pass_dirs order: TL, T, TR, R, BR, B, BL, L */

static int32_t step_to(const World *w, int32_t i, unsigned d)
{
    int x = i % w->map.w + dx_of(d), y = i / w->map.w + dy_of(d);
    if (x < 0 || y < 0 || x >= w->map.w || y >= w->map.h)
        return -1;
    return y * w->map.w + x;
}

/* The k (pass_dirs index) of the step from a to its neighbour b. */
static int k_between(const AiPath *p, int32_t a, int32_t b)
{
    int32_t d = b - a;
    int k;
    for (k = 0; k < 8; k++)
        if (p->off[k] == d)
            return k;
    return -1;
}

static unsigned dir_between(const World *w, int32_t a, int32_t b)
{
    int dx = b % w->map.w - a % w->map.w, dy = b / w->map.w - a / w->map.w, k;
    for (k = 0; k < 8; k++)
        if (dx_of(pass_dirs[k]) == dx && dy_of(pass_dirs[k]) == dy)
            return pass_dirs[k];
    return 0;
}

static int is_water(const World *w, int32_t i) { return (w->pass[i] & PF_WATER) != 0; }

/* Object type classes, from objinfo.h, as a table (the search asks for every tile it enters). */
enum { TC_STAY_FRONT = 0x01, TC_PICKUP = 0x02, TC_ACTION_LAND = 0x04, TC_ACTION_WATER = 0x08 };
static uint8_t type_class[OBJTAB_NTYPES];
static int type_class_done;

static void init_type_class(void)
{
    unsigned t;
    if (type_class_done)
        return;
    for (t = 0; t < OBJTAB_NTYPES; t++)
        type_class[t] = (uint8_t)((obj_need_stay_front(t) ? TC_STAY_FRONT : 0) | (obj_is_pickup(t) ? TC_PICKUP : 0) |
                                  (obj_is_ingame_action(t, 0) ? TC_ACTION_LAND : 0) | (obj_is_ingame_action(t, 1) ? TC_ACTION_WATER : 0));
    type_class_done = 1;
}

static unsigned tclass(unsigned t) { return t < OBJTAB_NTYPES ? type_class[t] : 0; }

static const uint8_t reflect_k[8] = { 4, 5, 6, 7, 0, 1, 2, 3 }; /* pass_dirs index of the opposite direction */

/* pass_can_move_ex(from, pass_dirs[k]) for a neighbour that is on the map: the same rules
 * (pass.c isMovementAllowedForColor / Tile::isPassableFrom) without its index arithmetic. */
static int can_step(const AiPath *p, const World *w, int32_t from, int k)
{
    const uint16_t *pass = w->pass;
    int32_t to = from + p->off[k];
    int from_water = (pass[from] & PF_WATER) != 0, to_water = (pass[to] & PF_WATER) != 0;
    if (!(pass[from] & pass_dirs[k]))
        return 0;
    if (from_water && is_diag((unsigned)k)) {
        /* a boat cannot sail diagonally through a corner formed by land */
        int32_t h = from + dx_of(pass_dirs[k]), v = from + dy_of(pass_dirs[k]) * p->w;
        if ((pass[to] & PF_WATER) && (!(pass[h] & PF_WATER) || !(pass[v] & PF_WATER)))
            return 0;
    }
    if (from_water) {
        if (to_water) {
            if (w->types[to] == OBJ_BOAT)
                return 0;
        } else if (!pass_can_disembark(pass, w->types, to)) {
            return 0;
        }
    } else if (to_water) {
        unsigned t = w->types[to];
        if (t != OBJ_SHIPWRECK && t != OBJ_HERO && t != OBJ_BOAT)
            return 0;
    }
    return (pass[to] & pass_dirs[reflect_k[k]]) != 0;
}

/* ---------------------------------------------------------------- caches */

/* Directions (pass_dirs bits) that stay on the map from (x, y). */
static unsigned on_map_dirs(const AiPath *p, int x, int y)
{
    unsigned d = DIRECTION_ALL & ~(unsigned)D_CENTER;
    if (x == 0)
        d &= ~(unsigned)(D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT);
    if (x == p->w - 1)
        d &= ~(unsigned)(D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT);
    if (y == 0)
        d &= ~(unsigned)(D_TOP_LEFT | D_TOP | D_TOP_RIGHT);
    if (y == p->h - 1)
        d &= ~(unsigned)(D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT);
    return d;
}

/* Tile::isSuitableForSummoningBoat */
static int summon_tile(const World *w, int32_t t)
{
    unsigned ty = w->types[t];
    return (w->pass[t] & PF_WATER) && (w->pass[t] & PF_SUMMON_PARTS) && ty != OBJ_HERO && ty != OBJ_EVENT;
}

static void refresh_one(AiPath *p, const World *w, int32_t i, int x, int y)
{
    uint8_t m = 0, sm = 0, g = w->types[i] == OBJ_MONSTER;
    unsigned ok = on_map_dirs(p, x, y), exits = PASS_DIRS(w->pass[i]) & ok;
    int k, land = !(w->pass[i] & PF_WATER);
    for (k = 0; k < 8; k++) {
        unsigned d = pass_dirs[k];
        int32_t to;
        if (!(ok & d))
            continue;
        to = i + p->off[k];
        if (w->types[to] == OBJ_MONSTER)
            g = 1;
        if ((exits & d) && can_step(p, w, i, k))
            m |= (uint8_t)(1u << k);
        else if (land && (exits & d) && summon_tile(w, to) && (w->pass[to] & pass_dirs[reflect_k[k]]))
            sm |= (uint8_t)(1u << k); /* isMovementAllowedForColor's Summon Boat case */
    }
    p->mask[i] = m;
    p->smask[i] = sm;
    p->guard[i] = g;
    p->mstr[i] = 0;
}

void aipath_refresh(AiPath *p, const World *w, int x0, int y0, int x1, int y1, int margin)
{
    int x, y;
    x0 -= margin, y0 -= margin, x1 += margin, y1 += margin;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > p->w - 1)
        x1 = p->w - 1;
    if (y1 > p->h - 1)
        y1 = p->h - 1;
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            refresh_one(p, w, y * p->w + x, x, y);
}

void aipath_fog_changed(AiPath *p, int x0, int y0, int x1, int y1)
{
    int bx, by, bx0, by0, bx1, by1;
    uint8_t bit;
    if (!p->fog)
        return;
    bit = FOG_BIT(p->color);
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > p->w - 1)
        x1 = p->w - 1;
    if (y1 > p->h - 1)
        y1 = p->h - 1;
    bx0 = x0 >> 3, by0 = y0 >> 3, bx1 = x1 >> 3, by1 = y1 >> 3;
    for (by = by0; by <= by1; by++)
        for (bx = bx0; bx <= bx1; bx++) {
            int x, y, xe = bx * 8 + 8 > p->w ? p->w : bx * 8 + 8, ye = by * 8 + 8 > p->h ? p->h : by * 8 + 8;
            unsigned n = 0;
            for (y = by * 8; y < ye; y++) {
                const uint8_t *row = p->fog->bits + (size_t)y * p->w;
                for (x = bx * 8; x < xe; x++)
                    n += (row[x] & bit) != 0;
            }
            p->fogblk[by * p->bw + bx] = (uint8_t)n;
        }
}

void aipath_hero_moved(AiPath *p, const World *w, int32_t tile)
{
    int x = p->xs[tile], y = p->ys[tile], k;
    unsigned ok = on_map_dirs(p, x, y);
    int water = (w->pass[tile] & PF_WATER) != 0;
    for (k = 0; k < 8 && !water; k++)
        if ((ok & pass_dirs[k]) && (w->pass[tile + p->off[k]] & PF_WATER))
            water = 1;
    if (water)
        aipath_refresh(p, w, x, y, x, y, 1);
}

void aipath_refresh_tile(AiPath *p, const World *w, int tile)
{
    int x = tile % p->w, y = tile / p->w;
    aipath_refresh(p, w, x, y, x, y, 2);
}

int aipath_init(AiPath *p, const World *w)
{
    int i, k;
    memset(p, 0, sizeof *p);
    p->w = w->map.w;
    p->h = w->map.h;
    p->n = p->w * p->h;
    p->start = -1;
    p->mask = malloc((size_t)p->n);
    p->smask = malloc((size_t)p->n);
    p->guard = malloc((size_t)p->n);
    p->xs = malloc((size_t)p->n);
    p->bw = (p->w + 7) / 8;
    p->bh = (p->h + 7) / 8;
    p->fogblk = calloc((size_t)p->bw * p->bh, 1);
    p->ys = malloc((size_t)p->n);
    p->pen = malloc((size_t)p->n * 4);
    p->mstr = calloc((size_t)p->n, sizeof *p->mstr);
    p->snap_pass = malloc((size_t)p->n * sizeof *p->snap_pass);
    p->snap_types = malloc((size_t)p->n * sizeof *p->snap_types);
    p->nodes = calloc((size_t)p->n, sizeof *p->nodes);
    p->qcap = (size_t)p->n * 2;
    p->queue = malloc(p->qcap * sizeof *p->queue);
    if (!p->mask || !p->smask || !p->guard || !p->fogblk || !p->xs || !p->ys || !p->pen || !p->mstr || !p->snap_pass || !p->snap_types || !p->nodes || !p->queue) {
        aipath_free(p);
        return -1;
    }
    init_type_class();
    for (k = 0; k < 8; k++)
        p->off[k] = dy_of(pass_dirs[k]) * p->w + dx_of(pass_dirs[k]);
    for (i = 0; i < p->n; i++) {
        p->xs[i] = (uint8_t)(i % p->w);
        p->ys[i] = (uint8_t)(i / p->w);
        unsigned s;
        for (s = 0; s < 4; s++) {
            unsigned v = ground_tile_penalty(&w->map, i, s);
            p->pen[i * 4 + s] = (uint8_t)(v > 255 ? 255 : v);
        }
    }
    aipath_refresh(p, w, 0, 0, p->w - 1, p->h - 1, 0);
    memcpy(p->snap_pass, w->pass, (size_t)p->n * sizeof *p->snap_pass);
    memcpy(p->snap_types, w->types, (size_t)p->n * sizeof *p->snap_types);
    return 0;
}

void aipath_free(AiPath *p)
{
    free(p->mask);
    free(p->smask);
    free(p->guard);
    free(p->xs);
    free(p->fogblk);
    free(p->ys);
    free(p->pen);
    free(p->mstr);
    free(p->snap_pass);
    free(p->snap_types);
    free(p->nodes);
    free(p->queue);
    memset(p, 0, sizeof *p);
}

void aipath_sync(AiPath *p, const World *w, const Fog *fog, uint8_t color)
{
    int32_t i;
    p->fog = fog;
    p->color = color;
    {
        int x = 0, y = 0;
        for (i = 0; i < p->n; i++) {
            if (w->pass[i] != p->snap_pass[i])
                aipath_refresh(p, w, x, y, x, y, 1);
            else if (w->types[i] != p->snap_types[i]) {
                if ((w->types[i] == OBJ_HERO || p->snap_types[i] == OBJ_HERO) && w->types[i] != OBJ_MONSTER && p->snap_types[i] != OBJ_MONSTER)
                    aipath_hero_moved(p, w, i);
                else
                    aipath_refresh(p, w, x, y, x, y, 1);
            }
            if (++x == p->w)
                x = 0, y++;
        }
    }
    memcpy(p->snap_pass, w->pass, (size_t)p->n * sizeof *p->snap_pass);
    memcpy(p->snap_types, w->types, (size_t)p->n * sizeof *p->snap_types);
    memset(p->mstr, 0, (size_t)p->n * sizeof *p->mstr); /* monsters grow, battles change stacks */
    aipath_fog_changed(p, 0, 0, p->w - 1, p->h - 1);
    p->start = -1;
}

/* ---------------------------------------------------------------- tile rules */

int aipath_protecting_monsters(const World *w, int32_t i, int check_tile, int32_t out[9])
{
    unsigned t = w->types[i];
    uint16_t pass_here = w->pass[i];
    int n = 0, k;
    if (check_tile && obj_need_stay_front(t)) {
        if (t == OBJ_MONSTER)
            out[n++] = i;
        return n;
    }
    for (k = 0; k < 8; k++) {
        unsigned to = pass_dirs[k], from;
        int32_t m = step_to(w, i, to);
        uint16_t pm;
        if (m < 0 || w->types[m] != OBJ_MONSTER || is_water(w, i) != is_water(w, m))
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
    if (check_tile && t == OBJ_MONSTER)
        out[n++] = i;
    return n;
}

/* The same for the search: index offsets and coordinate tables instead of divisions. */
static int protecting(const AiPath *p, const World *w, int32_t i, int32_t out[9])
{
    unsigned t = w->types[i], ok = on_map_dirs(p, p->xs[i], p->ys[i]);
    uint16_t pass_here = w->pass[i];
    int n = 0, k, water = (pass_here & PF_WATER) != 0;
    if (tclass(t) & TC_STAY_FRONT) {
        if (t == OBJ_MONSTER)
            out[n++] = i;
        return n;
    }
    for (k = 0; k < 8; k++) {
        unsigned to = pass_dirs[k], from = pass_dirs[reflect_k[k]];
        int32_t m;
        uint16_t pm;
        if (!(ok & to))
            continue;
        m = i + p->off[k];
        if (w->types[m] != OBJ_MONSTER || water != ((w->pass[m] & PF_WATER) != 0))
            continue;
        pm = w->pass[m];
        if ((pass_here & to) && (pm & from))
            out[n++] = m;
        else if ((from == D_TOP_LEFT && (pass_here & D_BOTTOM) && (pm & D_LEFT)) ||
                 (from == D_TOP_RIGHT && (pass_here & D_BOTTOM) && (pm & D_RIGHT)) ||
                 (from == D_BOTTOM_RIGHT && (pass_here & D_TOP) && (pm & D_RIGHT)) ||
                 (from == D_BOTTOM_LEFT && (pass_here & D_TOP) && (pm & D_LEFT)))
            out[n++] = m;
    }
    if (t == OBJ_MONSTER)
        out[n++] = i;
    return n;
}

uint32_t aipath_monster_strength(AiPath *p, const World *w, int32_t tile)
{
    if (!p->mstr[tile]) {
        const TileMeta *t = tilestate_get(w, tile);
        unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
        uint32_t s = 1;
        if (t && monster_is_valid(mon) && t->m0) {
            Army a;
            army_clear(&a);
            army_add(&a, mon, t->m0 > 65535 ? 65535 : t->m0);
            s = army_strength(&a);
            if (!s)
                s = 1;
        }
        p->mstr[tile] = s;
    }
    return p->mstr[tile];
}

/* Army(tile).GetStrength() for the guards of an artifact (getArtifactCaptureCondition). */
static uint32_t artifact_guard_strength(unsigned cond)
{
    static const uint8_t mon[] = { MON_ROGUE, MON_GENIE, MON_PALADIN, MON_CYCLOPS, MON_PHOENIX, MON_GREEN_DRAGON, MON_TITAN, MON_BONE_DRAGON };
    Army a;
    if (cond < ACC_FIGHT_50_ROGUES || cond > ACC_FIGHT_1_BONE_DRAGON)
        return 0;
    army_clear(&a);
    army_add(&a, mon[cond - ACC_FIGHT_50_ROGUES], cond == ACC_FIGHT_50_ROGUES ? 50 : 1);
    return army_strength(&a);
}

/* enemy * adv10 <= ours * 10 in 32 bits (FP: both scaled down when large). */
static int beats(uint32_t enemy, unsigned adv10, uint32_t ours)
{
    while (enemy > 0x07FFFFFFu || ours > 0x07FFFFFFu)
        enemy >>= 1, ours >>= 1;
    return enemy * adv10 <= ours * 10u;
}

static uint8_t castle_color_at(const World *w, int32_t i)
{
    int c = castle_find_entrance(w->castles, w->ncastles, OBJ_CASTLE, i % w->map.w, i / w->map.w);
    return c < 0 ? (uint8_t)C_NONE : w->castles[c].color;
}

int aipath_player_walk_through(const World *w, int32_t i, int from_water)
{
    unsigned t = w->types[i];
    if (t == OBJ_HERO || t == OBJ_MONSTER || t == OBJ_BOAT)
        return 0;
    if (tclass(t) & (TC_PICKUP | (from_water ? TC_ACTION_WATER : TC_ACTION_LAND)))
        return 0;
    return from_water == is_water(w, i);
}

/* isTileAccessibleForAIWithArmy */
static int accessible_raw(AiPath *p, const World *w, int32_t i)
{
    int ok = 1;
    if (p->guard[i] && w->types[i] != OBJ_MONSTER) {
        int32_t m[9];
        int n = protecting(p, w, i, m), k;
        for (k = 0; k < n && ok; k++)
            if (!beats(aipath_monster_strength(p, w, m[k]), p->adv10, p->strength))
                ok = 0; /* isTileProtectionStrongerThan(strength / advantage) */
    }
    return ok;
}

static int accessible(AiPath *p, const World *w, int32_t i)
{
    AiNode *nd = &p->nodes[i];
    if (!(nd->flags & AIN_ACC_KNOWN))
        nd->flags |= (uint8_t)(AIN_ACC_KNOWN | (accessible_raw(p, w, i) ? AIN_ACC : 0));
    return (nd->flags & AIN_ACC) != 0;
}

/* isTileAvailableForWalkThroughForAIWithArmy */
static int walk_through_rule(AiPath *p, const World *w, int32_t i, int from_water)
{
    unsigned t = w->types[i];
    if (t == OBJ_HERO) {
        int other = w->hero_at[i] - 1;
        const Hero *o;
        if (from_water != is_water(w, i) || other < 0)
            return 0;
        o = &w->heroes[other];
        if (o->color == p->color || o->under == OBJ_CASTLE)
            return 0;
        return beats(army_strength_bonus(&o->st.army, (unsigned)herostats_attack(&o->st), (unsigned)herostats_defense(&o->st)), p->adv10,
                     p->strength);
    }
    if (tclass(t) & TC_PICKUP) {
        const TileMeta *m;
        if (t == OBJ_GENIE_LAMP)
            return 0;
        if (t != OBJ_ARTIFACT)
            return 1; /* resources, chests, campfires...: pick up and go on */
        m = tilestate_get(w, i);
        if (!m || !artifact_is_valid(m->m0))
            return 1;
        if (p->bag_full || (m->m0 == ART_MAGIC_BOOK && p->has_book))
            return 0;
        if (m->m2 >= ACC_PAY_2000_GOLD && m->m2 <= ACC_HAVE_LEADERSHIP)
            return 0; /* the planner decides about paying / skills */
        return beats(artifact_guard_strength(m->m2), p->adv10, p->strength);
    }
    if (t == OBJ_MONSTER)
        return 1; /* accessible() already compared the strengths */
    if (t == OBJ_BARRIER)
        return 0; /* TODO: barriers whose tent the kingdom visited */
    if (t == OBJ_BOAT)
        return !from_water; /* boats overcome the water: boarding is a step of the route */
    if (tclass(t) & TC_STAY_FRONT)
        return 0;
    if (t == OBJ_CASTLE)
        return castle_color_at(w, i) == p->color;
    /* isBattleMandatoryifObjectIsProtected: original maps have no guarded capture objects. */
    return 1;
}

static int walk_through(AiPath *p, const World *w, int32_t i, int from_water)
{
    AiNode *nd = &p->nodes[i];
    uint8_t known = from_water ? AIN_WW_KNOWN : AIN_WL_KNOWN, yes = from_water ? AIN_WW : AIN_WL;
    if (!(nd->flags & known))
        nd->flags |= (uint8_t)(known | (walk_through_rule(p, w, i, from_water) ? yes : 0));
    return (nd->flags & yes) != 0;
}

/* ---------------------------------------------------------------- search */

static uint32_t straight_penalty(const AiPath *p, const World *w, int32_t i)
{
    return (w->pass[i] & PF_ROAD) ? ROAD_PENALTY : p->pen[i * 4 + p->skill];
}

/* WorldPathfinder::getMovementPenalty with the "last move" rule. */
static uint32_t move_penalty(const AiPath *p, const World *w, int32_t from, int32_t to, int k)
{
    uint32_t pen = ((w->pass[from] & w->pass[to]) & PF_ROAD) ? ROAD_PENALTY : p->pen[from * 4 + p->skill];
    if (is_diag((unsigned)k))
        pen = pen * 3 / 2;
    if (p->max_points) {
        uint32_t left = p->nodes[from].remaining, straight = straight_penalty(p, w, from);
        if (left >= straight && left < pen)
            return left;
    }
    return pen;
}

static void push(AiPath *p, int32_t i)
{
    if (p->qn == p->qcap) {
        size_t cap = p->qcap * 2;
        int32_t *q = realloc(p->queue, cap * sizeof *q);
        if (!q)
            return;
        p->queue = q;
        p->qcap = cap;
    }
    p->queue[p->qn++] = i;
}

static void search(AiPath *p, const World *w)
{
    size_t done, qn;
    AiNode *nodes = p->nodes, *s;
    const uint8_t *fogbits = p->fog ? p->fog->bits : p->mask; /* no fog: any array, bit 0 */
    const uint8_t fogbit = p->fog ? FOG_BIT(p->color) : 0, *pen_s = p->pen + p->skill;
    const uint16_t *pass = w->pass;
    const int32_t start = p->start, *off = p->off;
    const uint32_t cap = p->cap ? p->cap : UINT32_MAX, maxl = p->max_points, maxw = p->max_water;
    const uint16_t *types = w->types;
    const uint8_t *smask = p->summon ? p->smask : NULL;
    int32_t *queue;
    uint16_t gen;

    if (++p->gen == 0) { /* wrapped: clear the old generations */
        int32_t i;
        for (i = 0; i < p->n; i++)
            nodes[i].gen = 0;
        p->gen = 1;
    }
    gen = p->gen;
    s = &nodes[start];
    s->from = -1, s->cost = 0, s->flags = 0, s->gen = gen;
    s->remaining = (uint16_t)(p->start_points > 65535 ? 65535 : p->start_points);
    p->qn = 0;
    push(p, start);
    {
        /* processTownPortal: the castles of Town Gate / Town Portal */
        int i;
        for (i = 0; i < p->ntown; i++) {
            int32_t ct = p->town[i];
            AiNode *t;
            if (ct == start || ct < 0 || ct >= p->n || p->town_cost > cap || nodes[ct].gen == gen)
                continue;
            t = &nodes[ct];
            t->gen = gen, t->flags = 0, t->from = start, t->cost = p->town_cost;
            t->remaining = (uint16_t)(p->start_points < p->town_cost ? 0 : p->start_points - p->town_cost);
            p->reached++;
            push(p, ct);
        }
    }
    p->searches++;
    queue = p->queue;
    qn = p->qn;

    for (done = 0; done < qn; done++) {
        int32_t cur = queue[done];
        AiNode *c = &nodes[cur];
        uint8_t m;
        int k;
        uint32_t base, straight, extra = 0, left = c->remaining, ccost, maxp;
        int road, cwater;
        if (cur != start) {
            unsigned t;
            if (!(c->flags & AIN_ACC_KNOWN) ? !accessible(p, w, cur) : !(c->flags & AIN_ACC)) {
                c->from = -1, c->cost = 0, c->remaining = 0; /* reset: unreachable */
                continue;
            }
            if (c->from < 0)
                continue; /* reset after it was queued */
            t = w->types[cur];
            if (t != OBJ_NONE || (pass[cur] ^ pass[c->from]) & PF_WATER) {
                if (!walk_through(p, w, cur, (pass[c->from] & PF_WATER) != 0))
                    continue;
                if ((tclass(t) & TC_STAY_FRONT) && t != OBJ_BOAT) {
                    /* AIWorldPathfinder::getMovementPenalty: the step onto the object again */
                    int32_t prev = c->from;
                    extra = move_penalty(p, w, prev, cur, k_between(p, prev, cur));
                }
            }
        }
        p->expanded++;
        m = p->mask[cur];
        if (smask)
            m |= smask[cur];
        if (!m)
            continue;
        cwater = (pass[cur] & PF_WATER) != 0;
        maxp = cwater ? maxw : maxl;
        if (qn + 8 > p->qcap) {
            size_t ncap = p->qcap * 2;
            int32_t *nq = realloc(p->queue, ncap * sizeof *nq);
            if (!nq)
                break; /* out of memory: the search ends early */
            p->queue = queue = nq;
            p->qcap = ncap;
        }
        road = (pass[cur] & PF_ROAD) != 0;
        base = pen_s[cur * 4];
        straight = road ? ROAD_PENALTY : base;
        ccost = c->cost;
        for (k = 0; m; k++, m >>= 1) {
            int32_t to;
            uint32_t pen, cost;
            AiNode *t;
            if (!(m & 1))
                continue;
            to = cur + off[k];
            if (to == start || (fogbits[to] & fogbit))
                continue;
            pen = road && (pass[to] & PF_ROAD) ? ROAD_PENALTY : base;
            if (!(k & 1))
                pen += pen >> 1; /* diagonal: * 3 / 2 */
            if (maxp && left >= straight && left < pen)
                pen = left; /* the last move of the turn */
            pen += extra;
            if (maxp && cwater != ((pass[to] & PF_WATER) != 0) &&
                (cwater || types[to] == OBJ_BOAT || !((p->mask[cur] >> k) & 1))) {
                /* boarding a boat (or one summoned) and going ashore spend all points left, or
                 * a whole day's when they are not enough */
                pen = pen > left ? maxp : left;
            }
            cost = ccost + pen;
            if (cost > cap)
                continue;
            t = &nodes[to];
            if (t->gen != gen) {
                t->gen = gen, t->flags = 0;
                p->reached++;
            } else if (t->from != -1 && t->cost <= cost) {
                continue;
            }
            t->from = cur;
            t->cost = cost;
            t->remaining = (uint16_t)(!maxp ? 0 : left < pen ? (maxp > pen ? maxp - pen : 0) : left - pen); /* subtractMovePoints */
            queue[qn++] = to;
        }
    }
    p->qn = qn;
}

void aipath_search_hero(AiPath *p, const World *w, int hero, unsigned adv10, uint32_t cap, uint32_t max_land, uint32_t max_water)
{
    const Hero *h = &w->heroes[hero];
    unsigned i, full = 1;
    p->start = world_index(w, h->x, h->y);
    p->start_points = h->move_points;
    p->max_points = max_land ? max_land : 1;
    p->max_water = max_water ? max_water : 1;
    p->strength = army_strength_bonus(&h->st.army, (unsigned)herostats_attack(&h->st), (unsigned)herostats_defense(&h->st));
    p->skill = (uint8_t)herostats_skill_level(&h->st, SK_PATHFINDING);
    if (p->skill > 3)
        p->skill = 3;
    p->adv10 = (uint8_t)adv10;
    p->cap = cap;
    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (h->st.artifacts[i] == ART_UNKNOWN)
            full = 0;
    p->bag_full = (uint8_t)full;
    p->has_book = (uint8_t)herostats_has_spell_book(&h->st);
    search(p, w);
}

void aipath_search_army(AiPath *p, const World *w, int32_t start, uint32_t strength, unsigned adv10, uint32_t cap)
{
    p->start = start;
    p->start_points = 0;
    p->max_points = p->max_water = 0;
    p->summon = 0;
    p->ntown = 0;
    p->strength = strength;
    p->skill = 3;
    p->adv10 = (uint8_t)adv10;
    p->cap = cap;
    p->bag_full = 0;
    p->has_book = 0;
    search(p, w);
}

int aipath_build(const AiPath *p, const World *w, int32_t target, int nearest_object, Path *out)
{
    int32_t chain[MAX_PATH], cur = target, last_valid = target;
    int n = 0, i, from_water;

    out->len = out->done = 0;
    out->dest = -1;
    if (target < 0 || p->start < 0 || !aipath_cost(p, target))
        return 0;
    from_water = is_water(w, p->start);
    while (cur != p->start) {
        if (cur < 0 || n == MAX_PATH)
            return 0;
        if (nearest_object && !aipath_player_walk_through(w, cur, from_water))
            last_valid = cur;
        chain[n++] = cur;
        cur = p->nodes[cur].from;
    }
    /* chain[n-1] is the first step; keep the steps up to last_valid. A first step by Town Gate /
     * Town Portal is not a route to walk (aipath_first_step). */
    if (n && (abs(p->xs[chain[n - 1]] - p->xs[p->start]) > 1 || abs(p->ys[chain[n - 1]] - p->ys[p->start]) > 1))
        return 0;
    for (i = n - 1; i >= 0; i--)
        if (chain[i] == last_valid)
            break;
    if (i < 0)
        return 0;
    {
        int len = n - i, s;
        for (s = 0; s < len; s++) {
            int32_t to = chain[n - 1 - s], from = p->nodes[to].from;
            out->steps[s].dir = (uint8_t)pass_dirs[k_between(p, from, to)];
            out->steps[s].penalty = (uint16_t)(p->nodes[to].cost - (from == p->start ? 0 : p->nodes[from].cost));
        }
        out->len = (int16_t)len;
        out->dest = last_valid;
        return len;
    }
}

int32_t aipath_first_step(const AiPath *p, int32_t target)
{
    int32_t cur = target, guard = 0;
    if (target < 0 || p->start < 0 || !aipath_cost(p, target))
        return -1;
    while (p->nodes[cur].from != p->start) {
        cur = p->nodes[cur].from;
        if (cur < 0 || ++guard > MAX_PATH * 4)
            return -1;
    }
    return cur;
}

/* Maps::isValidForDimensionDoor */
static int dd_valid(const World *w, int32_t t, int water)
{
    return (w->pass[t] & D_CENTER) && ((w->pass[t] & PF_WATER) != 0) == water && !obj_is_ingame_action(w->types[t], 0);
}

int aipath_dd_path(AiPath *p, const World *w, int32_t target, uint32_t sp, uint32_t sp_cost, uint32_t uses, uint32_t mp, uint32_t dd_mp,
                   int32_t *out, int max)
{
    int water, cx, cy, tx, ty, n = 0, limit = 7; /* Spell::CalculateDimensionDoorDistance() / 2 */
    uint32_t casts, used;
    if (p->start < 0 || target == p->start || !sp_cost || !dd_mp)
        return 0;
    if (!accessible_raw(p, w, target))
        return 0;
    casts = sp / sp_cost;
    if (mp / dd_mp < casts)
        casts = mp / dd_mp;
    if (uses < casts)
        casts = uses;
    water = (w->pass[p->start] & PF_WATER) != 0;
    cx = p->xs[p->start], cy = p->ys[p->start];
    tx = p->xs[target], ty = p->ys[target];
    for (used = 0; used < casts; used++) {
        int dx = tx - cx, dy = ty - cy, ax, ay;
        int32_t another;
        ax = cx + (dx > 0 ? (dx < limit ? dx : limit) : (dx > -limit ? dx : -limit));
        ay = cy + (dy > 0 ? (dy < limit ? dy : limit) : (dy > -limit ? dy : -limit));
        another = ay * p->w + ax;
        if (!dd_valid(w, another, water)) {
            int k, best = -1, bdx = 0, bdy = 0;
            unsigned ok = on_map_dirs(p, ax, ay);
            for (k = 0; k < 8; k++) {
                int32_t ni;
                int ddx, ddy;
                if (!(ok & pass_dirs[k]))
                    continue;
                ni = another + p->off[k];
                if (!dd_valid(w, ni, water))
                    continue;
                /* near the destination: the target must be reachable from there (fog ignored) */
                if (another == target && !aipath_step_ok(p, ni, reflect_k[k]))
                    continue;
                ddx = abs(cx - p->xs[ni]), ddy = abs(cy - p->ys[ni]);
                if (ddx > limit || ddy > limit)
                    continue;
                if (best < 0 || bdx + bdy > ddx + ddy)
                    best = ni, bdx = ddx, bdy = ddy;
            }
            if (best < 0)
                return 0;
            another = best;
        }
        if (n >= max)
            return 0;
        out[n++] = another;
        cx = p->xs[another], cy = p->ys[another];
        if (abs(tx - cx) <= 1 && abs(ty - cy) <= 1)
            return n;
    }
    return 0;
}

void aipath_walk(const AiPath *p, int32_t target, void (*fn)(int32_t tile, void *user), void *user)
{
    int32_t cur, guard = 0;
    if (target < 0 || !aipath_cost(p, target))
        return;
    cur = p->nodes[target].from;
    while (cur >= 0 && cur != p->start && guard++ < MAX_PATH * 4) {
        fn(cur, user);
        cur = p->nodes[cur].from;
    }
}

/* getSquaredScoutingRadiusLimit (fog.c radius_limit) */
static int32_t radius_limit(int32_t d)
{
    int32_t l;
    if (d == 7)
        return 66;
    if (d == 8)
        return 90;
    l = (d + 1) * (d + 1);
    return d < 6 ? l - d : l;
}

/* Some block touched by the square of radius around (x, y) has fogged tiles. */
static int fog_in_blocks(const AiPath *p, int x, int y, int radius)
{
    int bx0 = x - radius < 0 ? 0 : (x - radius) >> 3, bx1 = x + radius > p->w - 1 ? (p->w - 1) >> 3 : (x + radius) >> 3;
    int by0 = y - radius < 0 ? 0 : (y - radius) >> 3, by1 = y + radius > p->h - 1 ? (p->h - 1) >> 3 : (y + radius) >> 3, bx, by;
    for (by = by0; by <= by1; by++)
        for (bx = bx0; bx <= bx1; bx++)
            if (p->fogblk[by * p->bw + bx])
                return 1;
    return 0;
}

int aipath_fog_count(AiPath *p, int32_t tile, int radius, int at_most)
{
    int x, y, dy, n = 0;
    uint8_t bit;
    if (!p->fog || radius <= 0 || radius > 63)
        return 0;
    if (p->span_radius != radius) {
        int32_t lim = radius_limit(radius);
        for (dy = 0; dy <= radius; dy++) {
            int hw = -1;
            while (hw + 1 <= radius && (hw + 1) * (hw + 1) + dy * dy < lim)
                hw++;
            p->span[dy] = (uint8_t)(hw + 1); /* 0 = the row is empty */
        }
        p->span_radius = radius;
    }
    x = p->xs[tile];
    y = p->ys[tile];
    bit = FOG_BIT(p->color);
    if (!fog_in_blocks(p, x, y, radius))
        return 0; /* nothing fogged in the blocks the disc touches */
    for (dy = -radius; dy <= radius; dy++) {
        int yy = y + dy, hw = p->span[dy < 0 ? -dy : dy] - 1, x0, x1;
        const uint8_t *row;
        if (hw < 0 || yy < 0 || yy >= p->h)
            continue;
        x0 = x - hw < 0 ? 0 : x - hw;
        x1 = x + hw > p->w - 1 ? p->w - 1 : x + hw;
        row = p->fog->bits + (size_t)yy * p->w;
        for (; x0 <= x1; x0++)
            if (row[x0] & bit) {
                if (++n >= at_most && at_most > 0)
                    return n;
            }
    }
    return n;
}

/* Something in the 3x3 block around tile i is fogged for p->color (the tile itself is never
 * fogged when a search reached it). */
static int near_fog(const AiPath *p, int32_t i)
{
    const uint8_t *fb = p->fog->bits;
    uint8_t bit = FOG_BIT(p->color), acc;
    int x = p->xs[i], y = p->ys[i], w = p->w;
    int32_t l = x > 0 ? -1 : 0, r = x < w - 1 ? 1 : 0;
    acc = fb[i + l] | fb[i + r];
    if (y > 0)
        acc |= fb[i - w + l] | fb[i - w] | fb[i - w + r];
    if (y < p->h - 1)
        acc |= fb[i + w + l] | fb[i + w] | fb[i + w + r];
    return (acc & bit) != 0;
}

int32_t aipath_fog_tile(AiPath *p, const World *w, unsigned radius, int *expansion)
{
    AiNode *nodes = p->nodes;
    int32_t best = -1;
    uint32_t best_cost = UINT32_MAX;
    int best_reveal = -1, pass;
    size_t q;
    if (!p->fog)
        return -1;
    {
        int b, any = 0;
        for (b = 0; b < p->bw * p->bh && !any; b++)
            any = p->fogblk[b] != 0;
        if (!any)
            return -1; /* the whole map is explored */
    }
    /* Tiles next to the fog: each reveals at least that fogged neighbour, so only the cheapest
     * (and among equally cheap ones the most revealing) needs counting. */
    for (pass = 0; pass < 2; pass++) {
        uint8_t seen = pass == 0 ? AIN_SEEN : AIN_SEEN1;
        for (q = 0; q < p->qn; q++) {
            int32_t i = p->queue[q];
            AiNode *nd = &nodes[i];
            uint32_t c = nd->cost;
            unsigned t, ok_dirs;
            int k, ok = 0;
            if (!c || c > best_cost || (nd->flags & seen))
                continue;
            nd->flags |= seen;
            t = w->types[i];
            if (t == OBJ_HERO)
                continue; /* getMainObjectType(true): a hero is an action object */
            if (t != OBJ_STONE_LITHS && t != OBJ_WHIRLPOOL && t != OBJ_SIGN && (tclass(t) & TC_ACTION_LAND))
                continue; /* MP2::isSafeForFogDiscoveryObject */
            if (pass == 0) {
                ok = near_fog(p, i);
            } else if (fog_in_blocks(p, p->xs[i], p->ys[i], (int)radius)) {
                ok_dirs = on_map_dirs(p, p->xs[i], p->ys[i]);
                for (k = 0; k < 8 && !ok; k++)
                    if (ok_dirs & pass_dirs[k])
                        ok = !aipath_cost(p, i + p->off[k]);
            }
            if (!ok)
                continue;
            if (pass == 0) {
                if (c < best_cost) {
                    best = i, best_cost = c, best_reveal = -1;
                } else { /* a tie: the one that reveals more */
                    int rev = aipath_fog_count(p, i, (int)radius, 0);
                    if (best_reveal < 0)
                        best_reveal = aipath_fog_count(p, best, (int)radius, 0);
                    if (rev > best_reveal)
                        best = i, best_reveal = rev;
                }
            } else {
                int rev = aipath_fog_count(p, i, (int)radius, 0);
                if (rev && (c < best_cost || rev > best_reveal))
                    best = i, best_cost = c, best_reveal = rev;
            }
        }
        if (best >= 0) {
            *expansion = pass == 0;
            return best;
        }
    }
    *expansion = 0;
    return -1;
}
