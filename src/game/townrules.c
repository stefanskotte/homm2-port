#include "townrules.h"

#include "campaign.h"

#include <string.h>

#include "acttext.h"
#include "advmap.h"
#include "ground.h"
#include "mageguild.h"
#include "mapedit.h"
#include "objinfo.h"
#include "pass.h"
#include "rnd.h"
#include "turn.h"

/* boost::hash_combine with an integer's identity hash (as turn.c's week seeds). */
static uint32_t combine(uint32_t seed, uint32_t v)
{
    return seed ^ (v + 0x9e3779b9u + (seed << 6) + (seed >> 2));
}

/* A seed for rnd.h from such a hash: xorshift's first draws from seeds a few bits apart are
 * alike, so the bits are mixed first (MurmurHash3's finaliser). Never zero. */
static uint32_t mix(uint32_t h)
{
    h ^= h >> 16;
    h *= 0x85ebca6bu;
    h ^= h >> 13;
    h *= 0xc2b2ae35u;
    h ^= h >> 16;
    return h ? h : 1u;
}

/* ---------------------------------------------------------------- heroes for hire */

int kingdom_hero_count(const World *w, uint8_t color)
{
    int i, n = 0;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].color == color)
            n++;
    return n;
}

/* Heroes::isAvailableForHire: in the pool (not hired, jailed or on the map), not a campaign
 * hero unless a campaign award makes it one. */
static int available(const World *w, unsigned id)
{
    return id > HERO_UNKNOWN && id < HERO_COUNT && (id <= HERO_LAST_HIREABLE || campaign_hireable(id)) && !(w->taken[id] & HP_TAKEN);
}

/* World::GetHeroForHire(race, ignore): heropool_pick with the other offer kept out. */
static unsigned pick(World *w, unsigned race, unsigned ignore, uint32_t *seed)
{
    uint8_t was = ignore ? w->taken[ignore] : 0;
    int id;
    if (ignore)
        w->taken[ignore] |= HP_TAKEN;
    id = heropool_pick(w->taken, race, seed);
    if (ignore)
        w->taken[ignore] = was;
    return id > 0 ? (unsigned)id : 0;
}

void kingdom_recruits(World *w, uint8_t color, uint8_t out[2])
{
    Kingdom *k;
    int native, slot;
    if (color >= 6)
        return;
    k = &w->kingdoms[color];
    native = !k->recruit[0] && !k->recruit[1];
    for (slot = 0; slot < 2; slot++) {
        if (k->recruit[slot] && available(w, k->recruit[slot]))
            continue;
        if (slot == 0 && native) { /* a hero given as a campaign award, in the first week */
            unsigned special = campaign_special_recruit(w, color);
            if (special && available(w, special) && special != k->recruit[1]) {
                k->recruit[0] = (uint8_t)special;
                w->taken[special] |= HP_RECRUIT;
                continue;
            }
        }
        {
            /* a seed of its own per day, kingdom and slot (and how many heroes are out) */
            uint32_t seed = mix(combine(combine(combine(w->world_seed, w->day), (uint32_t)color * 2u + (uint32_t)slot),
                                        (uint32_t)w->nheroes));
            unsigned race = slot == 0 && native ? k->race : R_NONE;
            unsigned id = pick(w, race, k->recruit[slot ^ 1], &seed);
            k->recruit[slot] = (uint8_t)id;
            if (id)
                w->taken[id] |= HP_RECRUIT;
        }
    }
    if (out)
        out[0] = k->recruit[0], out[1] = k->recruit[1];
}

void world_reset_recruits(World *w)
{
    int c;
    unsigned id;
    for (c = 0; c < 6; c++)
        w->kingdoms[c].recruit[0] = w->kingdoms[c].recruit[1] = 0;
    for (id = 0; id < HERO_COUNT; id++)
        w->taken[id] &= (uint8_t)~HP_RECRUIT;
}

/* The World.heroes entry of a hero who was on the map and left it, -1 if none. */
static int gone_entry(const World *w, unsigned id)
{
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (w->heroes[i].gone && w->heroes[i].st.id == id)
            return i;
    return -1;
}

void recruit_stats(const World *w, unsigned id, HeroStats *out)
{
    int g = gone_entry(w, id);
    if (g >= 0) {
        *out = w->heroes[g].st;
    } else {
        uint32_t seed = mix(combine(w->world_seed, 0x52454352u + id)); /* fixed per hero and game */
        herostats_new(out, id, &seed);
    }
    if (army_is_empty(&out->army))
        army_hero_minimal(&out->army, out->race); /* Heroes::Recruit: _army.Reset( false ) */
}

int castle_guest_hero(const World *w, int castle)
{
    const Castle *c = &w->castles[castle];
    int i = w->hero_at[world_index(w, c->x, c->y)] - 1;
    return i >= 0 && !w->heroes[i].gone ? i : -1;
}

int castle_hire_status(const World *w, int castle)
{
    const Castle *c = &w->castles[castle];
    if (castle_guest_hero(w, castle) >= 0)
        return HIRE_GUEST;
    if (c->color >= 6 || kingdom_hero_count(w, c->color) >= KINGDOM_HEROES_MAX)
        return HIRE_TOO_MANY;
    if (w->kingdoms[c->color].res[RS_GOLD] < RECRUIT_HERO_COST)
        return HIRE_NO_GOLD;
    return HIRE_OK;
}

int castle_hire_hero(World *w, int castle, unsigned id)
{
    Castle *c = &w->castles[castle];
    Kingdom *k;
    HeroStats st;
    int i, tile;
    if (castle < 0 || castle >= w->ncastles || castle_hire_status(w, castle) != HIRE_OK || !available(w, id))
        return -1;
    k = &w->kingdoms[c->color];
    if (k->recruit[0] != id && k->recruit[1] != id)
        return -1;
    recruit_stats(w, id, &st);
    tile = world_index(w, c->x, c->y);
    if ((i = world_place_hero(w, &st, c->color, tile)) < 0)
        return -1;
    k->res[RS_GOLD] -= RECRUIT_HERO_COST;
    castle_train_hero(c, &w->heroes[i].st);
    return i;
}

int world_place_hero(World *w, const HeroStats *st, uint8_t color, int tile)
{
    Hero *h;
    int i = gone_entry(w, st->id);
    if (i < 0)
        for (i = 0; i < w->nheroes && !w->heroes[i].gone; i++)
            ;
    if (i == w->nheroes && w->nheroes >= MAX_HEROES)
        return -1;
    h = &w->heroes[i];
    memset(h, 0, sizeof *h);
    h->st = *st;
    h->x = (int16_t)(tile % w->map.w);
    h->y = (int16_t)(tile / w->map.w);
    h->color = color;
    h->race = st->race;
    h->portrait = st->portrait;
    h->dir = D_RIGHT;
    h->sprite = 18;
    h->path.dest = -1;
    memcpy(h->name, st->name, sizeof h->name);
    h->under = w->types[tile];
    w->types[tile] = OBJ_HERO;
    w->hero_at[tile] = (int16_t)(i + 1);
    w->taken[st->id] = (uint8_t)((w->taken[st->id] | HP_TAKEN) & ~HP_RECRUIT);
    if (i == w->nheroes)
        w->nheroes++;
    h->move_points = world_max_move_points(w, h);
    kingdom_recruits(w, color, NULL); /* a new offer in his place (Kingdom::GetRecruits) */
    return i;
}

/* ---------------------------------------------------------------- rumours */

void world_rumour(const World *w, char *out, int n)
{
    static const char *const fixed[9] = {
        "The ultimate artifact is really the %{name}.",
        "The ultimate artifact may be found in the %{name} regions of the world.",
        "The truth is out there.",
        "The dark side is stronger.",
        "The end of the world is near.",
        "The bones of Lord Slayer are buried in the foundation of the arena.",
        "A Black Dragon will take out a Titan any day of the week.",
        "He told her: Yada yada yada... and then she said: Blah, blah, blah...",
        "An unknown force is being resurrected..."
    };
    uint32_t seed = combine(w->world_seed, date_week_count(w->day)) ; /* World::GetWeekSeed */
    uint32_t s = seed, id = rnd_range(&s, 0, 9u + w->nrumours - 1);
    const char *t, *name = NULL;
    int tile;
    unsigned art;
    char region[16];
    out[0] = 0;
    if (id >= 9) {
        const MapBlock *b = &w->map.blocks[w->rumour[id - 9]];
        int len = b->size - 8;
        if (len > n - 1)
            len = n - 1;
        memcpy(out, w->map.blob + b->offset + 8, (size_t)len);
        out[len] = 0;
        return;
    }
    t = fixed[id];
    world_ultimate(w, &tile, &art);
    if (id == 0) {
        name = art && art < ACTTEXT_ARTIFACTS ? acttext_artifact[art] : NULL;
        if (!name)
            t = fixed[2];
    } else if (id == 1) {
        if (tile < 0)
            t = fixed[2];
        else {
            int x = tile % w->map.w, y = tile / w->map.w, col = x < w->map.w / 3 ? 0 : x < 2 * w->map.w / 3 ? 1 : 2;
            static const char *const names[3][3] = { { "north-west", "north", "north-east" },
                                                     { "west", "center", "east" },
                                                     { "south-west", "south", "south-east" } };
            int row = y < w->map.h / 3 ? 0 : y < 2 * w->map.h / 3 ? 1 : 2;
            strcpy(region, names[row][col]);
            name = region;
        }
    }
    {
        const char *p = strstr(t, "%{name}");
        int o = 0;
        while (*t && o < n - 1) {
            if (name && t == p) {
                const char *q = name;
                while (*q && o < n - 1)
                    out[o++] = *q++;
                t += 7;
            } else
                out[o++] = *t++;
        }
        out[o] = 0;
    }
}

/* ---------------------------------------------------------------- the marketplace */

unsigned kingdom_marketplaces(const World *w, uint8_t color)
{
    int k;
    unsigned n = 0;
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].color == color && (w->castles[k].buildings & BUILD_MARKETPLACE))
            n++;
    return n;
}

uint32_t trade_cost(unsigned markets, int from, int to)
{
    static const uint16_t res_res[9] = { 10, 7, 5, 4, 4, 3, 3, 3, 2 };
    static const uint16_t common_rare[9] = { 20, 14, 10, 8, 7, 6, 5, 5, 4 };
    static const uint16_t rare_common[9] = { 5, 4, 3, 2, 2, 2, 2, 2, 1 };
    static const uint16_t common_gold[9] = { 25, 37, 50, 62, 74, 87, 100, 112, 124 };
    static const uint16_t rare_gold[9] = { 50, 74, 100, 124, 149, 175, 200, 224, 249 };
    static const uint16_t gold_common[9] = { 2500, 1667, 1250, 1000, 834, 715, 625, 556, 500 };
    static const uint16_t gold_rare[9] = { 5000, 3334, 2500, 2000, 1667, 1429, 1250, 1112, 1000 };
    unsigned m;
    int common_to;
    if (!markets || from == to || from < 0 || to < 0 || from >= RS_COUNT || to >= RS_COUNT)
        return 0;
    m = (markets > 9 ? 9 : markets) - 1;
    common_to = to == RS_WOOD || to == RS_ORE;
    if (from == RS_GOLD)
        return common_to ? gold_common[m] : gold_rare[m];
    if (from == RS_WOOD || from == RS_ORE)
        return to == RS_GOLD ? common_gold[m] : common_to ? res_res[m] : common_rare[m];
    return to == RS_GOLD ? rare_gold[m] : common_to ? rare_common[m] : res_res[m];
}

/* ---------------------------------------------------------------- the shipyard */

/* Tile::isPassabilityTransparent: every ground part is a shadow or terrain part. */
static int transparent(const Map *m, int i)
{
    const MapTile *t = &m->tiles[i];
    unsigned k;
    for (k = 0; k < t->num_parts; k++) {
        const MapPart *q = &m->parts[t->first_part + k];
        if (q->layer != L_TOP && !obj_layer_is_transparent(q->layer))
            return 0;
    }
    return 1;
}

/* The three tiles two rows below the entrance, in fheroes2's order: centre, left, right. */
static int sea_tiles(const World *w, const Castle *c, int out[3])
{
    int n = 0, y = c->y + 2;
    if (y >= w->map.h)
        return 0;
    if (c->x >= 0 && c->x < w->map.w)
        out[n++] = y * w->map.w + c->x;
    if (c->x - 1 >= 0)
        out[n++] = y * w->map.w + c->x - 1;
    if (c->x + 1 < w->map.w)
        out[n++] = y * w->map.w + c->x + 1;
    return n;
}

int castle_has_boat(const World *w, int castle)
{
    int t[3], n = sea_tiles(w, &w->castles[castle], t), k;
    for (k = 0; k < n; k++)
        if (tile_is_water(&w->map, t[k]) && (w->types[t[k]] == OBJ_BOAT || w->types[t[k]] == OBJ_HERO))
            return 1;
    return 0;
}

int castle_boat_tile(const World *w, int castle)
{
    int t[3], n = sea_tiles(w, &w->castles[castle], t), k;
    for (k = 0; k < n; k++)
        if (tile_is_water(&w->map, t[k]) && w->hero_at[t[k]] == 0 &&
            (!mp2_main_part(&w->map, &w->map.tiles[t[k]]) || transparent(&w->map, t[k])))
            return t[k];
    return -1;
}

int castle_buy_boat(World *w, int castle, int32_t *changed, int max)
{
    Castle *c = &w->castles[castle];
    Kingdom *k;
    int tile, n = 0;
    if (!(c->buildings & BUILD_SHIPYARD) || c->color >= 6 || castle_has_boat(w, castle) || (tile = castle_boat_tile(w, castle)) < 0)
        return 0;
    k = &w->kingdoms[c->color];
    if (k->res[RS_GOLD] < BOAT_COST_GOLD || k->res[RS_WOOD] < BOAT_COST_WOOD)
        return 0;
    /* Tile::setBoat( Direction::RIGHT, kingdom.GetColor() ) */
    if (!advmap_put_boat(w, tile, D_RIGHT, c->color, changed, &n, max))
        return 0;
    k->res[RS_GOLD] -= BOAT_COST_GOLD;
    k->res[RS_WOOD] -= BOAT_COST_WOOD;
    return n ? n : 1;
}

/* ---------------------------------------------------------------- the castle on the map */

int castle_update_map_sprite(World *w, int castle, int32_t *changed, int max)
{
    /* Maps::UpdateCastleSprite's coordinates: the 16 town tiles and the 16 shadow tiles. */
    static const int8_t town[16][2] = { { 0, -3 }, { -2, -2 }, { -1, -2 }, { 0, -2 }, { 1, -2 }, { 2, -2 }, { -2, -1 }, { -1, -1 },
                                        { 0, -1 }, { 1, -1 }, { 2, -1 }, { -2, 0 }, { -1, 0 }, { 0, 0 }, { 1, 0 }, { 2, 0 } };
    static const int8_t shadow[16][2] = { { -4, -2 }, { -3, -2 }, { -2, -2 }, { -1, -2 }, { -5, -1 }, { -4, -1 }, { -3, -1 }, { -2, -1 },
                                          { -1, -1 }, { -4, 0 }, { -3, 0 }, { -2, 0 }, { -1, 0 }, { -3, 1 }, { -2, 1 }, { -1, 1 } };
    const Castle *c = &w->castles[castle];
    Map *m = &w->map;
    const MapPart *mp = mp2_main_part(m, &m->tiles[world_index(w, c->x, c->y)]);
    uint32_t uid;
    int n = 0, k, pass;
    if (!mp)
        return 0;
    uid = mp->uid;
    for (pass = 0; pass < 2; pass++)
        for (k = 0; k < 16; k++) {
            int x = c->x + (pass ? shadow[k][0] : town[k][0]), y = c->y + (pass ? shadow[k][1] : town[k][1]), t;
            MapPart *p;
            if (x < 0 || y < 0 || x >= m->w || y >= m->h)
                continue;
            t = y * m->w + x;
            /* Tile::updateObjectImageIndex( uid, icn, -16 ) */
            p = map_find_part(m, t, pass ? ICN_OBJNTWSH : ICN_OBJNTOWN, uid);
            if (!p || p->index < 16)
                continue;
            p->index = (uint8_t)(p->index - 16);
            if (n < max)
                changed[n++] = t;
        }
    return n;
}

int world_castle_build(World *w, int castle, uint32_t b, int32_t *changed, int max, int *nchanged)
{
    Castle *c = &w->castles[castle];
    int guest, n = 0;
    if (!castle_build(c, &w->kingdoms[c->color < 6 ? c->color : 0], b))
        return 0;
    if (b == BUILD_CASTLE && changed)
        n = castle_update_map_sprite(w, castle, changed, max);
    /* _trainGuestHeroAndCaptainInMageGuild (the captain is made for each battle: fight.c) */
    guest = castle_guest_hero(w, castle);
    if (guest >= 0 && ((b & BUILD_MAGEGUILD) || (b == BUILD_SPEC && castle_has_library_capability(c))))
        castle_train_hero(c, &w->heroes[guest].st);
    if (nchanged)
        *nchanged = n;
    return 1;
}
