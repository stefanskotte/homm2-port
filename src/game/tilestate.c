/* Per-object map state: see tilestate.h. Function names in comments are the fheroes2 originals. */
#include "tilestate.h"

#include <stdlib.h>
#include <string.h>

#include "acttext.h"
#include "ground.h"
#include "kingdom.h"
#include "monster.h"
#include "objinfo.h"
#include "randobj.h"
#include "rnd.h"

#define MONSTER_LIMIT 4000 /* GameStatic::getNeutralMonsterLimit for original maps */

/* ---- registry: World -> state ---- */

#define MAX_WORLDS 4
static struct {
    const World *w;
    TileState *s;
} reg[MAX_WORLDS];

TileState *tilestate_of(const World *w)
{
    int i;
    for (i = 0; i < MAX_WORLDS; i++)
        if (reg[i].w == w)
            return reg[i].s;
    return NULL;
}

void tilestate_free(World *w)
{
    int i, k;
    for (i = 0; i < MAX_WORLDS; i++)
        if (reg[i].w == w) {
            TileState *s = reg[i].s;
            for (k = 0; k < HERO_COUNT; k++)
                free(s->hero_visits[k].v);
            for (k = 0; k < 6; k++)
                free(s->kingdom_visits[k].v);
            free(s->meta);
            free(s);
            reg[i].w = NULL;
            reg[i].s = NULL;
        }
}

TileMeta *tilestate_get(const World *w, int tile)
{
    TileState *s = tilestate_of(w);
    int lo = 0, hi;
    if (!s)
        return NULL;
    hi = s->n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (s->meta[mid].tile == tile)
            return &s->meta[mid];
        if (s->meta[mid].tile < tile)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}

/* ---- small helpers ---- */

static unsigned rnd(World *w, unsigned lo, unsigned hi)
{
    return rnd_range(&w->seed, lo, hi);
}

/* Rand::Queue: weighted choice among values[0..n) with weights; weights need not sum to 100. */
static unsigned rnd_queue(World *w, const uint8_t *values, const uint8_t *weights, int n)
{
    unsigned sum = 0, r;
    int i;
    for (i = 0; i < n; i++)
        sum += weights[i];
    r = rnd(w, 0, sum - 1);
    for (i = 0; i < n; i++) {
        if (r < weights[i])
            return values[i];
        r -= weights[i];
    }
    return values[n - 1];
}

/* Resource::Rand(includeGold) as RS_* */
static unsigned rnd_resource(World *w, int gold)
{
    return rnd(w, 0, gold ? RS_GOLD : RS_GEMS);
}

/* The tile's object type without a hero on it (Tile::getMainObjectType(false)). */
static unsigned type_under(const World *w, int tile)
{
    int h = w->hero_at ? w->hero_at[tile] : 0;
    return h ? w->heroes[h - 1].under : w->types[tile];
}

static const MapPart *main_part(const World *w, int tile)
{
    return mp2_main_part(&w->map, &w->map.tiles[tile]);
}

/* The first part of the tile with an ICN, the main part first, then the other ground parts. */
static const MapPart *part_with_icn(const World *w, int tile, unsigned icn)
{
    const MapTile *t = &w->map.tiles[tile];
    const MapPart *m = main_part(w, tile);
    int k;
    if (m && m->icn_type == icn)
        return m;
    for (k = 0; k < t->num_parts; k++) {
        const MapPart *p = &w->map.parts[t->first_part + k];
        if (p->layer != L_TOP && p->icn_type == icn)
            return p;
    }
    return NULL;
}

unsigned tilestate_rand_artifact(World *w, unsigned level)
{
    TileState *s = tilestate_of(w);
    uint8_t tmp[RT_ARTIFACTS];
    if (!s) {
        memset(tmp, 0, sizeof tmp);
        return randobj_artifact(tmp, level, 0, &w->seed);
    }
    return randobj_artifact(s->art_status, level, s->pol, &w->seed);
}

unsigned tilestate_rand_spell(World *w, unsigned level)
{
    uint8_t cand[ACTTEXT_SPELLS];
    unsigned n = 0, id;
    for (id = 1; id < ACTTEXT_SPELLS; id++)
        if (acttext_spell_level[id] == level)
            cand[n++] = (uint8_t)id;
    return n ? cand[rnd(w, 0, n - 1)] : 0;
}

unsigned tilestate_monster(const World *w, int tile, unsigned type)
{
    const MapPart *p;
    switch (type) {
    case OBJ_WATCH_TOWER: return MON_ORC;
    case OBJ_EXCAVATION: return MON_SKELETON;
    case OBJ_CAVE: return MON_CENTAUR;
    case OBJ_TREE_HOUSE: return MON_SPRITE;
    case OBJ_ARCHER_HOUSE: return MON_ARCHER;
    case OBJ_GOBLIN_HUT: return MON_GOBLIN;
    case OBJ_DWARF_COTTAGE: return MON_DWARF;
    case OBJ_HALFLING_HOLE: return MON_HALFLING;
    case OBJ_PEASANT_HUT: return MON_PEASANT;
    case OBJ_RUINS: return MON_MEDUSA;
    case OBJ_TREE_CITY: return MON_SPRITE;
    case OBJ_WAGON_CAMP: return MON_ROGUE;
    case OBJ_DESERT_TENT: return MON_NOMAD;
    case OBJ_TROLL_BRIDGE: return MON_TROLL;
    case OBJ_DRAGON_CITY: return MON_RED_DRAGON;
    case OBJ_CITY_OF_DEAD: return MON_POWER_LICH;
    case OBJ_GENIE_LAMP: return MON_GENIE;
    case OBJ_ABANDONED_MINE: return MON_GHOST;
    case OBJ_WATER_ALTAR: return MON_WATER_ELEMENT;
    case OBJ_AIR_ALTAR: return MON_AIR_ELEMENT;
    case OBJ_FIRE_ALTAR: return MON_FIRE_ELEMENT;
    case OBJ_EARTH_ALTAR: return MON_EARTH_ELEMENT;
    case OBJ_BARROW_MOUNDS: return MON_GHOST;
    case OBJ_MONSTER:
        p = main_part(w, tile);
        return p && p->icn_type == ICN_MONS32 ? monster_from_mons32(p->index) : MON_UNKNOWN;
    default:
        return MON_UNKNOWN; /* capture objects: guards only come from Set Guardian spells (TODO) */
    }
}

/* ---- object setup ---- */

/* updateDwellingPopulationOnTile */
static void update_dwelling(World *w, TileMeta *t, unsigned type, int first)
{
    uint32_t count = first ? 0 : t->m0;
    switch (type) {
    case OBJ_HALFLING_HOLE: count += first ? rnd(w, 20, 40) : rnd(w, 5, 10); break;
    case OBJ_PEASANT_HUT: count += first ? rnd(w, 20, 50) : rnd(w, 5, 10); break;
    case OBJ_EXCAVATION:
    case OBJ_TREE_HOUSE: count += first ? rnd(w, 10, 25) : rnd(w, 4, 8); break;
    case OBJ_CAVE: count += first ? rnd(w, 10, 20) : rnd(w, 3, 6); break;
    case OBJ_GOBLIN_HUT: count += first ? rnd(w, 15, 40) : rnd(w, 3, 6); break;
    case OBJ_TREE_CITY: count += first ? rnd(w, 20, 40) : rnd(w, 10, 20); break;
    case OBJ_WATCH_TOWER: count += first ? rnd(w, 7, 10) : rnd(w, 2, 4); break;
    case OBJ_ARCHER_HOUSE: count += first ? rnd(w, 10, 25) : rnd(w, 2, 4); break;
    case OBJ_DWARF_COTTAGE: count += first ? rnd(w, 10, 20) : rnd(w, 3, 6); break;
    case OBJ_WAGON_CAMP: count += first ? rnd(w, 30, 50) : rnd(w, 3, 6); break;
    case OBJ_DESERT_TENT: count += first ? rnd(w, 10, 20) : rnd(w, 1, 3); break;
    case OBJ_RUINS: count += first ? rnd(w, 3, 5) : rnd(w, 1, 3); break;
    case OBJ_WATER_ALTAR:
    case OBJ_AIR_ALTAR:
    case OBJ_FIRE_ALTAR:
    case OBJ_EARTH_ALTAR:
    case OBJ_BARROW_MOUNDS: count += rnd(w, 2, 5); break;
    case OBJ_TROLL_BRIDGE:
    case OBJ_CITY_OF_DEAD:
        if (first)
            count = rnd(w, 4, 6);
        else if (t->color != C_NONE)
            count += rnd(w, 1, 3); /* captured: +1-3 a week */
        break;
    case OBJ_DRAGON_CITY:
        if (first)
            count = 2;
        else if (t->color != C_NONE)
            ++count;
        break;
    default:
        return;
    }
    t->m0 = count;
}

static int is_dwelling(unsigned type)
{
    switch (type) {
    case OBJ_AIR_ALTAR: case OBJ_ARCHER_HOUSE: case OBJ_BARROW_MOUNDS: case OBJ_CAVE: case OBJ_CITY_OF_DEAD:
    case OBJ_DESERT_TENT: case OBJ_DRAGON_CITY: case OBJ_DWARF_COTTAGE: case OBJ_EARTH_ALTAR: case OBJ_EXCAVATION:
    case OBJ_FIRE_ALTAR: case OBJ_GOBLIN_HUT: case OBJ_HALFLING_HOLE: case OBJ_PEASANT_HUT: case OBJ_RUINS:
    case OBJ_TREE_CITY: case OBJ_TREE_HOUSE: case OBJ_TROLL_BRIDGE: case OBJ_WAGON_CAMP: case OBJ_WATCH_TOWER:
    case OBJ_WATER_ALTAR:
        return 1;
    default:
        return 0;
    }
}

/* updateObjectInfoTile */
static void update_object_info(World *w, TileMeta *t, unsigned type, int first)
{
    switch (type) {
    case OBJ_MAGIC_GARDEN: /* 5 gems or 500 gold */
        if (rnd(w, 0, 1))
            t->m0 = RS_GEMS + 1, t->m1 = 5;
        else
            t->m0 = RS_GOLD + 1, t->m1 = 500;
        break;
    case OBJ_WATER_WHEEL: /* 500 gold the first week, 1000 later */
        t->m0 = RS_GOLD + 1;
        t->m1 = first ? 500 : 1000;
        break;
    case OBJ_WINDMILL: { /* 2 of a random resource, not wood (nor gold) */
        unsigned r = RS_WOOD;
        while (r == RS_WOOD)
            r = rnd_resource(w, 0);
        t->m0 = r + 1;
        t->m1 = 2;
        break;
    }
    default:
        if (is_dwelling(type))
            update_dwelling(w, t, type, first);
        break;
    }
}

/* setMonsterOnTile's join condition. defined: the map maker set the stack size. */
static void setup_monster(World *w, TileMeta *t, int defined)
{
    unsigned mon = tilestate_monster(w, t->tile, OBJ_MONSTER);
    t->m0 = w->map.tiles[t->tile].quantity; /* randobj.c gave random-sized stacks their count */
    if (!t->m0)
        t->m0 = monster_rnd_size(mon, &w->seed);
    if (mon == MON_GHOST || monster_has(mon, MF_ELEMENTAL))
        t->m2 = JOIN_SKIP;
    else if (defined || (w->week.name == WEEK_MONSTERS && w->week.monster == mon))
        t->m2 = JOIN_MONEY;
    else
        t->m2 = 3 > rnd(w, 1, 10) ? JOIN_FREE : JOIN_MONEY; /* 20% */
}

/* setInitialObjectInfo for one action tile. quantity: the MP2 metadata[0]. */
const uint8_t *tilestate_block(const World *w, int tile, unsigned *size)
{
    unsigned q = w->map.tiles[tile].quantity;
    if (q < 1 || q > (unsigned)w->map.num_blocks)
        return NULL;
    *size = w->map.blocks[q - 1].size;
    return w->map.blob + w->map.blocks[q - 1].offset;
}

unsigned tilestate_barrier_color(const World *w, int tile, unsigned type)
{
    const MapPart *p = mp2_main_part(&w->map, &w->map.tiles[tile]);
    if (!p || p->icn_type != ICN_X_LOC3)
        return 0;
    if (type == OBJ_BARRIER && p->index >= 60 && p->index <= 102)
        return (p->index - 60u) / 6 + 1;
    if (type == OBJ_TRAVELLER_TENT && p->index >= 110 && p->index <= 138)
        return (p->index - 110u) / 4 + 1;
    return 0;
}

/* MapSphinx::validate: a reward, a riddle and an answer. */
static int sphinx_valid(const uint8_t *b, unsigned size)
{
    int k, any = 0;
    if (!b || size < SPHINX_BLOCK_MIN || b[0] != 0 || !b[SPHINX_RIDDLE])
        return 0;
    for (k = 0; k < RS_COUNT; k++)
        any |= b[1 + 4 * k] | b[2 + 4 * k] | b[3 + 4 * k] | b[4 + 4 * k];
    if (!any && !artifact_is_valid((unsigned)(b[29] | b[30] << 8) + 1u))
        return 0;
    for (k = 0; k < b[31] && k < 8; k++)
        if (b[32 + 13 * k])
            return 1;
    return 0;
}

static void setup_tile(World *w, TileMeta *t, int defined_count)
{
    unsigned type = t->type, q = w->map.tiles[t->tile].quantity;
    const MapPart *p;
    static const uint8_t v012[] = { 0, 1, 2 }, v123[] = { 1, 2, 3 }, v1234[] = { 1, 2, 3, 4 };

    t->m0 = t->m1 = t->m2 = 0;
    switch (type) {
    case OBJ_WITCHS_HUT: {
        static const uint8_t skills[12] = { SK_PATHFINDING, SK_ARCHERY, SK_LOGISTICS, SK_SCOUTING, SK_DIPLOMACY, SK_NAVIGATION,
                                            SK_WISDOM, SK_MYSTICISM, SK_LUCK, SK_BALLISTICS, SK_EAGLE_EYE, SK_ESTATES };
        t->m0 = q && q < SK_COUNT ? q : skills[rnd(w, 0, 11)]; /* set by the map maker, else random */
        break;
    }
    case OBJ_EVENT: { /* MapEvent::LoadFromMP2 (no data: an event that never happens) */
        unsigned size;
        const uint8_t *b = tilestate_block(w, t->tile, &size);
        int c;
        if (b && size >= EVENT_BLOCK_MIN && b[0] == 1) {
            for (c = 0; c < 6; c++)
                if (b[43 + c])
                    t->m0 |= 1u << c;
            t->m1 = b[31] != 0;
            t->m2 = b[32] != 0;
        }
        break;
    }
    case OBJ_SPHINX: {
        unsigned size;
        const uint8_t *b = tilestate_block(w, t->tile, &size);
        t->m0 = (uint32_t)sphinx_valid(b, size);
        break;
    }
    case OBJ_BARRIER:
    case OBJ_TRAVELLER_TENT:
        t->m0 = tilestate_barrier_color(w, t->tile, type); /* setBarrierColorOnTile */
        break;
    case OBJ_SHRINE_FIRST_CIRCLE:
    case OBJ_SHRINE_SECOND_CIRCLE:
    case OBJ_SHRINE_THIRD_CIRCLE:
    case OBJ_PYRAMID: {
        unsigned level = type == OBJ_SHRINE_FIRST_CIRCLE ? 1 : type == OBJ_SHRINE_SECOND_CIRCLE ? 2 : type == OBJ_SHRINE_THIRD_CIRCLE ? 3 : 5;
        t->m0 = q && q < ACTTEXT_SPELLS ? q : tilestate_rand_spell(w, level);
        break;
    }
    case OBJ_SKELETON: /* 80% empty, 20% an artifact */
        t->m0 = rnd(w, 1, 100) <= 20 ? tilestate_rand_artifact(w, RT_ART_ALL_NORMAL) : 0;
        break;
    case OBJ_WAGON: { /* 20 empty : 10 artifact : 50 resource */
        static const uint8_t wt[] = { 20, 10, 50 };
        switch (rnd_queue(w, v012, wt, 3)) {
        case 1:
            t->m0 = tilestate_rand_artifact(w, rnd(w, 0, 1) ? RT_ART_TREASURE : RT_ART_MINOR);
            break;
        case 2:
            t->m1 = rnd_resource(w, 0) + 1;
            t->m2 = (uint8_t)rnd(w, 2, 5);
            break;
        default:
            break;
        }
        break;
    }
    case OBJ_ARTIFACT: {
        unsigned art;
        p = part_with_icn(w, t->tile, ICN_OBJNARTI);
        art = p ? (p->index + 1u) / 2 : 0; /* Artifact::getArtifactFromMapSpriteIndex */
        if (!artifact_is_valid(art))
            return;
        if (art == ART_SPELL_SCROLL) {
            unsigned sp = q + 1; /* the MP2 spell id is one less */
            t->m1 = sp < 1 ? 1 : sp > 65 ? 65 : sp;
            t->m2 = ACC_CONTAINS_SPELL;
        } else {
            unsigned cond = rnd(w, 1, 10) < 4 ? rnd(w, 1, 13) : 0; /* 70% no condition */
            t->m2 = (uint8_t)cond;
            if (cond == ACC_PAY_2500_GOLD_AND_3_RESOURCES || cond == ACC_PAY_3000_GOLD_AND_5_RESOURCES)
                t->m1 = rnd_resource(w, 0) + 1;
        }
        t->m0 = art;
        break;
    }
    case OBJ_RESOURCE: {
        unsigned rs = RS_COUNT, count = 0;
        p = part_with_icn(w, t->tile, ICN_OBJNRSRC);
        if (p && (p->index & 1) && p->index <= 13)
            rs = (p->index - 1u) / 2; /* Resource::FromIndexSprite */
        switch (rs) {
        case RS_GOLD: count = 100 * rnd(w, 5, 10); break;
        case RS_WOOD:
        case RS_ORE: count = rnd(w, 5, 10); break;
        case RS_MERCURY:
        case RS_SULFUR:
        case RS_CRYSTAL:
        case RS_GEMS: count = rnd(w, 3, 6); break;
        default: rs = RS_WOOD; count = 0; break; /* broken resource: 0 wood */
        }
        t->m0 = rs + 1;
        t->m1 = count;
        break;
    }
    case OBJ_BARREL:
    case OBJ_CAMPFIRE: /* 4-6 of a resource (not gold) and 100 times that in gold */
        t->m0 = rnd_resource(w, 0) + 1;
        t->m1 = rnd(w, 4, 6);
        break;
    case OBJ_LEAN_TO:
        t->m0 = rnd_resource(w, 0) + 1;
        t->m1 = rnd(w, 1, 4);
        break;
    case OBJ_FLOTSAM:
        switch (rnd(w, 1, 4)) {
        case 1: t->m0 = 10; t->m1 = 500; break; /* wood, gold */
        case 2: t->m0 = 5; t->m1 = 200; break;
        case 3: t->m0 = 5; break;
        default: break;
        }
        break;
    case OBJ_SHIPWRECK_SURVIVOR: {
        static const uint8_t wt[] = { 55, 30, 15 };
        unsigned v = rnd_queue(w, v123, wt, 3);
        t->m0 = tilestate_rand_artifact(w, v == 1 ? RT_ART_TREASURE : v == 2 ? RT_ART_MINOR : RT_ART_MAJOR);
        break;
    }
    case OBJ_TREASURE_CHEST:
        if (!tile_is_water(&w->map, t->tile)) {
            static const uint8_t wt[] = { 31, 32, 32, 5 };
            switch (rnd_queue(w, v1234, wt, 4)) {
            case 1: t->m1 = 2000; break;
            case 2: t->m1 = 1500; break;
            case 3: t->m1 = 1000; break;
            default: t->m0 = tilestate_rand_artifact(w, RT_ART_TREASURE); break;
            }
            break;
        }
        /* A treasure chest on water ("Alteris 2"): fheroes2 turns it into a Sea Chest (also its
         * sprite: TODO). */
        /* fall through */
    case OBJ_SEA_CHEST: {
        static const uint8_t wt[] = { 20, 70, 10 };
        switch (rnd_queue(w, v012, wt, 3)) {
        case 1: t->m1 = 1500; break;
        case 2: t->m0 = tilestate_rand_artifact(w, RT_ART_TREASURE); t->m1 = 1000; break;
        default: break;
        }
        break;
    }
    case OBJ_DERELICT_SHIP:
        t->m0 = RS_GOLD + 1;
        t->m1 = 5000;
        break;
    case OBJ_SHIPWRECK: { /* ShipwreckCaptureCondition: 10 ghosts 1000 gold, 15 / 2000, 25 / 5000, 50 / 2000 + artifact */
        static const uint8_t wt[] = { 40, 30, 20, 10 };
        t->m2 = (uint8_t)rnd_queue(w, v1234, wt, 4);
        t->m1 = t->m2 == 1 ? 1000 : t->m2 == 3 ? 5000 : 2000;
        if (t->m2 == 4)
            t->m0 = tilestate_rand_artifact(w, RT_ART_ALL_NORMAL);
        break;
    }
    case OBJ_GRAVEYARD:
        t->m0 = tilestate_rand_artifact(w, RT_ART_ALL_NORMAL);
        t->m1 = 1000;
        break;
    case OBJ_DAEMON_CAVE: /* DaemonCaveCaptureBonus 1..4 */
        t->m2 = (uint8_t)rnd(w, 1, 4);
        if (t->m2 == 2 || t->m2 == 4)
            t->m1 = 2500;
        else if (t->m2 == 3)
            t->m0 = tilestate_rand_artifact(w, RT_ART_ALL_NORMAL);
        break;
    case OBJ_TREE_OF_KNOWLEDGE: /* 10 gems, 2000 gold or free */
        switch (rnd(w, 1, 3)) {
        case 1: t->m0 = RS_GEMS + 1; t->m1 = 10; break;
        case 2: t->m0 = RS_GOLD + 1; t->m1 = 2000; break;
        default: break;
        }
        break;
    case OBJ_ALCHEMIST_LAB:
        t->m0 = RS_MERCURY + 1;
        t->m1 = (uint32_t)mine_income(RS_MERCURY);
        break;
    case OBJ_SAWMILL:
        t->m0 = RS_WOOD + 1;
        t->m1 = (uint32_t)mine_income(RS_WOOD);
        break;
    case OBJ_MINE: {
        static const uint8_t mine_rs[5] = { RS_ORE, RS_SULFUR, RS_CRYSTAL, RS_GEMS, RS_GOLD };
        p = part_with_icn(w, t->tile, ICN_EXTRAOVR);
        if (p && p->index < 5) {
            t->m0 = mine_rs[p->index] + 1u;
            t->m1 = (uint32_t)mine_income(mine_rs[p->index]);
        }
        /* else a hacked mine: fheroes2 makes it OBJ_NONE (pass.c does for the type) */
        break;
    }
    case OBJ_ABANDONED_MINE:
        t->m0 = rnd(w, 30, 60); /* ghosts, set once */
        break;
    case OBJ_GENIE_LAMP:
        t->m0 = rnd(w, 2, 4); /* genies, set once */
        break;
    case OBJ_MONSTER:
        setup_monster(w, t, defined_count);
        break;
    case OBJ_MAGIC_GARDEN:
    case OBJ_WATER_WHEEL:
    case OBJ_WINDMILL:
        update_object_info(w, t, type, 1);
        break;
    default:
        if (is_dwelling(type))
            update_dwelling(w, t, type, 1);
        break;
    }
}

TileState *tilestate_init(World *w, int pol, const uint8_t *art_status, const uint8_t *mp2, size_t len)
{
    TileState *s;
    int n = w->map.w * w->map.h, i, k, slot;

    tilestate_free(w);
    for (slot = 0; slot < MAX_WORLDS && reg[slot].w; slot++)
        ;
    if (slot == MAX_WORLDS)
        return NULL;
    s = calloc(1, sizeof *s);
    if (!s)
        return NULL;
    s->pol = (uint8_t)(pol != 0);
    for (i = k = 0; i < n; i++)
        if (obj_is_action(type_under(w, i)))
            k++;
    s->meta = calloc((size_t)(k ? k : 1), sizeof(TileMeta));
    if (!s->meta) {
        free(s);
        return NULL;
    }
    reg[slot].w = w;
    reg[slot].s = s;

    if (art_status)
        memcpy(s->art_status, art_status, sizeof s->art_status);
    else
        for (i = 0; i < n; i++) /* the artifacts lying on the map count as chosen */
            if (type_under(w, i) == OBJ_ARTIFACT) {
                const MapPart *p = part_with_icn(w, i, ICN_OBJNARTI);
                unsigned art = p ? (p->index + 1u) / 2 : 0;
                if (art < RT_ARTIFACTS)
                    s->art_status[art] |= 2;
            }

    for (i = 0; i < n; i++) {
        unsigned type = type_under(w, i);
        TileMeta *t;
        int defined = 0;
        if (!obj_is_action(type))
            continue;
        t = &s->meta[s->n++];
        t->tile = i;
        t->type = (uint16_t)type;
        t->color = C_NONE;
        if (type == OBJ_CASTLE) {
            int c = castle_find_entrance(w->castles, w->ncastles, type, i % w->map.w, i / w->map.w);
            if (c >= 0)
                t->color = w->castles[c].color;
        }
        if (type == OBJ_MONSTER && mp2 && len >= 428 + (size_t)(i + 1) * 20) {
            const uint8_t *mt = mp2 + 428 + (size_t)i * 20;
            defined = (((mt[5] << 8) + mt[4]) >> 3) != 0;
        }
        setup_tile(w, t, defined);
        if (type == OBJ_LIGHTHOUSE && s->nlight < 32)
            s->light[s->nlight++] = i;
    }
    return s;
}

/* ---- visits ---- */

static int is_day_life(unsigned type) /* MP2::isDayLife */
{
    return type == OBJ_MAGIC_WELL;
}

static int is_week_life(unsigned type) /* MP2::isWeekLife */
{
    switch (type) {
    case OBJ_ARTESIAN_SPRING: case OBJ_MAGIC_GARDEN: case OBJ_STABLES: case OBJ_WATER_WHEEL: case OBJ_WINDMILL:
    case OBJ_HERO:
        return 1;
    default:
        return is_dwelling(type);
    }
}

static int is_battle_life(unsigned type) /* MP2::isBattleLife */
{
    switch (type) {
    case OBJ_FAERIE_RING: case OBJ_FOUNTAIN: case OBJ_IDOL: case OBJ_PYRAMID: case OBJ_BUOY: case OBJ_DERELICT_SHIP:
    case OBJ_GRAVEYARD: case OBJ_MERMAID: case OBJ_OASIS: case OBJ_SHIPWRECK: case OBJ_TEMPLE: case OBJ_WATERING_HOLE:
    case OBJ_BLACK_CAT:
        return 1;
    default:
        return 0;
    }
}

static VisitList *visits(const World *w, int hero, int global)
{
    TileState *s = tilestate_of(w);
    const Hero *h;
    if (!s || hero < 0 || hero >= w->nheroes)
        return NULL;
    h = &w->heroes[hero];
    if (global)
        return h->color < 6 ? &s->kingdom_visits[h->color] : NULL;
    return h->st.id < HERO_COUNT ? &s->hero_visits[h->st.id] : NULL;
}

static int list_has(const VisitList *l, int tile, unsigned type)
{
    int i;
    for (i = 0; l && i < l->n; i++)
        if (l->v[i].tile == tile && l->v[i].type == type)
            return 1;
    return 0;
}

static void list_add(VisitList *l, int tile, unsigned type)
{
    if (!l || list_has(l, tile, type) || type == OBJ_NONE)
        return;
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 16;
        Visit *v = realloc(l->v, (size_t)cap * sizeof *v);
        if (!v)
            return;
        l->v = v;
        l->cap = cap;
    }
    l->v[l->n].tile = tile;
    l->v[l->n].type = (uint16_t)type;
    l->n++;
}

static void list_remove_if(VisitList *l, int (*pred)(unsigned))
{
    int i, n = 0;
    for (i = 0; i < l->n; i++)
        if (!pred(l->v[i].type))
            l->v[n++] = l->v[i];
    l->n = n;
}

static void mark(World *w, VisitList *l, int tile, unsigned type)
{
    const MapPart *mp = main_part(w, tile);
    uint32_t uid = mp ? mp->uid : 0;
    int x0 = tile % w->map.w, y0 = tile / w->map.w, dx, dy;
    if (!l || !obj_is_action(type))
        return;
    list_add(l, tile, type);
    /* An object can be bigger than one tile: mark its other tiles too
     * (Maps::maxActionGroundObjectDimensions - 1 = 3 around). */
    for (dy = -3; dy <= 3; dy++)
        for (dx = -3; dx <= 3; dx++) {
            int x = x0 + dx, y = y0 + dy, j;
            const MapPart *p;
            if ((!dx && !dy) || x < 0 || y < 0 || x >= w->map.w || y >= w->map.h)
                continue;
            j = y * w->map.w + x;
            p = main_part(w, j);
            if (type_under(w, j) == type && p && p->uid == uid)
                list_add(l, j, type);
        }
}

void visit_set(World *w, int hero, int tile, unsigned type, int global)
{
    mark(w, visits(w, hero, global), tile, type);
}

void visit_set_allies(World *w, int hero, int tile, unsigned type)
{
    TileState *s = tilestate_of(w);
    int c;
    if (!s || hero < 0 || hero >= w->nheroes)
        return;
    for (c = 0; c < 6; c++)
        if (world_friends(w, w->heroes[hero].color, (unsigned)c))
            mark(w, &s->kingdom_visits[c], tile, type);
}

int visit_is(const World *w, int hero, int tile, unsigned type, int global)
{
    const VisitList *l = visits(w, hero, global);
    if (!l)
        return 0;
    if (global) { /* Kingdom::isVisited: the first entry for the tile decides */
        int i;
        for (i = l->n - 1; i >= 0; i--)
            if (l->v[i].tile == tile)
                return l->v[i].type == type;
        return 0;
    }
    return list_has(l, tile, type);
}

int visit_type(const World *w, int hero, unsigned type, int global)
{
    const VisitList *l = visits(w, hero, global);
    int i;
    for (i = 0; l && i < l->n; i++)
        if (l->v[i].type == type)
            return 1;
    return 0;
}

int visit_any_kingdom(const World *w, int tile, unsigned type)
{
    TileState *s = tilestate_of(w);
    int c;
    for (c = 0; s && c < 6; c++)
        if (w->kingdoms[c].playing && list_has(&s->kingdom_visits[c], tile, type))
            return 1;
    return 0;
}

void visit_after_battle(World *w, int hero)
{
    VisitList *l = visits(w, hero, 0);
    if (l)
        list_remove_if(l, is_battle_life);
}

/* ---- new day / week ---- */

void tilestate_new_day(World *w)
{
    TileState *s = tilestate_of(w);
    int k;
    if (!s)
        return;
    for (k = 0; k < HERO_COUNT; k++)
        list_remove_if(&s->hero_visits[k], is_day_life);
    for (k = 0; k < 6; k++)
        list_remove_if(&s->kingdom_visits[k], is_day_life);
}

/* updateMonstersOnTile */
static void grow_monsters(World *w, TileMeta *t)
{
    uint32_t before = t->m0, growth;
    if (before == 0 || before >= MONSTER_LIMIT)
        return;
    growth = before / 7 + (rnd(w, 1, 7) <= before % 7 ? 1 : 0);
    if (growth > MONSTER_LIMIT - before)
        growth = MONSTER_LIMIT - before;
    t->m0 = before + growth;
}

void tilestate_new_week(World *w, unsigned week)
{
    TileState *s = tilestate_of(w);
    int k;
    if (!s)
        return;
    if (week > 1)
        for (k = 0; k < s->n; k++) {
            TileMeta *t = &s->meta[k];
            unsigned type = type_under(w, t->tile);
            if (type != t->type)
                continue; /* the object has gone or changed */
            if (is_week_life(type))
                update_object_info(w, t, type, 0);
            else if (w->types[t->tile] == OBJ_MONSTER)
                grow_monsters(w, t);
        }
    for (k = 0; k < HERO_COUNT; k++)
        list_remove_if(&s->hero_visits[k], is_week_life);
    for (k = 0; k < 6; k++)
        list_remove_if(&s->kingdom_visits[k], is_week_life);
}
