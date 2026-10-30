/* AI pathfinding: see aipath.h. Ported from fheroes2 (GPL-2.0-or-later)
 * world/world_pathfinding.cpp (AIWorldPathfinder, isTileAvailableForWalkThroughForAIWithArmy,
 * isTileAccessibleForAIWithArmy, getFogDiscoveryTile, buildPath, getObjectsOnTheWay) and
 * maps/maps.cpp (getMonstersProtectingTile, isTileProtectionStrongerThan). */
#include "aipath.h"

#include <stdlib.h>
#include <string.h>

#include "advmap.h"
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

/* The step masks of a water tile i: can_step from the water for each direction (no Summon Boat
 * steps), its rules inlined. */
static __attribute__((noinline)) void refresh_water(AiPath *p, const World *w, int32_t i, unsigned ok)
{
    const uint16_t *pass = w->pass, *types = w->types;
    const int32_t *off = p->off;
    unsigned exits = PASS_DIRS(pass[i]) & ok, bit;
    uint8_t m = 0, g = types[i] == OBJ_MONSTER;
    int k;
    for (k = 0, bit = 1; k < 8; k++, bit <<= 1) {
        unsigned d = pass_dirs[k], pt, tt;
        int32_t to;
        if (!(ok & d))
            continue;
        to = i + off[k];
        tt = types[to];
        g |= tt == OBJ_MONSTER;
        if (!(exits & d))
            continue;
        pt = pass[to];
        if (!(pt & pass_dirs[reflect_k[k]]))
            continue;
        if (pt & PF_WATER) {
            /* a boat cannot sail diagonally through a corner formed by land, nor onto a boat */
            if (is_diag((unsigned)k) && (!(pass[i + dx_of(d)] & PF_WATER) || !(pass[i + dy_of(d) * p->w] & PF_WATER)))
                continue;
            if (tt == OBJ_BOAT)
                continue;
        } else if (tt != OBJ_COAST && (tt == OBJ_HERO || tt == OBJ_EVENT || !(pt & PF_PARTS_CLEAR))) {
            continue; /* pass_can_disembark */
        }
        m |= (uint8_t)bit;
    }
    p->mask[i] = m;
    p->smask[i] = 0;
    p->guard[i] = (uint8_t)(g | AIP_KNOWN);
    p->mstr[i] = 0;
}

/* The step masks of tile i at (x, y): can_step and the Summon Boat case for each direction.
 * Land tiles (nearly all) by a short loop: it and what it calls must fit the 68020/030's
 * 256-byte instruction cache (a whole-map refresh streamed 1 KB of code per tile before). */
static void refresh_one(AiPath *p, const World *w, int32_t i, int x, int y)
{
    const uint16_t *pass = w->pass, *types = w->types, *pt;
    const int32_t *off = p->off;
    unsigned pi = pass[i], ok = on_map_dirs(p, x, y), exits = PASS_DIRS(pi) & ok, bit;
    uint8_t m = 0, sm = 0, g = 0;
    int k;
    if (pi & PF_WATER) {
        refresh_water(p, w, i, ok);
        return;
    }
    for (k = 0, bit = 1; k < 8; k++, bit <<= 1) {
        unsigned d = pass_dirs[k], tt, pp;
        int32_t to;
        if (!(ok & d))
            continue;
        to = i + off[k];
        tt = types[to];
        g |= tt == OBJ_MONSTER;
        if (!(exits & d))
            continue;
        pt = pass + to;
        pp = *pt;
        if (!(pp & pass_dirs[reflect_k[k]]))
            continue; /* neither a step nor a Summon Boat step */
        if (!(pp & PF_WATER) || tt == OBJ_SHIPWRECK || tt == OBJ_HERO || tt == OBJ_BOAT)
            m |= (uint8_t)bit;
        else if ((pp & PF_SUMMON_PARTS) && tt != OBJ_EVENT)
            sm |= (uint8_t)bit; /* isMovementAllowedForColor's Summon Boat case */
    }
    p->mask[i] = m;
    p->smask[i] = sm;
    p->guard[i] = (uint8_t)(g | (types[i] == OBJ_MONSTER) | AIP_KNOWN);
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
    {
        /* whole 8-tile block rows four tiles a time: the bit of each byte moved to its bit 0
         * and added up lane by lane (at most 64 per lane) */
        typedef uint32_t __attribute__((may_alias)) u32a;
        int lanes = !(p->w & 3) && !((uintptr_t)p->fog->bits & 3), sh;
        for (sh = 0; sh < 8 && !(bit & (1u << sh)); sh++)
            ;
        for (by = by0; by <= by1; by++)
            for (bx = bx0; bx <= bx1; bx++) {
                int x, y, xe = bx * 8 + 8 > p->w ? p->w : bx * 8 + 8, ye = by * 8 + 8 > p->h ? p->h : by * 8 + 8;
                unsigned n = 0;
                if (lanes && xe == bx * 8 + 8) {
                    uint32_t acc = 0;
                    const u32a *q = (const u32a *)(const void *)(p->fog->bits + (size_t)(by * 8) * p->w + bx * 8);
                    for (y = by * 8; y < ye; y++, q += p->w / 4)
                        acc += ((q[0] >> sh) & 0x01010101u) + ((q[1] >> sh) & 0x01010101u);
                    n = (acc & 0xFF) + ((acc >> 8) & 0xFF) + ((acc >> 16) & 0xFF) + (acc >> 24);
                } else {
                    for (y = by * 8; y < ye; y++) {
                        const uint8_t *row = p->fog->bits + (size_t)y * p->w;
                        for (x = bx * 8; x < xe; x++)
                            n += (row[x] & bit) != 0;
                    }
                }
                p->fogblk[by * p->bw + bx] = (uint8_t)n;
            }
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

void aipath_ensure_tile(AiPath *p, const World *w, int32_t tile)
{
    refresh_one(p, w, tile, p->xs[tile], p->ys[tile]);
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
    p->guard = calloc((size_t)p->n, 1); /* nothing known (aipath_ensure) */
    p->xs = malloc((size_t)p->n);
    p->bw = (p->w + 7) / 8;
    p->bh = (p->h + 7) / 8;
    p->fogblk = calloc((size_t)p->bw * p->bh, 1);
    p->ys = malloc((size_t)p->n);
    p->pen = malloc((size_t)p->n * 4);
    p->mstr = calloc((size_t)p->n, sizeof *p->mstr);
    p->mset = malloc(AIP_MSET * sizeof *p->mset);
    p->snap_pass = malloc((size_t)p->n * sizeof *p->snap_pass);
    p->snap_types = malloc((size_t)p->n * sizeof *p->snap_types);
    p->nodes = calloc((size_t)p->n, sizeof *p->nodes);
    p->qcap = (size_t)p->n * 2;
    p->queue = malloc(p->qcap * sizeof *p->queue);
    if (!p->mask || !p->smask || !p->guard || !p->fogblk || !p->xs || !p->ys || !p->pen || !p->mstr || !p->mset || !p->snap_pass || !p->snap_types || !p->nodes || !p->queue) {
        aipath_free(p);
        return -1;
    }
    init_type_class();
    for (k = 0; k < 8; k++)
        p->off[k] = dy_of(pass_dirs[k]) * p->w + dx_of(pass_dirs[k]);
    {
        /* the ground penalties by Pathfinding level, per ground (ground_tile_penalty) */
        unsigned last = ~0u, s;
        uint8_t pen4[4] = { 0, 0, 0, 0 };
        int x = 0, y = 0;
        for (i = 0; i < p->n; i++) {
            unsigned g = ground_of_terrain(w->map.tiles[i].terrain);
            p->xs[i] = (uint8_t)x;
            p->ys[i] = (uint8_t)y;
            if (++x == p->w)
                x = 0, y++;
            if (g != last) {
                for (s = 0; s < 4; s++) {
                    unsigned v = ground_penalty(g, s);
                    pen4[s] = (uint8_t)(v > 255 ? 255 : v);
                }
                last = g;
            }
            memcpy(p->pen + (size_t)i * 4, pen4, 4);
        }
    }
    memcpy(p->snap_pass, w->pass, (size_t)p->n * sizeof *p->snap_pass);
    memcpy(p->snap_types, w->types, (size_t)p->n * sizeof *p->snap_types);
    {
        static AdvTeleport tp[256];
        int n = advmap_teleports(w, tp, 256);
        if (n && (p->tp = malloc((size_t)n * sizeof *p->tp)) != NULL)
            memcpy(p->tp, tp, (size_t)n * sizeof *p->tp), p->ntp = n;
    }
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
    free(p->mset);
    free(p->snap_pass);
    free(p->snap_types);
    free(p->nodes);
    free(p->queue);
    free(p->tp);
    memset(p, 0, sizeof *p);
}

void aipath_sync(AiPath *p, const World *w, const Fog *fog, uint8_t color)
{
    int32_t i;
    p->fog = fog;
    p->color = color;
    {
        /* two tiles at a time while nothing changed (the arrays are 4-byte aligned) */
        typedef uint32_t __attribute__((may_alias)) u32a;
        const u32a *wp = (const u32a *)(const void *)w->pass, *wt = (const u32a *)(const void *)w->types;
        const u32a *sp = (const u32a *)(const void *)p->snap_pass, *st = (const u32a *)(const void *)p->snap_types;
        int32_t pairs = p->n / 2, j;
        for (j = 0; j <= pairs; j++) {
            int32_t e;
            if (j < pairs && !((wp[j] ^ sp[j]) | (wt[j] ^ st[j])))
                continue;
            for (i = 2 * j, e = j < pairs ? i + 2 : p->n; i < e; i++) {
                if (w->pass[i] != p->snap_pass[i])
                    aipath_refresh(p, w, p->xs[i], p->ys[i], p->xs[i], p->ys[i], 1);
                else if (w->types[i] != p->snap_types[i]) {
                    if ((w->types[i] == OBJ_HERO || p->snap_types[i] == OBJ_HERO) && w->types[i] != OBJ_MONSTER && p->snap_types[i] != OBJ_MONSTER)
                        aipath_hero_moved(p, w, i);
                    else
                        aipath_refresh(p, w, p->xs[i], p->ys[i], p->xs[i], p->ys[i], 1);
                }
            }
            /* the snapshot of these tiles is the world's again (refreshes read the world only) */
            for (i = 2 * j; i < e; i++)
                p->snap_pass[i] = w->pass[i], p->snap_types[i] = w->types[i];
        }
    }
    /* monsters grow, battles change stacks: the strengths computed are forgotten */
    if (p->msetn > AIP_MSET)
        memset(p->mstr, 0, (size_t)p->n * sizeof *p->mstr);
    else
        while (p->msetn > 0)
            p->mstr[p->mset[--p->msetn]] = 0;
    p->msetn = 0;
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
        if (p->msetn < AIP_MSET)
            p->mset[p->msetn] = tile;
        p->msetn++;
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
    aipath_ensure(p, w, i);
    if ((p->guard[i] & 1) && w->types[i] != OBJ_MONSTER) {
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
        if (world_friends(w, p->color, o->color) || o->under == OBJ_CASTLE)
            return 0; /* friendly heroes cannot be passed through */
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
    if (t == OBJ_MONSTER) /* the stack itself (accessible() lets every monster tile in: next to the
                           * start, after stone liths, nothing else compared it) */
        return beats(aipath_monster_strength(p, w, i), p->adv10, p->strength);
    if (t == OBJ_BARRIER) { /* the kingdom may have the word */
        const TileMeta *m = tilestate_get(w, i);
        return m && p->color < 6 && (w->kingdoms[p->color].visited_tents & 1u << m->m0) != 0;
    }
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

/* The steps out of one node of the search (search's inner loop): the neighbours in the node's
 * step mask, in pass_dirs order. Its own context struct, so that the 68030 version below keeps
 * it all in registers or in one small block (the data cache holds 256 bytes). The offsets are
 * fixed: the assembler version uses them. */
typedef struct {
    AiNode *nodes;            /*  0 */
    const uint16_t *pass;     /*  4 */
    const uint8_t *fogbits;   /*  8 */
    const uint16_t *types;    /* 12 */
    int32_t *qp;              /* 16: where the next queued tile goes (in/out) */
    uint32_t cap;             /* 20 */
    int32_t start;            /* 24 */
    uint32_t reached;         /* 28: in/out */
    int32_t cur;              /* 32: the node */
    uint32_t ccost;           /* 36: its cost */
    uint32_t left;            /* 40: its move points left */
    uint32_t maxp;            /* 44: a day's move points where it is (0: no move points) */
    uint32_t pr[4];           /* 48: the step's penalty, [onto a road from a road][diagonal] */
    int32_t off[8];           /* 64: index offset per pass_dirs[k] */
    uint16_t gen;             /* 96 */
    uint16_t cpw;             /* 98: pass[cur] & PF_WATER */
    uint8_t fogbit;           /* 100 */
    uint8_t m;                /* 101: the steps to try */
    uint8_t m0;               /* 102: the step mask without Summon Boat steps */
    uint8_t cwater;           /* 103: cur is water */
} AiExpand;

#if defined(__amigaos__) && (defined(__mc68020__) || defined(__mc68030__) || defined(__mc68040__) || defined(__mc68060__)) && !defined(AIPATH_NO_ASM)
#define AIPATH_EXPAND_ASM
/* aipath_expand in 68020+ assembler (the C version below is the reference: the same steps; the
 * host and the vamos build of aitest must give the same results). The loop over the 8
 * directions is not unrolled: it is 224 bytes and calls nothing, inside the 68020/030
 * instruction cache's 256 bytes. a0 = x, a1 = nodes, a2 = pass, a3 = fogbits,
 * a4 = qp, a5 = off, d1 = m (shifted), d2 = k, d3 = to, d4 = pen, d5 = cost, d6 = cur,
 * d7 = ccost. */
void aipath_expand(AiExpand *x);
__asm__(
    "	.text\n"
    "	.even\n"
    "	.globl	_aipath_expand\n"
    "_aipath_expand:\n"
    "	movem.l	%d2-%d7/%a2-%a6,-(%sp)\n"
    "	move.l	48(%sp),%a0\n"
    "	move.l	(%a0),%a1\n"
    "	move.l	4(%a0),%a2\n"
    "	move.l	8(%a0),%a3\n"
    "	move.l	16(%a0),%a4\n"
    "	lea	64(%a0),%a5\n"
    "	move.l	32(%a0),%d6\n"
    "	move.l	36(%a0),%d7\n"
    "	moveq	#0,%d1\n"
    "	move.b	101(%a0),%d1\n"
    "	moveq	#0,%d2\n"
    ".Lx_loop:\n"
    "	lsr.b	#1,%d1\n"
    "	bcc	.Lx_next\n"
    "	move.l	%d6,%d3\n"
    "	add.l	(%a5,%d2.w*4),%d3\n"            /* to = cur + off[k] */
    "	cmp.l	24(%a0),%d3\n"
    "	beq	.Lx_next\n"                       /* the start */
    "	move.b	100(%a0),%d0\n"
    "	and.b	(%a3,%d3.l),%d0\n"
    "	bne	.Lx_next\n"                       /* fogged */
    "	moveq	#0,%d0\n"
    "	move.w	(%a2,%d3.l*2),%d0\n"            /* pt = pass[to] */
    "	moveq	#0,%d4\n"
    "	btst	#10,%d0\n"                       /* PF_ROAD */
    "	beq.s	.Lx_nr\n"
    "	moveq	#8,%d4\n"
    ".Lx_nr:\n"
    "	btst	#0,%d2\n"
    "	bne.s	.Lx_st\n"
    "	addq.l	#4,%d4\n"                       /* diagonal (k even) */
    ".Lx_st:\n"
    "	move.l	48(%a0,%d4.l),%d4\n"            /* pen */
    "	tst.l	44(%a0)\n"
    "	beq.s	.Lx_cost\n"
    "	move.w	%d0,%d5\n"
    "	and.w	#0x200,%d5\n"                    /* PF_WATER */
    "	cmp.w	98(%a0),%d5\n"
    "	beq.s	.Lx_cost\n"                       /* no change between land and water */
    "	tst.b	103(%a0)\n"
    "	bne.s	.Lx_board\n"
    "	move.l	12(%a0),%a6\n"
    "	cmp.w	#171,(%a6,%d3.l*2)\n"            /* OBJ_BOAT */
    "	beq.s	.Lx_board\n"
    "	move.b	102(%a0),%d5\n"
    "	btst	%d2,%d5\n"
    "	bne.s	.Lx_cost\n"                       /* a step of the mask, not a summoned boat */
    ".Lx_board:\n"
    "	cmp.l	40(%a0),%d4\n"
    "	bls.s	.Lx_bleft\n"
    "	move.l	44(%a0),%d4\n"                  /* pen > left: a whole day's */
    "	bra.s	.Lx_cost\n"
    ".Lx_bleft:\n"
    "	move.l	40(%a0),%d4\n"                  /* else all that is left */
    ".Lx_cost:\n"
    "	move.l	%d7,%d5\n"
    "	add.l	%d4,%d5\n"                       /* cost */
    "	cmp.l	20(%a0),%d5\n"
    "	bhi.s	.Lx_next\n"                       /* beyond the cap */
    "	move.l	%d3,%d0\n"
    "	lsl.l	#4,%d0\n"
    "	lea	(%a1,%d0.l),%a6\n"              /* t = &nodes[to] */
    "	move.w	96(%a0),%d0\n"
    "	cmp.w	10(%a6),%d0\n"
    "	beq.s	.Lx_seen\n"
    "	move.w	%d0,10(%a6)\n"                   /* a new node of this search */
    "	clr.b	12(%a6)\n"
    "	addq.l	#1,28(%a0)\n"
    "	bra.s	.Lx_take\n"
    ".Lx_seen:\n"
    "	moveq	#-1,%d0\n"
    "	cmp.l	(%a6),%d0\n"
    "	beq.s	.Lx_take\n"                       /* reset: unreachable */
    "	cmp.l	4(%a6),%d5\n"
    "	bcc.s	.Lx_next\n"                       /* not cheaper */
    ".Lx_take:\n"
    "	move.l	%d6,(%a6)\n"
    "	move.l	%d5,4(%a6)\n"
    "	moveq	#0,%d0\n"                        /* remaining (subtractMovePoints) */
    "	move.l	44(%a0),%d5\n"
    "	beq.s	.Lx_rem\n"
    "	cmp.l	40(%a0),%d4\n"
    "	bls.s	.Lx_rleft\n"
    "	cmp.l	%d4,%d5\n"
    "	bls.s	.Lx_rem\n"
    "	move.l	%d5,%d0\n"
    "	sub.l	%d4,%d0\n"
    "	bra.s	.Lx_rem\n"
    ".Lx_rleft:\n"
    "	move.l	40(%a0),%d0\n"
    "	sub.l	%d4,%d0\n"
    ".Lx_rem:\n"
    "	move.w	%d0,8(%a6)\n"
    "	move.l	%d3,(%a4)+\n"
    ".Lx_next:\n"
    "	addq.w	#1,%d2\n"
    "	tst.b	%d1\n"
    "	bne	.Lx_loop\n"
    "	move.l	%a4,16(%a0)\n"
    "	movem.l	(%sp)+,%d2-%d7/%a2-%a6\n"
    "	rts\n");
#else
static void aipath_expand(AiExpand *x)
{
    AiNode *nodes = x->nodes;
    const uint16_t *pass = x->pass;
    int32_t *qp = x->qp, cur = x->cur;
    unsigned m = x->m, k;
    for (k = 0; m; k++, m >>= 1) {
        int32_t to;
        unsigned pt;
        uint32_t pen, cost;
        AiNode *t;
        if (!(m & 1))
            continue;
        to = cur + x->off[k];
        if (to == x->start || (x->fogbits[to] & x->fogbit))
            continue;
        pt = pass[to];
        pen = x->pr[((pt & PF_ROAD) ? 2 : 0) + !(k & 1)];
        if (x->maxp && (pt & PF_WATER) != x->cpw && (x->cwater || x->types[to] == OBJ_BOAT || !((x->m0 >> k) & 1))) {
            /* boarding a boat (or one summoned) and going ashore spend all points left, or
             * a whole day's when they are not enough */
            pen = pen > x->left ? x->maxp : x->left;
        }
        cost = x->ccost + pen;
        if (cost > x->cap)
            continue;
        t = &nodes[to];
        if (t->gen != x->gen) {
            t->gen = x->gen, t->flags = 0;
            x->reached++;
        } else if (t->from != -1 && t->cost <= cost) {
            continue;
        }
        t->from = cur;
        t->cost = cost;
        t->remaining = (uint16_t)(!x->maxp ? 0 : x->left < pen ? (x->maxp > pen ? x->maxp - pen : 0) : x->left - pen); /* subtractMovePoints */
        *qp++ = to;
    }
    x->qp = qp;
}
#endif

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
    unsigned long expanded = 0;
    static AiExpand x; /* static: one block the expansion loop reads, not on the stack */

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
    x.nodes = nodes;
    x.pass = pass;
    x.fogbits = fogbits;
    x.types = types;
    x.cap = cap;
    x.start = start;
    x.reached = 0;
    memcpy(x.off, off, sizeof x.off);
    x.gen = gen;
    x.fogbit = fogbit;

    for (done = 0; done < qn; done++) {
        int32_t cur = queue[done];
        AiNode *c = &nodes[cur];
        unsigned m, m0, cp;
        uint32_t extra = 0, left, maxp;
        int cwater;
        if (cur != start) {
            unsigned t;
            if (!(c->flags & AIN_ACC_KNOWN) ? !accessible(p, w, cur) : !(c->flags & AIN_ACC)) {
                c->from = -1, c->cost = 0, c->remaining = 0; /* reset: unreachable */
                continue;
            }
            if (c->from < 0)
                continue; /* reset after it was queued */
            t = types[cur];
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
        if (cur != start && p->ntp && (types[cur] == OBJ_STONE_LITHS || types[cur] == OBJ_WHIRLPOOL)) {
            /* processCurrentNode: the other ends at the same cost; past the tile only for a route
             * that came out of it */
            int32_t ends[16];
            int ne = advmap_teleport_ends_in(w, p->tp, p->ntp, cur, ends, 16), e, came_out = 0;
            if (qn + (size_t)ne > p->qcap) {
                size_t ncap = p->qcap * 2;
                int32_t *nq = realloc(p->queue, ncap * sizeof *nq);
                if (!nq)
                    break;
                p->queue = queue = nq;
                p->qcap = ncap;
            }
            for (e = 0; e < ne; e++) {
                int32_t to = ends[e];
                AiNode *t = &nodes[to];
                if (to == c->from)
                    came_out = 1;
                if (to == start)
                    continue;
                if (t->gen != gen)
                    t->gen = gen, t->flags = 0, p->reached++;
                else if (t->from != -1 && t->cost <= c->cost)
                    continue;
                t->from = cur, t->cost = c->cost, t->remaining = c->remaining;
                queue[qn++] = to;
            }
            if (ne && !came_out)
                continue;
        }
        expanded++;
        aipath_ensure(p, w, cur);
        m = m0 = p->mask[cur];
        if (smask)
            m |= smask[cur];
        if (!m)
            continue;
        cp = pass[cur];
        cwater = (cp & PF_WATER) != 0;
        maxp = cwater ? maxw : maxl;
        if (qn + 8 > p->qcap) {
            size_t ncap = p->qcap * 2;
            int32_t *nq = realloc(p->queue, ncap * sizeof *nq);
            if (!nq)
                break; /* out of memory: the search ends early */
            p->queue = queue = nq;
            p->qcap = ncap;
        }
        x.cur = cur;
        x.ccost = c->cost;
        x.left = left = c->remaining;
        x.maxp = maxp;
        x.m = (uint8_t)m;
        x.m0 = (uint8_t)m0;
        x.cwater = (uint8_t)cwater;
        x.cpw = (uint16_t)(cp & PF_WATER);
        {
            /* the step's penalty by [both on a road][diagonal] (diagonal: * 3 / 2), with the
             * last move of the turn and extra applied: the same for every neighbour (off a
             * road the road entries are the others: aipath_expand only looks at the target) */
            uint32_t base = pen_s[cur * 4], straight = (cp & PF_ROAD) ? ROAD_PENALTY : base;
            int r;
            x.pr[0] = base;
            x.pr[1] = base + (base >> 1);
            x.pr[2] = ROAD_PENALTY;
            x.pr[3] = ROAD_PENALTY + (ROAD_PENALTY >> 1);
            for (r = 0; r < 4; r++) {
                if (maxp && left >= straight && left < x.pr[r])
                    x.pr[r] = left; /* the last move of the turn */
                x.pr[r] += extra;
            }
            if (!(cp & PF_ROAD))
                x.pr[2] = x.pr[0], x.pr[3] = x.pr[1];
        }
        x.qp = queue + qn;
        aipath_expand(&x);
        qn = (size_t)(x.qp - queue);
    }
    p->qn = qn;
    p->expanded += expanded;
    p->reached += x.reached;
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
            if (abs(p->xs[to] - p->xs[from]) > 1 || abs(p->ys[to] - p->ys[from]) > 1) {
                last_valid = from; /* through stone liths / a whirlpool: the route ends on it */
                break;
            }
            out->steps[s].dir = (uint8_t)pass_dirs[k_between(p, from, to)];
            out->steps[s].penalty = (uint16_t)(p->nodes[to].cost - (from == p->start ? 0 : p->nodes[from].cost));
        }
        if (!s)
            return 0;
        out->len = (int16_t)s;
        out->dest = last_valid;
        return s;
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
                if (another == target && !aipath_step_ok(p, w, ni, reflect_k[k]))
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
