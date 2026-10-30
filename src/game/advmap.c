/* Adventure map rules beyond one object's visit: see advmap.h. Function names in comments are
 * fheroes2's. */
#include "advmap.h"

#include <stdlib.h>

#include <stdio.h>
#include <string.h>

#include "../common/mus.h"
#include "acttext.h"
#include "battle.h"
#include "mapedit.h"
#include "monster.h"
#include "objinfo.h"
#include "pass.h"
#include "rnd.h"

#define SEED_ULTIMATE 0x5A17A2C1u /* advmap's draws from World.world_seed (see advmap.h) */
#define SEED_PUZZLE 0x2F6B19E5u

/* A seed for rnd.h from the world's and a salt, the bits mixed first (MurmurHash3's finaliser):
 * xorshift's first draws from seeds a few bits apart are alike (as townrules.c's mix). */
static uint32_t mixed(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85EBCA6Bu;
    h ^= h >> 13;
    h *= 0xC2B2AE35u;
    h ^= h >> 16;
    return h ? h : 1;
}

AdvState *advmap_of(const World *w)
{
    TileState *s = tilestate_of(w);
    return s ? &s->adv : NULL;
}

static void note(int32_t *changed, int *n, int max, int tile)
{
    int k;
    if (!changed || !n)
        return;
    for (k = 0; k < *n; k++)
        if (changed[k] == tile)
            return;
    if (*n < max)
        changed[(*n)++] = tile;
}

static void say(ActionResult *r, const char *title, const char *text)
{
    ActMessage *m = &r->msg[r->nmsg < ACT_MESSAGES ? r->nmsg++ : ACT_MESSAGES - 1];
    size_t n;
    memset(m, 0, sizeof *m);
    n = strlen(title);
    memcpy(m->title, title, n < sizeof m->title ? n + 1 : sizeof m->title - 1);
    n = strlen(text);
    memcpy(m->text, text, n < sizeof m->text ? n + 1 : sizeof m->text - 1);
}

/* ---------------------------------------------------------------- the Ultimate Artifact */

/* Tile::isSuitableForUltimateArtifact: land, passable, nothing on it but shadows. The heroes'
 * marker parts still in the Map (world_load) do not count. */
int advmap_tile_diggable(const World *w, int tile)
{
    const MapTile *t = &w->map.tiles[tile];
    int k;
    if (tile_is_water(&w->map, tile) || !(w->pass[tile] & D_CENTER))
        return 0;
    for (k = 0; k < t->num_parts; k++) {
        const MapPart *p = &w->map.parts[t->first_part + k];
        if (p->layer == L_TOP || p->icn_type == ICN_MINIHERO)
            continue;
        if (!obj_part_is_shadow(p->icn_type, p->index))
            return 0;
    }
    return 1;
}

static int ultimate_ok(const World *w, int tile) /* checkTileForSuitabilityForUltArt */
{
    int x = tile % w->map.w, y = tile / w->map.w;
    if (x < ULTIMATE_EDGE || x >= w->map.w - ULTIMATE_EDGE || y < ULTIMATE_EDGE || y >= w->map.h - ULTIMATE_EDGE)
        return 0;
    return advmap_tile_diggable(w, tile);
}

static uint32_t new_uid(const Map *m);
int advmap_put_boat(World *w, int tile, unsigned dir, uint8_t color, int32_t *changed, int *n, int max);

/* A boat the map file has on land is moved to water next to it (pass.c, World::ProcessNewMP2Map),
 * but only in World.types: every refresh of the tiles there would move it again. It becomes a
 * boat of its own on its water tile (RocRound.mx2 (20,69), Alteris2.mp2 (54,97)). */
static void fix_moved_boat(World *w, int tile)
{
    int32_t ch[16];
    int dx, dy, nc = 0;
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int x = tile % w->map.w + dx, y = tile / w->map.w + dy, j;
            const MapPart *lp;
            if (x < 0 || y < 0 || x >= w->map.w || y >= w->map.h)
                continue;
            j = y * w->map.w + x;
            if (w->map.tiles[j].object_type != OBJ_BOAT || tile_is_water(&w->map, j))
                continue;
            if ((lp = mp2_main_part(&w->map, &w->map.tiles[j])) != NULL)
                map_remove_object(&w->map, lp->uid, j, ch, 8);
            w->map.tiles[j].object_type = OBJ_NONE;
        }
    w->types[tile] = OBJ_NONE;
    advmap_put_boat(w, tile, D_RIGHT, C_NONE, ch, &nc, 16);
}

void advmap_init(World *w, int tile, unsigned radius, unsigned art)
{
    AdvState *a = advmap_of(w);
    uint32_t seed = mixed(w->world_seed ^ SEED_ULTIMATE);
    int n = w->map.w * w->map.h, i, count = 0, pick;
    if (!a)
        return;
    memset(a, 0, sizeof *a);
    a->ultimate_tile = -1;
    a->ultimate_art = (uint8_t)art;
    if (tile < 0) {
        /* No tile set: any suitable one (Rand::Get( pool )); ultimate_ok over the tiles off
         * the edges, row by row (in tile order, without a division per tile). */
        int x, y, x0 = ULTIMATE_EDGE, x1 = w->map.w - ULTIMATE_EDGE, y0 = ULTIMATE_EDGE, y1 = w->map.h - ULTIMATE_EDGE;
        uint8_t *ok = malloc((size_t)n); /* the tiles found suitable (none: asked again) */
        for (y = y0; y < y1; y++)
            for (x = x0, i = y * w->map.w + x0; x < x1; x++, i++) {
                int d = advmap_tile_diggable(w, i);
                if (ok)
                    ok[i] = (uint8_t)d;
                count += d;
            }
        if (count) {
            pick = (int)rnd_range(&seed, 0, (uint32_t)count - 1);
            i = n;
            for (y = y0; y < y1 && i == n; y++)
                for (x = x0; x < x1; x++)
                    if ((ok ? ok[y * w->map.w + x] : advmap_tile_diggable(w, y * w->map.w + x)) && pick-- == 0) {
                        i = y * w->map.w + x;
                        break;
                    }
            a->ultimate_tile = i;
        }
        free(ok);
    } else {
        /* Within the radius around the predefined tile (getAroundIndexes + the centre), else
         * the tile itself. */
        int cx = tile % w->map.w, cy = tile / w->map.w, x, y, r = (int)radius;
        a->ultimate_tile = tile;
        for (y = cy - r; y <= cy + r; y++)
            for (x = cx - r; x <= cx + r; x++)
                if (x >= 0 && y >= 0 && x < w->map.w && y < w->map.h)
                    count += ultimate_ok(w, y * w->map.w + x);
        if (r > 0 && count) {
            pick = (int)rnd_range(&seed, 0, (uint32_t)count - 1);
            for (y = cy - r; y <= cy + r && pick >= 0; y++)
                for (x = cx - r; x <= cx + r && pick >= 0; x++)
                    if (x >= 0 && y >= 0 && x < w->map.w && y < w->map.h && ultimate_ok(w, y * w->map.w + x) && pick-- == 0)
                        a->ultimate_tile = y * w->map.w + x;
        }
    }
    /* UltimateArtifact::Set: shown behind one of the last four central pieces of the puzzle */
    a->ultimate_dx = (int8_t)((int)rnd_range(&seed, 0, 4) - 2);
    a->ultimate_dy = (int8_t)((int)rnd_range(&seed, 0, 2) - 1);    /* World::ProcessNewMP2Map gives the map's boats a BOAT32 18 part of their own (a new UID):
     * the file's OBJNWAT2 23 is not a boat to Tile::updateObjectType (the boat would go when
     * something next to it changes: Alteris2.mp2 (54,97), the artifact next to it picked up). */
    {
        uint32_t uid = new_uid(&w->map);
        for (i = 0; i < n; i++)
            if (w->types[i] == OBJ_BOAT) {
                const MapPart *mp = mp2_main_part(&w->map, &w->map.tiles[i]);
                if (mp) {
                    MapPart *bp = &w->map.parts[mp - w->map.parts];
                    if (bp->icn_type != ICN_BOAT32) /* the file's OBJNWAT2 23 is no boat to the rules */
                        bp->icn_type = ICN_BOAT32, bp->index = 18;
                    bp->uid = uid++;
                } else if (tile_is_water(&w->map, i))
                    fix_moved_boat(w, i);
            }
    }
}

int advmap_hole_sprite(const World *w, int tile, unsigned *icn, unsigned *index)
{
    enum { OBJNDSRT = 55, OBJNSNOW = 52, OBJNSWMP = 53, OBJNCRCK = 57, OBJNLAVA = 54, OBJNDIRT = 56, OBJNGRA2 = 48 };
    switch (ground_of_terrain(w->map.tiles[tile].terrain)) {
    case G_DESERT: *icn = OBJNDSRT, *index = 68; return 1;
    case G_SNOW: *icn = OBJNSNOW, *index = 11; return 1;
    case G_SWAMP: *icn = OBJNSWMP, *index = 86; return 1;
    case G_WASTELAND: *icn = OBJNCRCK, *index = 70; return 1;
    case G_LAVA: *icn = OBJNLAVA, *index = 26; return 1;
    case G_DIRT: *icn = OBJNDIRT, *index = 140; return 1;
    case G_BEACH: /* beach has no hole of its own: grass's */
    case G_GRASS: *icn = OBJNGRA2, *index = 9; return 1;
    default: return 0; /* water */
    }
}

int advmap_hidden_for_puzzle(unsigned terrain, unsigned icn, unsigned index)
{
    enum { OBJNRSRC = 46, OBJNMULT = 59 };
    static const struct { uint16_t ground; uint8_t icn, index; } holes[] = {
        { G_DESERT, 55, 68 }, { G_SNOW, 52, 11 }, { G_SWAMP, 53, 86 }, { G_WASTELAND, 57, 70 },
        { G_LAVA, 54, 26 }, { G_DIRT, 56, 140 }, { G_BEACH, 48, 9 }, { G_GRASS, 48, 9 }
    };
    unsigned g = ground_of_terrain(terrain), k;
    if (icn <= ICN_MINIHERO || icn == OBJNRSRC) /* unused types, boats, ghosts, artifacts, monsters, flags, heroes, resources */
        return 1;
    if (icn == OBJNMULT && index >= 124 && index <= 137)
        return 1; /* the campfire */
    for (k = 0; k < sizeof holes / sizeof *holes; k++)
        if (holes[k].ground == g)
            return icn == holes[k].icn && index == holes[k].index;
    return 0;
}

/* One more than the largest UID of the parts on the map. Only the tiles' parts count (the pool
 * keeps removed ones), so a game loaded from a save gets the same UIDs as the one saved. */
static uint32_t new_uid(const Map *m)
{
    uint32_t uid = 0;
    int i, k;
    for (i = 0; i < m->w * m->h; i++) {
        const MapPart *p = m->parts + m->tiles[i].first_part;
        for (k = 0; k < m->tiles[i].num_parts; k++)
            if (p[k].uid > uid)
                uid = p[k].uid;
    }
    return uid + 1;
}

int advmap_dig(World *w, int hero, ActionResult *r)
{
    AdvState *a = advmap_of(w);
    Hero *h = &w->heroes[hero];
    int tile = world_index(w, h->x, h->y), k, found = 0;
    memset(r, 0, sizeof *r);
    r->hero = (int16_t)hero;
    r->tile = tile;
    if (hero_on_boat(w, h)) {
        say(r, "", "Try looking on land!!!");
        return -1;
    }
    for (k = 0; k < HERO_ARTIFACTS && h->st.artifacts[k] != ART_UNKNOWN; k++)
        ;
    if (k == HERO_ARTIFACTS) {
        say(r, "", "Searching for the Ultimate Artifact is fruitless. Your hero could not carry it even if he found it - all his artifact slots are full.");
        return -1;
    }
    if (world_max_move_points(w, h) > h->move_points) {
        say(r, "", "Digging for artifacts requires a whole day, try again tomorrow.");
        return -1;
    }
    if (a && (advmap_tile_diggable(w, tile) || (tile == a->ultimate_tile && !a->ultimate_found))) {
        unsigned icn, index;
        h->move_points = 0;
        h->path.len = h->path.done = 0;
        h->path.dest = -1;
        r->hero_changed = 1;
        /* World::DiggingForUltimateArtifact: the hole goes on the terrain layer */
        if (advmap_hole_sprite(w, tile, &icn, &index)) {
            MapPart p;
            memset(&p, 0, sizeof p);
            p.icn_type = (uint8_t)icn;
            p.index = (uint8_t)index;
            p.layer = L_TERRAIN;
            p.uid = new_uid(&w->map);
            if (map_add_part(&w->map, tile, &p))
                note(r->changed, &r->nchanged, ACT_CHANGED, tile);
        }
        if (tile == a->ultimate_tile && !a->ultimate_found) {
            char text[ACT_TEXT];
            const char *name = a->ultimate_art < ACTTEXT_ARTIFACTS && acttext_artifact[a->ultimate_art] ? acttext_artifact[a->ultimate_art] : "";
            ActMessage *m;
            a->ultimate_found = 1;
            found = 1;
            herostats_add_artifact(&h->st, a->ultimate_art);
            snprintf(text, sizeof text, "After spending many hours digging here, you have uncovered the %s.", name);
            say(r, "Congratulations!", text);
            m = &r->msg[r->nmsg - 1];
            m->sound = ASND_TREASURE;
            m->theme = MUS_ULTIMATE_ARTIFACT;
            m->rewards[0].kind = AR_ARTIFACT;
            m->rewards[0].id = a->ultimate_art;
            m->nrewards = 1;
        } else {
            say(r, "", "Nothing here. Where could it be?");
            r->msg[r->nmsg - 1].sound = ASND_DIG;
        }
        return found;
    }
    say(r, "", "Try searching on clear ground.");
    return -1;
}

/* ---------------------------------------------------------------- boats */

static AdvBoat *boat_entry(const World *w, int tile)
{
    AdvState *a = advmap_of(w);
    int k;
    if (!a)
        return NULL;
    for (k = 0; k < a->nboats; k++)
        if (a->boats[k].tile == tile)
            return &a->boats[k];
    return NULL;
}

uint8_t advmap_boat_color(const World *w, int tile)
{
    const AdvBoat *b = boat_entry(w, tile);
    return b ? b->color : C_NONE;
}

static void set_boat_color(World *w, int tile, uint8_t color)
{
    AdvState *a = advmap_of(w);
    AdvBoat *b = boat_entry(w, tile);
    if (!a)
        return;
    if (color >= 6) { /* resetBoatOwnerColor */
        if (b)
            *b = a->boats[--a->nboats];
        return;
    }
    if (!b && a->nboats < ADV_BOATS)
        b = &a->boats[a->nboats++];
    if (b)
        b->tile = tile, b->color = color;
}

static unsigned boat_index(unsigned dir) /* Tile::setBoat: left directions are flipped (+ 128) */
{
    switch (dir) {
    case D_TOP: return 0;
    case D_TOP_RIGHT: return 9;
    case D_BOTTOM_RIGHT: return 27;
    case D_BOTTOM: return 36;
    case D_BOTTOM_LEFT: return 27 + 128;
    case D_LEFT: return 18 + 128;
    case D_TOP_LEFT: return 9 + 128;
    default: return 18;
    }
}

static unsigned boat_dir(unsigned index) /* Tile::getBoatDirection, 0 for Direction::UNKNOWN */
{
    switch (index) {
    case 0: return D_TOP;
    case 9: return D_TOP_RIGHT;
    case 18: return D_RIGHT;
    case 27: return D_BOTTOM_RIGHT;
    case 36: return D_BOTTOM;
    case 27 + 128: return D_BOTTOM_LEFT;
    case 18 + 128: return D_LEFT;
    case 9 + 128: return D_TOP_LEFT;
    default: return 0;
    }
}

int advmap_put_boat(World *w, int tile, unsigned dir, uint8_t color, int32_t *changed, int *n, int max)
{
    MapPart p;
    int32_t one = tile;
    if (!tile_is_water(&w->map, tile))
        return 0;
    memset(&p, 0, sizeof p);
    p.icn_type = ICN_BOAT32;
    p.index = (uint8_t)boat_index(dir);
    p.layer = L_OBJECT;
    p.uid = new_uid(&w->map);
    if (!map_add_part(&w->map, tile, &p))
        return 0;
    w->map.tiles[tile].object_type = OBJ_BOAT;
    map_refresh_tiles(w, &one, 1);
    set_boat_color(w, tile, color);
    note(changed, n, max, tile);
    return 1;
}

unsigned advmap_take_boat(World *w, int tile, int32_t *changed, int *n, int max)
{
    /* Tile::resetMainObjectPart: the boat is the tile's main part, a BOAT32 sprite or, for the
     * map's own boats, the MP2 file's boat (fheroes2 replaces it with BOAT32 18 when it loads) */
    const MapPart *mp = mp2_main_part(&w->map, &w->map.tiles[tile]);
    int32_t ch[8];
    unsigned dir = D_RIGHT;
    int k, nch;
    set_boat_color(w, tile, C_NONE);
    if (!mp || w->types[tile] != OBJ_BOAT)
        return 0;
    if (mp->icn_type == ICN_BOAT32)
        dir = boat_dir(mp->index);
    nch = map_remove_object(&w->map, mp->uid, tile, ch, 8);
    map_refresh_tiles(w, ch, nch);
    for (k = 0; k < nch; k++)
        note(changed, n, max, ch[k]);
    return dir ? dir : D_RIGHT;
}

void advmap_move_hero(World *w, int i, int tile)
{
    Hero *h = &w->heroes[i];
    int from = world_index(w, h->x, h->y);
    if (w->hero_at[from] == i + 1) {
        w->types[from] = h->under;
        w->hero_at[from] = 0;
    }
    h->under = w->types[tile];
    w->types[tile] = OBJ_HERO;
    w->hero_at[tile] = (int16_t)(i + 1);
    h->x = (int16_t)(tile % w->map.w);
    h->y = (int16_t)(tile / w->map.w);
}

/* Maps::getObjectPartByActionType: the tile's main part, else one of its other parts below the
 * top layer, whose sprite is an object of type; NULL if none. */
static const MapPart *action_part(const World *w, int tile, unsigned type)
{
    const MapTile *t = &w->map.tiles[tile];
    const MapPart *mp = mp2_main_part(&w->map, t);
    int k;
    if (mp && obj_type_by_icn(mp->icn_type, mp->index) == type)
        return mp;
    for (k = 0; k < t->num_parts; k++) {
        const MapPart *p = &w->map.parts[t->first_part + k];
        if (p->layer != L_TOP && obj_type_by_icn(p->icn_type, p->index) == type)
            return p;
    }
    return NULL;
}

int advmap_teleports(const World *w, AdvTeleport *out, int max)
{
    int i, n = 0, k;
    static const uint16_t types[2] = { OBJ_STONE_LITHS, OBJ_WHIRLPOOL };
    for (i = 0; i < w->map.w * w->map.h && n < max; i++)
        for (k = 0; k < 2 && n < max; k++) {
            const MapPart *p = action_part(w, i, types[k]);
            if (!p)
                continue;
            out[n].tile = i;
            out[n].type = types[k];
            out[n].icn = p->icn_type;
            out[n].index = p->index;
            out[n].water = (uint8_t)tile_is_water(&w->map, i);
            out[n++].uid = p->uid;
        }
    return n;
}

int advmap_teleport_ends_in(const World *w, const AdvTeleport *list, int n, int tile, int32_t *out, int max)
{
    const AdvTeleport *in = NULL;
    int i, m = 0;
    for (i = 0; i < n && !in; i++)
        if (list[i].tile == tile)
            in = &list[i];
    if (!in)
        return 0;
    for (i = 0; i < n && m < max; i++) {
        const AdvTeleport *o = &list[i];
        if (o->tile == tile || o->type != in->type || o->icn != in->icn || o->index != in->index || w->types[o->tile] != in->type)
            continue;
        if (in->type == OBJ_STONE_LITHS ? o->water != in->water : o->uid == in->uid)
            continue;
        out[m++] = o->tile;
    }
    return m;
}

int advmap_teleport_ends(const World *w, int tile, unsigned type, int32_t *out, int max)
{
    static AdvTeleport list[256];
    int n = advmap_teleports(w, list, 256), i;
    for (i = 0; i < n; i++)
        if (list[i].tile == tile && list[i].type == type)
            return advmap_teleport_ends_in(w, list, n, tile, out, max);
    return 0;
}

static void reset_route(Hero *h)
{
    h->path.len = h->path.done = 0;
    h->path.dest = -1;
    h->moving = 0;
}

static unsigned frame0(unsigned dir) /* the standing sprite of a direction */
{
    switch (dir) {
    case D_TOP: return 0;
    case D_TOP_RIGHT: case D_TOP_LEFT: return 9;
    case D_RIGHT: case D_LEFT: return 18;
    case D_BOTTOM_RIGHT: case D_BOTTOM_LEFT: return 27;
    default: return 36;
    }
}

void advmap_board(World *w, int hero, int tile, ActionResult *r)
{
    Hero *h = &w->heroes[hero];
    int from = world_index(w, h->x, h->y);
    /* The boat's object goes, the hero takes its place and looks its way. */
    unsigned dir = advmap_take_boat(w, tile, r->changed, &r->nchanged, ACT_CHANGED);
    advmap_move_hero(w, hero, tile);
    h->move_points = 0; /* ResetMovePoints */
    reset_route(h);
    if (dir)
        h->dir = (uint8_t)dir;
    h->sprite = (uint8_t)frame0(h->dir);
    r->hero_changed = 1;
    r->event = AE_BOARD_BOAT;
    r->event_arg = from;
    r->sound = ASND_KILLFADE;
}

static unsigned dir_to(const World *w, int from, int to)
{
    int dx = to % w->map.w - from % w->map.w, dy = to / w->map.w - from / w->map.w;
    if (dy < 0)
        return dx < 0 ? D_TOP_LEFT : dx > 0 ? D_TOP_RIGHT : D_TOP;
    if (dy > 0)
        return dx < 0 ? D_BOTTOM_LEFT : dx > 0 ? D_BOTTOM_RIGHT : D_BOTTOM;
    return dx < 0 ? D_LEFT : D_RIGHT;
}

void advmap_disembark(World *w, int hero, int tile, ActionResult *r)
{
    Hero *h = &w->heroes[hero];
    int from = world_index(w, h->x, h->y);
    unsigned dir = dir_to(w, from, tile);
    advmap_move_hero(w, hero, tile);
    h->move_points = 0;
    reset_route(h);
    h->dir = (uint8_t)dir;
    h->sprite = (uint8_t)frame0(dir);
    advmap_put_boat(w, from, dir, h->color, r->changed, &r->nchanged, ACT_CHANGED);
    r->hero_changed = 1;
    r->event = AE_DISEMBARK;
    r->event_arg = from;
    r->sound = ASND_KILLFADE;
}

int advmap_can_disembark(const World *w, int hero, int tile)
{
    const Hero *h = &w->heroes[hero];
    return hero_on_boat(w, h) && pass_can_disembark(w->pass, w->types, tile);
}

/* ---------------------------------------------------------------- the puzzle */

/* Puzzle::zone1_order .. zone4_order before Rand::Shuffle */
static const uint8_t zone1[24] = { 0, 1, 2, 3, 4, 5, 6, 11, 12, 17, 18, 23, 24, 29, 30, 35, 36, 41, 42, 43, 44, 45, 46, 47 };
static const uint8_t zone2[16] = { 7, 8, 9, 10, 13, 16, 19, 22, 25, 28, 31, 34, 37, 38, 39, 40 };
static const uint8_t zone3[4] = { 14, 15, 32, 33 };
static const uint8_t zone4[4] = { 20, 21, 26, 27 };

/* The kingdom's shuffled order of zone z (each kingdom has its own Puzzle). */
static int zone_order(const World *w, uint8_t color, int z, uint8_t out[24])
{
    static const uint8_t *const zones[4] = { zone1, zone2, zone3, zone4 };
    static const int sizes[4] = { 24, 16, 4, 4 };
    uint32_t s = mixed((w->world_seed ^ SEED_PUZZLE) + 0x9E3779B9u * (uint32_t)(color * 4 + z + 1));
    int n = sizes[z], i;
    memcpy(out, zones[z], (size_t)n);
    for (i = n - 1; i > 0; i--) {
        int j = (int)rnd_range(&s, 0, (uint32_t)i);
        uint8_t t = out[i];
        out[i] = out[j];
        out[j] = t;
    }
    return n;
}

int advmap_puzzle_piece(const World *w, uint8_t color, int piece)
{
    const AdvState *a = advmap_of(w);
    return a && color < 6 && piece >= 0 && piece < PUZZLE_PIECES && (a->puzzle[color][piece >> 3] >> (piece & 7) & 1);
}

int advmap_puzzle_open(const World *w, uint8_t color)
{
    int i, n = 0;
    for (i = 0; i < PUZZLE_PIECES; i++)
        n += advmap_puzzle_piece(w, color, i);
    return n;
}

unsigned advmap_obelisks(const World *w)
{
    const TileState *s = tilestate_of(w);
    unsigned n = 0;
    int k;
    for (k = 0; s && k < s->n; k++)
        n += s->meta[k].type == OBJ_OBELISK;
    return n ? n : 6;
}

unsigned advmap_obelisks_visited(const World *w, uint8_t color)
{
    const TileState *s = tilestate_of(w);
    unsigned n = 0;
    int k;
    if (!s || color >= 6)
        return 0;
    for (k = 0; k < s->kingdom_visits[color].n; k++)
        n += s->kingdom_visits[color].v[k].type == OBJ_OBELISK;
    return n;
}

int advmap_puzzle_update(World *w, uint8_t color)
{
    AdvState *a = advmap_of(w);
    int open = advmap_puzzle_open(w, color), want, need, z, opened = 0;
    if (!a || color >= 6)
        return 0;
    want = (int)(advmap_obelisks_visited(w, color) * PUZZLE_PIECES / advmap_obelisks(w));
    need = want > open ? want - open : 0;
    /* ZoneOpenFirstTiles for each zone in turn: the edge first, the centre last */
    for (z = 0; z < 4 && need > 0; z++) {
        uint8_t order[24];
        int n = zone_order(w, color, z, order), i;
        for (i = 0; i < n && need > 0; i++)
            if (!advmap_puzzle_piece(w, color, order[i])) {
                a->puzzle[color][order[i] >> 3] |= (uint8_t)(1u << (order[i] & 7));
                need--;
                opened++;
            }
    }
    return opened;
}

/* ---------------------------------------------------------------- mine guardians */

const AdvGuard *advmap_guard(const World *w, int tile)
{
    const AdvState *a = advmap_of(w);
    int k;
    for (k = 0; a && k < a->nguards; k++)
        if (a->guards[k].tile == tile)
            return &a->guards[k];
    return NULL;
}

int advmap_set_guard(World *w, int tile, unsigned spell, unsigned count)
{
    AdvState *a = advmap_of(w);
    AdvGuard *g = (AdvGuard *)advmap_guard(w, tile);
    if (!a)
        return 0;
    if (!g) {
        if (a->nguards >= ADV_GUARDS)
            return 0;
        g = &a->guards[a->nguards++];
    }
    g->tile = tile;
    g->spell = (uint8_t)spell;
    g->count = (uint16_t)(count > 65535 ? 65535 : count);
    return 1;
}

void advmap_clear_guard(World *w, int tile)
{
    AdvState *a = advmap_of(w);
    AdvGuard *g = (AdvGuard *)advmap_guard(w, tile);
    if (a && g)
        *g = a->guards[--a->nguards];
}

unsigned advmap_guard_monster(unsigned spell)
{
    switch (spell) {
    case SPELL_HAUNT: return MON_GHOST;
    case SPELL_SETEGUARDIAN: return MON_EARTH_ELEMENT;
    case SPELL_SETAGUARDIAN: return MON_AIR_ELEMENT;
    case SPELL_SETFGUARDIAN: return MON_FIRE_ELEMENT;
    case SPELL_SETWGUARDIAN: return MON_WATER_ELEMENT;
    default: return MON_UNKNOWN;
    }
}

/* ---------------------------------------------------------------- the rest */

int advmap_eyes_of_magi(const World *w, int32_t *out, int max)
{
    const TileState *s = tilestate_of(w);
    int k, n = 0;
    for (k = 0; s && k < s->n && n < max; k++)
        if (s->meta[k].type == OBJ_EYE_OF_MAGI)
            out[n++] = s->meta[k].tile;
    return n;
}

void advmap_vision_add(World *w, uint8_t color, int32_t tile)
{
    AdvState *a = advmap_of(w);
    if (!a || color >= 6 || advmap_vision_has(w, color, tile) || a->nvision[color] >= ADV_VISION)
        return;
    a->vision[color][a->nvision[color]++] = tile;
}

int advmap_vision_has(const World *w, uint8_t color, int32_t tile)
{
    const AdvState *a = advmap_of(w);
    int i;
    if (!a || color >= 6)
        return 0;
    for (i = 0; i < a->nvision[color]; i++)
        if (a->vision[color][i] == tile)
            return 1;
    return 0;
}
