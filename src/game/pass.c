/* Passability: see pass.h. Function names in comments are the fheroes2 originals this mirrors. */
#include "pass.h"

#include <stdlib.h>
#include <string.h>

#include "../conv/io.h"
#include "ground.h"
#include "objinfo.h"

const uint16_t pass_dirs[8] = { D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_RIGHT, D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT };

unsigned dir_reflect(unsigned d)
{
    switch (d) {
    case D_TOP_LEFT: return D_BOTTOM_RIGHT;
    case D_TOP: return D_BOTTOM;
    case D_TOP_RIGHT: return D_BOTTOM_LEFT;
    case D_LEFT: return D_RIGHT;
    case D_RIGHT: return D_LEFT;
    case D_BOTTOM_LEFT: return D_TOP_RIGHT;
    case D_BOTTOM: return D_TOP;
    case D_BOTTOM_RIGHT: return D_TOP_LEFT;
    default: return 0;
    }
}

int dir_neighbour(const Map *m, int i, unsigned d)
{
    int w = m->w, x = i % w;
    int top = i >= w, bottom = i < w * (m->h - 1), left = x != 0, right = x < w - 1;
    switch (d) {
    case D_TOP: return top ? i - w : -1;
    case D_TOP_RIGHT: return top && right ? i - w + 1 : -1;
    case D_RIGHT: return right ? i + 1 : -1;
    case D_BOTTOM_RIGHT: return bottom && right ? i + w + 1 : -1;
    case D_BOTTOM: return bottom ? i + w : -1;
    case D_BOTTOM_LEFT: return bottom && left ? i + w - 1 : -1;
    case D_LEFT: return left ? i - 1 : -1;
    case D_TOP_LEFT: return top && left ? i - w - 1 : -1;
    default: return -1;
    }
}

/* ---- Working copy of the tiles: fheroes2's Maps::Tile object parts ---- */

/* Maps::ObjectPart. icn == 0: no part; an absent main part is {0, 0, 0, 0}, as in fheroes2. */
typedef struct {
    uint32_t uid;
    uint8_t icn, idx, layer, pad;
} Part;

typedef struct {
    Part main;          /* _mainObjectPart */
    uint32_t g;         /* _groundObjectPart: pool[g .. g + ng), capacity gcap */
    uint8_t ng, gcap;   /* _topObjectPart: pool[g + gcap .. + nt), capacity tcap */
    uint8_t nt, tcap;
    uint16_t type;      /* _mainObjectType; for a hero tile the type under the hero */
    uint8_t hero;       /* a hero stands here (its _mainObjectType is OBJ_HERO) */
    uint8_t flags;      /* WF_*: facts of the map's tile, noted once by build() */
} WTile;

enum { WF_WATER = 0x01, WF_ROAD = 0x02 }; /* Tile::isWater, Tile::isRoad (tile_has_road) */

typedef struct {
    const Map *m;
    int w, h, n;
    WTile *t;
    Part *pool;
    uint32_t next_uid;
} W;

#define GND(W, i) (&(W)->pool[(W)->t[i].g])
#define TOP(W, i) (&(W)->pool[(W)->t[i].g + (W)->t[i].gcap])

static int water(const W *w, int i)
{
    return (w->t[i].flags & WF_WATER) != 0;
}

/* getMainObjectType() (with heroes) */
static unsigned raw_type(const W *w, int i)
{
    return w->t[i].hero ? OBJ_HERO : w->t[i].type;
}

static void ground_insert(W *w, int i, int at, Part p)
{
    WTile *t = &w->t[i];
    Part *g = GND(w, i);
    if (t->ng >= t->gcap)
        die("pass: ground part capacity exceeded at tile %d", i);
    memmove(g + at + 1, g + at, (size_t)(t->ng - at) * sizeof(Part));
    g[at] = p;
    t->ng++;
}

static void ground_erase(W *w, int i, int at)
{
    WTile *t = &w->t[i];
    Part *g = GND(w, i);
    int k;
    for (k = at; k < t->ng - 1; k++) /* a few parts: no memmove call */
        g[k] = g[k + 1];
    t->ng--;
}

static void top_push(W *w, int i, Part p)
{
    WTile *t = &w->t[i];
    if (t->nt >= t->tcap)
        die("pass: top part capacity exceeded at tile %d", i);
    TOP(w, i)[t->nt++] = p;
}

static int is_shadow_part(const Part *p)
{
    return obj_part_is_shadow(p->icn, p->idx);
}

/* Tile::sortObjectParts: re-pick the main part from the ground parts. */
static void sort_parts(W *w, int i)
{
    WTile *t = &w->t[i];
    Part *g;
    int a, b;
    if (!t->ng)
        return;
    if (t->main.icn)
        ground_insert(w, i, 0, t->main);
    g = GND(w, i);
    for (a = 1; a < t->ng; a++) { /* stable, by layer descending */
        Part v = g[a];
        for (b = a; b > 0 && g[b - 1].layer < v.layer; b--)
            g[b] = g[b - 1];
        g[b] = v;
    }
    for (a = t->ng - 1; a >= 0; a--) {
        if (g[a].icn != ICN_FLAG32) {
            t->main = g[a];
            ground_erase(w, i, a);
            break;
        }
    }
}

/* Tile::updateObjectType */
static __attribute__((noinline)) void update_object_type(W *w, int i)
{
    WTile *t = &w->t[i];
    const Part *g = GND(w, i), *tp = TOP(w, i);
    unsigned ot, ty;
    int k;

    if (raw_type(w, i) == OBJ_EVENT)
        return; /* fheroes2 also drops events whose info block is missing; we assume it exists */
    ot = obj_type_by_icn(t->main.icn, t->main.idx);
    if (obj_is_action(ot)) {
        t->type = (uint16_t)ot;
        return;
    }
    for (k = t->ng - 1; k >= 0; k--) {
        ty = obj_type_by_icn(g[k].icn, g[k].idx);
        if (ty == OBJ_NONE)
            continue;
        if (obj_is_action(ty)) {
            t->type = (uint16_t)ty;
            return;
        }
        if (ot == OBJ_NONE)
            ot = ty;
    }
    for (k = t->nt - 1; k >= 0; k--) {
        ty = obj_type_by_icn(tp[k].icn, tp[k].idx);
        if (ty != OBJ_NONE) {
            t->type = (uint16_t)ty;
            return;
        }
    }
    if (ot != OBJ_NONE || water(w, i)) {
        t->type = (uint16_t)ot;
        return;
    }
    {
        int x = i % w->w, y = i / w->w, dx, dy;
        for (dy = -1; dy <= 1; dy++)
            for (dx = -1; dx <= 1; dx++) {
                int xx = x + dx, yy = y + dy;
                if ((dx || dy) && xx >= 0 && yy >= 0 && xx < w->w && yy < w->h && water(w, yy * w->w + xx)) {
                    t->type = OBJ_COAST;
                    return;
                }
            }
    }
    t->type = OBJ_NONE;
}

/* Tile::removeObjectPartsByUID, without its passability updates (all recomputed at the end). */
static int remove_parts_by_uid(W *w, int i, uint32_t uid)
{
    WTile *t = &w->t[i];
    int removed = 0, k, n;
    Part *g = GND(w, i), *tp = TOP(w, i);

    for (k = n = 0; k < t->ng; k++)
        if (g[k].uid != uid)
            g[n++] = g[k];
    removed |= n != t->ng;
    t->ng = (uint8_t)n;
    for (k = n = 0; k < t->nt; k++)
        if (tp[k].uid != uid)
            tp[n++] = tp[k];
    removed |= n != t->nt;
    t->nt = (uint8_t)n;
    if (t->main.uid == uid) {
        memset(&t->main, 0, sizeof(t->main));
        sort_parts(w, i);
        removed = 1;
    }
    if (removed)
        update_object_type(w, i); /* a hero standing here keeps standing (t->hero) */
    return removed;
}

/* Tile::replaceObject */
static void replace_object(W *w, int i, uint32_t uid, unsigned oicn, unsigned nicn, unsigned oidx, unsigned nidx)
{
    WTile *t = &w->t[i];
    Part *g = GND(w, i), *tp = TOP(w, i);
    int k;
    for (k = 0; k < t->ng; k++)
        if (g[k].uid == uid && g[k].icn == oicn && g[k].idx == oidx) {
            g[k].icn = (uint8_t)nicn, g[k].idx = (uint8_t)nidx;
            return;
        }
    for (k = 0; k < t->nt; k++)
        if (tp[k].uid == uid && tp[k].icn == oicn && tp[k].idx == oidx) {
            tp[k].icn = (uint8_t)nicn, tp[k].idx = (uint8_t)nidx;
            return;
        }
    if (t->main.uid == uid && t->main.icn == oicn && t->main.idx == oidx)
        t->main.icn = (uint8_t)nicn, t->main.idx = (uint8_t)nidx;
}

static int abs_index(const W *w, int x, int y) /* Maps::GetIndexFromAbsPoint + isValidAbsIndex */
{
    int i;
    if (x < 0 || y < 0)
        return -1;
    i = y * w->w + x;
    return i < w->n ? i : -1;
}

/* Maps::UpdateCastleSprite(center, race, isCastle, isRandom = true) */
static void update_random_castle_sprite(W *w, int cx, int cy, unsigned race_index, int is_castle)
{
    static const int8_t castle_xy[16][2] = { { 0, -3 }, { -2, -2 }, { -1, -2 }, { 0, -2 }, { 1, -2 }, { 2, -2 }, { -2, -1 }, { -1, -1 },
                                             { 0, -1 }, { 1, -1 },  { 2, -1 },  { -2, 0 }, { -1, 0 }, { 0, 0 },  { 1, 0 },   { 2, 0 } };
    static const int8_t shadow_xy[16][2] = { { -4, -2 }, { -3, -2 }, { -2, -2 }, { -1, -2 }, { -5, -1 }, { -4, -1 }, { -3, -1 }, { -2, -1 },
                                             { -1, -1 }, { -4, 0 },  { -3, 0 },  { -2, 0 },  { -1, 0 },  { -3, 1 },  { -2, 1 },  { -1, 1 } };
    int e = abs_index(w, cx, cy), k;
    unsigned type, off = is_castle ? 0 : 16;
    uint32_t uid;
    if (e < 0)
        return;
    type = raw_type(w, e);
    if (type != OBJ_RANDOM_CASTLE && type != OBJ_RANDOM_TOWN)
        return;
    uid = w->t[e].main.uid;
    for (k = 0; k < 16; k++) {
        unsigned full = (k + off + race_index * 32) & 0xFF, look = k + off;
        int ti = abs_index(w, cx + castle_xy[k][0], cy + castle_xy[k][1]);
        int si = abs_index(w, cx + shadow_xy[k][0], cy + shadow_xy[k][1]);
        if (ti >= 0) {
            replace_object(w, ti, uid, ICN_OBJNTWRD, ICN_OBJNTOWN, look, full);
            if (k == 0) {
                Part *tp = TOP(w, ti);
                int j;
                for (j = 0; j < w->t[ti].nt; j++)
                    if (tp[j].uid == uid) { /* Tile::getTopObjectPart: the first one */
                        if (tp[j].icn == ICN_OBJNTWRD)
                            tp[j].icn = ICN_OBJNTOWN, tp[j].idx = (uint8_t)(full - 16);
                        break;
                    }
            }
        }
        if (si >= 0)
            replace_object(w, si, uid, ICN_OBJNTWRD, ICN_OBJNTWSH, look + 32, full);
    }
}

/* Maps::ReplaceRandomCastleObjectId */
static void replace_random_castle_type(W *w, int cx, int cy)
{
    int x, y, i;
    for (y = -3; y < 2; y++)
        for (x = -2; x < 3; x++) {
            i = (cy + y) * w->w + cx + x; /* fheroes2 does not check the bounds here */
            if (i >= 0 && i < w->n && (w->t[i].type == OBJ_NON_ACTION_RANDOM_CASTLE || w->t[i].type == OBJ_NON_ACTION_RANDOM_TOWN))
                w->t[i].type = OBJ_NON_ACTION_CASTLE;
        }
    i = cy * w->w + cx;
    if (i >= 0 && i < w->n)
        w->t[i].type = OBJ_CASTLE;
}

/* The random castle/town part of World::LoadMapMP2's info block loop. */
static void load_random_castles(W *w)
{
    const Map *m = w->m;
    int b, i, c, nobj = 0, *objs = xcalloc((size_t)w->n + 1, sizeof(int));
    /* vec_object: tiles needing extended metadata, as loaded. */
    for (i = 0; i < w->n; i++)
        if (obj_need_ext_metadata(w->t[i].type))
            objs[nobj++] = i;
    for (b = 0; b < m->num_blocks; b++) {
        const uint8_t *blk = m->blob + m->blocks[b].offset;
        int tile = -1, x, y;
        if (m->blocks[b].size == 0)
            continue;
        /* The first tile (in map order) needing extended metadata whose main part is on the
         * object layer and whose metadata is this block's number. */
        for (i = 0; i < nobj; i++)
            if (w->t[objs[i]].main.layer == L_OBJECT && m->tiles[objs[i]].quantity == b + 1) {
                tile = objs[i];
                break;
            }
        if (tile < 0 || (w->t[tile].type != OBJ_RANDOM_TOWN && w->t[tile].type != OBJ_RANDOM_CASTLE) || m->blocks[b].size != 70)
            continue;
        /* AllCastles::Get: the first castle whose area covers the tile. */
        x = tile % w->w, y = tile / w->w;
        for (c = 0; c < 72; c++) {
            const MapPos *p = &m->castles[c];
            int dx = x - p->x, dy = y - p->y;
            if ((p->x == 0xFF && p->y == 0xFF) || (p->type & 0x7F) > 6)
                continue;
            if ((dy >= -2 && dy <= 1 && dx >= -2 && dx <= 2 && !(dy == 1 && dx == 0)) || (dy == -3 && dx == 0))
                break;
        }
        if (c == 72)
            continue;
        /* Castle::LoadFromMP2: byte 38 race (other values: random, any race gives the same
         * passability), byte 39 castle built. */
        update_random_castle_sprite(w, m->castles[c].x, m->castles[c].y, blk[38] < 6 ? blk[38] : 0, blk[39] != 0);
        replace_random_castle_type(w, m->castles[c].x, m->castles[c].y);
    }
    free(objs);
}

/* Tile::fixMP2MapTileObjectType */
static int pol_part(W *w, int i, const Part *p) /* updatePriceOfLoyaltyObjectType */
{
    unsigned ty;
    if (p->icn != ICN_X_LOC1 && p->icn != ICN_X_LOC2 && p->icn != ICN_X_LOC3)
        return 0;
    if (!obj_part_known(p->icn, p->idx))
        return 0;
    ty = obj_type_by_icn(p->icn, p->idx);
    if (ty == OBJ_NONE)
        update_object_type(w, i);
    else
        w->t[i].type = (uint16_t)ty;
    return 1;
}

static void fix_mp2_type(W *w, int i)
{
    WTile *t = &w->t[i];
    unsigned ot = t->type;
    int k;

    if (ot == OBJ_SKELETON && t->main.icn == ICN_OBJNDSRT && t->main.idx == 83) {
        t->type = OBJ_NON_ACTION_SKELETON;
        return;
    }
    if (ot == OBJ_NON_ACTION_OASIS && t->main.icn == ICN_OBJNDSRT && (t->main.idx == 105 || t->main.idx == 106)) {
        top_push(w, i, t->main);
        memset(&t->main, 0, sizeof(t->main));
        return;
    }
    if (ot == OBJ_ROCK && t->main.icn == ICN_X_LOC2 && t->main.idx >= 111 && t->main.idx <= 135) {
        t->type = OBJ_REEFS;
        return;
    }
    if (ot == OBJ_COAST && water(w, i)) {
        t->type = OBJ_NONE;
        return;
    }
    if (t->main.icn == ICN_MONS32) {
        static const uint16_t rnd[5] = { OBJ_RANDOM_MONSTER, OBJ_RANDOM_MONSTER_WEAK, OBJ_RANDOM_MONSTER_MEDIUM, OBJ_RANDOM_MONSTER_STRONG,
                                         OBJ_RANDOM_MONSTER_VERY_STRONG };
        if (t->main.idx >= 66 && t->main.idx <= 70 && rnd[t->main.idx - 66] != ot) {
            t->type = rnd[t->main.idx - 66];
            return;
        }
    }
    switch (ot) {
    case OBJ_NON_ACTION_EXPANSION_DWELLING:
    case OBJ_NON_ACTION_EXPANSION_OBJECT:
    case OBJ_EXPANSION_DWELLING:
    case OBJ_EXPANSION_OBJECT: {
        Part p = t->main;
        if (pol_part(w, i, &p))
            return;
        for (k = 0; k < t->ng; k++) {
            p = GND(w, i)[k];
            if (pol_part(w, i, &p))
                return;
        }
        for (k = 0; k < t->nt; k++) {
            p = TOP(w, i)[k];
            if (pol_part(w, i, &p))
                return;
        }
        break;
    }
    default:
        break;
    }
}

/* World::updateTileMetadata: the cases that change object parts or the object type. Random
 * artifacts / resources / monsters get their final type; the random choice of sprite is not made
 * (it changes sprite indices only, never passability). */
static void update_tile_metadata(W *w, int i, unsigned type)
{
    WTile *t = &w->t[i];
    int k;
    switch (type) {
    case OBJ_MINE:
        if (t->main.icn != ICN_EXTRAOVR) {
            Part *g = GND(w, i);
            for (k = 0; k < t->ng; k++)
                if (g[k].icn == ICN_EXTRAOVR && g[k].uid == t->main.uid) {
                    Part tmp = t->main;
                    t->main = g[k];
                    g[k] = tmp;
                    break;
                }
        }
        if (t->main.icn != ICN_EXTRAOVR || t->main.idx > 4)
            t->type = OBJ_NONE; /* a hacked mine */
        break;
    case OBJ_BOAT:
        t->main.icn = ICN_BOAT32;
        t->main.idx = 18;
        break;
    case OBJ_EVENT:
        memset(&t->main, 0, sizeof(t->main)); /* events are invisible */
        break;
    case OBJ_RANDOM_ARTIFACT:
    case OBJ_RANDOM_ARTIFACT_TREASURE:
    case OBJ_RANDOM_ARTIFACT_MINOR:
    case OBJ_RANDOM_ARTIFACT_MAJOR:
        t->type = OBJ_ARTIFACT;
        break;
    case OBJ_RANDOM_RESOURCE:
        t->type = OBJ_RESOURCE;
        break;
    case OBJ_RANDOM_MONSTER:
    case OBJ_RANDOM_MONSTER_WEAK:
    case OBJ_RANDOM_MONSTER_MEDIUM:
    case OBJ_RANDOM_MONSTER_STRONG:
    case OBJ_RANDOM_MONSTER_VERY_STRONG:
    case OBJ_MONSTER:
        /* setMonsterOnTile: the monster sprite becomes the main part. */
        t->type = OBJ_MONSTER;
        if (t->main.icn != ICN_MONS32) {
            if (t->main.icn)
                ground_insert(w, i, t->ng, t->main);
            t->main.uid = ++w->next_uid;
            t->main.icn = ICN_MONS32;
            t->main.layer = L_OBJECT;
            t->main.idx = 0;
        }
        break;
    case OBJ_HERO:
        /* Remove the editor's hero sprite; the hero (placed by the game) stands on what is left. */
        if (t->main.icn == ICN_MINIHERO)
            remove_parts_by_uid(w, i, t->main.uid);
        else
            t->type = OBJ_NONE; /* Tile::setHero: setObjectTypeUnderHero(OBJ_HERO) gives OBJ_NONE */
        t->hero = 1;
        if (t->type != OBJ_HERO)
            update_tile_metadata(w, i, t->type);
        break;
    default:
        break;
    }
}

/* Tile::setBoat(Direction::RIGHT) */
static void set_boat(W *w, int i)
{
    WTile *t = &w->t[i];
    if (t->main.icn)
        ground_insert(w, i, 0, t->main);
    t->type = OBJ_BOAT;
    t->main.layer = L_OBJECT;
    t->main.icn = ICN_BOAT32;
    t->main.idx = 18;
    t->main.uid = ++w->next_uid;
}

/* Maps::removeMainObjectFromTile -> removeObjectFromTileByType -> removeObjectFromMapByUID */
static void remove_main_object(W *w, int start)
{
    WTile *t = &w->t[start];
    unsigned type = raw_type(w, start);
    uint32_t uid = 0;
    int k, *queue, nq = 0, head;
    uint8_t *done;

    if (obj_type_by_icn(t->main.icn, t->main.idx) == type)
        uid = t->main.uid;
    for (k = t->nt - 1; !uid && k >= 0; k--)
        if (obj_type_by_icn(TOP(w, start)[k].icn, TOP(w, start)[k].idx) == type)
            uid = TOP(w, start)[k].uid;
    for (k = t->ng - 1; !uid && k >= 0; k--)
        if (obj_type_by_icn(GND(w, start)[k].icn, GND(w, start)[k].idx) == type)
            uid = GND(w, start)[k].uid;
    if (!uid)
        return;
    /* Flood over the neighbours that held parts of the object. */
    queue = xcalloc((size_t)w->n * 9 + 1, sizeof(int));
    done = xcalloc((size_t)w->n, 1);
    queue[nq++] = start;
    for (head = 0; head < nq; head++) {
        int c = queue[head], x, y, dx, dy;
        if (done[c])
            continue;
        if (remove_parts_by_uid(w, c, uid)) {
            x = c % w->w, y = c / w->w;
            for (dy = -1; dy <= 1; dy++)
                for (dx = -1; dx <= 1; dx++) {
                    int xx = x + dx, yy = y + dy;
                    if ((dx || dy) && xx >= 0 && yy >= 0 && xx < w->w && yy < w->h && !done[yy * w->w + xx])
                        queue[nq++] = yy * w->w + xx;
                }
        }
        done[c] = 1;
    }
    free(queue);
    free(done);
}

/* Build the working tiles from the loaded map (World::LoadMapMP2's tile loop, Tile::Init). */
static void build(W *w, const Map *m)
{
    int i, k;
    size_t cap = 0;

    w->m = m;
    w->w = m->w, w->h = m->h, w->n = m->w * m->h;
    w->t = xcalloc((size_t)w->n, sizeof(WTile));
    w->next_uid = 0x7F000000u; /* fresh UIDs for parts created here; they only need to be unique */
    for (i = 0; i < w->n; i++) {
        const MapTile *mt = &m->tiles[i];
        WTile *t = &w->t[i];
        unsigned type = mt->object_type, ng = 0, nt, crck;
        t->flags = (uint8_t)(mt->terrain < 30 ? WF_WATER : 0);
        /* Thatched Hut is converted to Peasant Hut. */
        if (type == 65)
            type = OBJ_NON_ACTION_PEASANT_HUT;
        else if (type == 193)
            type = OBJ_PEASANT_HUT;
        t->type = (uint16_t)type;
        t->g = (uint32_t)cap;
        if (mt->num_parts) {
            const MapPart *mp = m->parts + mt->first_part;
            while (ng < mt->num_parts && mp[ng].layer != L_TOP)
                ng++;
        }
        nt = mt->num_parts - ng;
        crck = nt && m->parts[mt->first_part + ng].icn_type == ICN_OBJNCRCK && m->parts[mt->first_part + ng].index == 226;
        t->gcap = (uint8_t)(ng + crck + (water(w, i) || (type >= OBJ_RANDOM_MONSTER && type <= OBJ_RANDOM_MONSTER_VERY_STRONG) ||
                                      type == OBJ_MONSTER || type == OBJ_RANDOM_MONSTER || type == OBJ_HERO));
        t->tcap = (uint8_t)(nt + (type == OBJ_NON_ACTION_OASIS));
        cap += t->gcap + t->tcap;
    }
    w->pool = xcalloc(cap ? cap : 1, sizeof(Part));
    for (i = 0; i < w->n; i++) {
        const MapTile *mt = &m->tiles[i];
        WTile *t = &w->t[i];
        Part *g = GND(w, i);
        int first_top = 0;
        if (!mt->num_parts)
            continue; /* nothing to copy, no main part */
        while (first_top < mt->num_parts && m->parts[mt->first_part + first_top].layer != L_TOP)
            first_top++;
        for (k = 0; k < mt->num_parts; k++) {
            const MapPart *mp = &m->parts[mt->first_part + k];
            Part p;
            p.uid = mp->uid, p.icn = mp->icn_type, p.idx = mp->index, p.layer = mp->layer, p.pad = 0;
            if (mp->layer != L_TOP && obj_part_is_road(mp->icn_type, mp->index))
                t->flags |= WF_ROAD; /* tile_has_road: the parts as loaded */
            if (mp->layer != L_TOP) {
                g[t->ng++] = p;
            } else if (k == first_top && mp->icn_type == ICN_OBJNCRCK && mp->index == 226) {
                /* Tile::Init: the tile's own top part OBJNCRCK 226 goes to the ground, terrain
                 * layer. mp2.c keeps the tile's own top part first, but cannot tell it from an
                 * addon's when the tile has none; no original map has that case. In the sorted
                 * ground list it follows the tile's own ground part if that is terrain layer too
                 * (then it is first), else it comes first. */
                p.layer = L_TERRAIN;
                ground_insert(w, i, (t->ng && g[0].layer == L_TERRAIN) ? 1 : 0, p);
            } else {
                TOP(w, i)[t->nt++] = p;
            }
        }
        /* Tile::sortObjectParts (the ground order is already sorted by mp2.c). */
        for (k = t->ng - 1; k >= 0; k--)
            if (g[k].icn != ICN_FLAG32) {
                t->main = g[k];
                ground_erase(w, i, k);
                break;
            }
    }
}

/* ---- Passability: Tile::getTileIndependentPassability and friends ---- */

static unsigned part_pass_calc(unsigned icn, unsigned idx, unsigned layer, int *action)
{
    unsigned type;
    if (icn == ICN_ROAD || icn == ICN_STREAM || icn == ICN_FLAG32)
        return DIRECTION_ALL;
    type = obj_type_by_icn(icn, idx);
    if (obj_is_action(type)) {
        *action = 1;
        return obj_action_direction(type);
    }
    if (type == OBJ_REEFS)
        return 0;
    if (!obj_layer_is_transparent(layer) && !obj_part_is_shadow(icn, idx))
        return DIRECTION_CENTER_ROW | DIRECTION_BOTTOM_ROW;
    return DIRECTION_ALL;
}

/* part_pass_calc per sprite, made at the first use (0: not yet): bits 0-8 the passability on
 * a layer that is not transparent, PP_ACTION an action object's, PP_LAYER: on a transparent
 * layer DIRECTION_ALL instead. */
#define PP_ACTION 0x0200
#define PP_LAYER 0x0400
#define PP_KNOWN 0x8000
static uint16_t part_pass_tab[64 * 256];

static __attribute__((noinline)) unsigned part_pass_fill(unsigned icn, unsigned idx)
{
    int act = 0;
    unsigned opaque = part_pass_calc(icn, idx, 0, &act), clear = part_pass_calc(icn, idx, 2, &act);
    unsigned v = PP_KNOWN | opaque | (act ? PP_ACTION : 0) | (clear != opaque ? PP_LAYER : 0);
    part_pass_tab[icn * 256 + idx] = (uint16_t)v;
    return v;
}

/* The passability of part p on its layer; *action set for an action object's. */
static inline unsigned part_pass(const Part *p, int *action)
{
    unsigned v;
    if (p->icn >= 64)
        return part_pass_calc(p->icn, p->idx, p->layer, action);
    v = part_pass_tab[p->icn * 256 + p->idx];
    if (!v)
        v = part_pass_fill(p->icn, p->idx);
    if (v & PP_ACTION)
        *action = 1;
    return (v & PP_LAYER) && obj_layer_is_transparent(p->layer) ? DIRECTION_ALL : v & DIRECTION_ALL;
}

static __attribute__((noinline)) unsigned indep_pass(const W *w, int i)
{
    const WTile *t = &w->t[i];
    const Part *g = GND(w, i) + t->ng;
    unsigned pass = DIRECTION_ALL;
    int action = 0, k;
    if (t->main.icn) {
        pass &= part_pass(&t->main, &action);
        if (action)
            return pass;
    }
    for (k = t->ng; k > 0; k--) {
        pass &= part_pass(--g, &action);
        if (action)
            return pass;
    }
    return pass;
}

/* Tile::isAnyTallObjectOnTile: an object here has a top-layer part on the tile above. */
static __attribute__((noinline)) int is_tall(const W *w, int i)
{
    const WTile *t = &w->t[i];
    const Part *g = GND(w, i), *above;
    int k, j, a;
    if (i < w->w)
        return 0;
    a = i - w->w;
    above = TOP(w, a);
    for (j = 0; j < w->t[a].nt; j++) {
        if (t->main.icn && !obj_layer_is_transparent(t->main.layer) && above[j].uid == t->main.uid)
            return 1;
        for (k = 0; k < t->ng; k++)
            if (!obj_layer_is_transparent(g[k].layer) && above[j].uid == g[k].uid)
                return 1;
    }
    return 0;
}

/* Tile::doesObjectExist */
static int object_exists(const W *w, int i, uint32_t uid)
{
    const WTile *t = &w->t[i];
    const Part *g = GND(w, i);
    int k;
    if (t->main.uid == uid && !obj_layer_is_transparent(t->main.layer))
        return 1;
    for (k = 0; k < t->ng; k++)
        if (g[k].uid == uid && !obj_layer_is_transparent(g[k].layer))
            return 1;
    return 0;
}

static int has_icn(const W *w, int i, unsigned icn)
{
    const WTile *t = &w->t[i];
    int k;
    if (t->main.icn == icn)
        return 1;
    for (k = 0; k < t->ng; k++)
        if (GND(w, i)[k].icn == icn)
            return 1;
    for (k = 0; k < t->nt; k++)
        if (TOP(w, i)[k].icn == icn)
            return 1;
    return 0;
}

/* bottom.containsAnyObjectIcnType(tile.getValidObjectIcnTypes()) */
static int shares_icn(const W *w, int bottom, int i)
{
    const WTile *t = &w->t[i];
    int k;
    if (t->main.icn && has_icn(w, bottom, t->main.icn))
        return 1;
    for (k = 0; k < t->ng; k++)
        if (has_icn(w, bottom, GND(w, i)[k].icn))
            return 1;
    for (k = 0; k < t->nt; k++)
        if (has_icn(w, bottom, TOP(w, i)[k].icn))
            return 1;
    return 0;
}

static int has_uid(const W *w, int i, uint32_t uid) /* uid in {main, ground, top} uids */
{
    const WTile *t = &w->t[i];
    int k;
    if (t->main.uid == uid)
        return 1;
    for (k = 0; k < t->ng; k++)
        if (GND(w, i)[k].uid == uid)
            return 1;
    for (k = 0; k < t->nt; k++)
        if (TOP(w, i)[k].uid == uid)
            return 1;
    return 0;
}

/* Tile::getIndexOfMainTile */
static int main_tile_of(const W *w, int i)
{
    unsigned ot = w->t[i].type, corr = obj_base_action_type(ot);
    int x, y;
    if (corr == ot)
        return i;
    for (y = 3; y >= -1; y--)
        for (x = -3; x <= 3; x++) {
            int j = i + y * w->w + x;
            if (j >= 0 && j < w->n && w->t[j].type == corr && w->t[j].main.uid != 0 && has_uid(w, i, w->t[j].main.uid))
                return j;
        }
    return -1;
}

/* Tile::isDetachedObject */
static int is_detached(const W *w, int i)
{
    const WTile *t = &w->t[i];
    unsigned ot = t->type;
    uint32_t uid;
    int mt, k;
    if (obj_is_detached_type(ot))
        return 1;
    if (!obj_is_detached_type(obj_base_action_type(ot)))
        return 0;
    mt = main_tile_of(w, i);
    if (mt < 0)
        return 0;
    uid = w->t[mt].main.uid;
    if (t->main.uid == uid)
        return !obj_layer_is_transparent(t->main.layer);
    for (k = 0; k < t->ng; k++)
        if (GND(w, i)[k].uid == uid)
            return !obj_layer_is_transparent(GND(w, i)[k].layer);
    return 0;
}

/* Tile::updatePassability */
/* is_tall(w, j) is 0 when the tile above j has no top parts (the cheap test first). */
#define MAYBE_TALL(w, j) ((j) >= (w)->w && (w)->t[(j) - (w)->w].nt && is_tall(w, j))

static __attribute__((noinline)) unsigned update_pass(const W *w, int i, int x, unsigned pass)
{
    const WTile *t = &w->t[i];
    const Part *g = GND(w, i);
    int b, k, valid;
    unsigned ot, bt, corr;
    const WTile *bot;

    if (pass == 0)
        return 0;
    /* A tall object on the left / right blocks the diagonal moves to the top. */
    if ((pass & D_TOP_LEFT) && x > 0 && MAYBE_TALL(w, i - 1) && !(indep_pass(w, i - 1) & D_TOP))
        pass &= ~(unsigned)D_TOP_LEFT;
    if ((pass & D_TOP_RIGHT) && x < w->w - 1 && MAYBE_TALL(w, i + 1) && !(indep_pass(w, i + 1) & D_TOP))
        pass &= ~(unsigned)D_TOP_RIGHT;

    ot = t->type;
    if (obj_is_action(ot))
        return pass;
    /* Tile::isShadow */
    if (is_shadow_part(&t->main)) {
        for (k = 0; k < t->ng && is_shadow_part(&g[k]); k++)
            ;
        if (k == t->ng)
            return pass;
    }
    if (!t->main.icn || obj_layer_is_transparent(t->main.layer))
        return pass;
    if (i >= w->n - w->w)
        return 0; /* the object touches the bottom of the map */
    b = i + w->w;
    bot = &w->t[b];
    if (!water(w, i) && water(w, b))
        return 0;
    /* The tile below continues the same object. */
    if (object_exists(w, b, t->main.uid))
        return 0;
    for (k = 0; k < t->ng; k++)
        if (!obj_layer_is_transparent(g[k].layer) && object_exists(w, b, g[k].uid))
            return 0;
    bt = bot->type;
    if (obj_is_action(bt) && (indep_pass(w, b) & D_TOP))
        return pass;
    for (k = valid = 0; k < t->ng; k++)
        if (!is_shadow_part(&g[k]) && g[k].icn != ICN_ROAD && g[k].icn != ICN_STREAM && g[k].icn != ICN_FLAG32)
            valid++;
    if (!(valid == 0 && t->nt == 0 && bot->main.icn != t->main.icn) && !is_detached(w, i) && bot->main.icn &&
        !obj_layer_is_transparent(bot->main.layer)) {
        corr = obj_base_action_type(bt);
        if (obj_is_action(bt) || obj_is_action(corr))
            return (!obj_is_short(bt) && !obj_is_short(corr)) ? 0 : pass;
        if (!(obj_is_short(bt) || (!shares_icn(w, b, i) && (obj_is_combined(ot) || obj_is_combined(bt)))))
            return 0;
    }
    return pass;
}

/* Static PF_* flags. A part is "easy" on a transparent layer or as a shadow; the parts are
 * clear when each is easy or a road, stream or flag, summon-clear when each is easy or a flag. */
static __attribute__((noinline)) unsigned tile_flags(const W *w, int i)
{
    const WTile *t = &w->t[i];
    const Part *p = GND(w, i), *e = p + t->ng;
    unsigned f = ((t->flags & WF_WATER) ? PF_WATER : 0) | ((t->flags & WF_ROAD) ? PF_ROAD : 0), ty = t->type;
    int clear = 1, summon = 1;
    if (t->main.icn)
        p = &t->main, e = GND(w, i) + t->ng; /* the main part first, then the ground */
    while (p != e) {
        unsigned icn = p->icn;
        if (icn != ICN_FLAG32 && !obj_layer_is_transparent(p->layer) && !obj_part_is_shadow(icn, p->idx)) {
            summon = 0;
            if (icn != ICN_ROAD && icn != ICN_STREAM) {
                clear = 0;
                break;
            }
        }
        p = p == &t->main ? GND(w, i) : p + 1;
    }
    if (clear)
        f |= PF_PARTS_CLEAR;
    if (summon)
        f |= PF_SUMMON_PARTS;
    if (ty == OBJ_COAST || (ty != OBJ_HERO && ty != OBJ_EVENT && !(t->flags & WF_WATER) && clear))
        f |= PF_DISEMBARK;
    if (ty == OBJ_BOAT)
        f |= PF_BOAT;
    if (ty == OBJ_SHIPWRECK)
        f |= PF_SHIPWRECK;
    return f;
}

/* The types fix_mp2_type and update_tile_metadata act on (World::ProcessNewMP2Map's loop, with
 * a main part of ICN_MONS32 or a hero on the tile they may act on any). */
static int process_type_calc(unsigned type)
{
    switch (type) {
    case OBJ_SKELETON:
    case OBJ_NON_ACTION_OASIS:
    case OBJ_ROCK:
    case OBJ_COAST:
    case OBJ_NON_ACTION_EXPANSION_DWELLING:
    case OBJ_NON_ACTION_EXPANSION_OBJECT:
    case OBJ_EXPANSION_DWELLING:
    case OBJ_EXPANSION_OBJECT:
    case OBJ_MINE:
    case OBJ_BOAT:
    case OBJ_EVENT:
    case OBJ_RANDOM_ARTIFACT:
    case OBJ_RANDOM_ARTIFACT_TREASURE:
    case OBJ_RANDOM_ARTIFACT_MINOR:
    case OBJ_RANDOM_ARTIFACT_MAJOR:
    case OBJ_RANDOM_RESOURCE:
    case OBJ_RANDOM_MONSTER:
    case OBJ_RANDOM_MONSTER_WEAK:
    case OBJ_RANDOM_MONSTER_MEDIUM:
    case OBJ_RANDOM_MONSTER_STRONG:
    case OBJ_RANDOM_MONSTER_VERY_STRONG:
    case OBJ_MONSTER:
    case OBJ_HERO:
        return 1;
    default:
        return 0;
    }
}

/* process_type_calc per type (types are bytes), made at the first use */
static uint8_t ptype_bits[32];
static int ptype_ok;
static int process_type(unsigned type)
{
    if (type > 255)
        return process_type_calc(type);
    if (!ptype_ok) {
        unsigned k;
        for (k = 0; k < 256; k++)
            if (process_type_calc(k))
                ptype_bits[k >> 3] |= (uint8_t)(1u << (k & 7));
        ptype_ok = 1;
    }
    return (ptype_bits[type >> 3] >> (type & 7)) & 1;
}

static __attribute__((noinline)) void process_new(W *w, int i)
{
    fix_mp2_type(w, i);
    update_tile_metadata(w, i, raw_type(w, i));
    /* Hacked maps with a boat on land: move it to an empty water tile around. */
    if (raw_type(w, i) == OBJ_BOAT && !water(w, i)) {
        int x = i % w->w, y = i / w->w, dx, dy, done = 0;
        remove_main_object(w, i);
        for (dy = -1; dy <= 1 && !done; dy++)
            for (dx = -1; dx <= 1 && !done; dx++) {
                int xx = x + dx, yy = y + dy, j = yy * w->w + xx;
                if ((dx || dy) && xx >= 0 && yy >= 0 && xx < w->w && yy < w->h && water(w, j) && raw_type(w, j) == OBJ_NONE) {
                    set_boat(w, j);
                    done = 1;
                }
            }
    }
}

/* ---- The passes over all tiles (pass_compute_ex) ---- */

static int empty_tile(const WTile *t) { return !t->main.icn && !t->ng && !t->nt; }

/* update_object_type for every tile whose type is OBJ_NONE (no hero). An empty one: no part gives
 * it a type, so it is OBJ_NONE on the water, else OBJ_COAST next to the water (when the type of
 * the empty part {0, 0} is OBJ_NONE, as in the tables; else the function decides). */
static __attribute__((noinline)) void types_loop(W *w)
{
    WTile *t = w->t;
    int i, x = 0, y = 0, n = w->n, ww = w->w, empty_ok = obj_type_by_icn(0, 0) == OBJ_NONE;
    for (i = 0; i < n; i++, t++) {
        if (!t->hero && t->type == OBJ_NONE) {
            if (empty_ok && empty_tile(t) && !t->main.idx) {
                /* update_object_type's last part: next to the water is the coast */
                if (!(t->flags & WF_WATER)) {
                    const WTile *a = t - ww, *b = t + ww;
                    int l = x > 0, r = x < ww - 1;
                    unsigned acc = (l ? t[-1].flags : 0) | (r ? t[1].flags : 0);
                    if (y > 0)
                        acc |= (l ? a[-1].flags : 0) | a[0].flags | (r ? a[1].flags : 0);
                    if (y < w->h - 1)
                        acc |= (l ? b[-1].flags : 0) | b[0].flags | (r ? b[1].flags : 0);
                    t->type = (acc & WF_WATER) ? OBJ_COAST : OBJ_NONE;
                } else {
                    t->type = OBJ_NONE;
                }
            } else {
                update_object_type(w, i);
            }
        }
        if (++x == ww)
            x = 0, y++;
    }
}

static __attribute__((noinline)) void indep_loop(const W *w, uint16_t *pass)
{
    const WTile *t = w->t;
    int i, n = w->n;
    for (i = 0; i < n; i++, t++)
        pass[i] = (uint16_t)(empty_tile(t) ? DIRECTION_ALL : indep_pass(w, i));
}

/* update_pass; for an empty tile only its first part (the tall objects beside it) applies: it
 * has no main part. */
static __attribute__((noinline)) void update_loop(const W *w, uint16_t *pass)
{
    const WTile *t = w->t;
    int i, x = 0, n = w->n, ww = w->w;
    for (i = 0; i < n; i++, t++) {
        unsigned p = pass[i];
        if (p && empty_tile(t)) {
            if ((p & D_TOP_LEFT) && x > 0 && MAYBE_TALL(w, i - 1) && !(indep_pass(w, i - 1) & D_TOP))
                p &= ~(unsigned)D_TOP_LEFT;
            if ((p & D_TOP_RIGHT) && x < ww - 1 && MAYBE_TALL(w, i + 1) && !(indep_pass(w, i + 1) & D_TOP))
                p &= ~(unsigned)D_TOP_RIGHT;
        } else if (p) {
            /* update_pass returns p as it is for an action object, a tile without a main part or
             * with one on a transparent layer, unless a tall object beside it acts first */
            p = update_pass(w, i, x, p);
        }
        pass[i] = (uint16_t)p;
        if (++x == ww)
            x = 0;
    }
}

/* pass |= tile_flags; types = the object types. An empty tile has no parts: they are all clear. */
static __attribute__((noinline)) void flags_loop(const W *w, uint16_t *pass, uint16_t *types)
{
    const WTile *t = w->t;
    int i, n = w->n;
    for (i = 0; i < n; i++, t++) {
        unsigned f, ty = t->type;
        if (empty_tile(t)) {
            f = PF_PARTS_CLEAR | PF_SUMMON_PARTS | ((t->flags & WF_WATER) ? PF_WATER : 0) | ((t->flags & WF_ROAD) ? PF_ROAD : 0);
            if (ty == OBJ_COAST || (ty != OBJ_HERO && ty != OBJ_EVENT && !(t->flags & WF_WATER)))
                f |= PF_DISEMBARK;
            if (ty == OBJ_BOAT)
                f |= PF_BOAT;
            if (ty == OBJ_SHIPWRECK)
                f |= PF_SHIPWRECK;
        } else {
            f = tile_flags(w, i);
        }
        pass[i] = (uint16_t)(pass[i] | f);
        if (types)
            types[i] = (uint16_t)ty;
    }
}

void pass_compute_ex(const Map *m, uint16_t *pass, uint16_t *types)
{
    W w;
    int i;

    build(&w, m);
    /* World::LoadMapMP2: info blocks (random castles). */
    load_random_castles(&w);
    /* World::ProcessNewMP2Map: a short loop, the tiles fix_mp2_type, update_tile_metadata or the
     * boat rule can change (process_new) out of it */
    for (i = 0; i < w.n; i++)
        if (w.t[i].hero || w.t[i].main.icn == ICN_MONS32 || process_type(w.t[i].type))
            process_new(&w, i);
    /* World::setUltimateArtifact: the predefined Ultimate Artifact sprite is removed. */
    for (i = 0; i < w.n; i++)
        if (raw_type(&w, i) == OBJ_RANDOM_ULTIMATE_ARTIFACT) {
            uint32_t uid = w.t[i].main.uid;
            remove_parts_by_uid(&w, i, uid);
            if (i % w.w)
                remove_parts_by_uid(&w, i - 1, uid);
            break;
        }
    /* World::updatePassabilities: update_object_type for the tiles without an object type,
     * indep_pass, update_pass and tile_flags, each as a short loop over the tiles (the 68030's
     * instruction cache holds 256 bytes: one big loop body was fetched again for every tile),
     * an empty tile done inline, the others by the functions. */
    types_loop(&w);
    indep_loop(&w, pass);
    update_loop(&w, pass);
    flags_loop(&w, pass, types);
    free(w.t);
    free(w.pool);
}

void pass_compute(const Map *m, uint16_t *out)
{
    pass_compute_ex(m, out, NULL);
}

int pass_can_disembark(const uint16_t *pass, const uint16_t *types, int i)
{
    unsigned t;
    if (!types)
        return (pass[i] & PF_DISEMBARK) != 0;
    t = types[i];
    if (t == OBJ_COAST)
        return 1;
    if (t == OBJ_HERO || t == OBJ_EVENT || (pass[i] & PF_WATER))
        return 0;
    return (pass[i] & PF_PARTS_CLEAR) != 0;
}

/* Tile::isPassableFrom(direction, fromWater, ignoreFog = false, color) */
static int passable_from(const uint16_t *pass, const uint16_t *types, int to, unsigned dir, int from_water)
{
    int to_water = (pass[to] & PF_WATER) != 0;
    /* TODO: fog - if (isFog(color)) return 0; */
    if (from_water) {
        if (to_water) {
            if (types ? types[to] == OBJ_BOAT : (pass[to] & PF_BOAT) != 0)
                return 0;
        } else if (!pass_can_disembark(pass, types, to)) {
            return 0;
        }
    } else if (to_water) {
        if (types ? (types[to] != OBJ_SHIPWRECK && types[to] != OBJ_HERO && types[to] != OBJ_BOAT) : !(pass[to] & (PF_SHIPWRECK | PF_BOAT)))
            return 0;
    }
    /* TODO: a tile with an allied hero (other colour) or an allied castle's entrance is inaccessible. */
    return (dir & pass[to] & DIRECTION_ALL) != 0;
}

int pass_can_move_ex(const Map *m, const uint16_t *pass, const uint16_t *types, int from, unsigned dir, uint8_t color)
{
    int w = m->w, to = dir_neighbour(m, from, dir), from_water;
    (void)color;
    if (to < 0)
        return 0;
    from_water = (pass[from] & PF_WATER) != 0;
    if (from_water) {
        /* A boat cannot sail diagonally through a corner formed by land. */
#define WAT(i) ((pass[i] & PF_WATER) != 0)
        switch (dir) {
        case D_TOP_LEFT:
            if (WAT(from - w - 1) && (!WAT(from - 1) || !WAT(from - w)))
                return 0;
            break;
        case D_TOP_RIGHT:
            if (WAT(from - w + 1) && (!WAT(from + 1) || !WAT(from - w)))
                return 0;
            break;
        case D_BOTTOM_RIGHT:
            if (WAT(from + w + 1) && (!WAT(from + 1) || !WAT(from + w)))
                return 0;
            break;
        case D_BOTTOM_LEFT:
            if (WAT(from + w - 1) && (!WAT(from - 1) || !WAT(from + w)))
                return 0;
            break;
        default:
            break;
        }
#undef WAT
    }
    if (!(pass[from] & dir & DIRECTION_ALL))
        return 0;
    return passable_from(pass, types, to, dir_reflect(dir), from_water);
}

int pass_can_move(const Map *m, const uint16_t *pass, int from, unsigned dir)
{
    return pass_can_move_ex(m, pass, NULL, from, dir, 0);
}
