/* Random map objects: see randobj.h. Function names in comments are the fheroes2 originals. */
#include "randobj.h"

#include <stdlib.h>
#include <string.h>

#include "../conv/io.h"
#include "objinfo.h"
#include "randtab.h"
#include "rnd.h"

#define DELETED 0 /* icn_type of a part marked for removal (compacted at the end) */

typedef struct {
    Map *m;
    uint32_t next_uid;
    int deleted; /* parts marked DELETED */
} R;

/* ---- the Map's tiles seen as fheroes2's main / ground / top object parts ---- */

/* Tile::_mainObjectPart: the last ground (non-top) part in render order that is not a flag. */
static int main_part(const Map *m, int ti)
{
    const MapTile *t = &m->tiles[ti];
    int k;
    for (k = t->num_parts - 1; k >= 0; k--) {
        const MapPart *p = &m->parts[t->first_part + k];
        if (p->icn_type != DELETED && p->layer != L_TOP && p->icn_type != ICN_FLAG32)
            return (int)t->first_part + k;
    }
    return -1;
}

static unsigned main_uid(const Map *m, int ti)
{
    int mp = main_part(m, ti);
    return mp < 0 ? 0 : m->parts[mp].uid;
}

#define FOR_PARTS(m, ti, k) for (k = (int)(m)->tiles[ti].first_part; k < (int)((m)->tiles[ti].first_part + (m)->tiles[ti].num_parts); k++)
#define LIVE(p) ((p)->icn_type != DELETED)

/* Tile::getGroundObjectPart(uid), else the main part if it has the uid (as updateTileObjectIcnIndex). */
static MapPart *ground_or_main_by_uid(Map *m, int ti, uint32_t uid)
{
    int k, mp = main_part(m, ti);
    FOR_PARTS(m, ti, k) {
        MapPart *p = &m->parts[k];
        if (k != mp && LIVE(p) && p->layer != L_TOP && p->uid == uid)
            return p;
    }
    return mp >= 0 && m->parts[mp].uid == uid ? &m->parts[mp] : NULL;
}

/* Tile::updateTileObjectIcnIndex */
static void update_icn_index(Map *m, int ti, uint32_t uid, unsigned idx)
{
    MapPart *p = ground_or_main_by_uid(m, ti, uid);
    if (p)
        p->index = (uint8_t)idx;
}

/* Tile::getObjectIdByObjectIcnType: main, ground, then top parts. */
static uint32_t uid_by_icn(const Map *m, int ti, unsigned icn)
{
    int k, mp = main_part(m, ti), pass;
    if (mp >= 0 && m->parts[mp].icn_type == icn)
        return m->parts[mp].uid;
    for (pass = 0; pass < 2; pass++)
        FOR_PARTS(m, ti, k) {
            const MapPart *p = &m->parts[k];
            if (k != mp && LIVE(p) && (p->layer == L_TOP) == pass && p->icn_type == icn)
                return p->uid;
        }
    return 0;
}

/* Tile::replaceObject: ground parts, top parts, then the main part. */
static void replace_object(Map *m, int ti, uint32_t uid, unsigned oicn, unsigned nicn, unsigned oidx, unsigned nidx)
{
    int k, mp = main_part(m, ti), pass;
    for (pass = 0; pass < 2; pass++)
        FOR_PARTS(m, ti, k) {
            MapPart *p = &m->parts[k];
            if (k != mp && LIVE(p) && (p->layer == L_TOP) == pass && p->uid == uid && p->icn_type == oicn && p->index == oidx) {
                p->icn_type = (uint8_t)nicn, p->index = (uint8_t)nidx;
                return;
            }
        }
    if (mp >= 0) {
        MapPart *p = &m->parts[mp];
        if (p->uid == uid && p->icn_type == oicn && p->index == oidx)
            p->icn_type = (uint8_t)nicn, p->index = (uint8_t)nidx;
    }
}

/* Tile::removeObjectPartsByUID (the object type is the caller's business). */
static void remove_parts_by_uid(R *r, int ti, uint32_t uid)
{
    int k;
    FOR_PARTS(r->m, ti, k) {
        MapPart *p = &r->m->parts[k];
        if (LIVE(p) && p->uid == uid) {
            p->icn_type = DELETED;
            r->deleted++;
        }
    }
}

/* Insert a part into tile ti at tile-relative position pos (rare: the parts array is shifted). */
static void insert_part(Map *m, int ti, int pos, const MapPart *np)
{
    int i, n = m->w * m->h;
    uint32_t at = m->tiles[ti].first_part + (uint32_t)pos;
    MapPart *a = realloc(m->parts, (size_t)(m->num_parts + 1) * sizeof(MapPart));
    if (!a)
        die("out of memory resolving random objects");
    m->parts = a;
    memmove(a + at + 1, a + at, (size_t)(m->num_parts - (int)at) * sizeof(MapPart));
    a[at] = *np;
    m->num_parts++;
    m->tiles[ti].num_parts++;
    for (i = ti + 1; i < n; i++)
        m->tiles[i].first_part++;
}

static void compact(R *r)
{
    Map *m = r->m;
    int i, k, n = m->w * m->h;
    uint32_t out = 0;
    if (!r->deleted)
        return;
    for (i = 0; i < n; i++) {
        MapTile *t = &m->tiles[i];
        uint32_t first = out;
        for (k = 0; k < t->num_parts; k++) {
            MapPart p = m->parts[t->first_part + k];
            if (LIVE(&p))
                m->parts[out++] = p;
        }
        t->first_part = first;
        t->num_parts = (uint16_t)(out - first);
    }
    m->num_parts = (int)out;
    r->deleted = 0;
}

static uint32_t new_uid(R *r)
{
    if (!r->next_uid) {
        int k;
        for (k = 0; k < r->m->num_parts; k++)
            if (r->m->parts[k].uid > r->next_uid)
                r->next_uid = r->m->parts[k].uid;
    }
    return ++r->next_uid;
}

static int valid_xy(const Map *m, int x, int y) /* Maps::isValidAbsPoint */
{
    return x >= 0 && y >= 0 && x < m->w && y < m->h;
}

/* ---- random draws ---- */

unsigned randobj_monster(unsigned level, uint32_t *seed)
{
    if (level < 1 || level > 4)
        return rnd_range(seed, 0, RT_MONSTERS - 1); /* Rand::Get(PEASANT, WATER_ELEMENT) */
    return randtab_mon_level[level - 1][rnd_range(seed, 0, randtab_mon_level_count[level - 1] - 1u)];
}

unsigned randobj_monster_count(unsigned monster, uint32_t *seed)
{
    unsigned base = monster < RT_MONSTERS ? randtab_mon_rnd_size[monster] : 0;
    if (!base)
        return 0;
    return base > 1 ? rnd_range(seed, base / 2, base) : 1;
}

unsigned randobj_artifact(uint8_t status[104], unsigned level, int pol, uint32_t *seed)
{
    uint8_t cand[RT_ARTIFACTS];
    unsigned n = 0, id, pass, res;
    for (pass = 0; pass < 2 && !n; pass++)
        for (id = 1; id < RT_ARTIFACTS; id++)
            if ((randtab_artifact_level(id, pol) & level) && !(status[id] & 1) && (pass || !(status[id] & 2)))
                cand[n++] = (uint8_t)id;
    if (!n)
        return 0;
    res = cand[rnd_range(seed, 0, n - 1)];
    status[res] |= 2;
    return res;
}

/* ---- castles ---- */

/* AllCastles::Get(point): the first castle whose area covers the tile. */
static int castle_covering(const Map *m, int x, int y)
{
    int c;
    for (c = 0; c < 72; c++) {
        const MapPos *p = &m->castles[c];
        int dx = x - p->x, dy = y - p->y;
        if ((p->x == 0xFF && p->y == 0xFF) || (p->type & 0x7F) > 6)
            continue;
        if ((dy >= -2 && dy <= 1 && dx >= -2 && dx <= 2 && !(dy == 1 && dx == 0)) || (dy == -3 && dx == 0))
            return c;
    }
    return -1;
}

/* AllCastles::Get(point) for an entrance (getCastleEntrance): the castle at exactly that point. */
static int castle_at(const Map *m, int x, int y)
{
    int c;
    for (c = 0; c < 72; c++) {
        const MapPos *p = &m->castles[c];
        if (p->x == x && p->y == y && (p->type & 0x7F) <= 6)
            return c;
    }
    return -1;
}

/* Maps::UpdateCastleSprite(center, race, isCastle, isRandom = true) */
static void update_castle_sprite(Map *m, int cx, int cy, unsigned race, int is_castle)
{
    static const int8_t castle_xy[16][2] = { { 0, -3 }, { -2, -2 }, { -1, -2 }, { 0, -2 }, { 1, -2 }, { 2, -2 }, { -2, -1 }, { -1, -1 },
                                             { 0, -1 }, { 1, -1 },  { 2, -1 },  { -2, 0 }, { -1, 0 }, { 0, 0 },  { 1, 0 },   { 2, 0 } };
    static const int8_t shadow_xy[16][2] = { { -4, -2 }, { -3, -2 }, { -2, -2 }, { -1, -2 }, { -5, -1 }, { -4, -1 }, { -3, -1 }, { -2, -1 },
                                             { -1, -1 }, { -4, 0 },  { -3, 0 },  { -2, 0 },  { -1, 0 },  { -3, 1 },  { -2, 1 },  { -1, 1 } };
    unsigned type, off = is_castle ? 0 : 16, k;
    uint32_t uid;
    int e;
    if (!valid_xy(m, cx, cy))
        return;
    e = cy * m->w + cx;
    type = m->tiles[e].object_type;
    if (type != OBJ_RANDOM_CASTLE && type != OBJ_RANDOM_TOWN)
        return;
    uid = main_uid(m, e);
    for (k = 0; k < 16; k++) {
        unsigned full = (k + off + race * 32) & 0xFF, look = k + off;
        int tx = cx + castle_xy[k][0], ty = cy + castle_xy[k][1];
        int sx = cx + shadow_xy[k][0], sy = cy + shadow_xy[k][1];
        if (valid_xy(m, tx, ty)) {
            int ti = ty * m->w + tx, j;
            replace_object(m, ti, uid, ICN_OBJNTWRD, ICN_OBJNTOWN, look, full);
            if (k == 0)
                FOR_PARTS(m, ti, j) { /* Tile::getTopObjectPart(uid): the first one */
                    MapPart *p = &m->parts[j];
                    if (LIVE(p) && p->layer == L_TOP && p->uid == uid) {
                        if (p->icn_type == ICN_OBJNTWRD)
                            p->icn_type = ICN_OBJNTOWN, p->index = (uint8_t)(full - 16);
                        break;
                    }
                }
        }
        if (valid_xy(m, sx, sy))
            replace_object(m, sy * m->w + sx, uid, ICN_OBJNTWRD, ICN_OBJNTWSH, look + 32, full);
    }
}

/* Maps::ReplaceRandomCastleObjectId */
static void replace_random_castle_type(Map *m, int cx, int cy)
{
    int x, y, i, n = m->w * m->h;
    for (y = -3; y < 2; y++)
        for (x = -2; x < 3; x++) {
            i = (cy + y) * m->w + cx + x; /* fheroes2 does not check the bounds here */
            if (i >= 0 && i < n && (m->tiles[i].object_type == OBJ_NON_ACTION_RANDOM_CASTLE || m->tiles[i].object_type == OBJ_NON_ACTION_RANDOM_TOWN))
                m->tiles[i].object_type = OBJ_NON_ACTION_CASTLE;
        }
    i = cy * m->w + cx;
    if (i >= 0 && i < n)
        m->tiles[i].object_type = OBJ_CASTLE;
}

/* World::LoadMapMP2's info block loop, the castle part: Castle::LoadFromMP2's race, and the
 * random castles' sprites and types. */
static void load_castles(R *r, const uint8_t kingdom_race[6], uint32_t *seed, uint8_t race_out[72])
{
    Map *m = r->m;
    int b, i, c, n = m->w * m->h, nobj = 0, *objs = xcalloc((size_t)n + 1, sizeof(int));

    /* new Castle(x, y, race) from the castle list */
    for (c = 0; c < 72; c++) {
        const MapPos *p = &m->castles[c];
        race_out[c] = RANDOBJ_RACE_NONE;
        if (!(p->x == 0xFF && p->y == 0xFF) && (p->type & 0x7F) < 6)
            race_out[c] = (uint8_t)(p->type & 0x7F);
    }
    /* vec_object: tiles needing extended metadata, as loaded. */
    for (i = 0; i < n; i++)
        if (obj_need_ext_metadata(m->tiles[i].object_type))
            objs[nobj++] = i;
    for (b = 0; b < m->num_blocks; b++) {
        const uint8_t *blk = m->blob + m->blocks[b].offset;
        int tile = -1, x, y, is_random;
        unsigned type, race, color;
        if (m->blocks[b].size == 0)
            continue;
        for (i = 0; i < nobj; i++) {
            int mp = main_part(m, objs[i]);
            if (mp >= 0 && m->parts[mp].layer == L_OBJECT && m->tiles[objs[i]].quantity == b + 1) {
                tile = objs[i];
                break;
            }
        }
        if (tile < 0 || m->blocks[b].size != 70)
            continue;
        type = m->tiles[tile].object_type;
        x = tile % m->w, y = tile / m->w;
        if (type == OBJ_CASTLE)
            c = castle_at(m, x, y);
        else if (type == OBJ_RANDOM_TOWN || type == OBJ_RANDOM_CASTLE)
            c = castle_covering(m, x, y);
        else
            continue;
        if (c < 0)
            continue;
        is_random = type != OBJ_CASTLE;
        /* Castle::LoadFromMP2: byte 0 owner colour, 38 race, 39 castle built. */
        race = blk[38];
        if (race > 5) {
            color = blk[0];
            race = (color < 6 && kingdom_race && kingdom_race[color] < 6) ? kingdom_race[color] : rnd_range(seed, 0, 5); /* Race::Rand */
        }
        race_out[c] = (uint8_t)race;
        if (is_random) {
            update_castle_sprite(m, m->castles[c].x, m->castles[c].y, race, blk[39] != 0);
            replace_random_castle_type(m, m->castles[c].x, m->castles[c].y);
        }
    }
    free(objs);
}

/* ---- tiles: World::ProcessNewMP2Map -> updateTileMetadata -> setInitialObjectInfo ---- */

/* The part of Tile::fixMP2MapTileObjectType that concerns random objects: a random monster
 * sprite sets the random monster type. */
static unsigned fixed_type(const Map *m, int ti)
{
    static const uint8_t rnd[5] = { OBJ_RANDOM_MONSTER, OBJ_RANDOM_MONSTER_WEAK, OBJ_RANDOM_MONSTER_MEDIUM, OBJ_RANDOM_MONSTER_STRONG,
                                    OBJ_RANDOM_MONSTER_VERY_STRONG };
    unsigned type = m->tiles[ti].object_type;
    int mp = main_part(m, ti);
    if (mp >= 0 && m->parts[mp].icn_type == ICN_MONS32 && m->parts[mp].index >= 66 && m->parts[mp].index <= 70)
        return rnd[m->parts[mp].index - 66];
    return type;
}

/* setMonsterOnTile(tile, monster, metadata[0]), the map data part (the join condition is game
 * state: TODO in the monster module). */
static void set_monster(R *r, int ti, unsigned monster, uint32_t *seed)
{
    Map *m = r->m;
    MapTile *t = &m->tiles[ti];
    int mp = main_part(m, ti);
    t->object_type = OBJ_MONSTER;
    if (mp < 0 || m->parts[mp].icn_type != ICN_MONS32) {
        /* The old main part (if any) stays as a ground part; the new monster part becomes the
         * main one: it goes after the last ground part. */
        MapPart np;
        int pos = 0, k;
        for (k = 0; k < t->num_parts; k++)
            if (m->parts[t->first_part + k].layer != L_TOP)
                pos = k + 1;
        memset(&np, 0, sizeof np);
        np.icn_type = ICN_MONS32;
        np.layer = L_OBJECT;
        np.uid = new_uid(r);
        insert_part(m, ti, pos, &np);
        mp = (int)t->first_part + pos;
    }
    m->parts[mp].index = (uint8_t)monster;
    if (t->quantity == 0)
        t->quantity = (uint16_t)randobj_monster_count(monster, seed);
}

/* updateRandomMonster */
static void random_monster(R *r, int ti, unsigned type, uint32_t *seed)
{
    unsigned level = type == OBJ_RANDOM_MONSTER_WEAK ? 1 : type == OBJ_RANDOM_MONSTER_MEDIUM ? 2 : type == OBJ_RANDOM_MONSTER_STRONG ? 3
                   : type == OBJ_RANDOM_MONSTER_VERY_STRONG                                 ? 4
                                                                                            : 0;
    set_monster(r, ti, randobj_monster(level, seed), seed);
}

/* updateRandomArtifact / updateRandomResource: the sprite (and its shadow on the left tile). */
static void set_pickup_sprite(Map *m, int ti, unsigned icn, unsigned sprite)
{
    uint32_t uid = uid_by_icn(m, ti, icn);
    if (!uid)
        uid = main_uid(m, ti);
    update_icn_index(m, ti, uid, sprite);
    if (ti % m->w)
        update_icn_index(m, ti - 1, uid, sprite - 1);
}

/* The types randobj_resolve_ex's loop hands to resolve_tile. */
static int resolves(unsigned type)
{
    switch (type) {
    case OBJ_RANDOM_MONSTER:
    case OBJ_RANDOM_MONSTER_WEAK:
    case OBJ_RANDOM_MONSTER_MEDIUM:
    case OBJ_RANDOM_MONSTER_STRONG:
    case OBJ_RANDOM_MONSTER_VERY_STRONG:
    case OBJ_MONSTER:
    case OBJ_RANDOM_ARTIFACT:
    case OBJ_RANDOM_ARTIFACT_TREASURE:
    case OBJ_RANDOM_ARTIFACT_MINOR:
    case OBJ_RANDOM_ARTIFACT_MAJOR:
    case OBJ_RANDOM_RESOURCE:
    case OBJ_EVENT:
        return 1;
    default:
        return 0;
    }
}

/* The random object (or monster, event) of tile i (fixed_type type) resolved. */
static __attribute__((noinline)) void resolve_tile(R *r, int i, unsigned type, int pol, uint32_t *seed, RandObjInfo *info)
{
    Map *m = r->m;
    MapTile *t = &m->tiles[i];
    switch (type) {
    case OBJ_RANDOM_MONSTER:
    case OBJ_RANDOM_MONSTER_WEAK:
    case OBJ_RANDOM_MONSTER_MEDIUM:
    case OBJ_RANDOM_MONSTER_STRONG:
    case OBJ_RANDOM_MONSTER_VERY_STRONG:
        random_monster(r, i, type, seed);
        break;
    case OBJ_MONSTER: {
        int mp = main_part(m, i);
        set_monster(r, i, mp >= 0 && m->parts[mp].icn_type == ICN_MONS32 ? m->parts[mp].index : 0, seed);
        break;
    }
    case OBJ_RANDOM_ARTIFACT:
    case OBJ_RANDOM_ARTIFACT_TREASURE:
    case OBJ_RANDOM_ARTIFACT_MINOR:
    case OBJ_RANDOM_ARTIFACT_MAJOR: {
        unsigned lvl = type == OBJ_RANDOM_ARTIFACT_TREASURE ? RT_ART_TREASURE : type == OBJ_RANDOM_ARTIFACT_MINOR ? RT_ART_MINOR
                     : type == OBJ_RANDOM_ARTIFACT_MAJOR                                                     ? RT_ART_MAJOR
                                                                                                             : RT_ART_ALL_NORMAL;
        unsigned art = randobj_artifact(info->art_status, lvl, pol, seed);
        if (!art)
            break; /* fheroes2 then resets the tile's metadata and keeps the sprite */
        t->object_type = OBJ_ARTIFACT;
        set_pickup_sprite(m, i, ICN_OBJNARTI, art * 2 - 1);
        break;
    }
    case OBJ_RANDOM_RESOURCE:
        t->object_type = OBJ_RESOURCE;
        set_pickup_sprite(m, i, ICN_OBJNRSRC, rnd_range(seed, 0, RT_RESOURCES - 1) * 2 + 1); /* Resource::Rand(true) */
        break;
    case OBJ_EVENT: { /* events are invisible on the adventure map: Tile::resetMainObjectPart */
        int mp = main_part(m, i);
        if (mp >= 0) {
            m->parts[mp].icn_type = DELETED;
            r->deleted++;
        }
        break;
    }
    default:
        break;
    }
}

void randobj_resolve_ex(Map *m, const uint8_t kingdom_race[6], int pol, uint32_t *seed, RandObjInfo *info)
{
    RandObjInfo local;
    R r;
    int i, n = m->w * m->h;

    if (!info)
        info = &local;
    memset(info, 0, sizeof *info);
    info->ultimate_tile = -1;
    memset(&r, 0, sizeof r);
    r.m = m;

    /* updateArtifactStats: the artifact of an "obtain artifact" victory is never random
     * (info bytes 29: victory condition type, 3 = obtain artifact; 32: LE16 artifact id + 0,
     * 0 meaning the Ultimate Artifact). */
    if (m->info[29] == 3) {
        unsigned art = m->info[32] | (unsigned)m->info[33] << 8;
        if (art && art < RT_ARTIFACTS)
            info->art_status[art] |= 1;
    }

    load_castles(&r, kingdom_race, seed, info->castle_race);

    /* a short loop (the 68030's instruction cache), the objects that change out of it */
    for (i = 0; i < n; i++) {
        const MapTile *t = &m->tiles[i];
        unsigned type;
        if (t->object_type == OBJ_HERO)
            continue; /* placed by the game; what stands under a hero is never random */
        type = t->num_parts ? fixed_type(m, i) : t->object_type; /* no main part: no MONS32 one */
        if (resolves(type))
            resolve_tile(&r, i, type, pol, seed, info);
    }

    /* World::setUltimateArtifact: the predefined Ultimate Artifact's sprite and shadow go. */
    for (i = 0; i < n; i++)
        if (m->tiles[i].object_type == OBJ_RANDOM_ULTIMATE_ARTIFACT) {
            uint32_t uid = main_uid(m, i);
            info->ultimate_tile = i;
            info->ultimate_radius = m->tiles[i].quantity;
            remove_parts_by_uid(&r, i, uid);
            if (i % m->w)
                remove_parts_by_uid(&r, i - 1, uid);
            m->tiles[i].object_type = OBJ_NONE; /* Tile::updateObjectType: pass_compute redoes it */
            m->tiles[i].quantity = 0;
            break;
        }
    info->ultimate_artifact = (uint8_t)randobj_artifact(info->art_status, RT_ART_ULTIMATE, pol, seed);

    compact(&r);
}

void randobj_resolve(Map *m, const uint8_t kingdom_race[6], uint32_t *seed)
{
    randobj_resolve_ex(m, kingdom_race, 0, seed, NULL);
}
