/* The right-click information of the adventure map: see qinfo.h. Function names in comments are
 * fheroes2's (dialog/dialog_quickinfo.cpp unless noted). */
#include "qinfo.h"

#include <stdio.h>
#include <string.h>

#include "action.h"
#include "advmap.h"
#include "advspell.h"
#include "acttext.h"
#include "ground.h"
#include "heroinfo.h"
#include "kingdom.h"
#include "monster.h"
#include "objinfo.h"
#include "tilestate.h"

#define ICN_X_LOC3_TYPE 63

static const char *const resource_names[RS_COUNT] = { "Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold" };
/* fheroes2::getBarrierColorName / getTentColorName (BarrierColor 1..8) */
static const char *const barrier_names[9] = { "None", "Aqua", "Blue", "Brown", "Gold", "Green", "Orange", "Purple", "Red" };

/* ---------------------------------------------------------------- small helpers */

static void cat(char *out, int n, const char *s)
{
    size_t l = strlen(out);
    if ((int)l < n - 1)
        snprintf(out + l, (size_t)n - l, "%s", s);
}

static void lower_cat(char *out, int n, const char *s) /* StringReplaceWithLowercase */
{
    size_t l = strlen(out);
    for (; *s && (int)l < n - 1; s++, l++)
        out[l] = (char)(*s >= 'A' && *s <= 'Z' ? *s - 'A' + 'a' : *s);
    out[l] = 0;
}

static void num_cat(char *out, int n, uint32_t v)
{
    char b[16];
    snprintf(b, sizeof b, "%lu", (unsigned long)v);
    cat(out, n, b);
}

/* Tile::getMainObjectType( false ): the object under a hero, not the hero. */
static unsigned type_of(const World *w, int tile)
{
    unsigned t = w->types[tile];
    if (t == OBJ_HERO && w->hero_at[tile] > 0)
        return w->heroes[w->hero_at[tile] - 1].under;
    return t;
}

static int is_friend(const World *w, uint8_t a, uint8_t b) /* ColorBase::isFriends */
{
    return a < 6 && b < 6 && (a == b || (w->cond.friends[a] & (1u << b)) != 0);
}

static const char *object_name(unsigned type) /* MP2::StringObject */
{
    const char *s;
    switch (type) { /* the types past 255 (acttext.h has 0..255) */
    case OBJ_SWAMPY_LAKE:
    case OBJ_ACTION_SWAMPY_LAKE: return "Swampy Lake";
    case OBJ_FROZEN_LAKE:
    case OBJ_ACTION_FROZEN_LAKE: return "Frozen Lake";
    case OBJ_NON_ACTION_BLACK_CAT:
    case OBJ_BLACK_CAT: return "Black Cat";
    case OBJ_NON_ACTION_BARREL:
    case OBJ_BARREL: return "Barrel";
    default: break;
    }
    s = action_object_name(type);
    return s && *s ? s : "Unknown";
}

/* Kingdom::isVisited( tile ): the kingdom's entry for the tile (its first) has the tile's type. */
static int kingdom_visited_tile(const World *w, uint8_t color, int tile, unsigned type)
{
    const TileState *s = tilestate_of(w);
    int i;
    if (!s || color >= 6)
        return 0;
    for (i = s->kingdom_visits[color].n - 1; i >= 0; i--)
        if (s->kingdom_visits[color].v[i].tile == tile)
            return s->kingdom_visits[color].v[i].type == type;
    return 0;
}

static int kingdom_visited_type(const World *w, uint8_t color, unsigned type) /* Kingdom::isVisited( type ) */
{
    const TileState *s = tilestate_of(w);
    int i;
    if (!s || color >= 6)
        return 0;
    for (i = 0; i < s->kingdom_visits[color].n; i++)
        if (s->kingdom_visits[color].v[i].type == type)
            return 1;
    return 0;
}

static int dist_straight(const World *w, int a, int b) /* Maps::GetStraightLineDistance */
{
    int dx = a % w->map.w - b % w->map.w, dy = a / w->map.w - b / w->map.w;
    if (dx < 0)
        dx = -dx;
    if (dy < 0)
        dy = -dy;
    return dx > dy ? dx : dy;
}

int qinfo_crystal_ball(const World *w, uint8_t viewer, int tile)
{
    int i;
    for (i = 0; i < w->nheroes; i++) {
        const Hero *h = &w->heroes[i];
        if (h->gone || h->color != viewer || !herostats_has_artifact(&h->st, ART_CRYSTAL_BALL))
            continue;
        if (dist_straight(w, world_index(w, h->x, h->y), tile) <= VISIONS_DISTANCE)
            return 1;
    }
    return 0;
}

unsigned qinfo_thieves_guilds(const World *w, uint8_t viewer)
{
    unsigned n = 0;
    int i;
    for (i = 0; i < w->ncastles; i++)
        if (w->castles[i].color == viewer && castle_is_built(&w->castles[i], BUILD_THIEVESGUILD))
            n++;
    return n;
}

int qinfo_hero_full(const World *w, uint8_t viewer, int hero)
{
    const Hero *h = &w->heroes[hero];
    const AdvState *a = advmap_of(w);
    if (h->color >= 6 || is_friend(w, h->color, viewer))
        return 1;
    if (a && viewer < 6 && (a->modes[viewer] & KM_IDENTIFYHERO))
        return 1;
    return qinfo_crystal_ball(w, viewer, world_index(w, h->x, h->y));
}

int qinfo_castle_detailed(const World *w, uint8_t viewer, int castle)
{
    const Castle *c = &w->castles[castle];
    return is_friend(w, c->color, viewer) || qinfo_crystal_ball(w, viewer, world_index(w, c->x, c->y));
}

const char *qinfo_size_string(uint32_t count)
{
    if (count >= 1000) return "Legion";
    if (count >= 500) return "Zounds";
    if (count >= 250) return "Swarm";
    if (count >= 100) return "Throng";
    if (count >= 50) return "Horde";
    if (count >= 20) return "Lots";
    if (count >= 10) return "Pack";
    if (count >= 5) return "Several";
    return "Few";
}

/* Army::TroopSizeString: "A few\n%{monster}" ..., the plural lower case. */
static void troop_size_cat(char *out, int n, uint32_t count, unsigned mon)
{
    static const char *const pre[9] = { "A few\n", "Several\n", "A pack of\n", "Lots of\n", "A horde of\n",
                                        "A throng of\n", "A swarm of\n", "Zounds...\n", "A legion of\n" };
    int k = count >= 1000 ? 8 : count >= 500 ? 7 : count >= 250 ? 6 : count >= 100 ? 5 : count >= 50 ? 4 : count >= 20 ? 3 : count >= 10 ? 2 : count >= 5 ? 1 : 0;
    cat(out, n, pre[k]);
    lower_cat(out, n, monster_info(mon)->plural);
}

void qinfo_count_text(uint32_t count, int detailed, int abbreviate, int garrison, unsigned guilds, char *out, int n)
{
    if (detailed || !garrison) {
        if (!detailed)
            snprintf(out, (size_t)n, "%s", qinfo_size_string(count));
        else if (abbreviate && count >= 1000000)
            snprintf(out, (size_t)n, "%luM", (unsigned long)(count / 1000000));
        else if (abbreviate && count >= 1000)
            snprintf(out, (size_t)n, "%luK", (unsigned long)(count / 1000));
        else
            snprintf(out, (size_t)n, "%lu", (unsigned long)count);
    } else
        snprintf(out, (size_t)n, "%s", guilds == 1 ? "???" : qinfo_size_string(count));
}

/* ---------------------------------------------------------------- the main tile */

static int has_uid(const World *w, int tile, uint32_t uid)
{
    const MapTile *t = &w->map.tiles[tile];
    int k;
    for (k = 0; k < t->num_parts; k++)
        if (w->map.parts[t->first_part + k].uid == uid)
            return 1;
    return 0;
}

int qinfo_main_tile(const World *w, int tile)
{
    unsigned ot = type_of(w, tile), corr = obj_base_action_type(ot);
    int x, y, mw = w->map.w, n = w->map.w * w->map.h;
    if (corr == ot)
        return tile;
    for (y = 3; y >= -1; y--)
        for (x = -3; x <= 3; x++) {
            int j = tile + y * mw + x;
            const MapPart *p;
            if (j < 0 || j >= n || type_of(w, j) != corr)
                continue;
            p = mp2_main_part(&w->map, &w->map.tiles[j]);
            if (p && p->uid && has_uid(w, tile, p->uid))
                return j;
        }
    return -1;
}

/* ---------------------------------------------------------------- getQuickInfoText */

/* getMineIncomeString */
static void mine_income_cat(char *out, int n, int rs)
{
    int32_t v = rs >= 0 && rs < RS_COUNT ? mine_income(rs) : 0;
    char b[20];
    if (!v)
        return;
    snprintf(b, sizeof b, " (%c%ld)", v > 0 ? '+' : '-', (long)(v < 0 ? -v : v));
    cat(out, n, b);
}

static int mine_resource(const World *w, int tile, unsigned type) /* getDailyIncomeObjectResources */
{
    const TileMeta *t = tilestate_get(w, tile);
    if (type == OBJ_SAWMILL)
        return RS_WOOD;
    if (type == OBJ_ALCHEMIST_LAB)
        return RS_MERCURY;
    return t && t->m0 >= 1 && t->m0 <= RS_COUNT ? (int)t->m0 - 1 : -1;
}

static void mine_info(const World *w, int tile, int owned, char *out, int n) /* showMineInfo */
{
    static const char *const names[RS_COUNT] = { "Mine", "Mine", "Ore Mine", "Sulfur Mine", "Crystal Mine", "Gems Mine", "Gold Mine" };
    int rs = mine_resource(w, tile, OBJ_MINE);
    snprintf(out, (size_t)n, "%s", rs >= 0 ? names[rs] : "Mine"); /* Maps::GetMineName */
    if (owned)
        mine_income_cat(out, n, rs);
}

/* getTroopFromTile: the captured object's troop (a mine's guardians) or the monster and count. */
static int troop_of(const World *w, int tile, unsigned type, unsigned *mon, uint32_t *count)
{
    const TileMeta *t;
    *mon = MON_UNKNOWN, *count = 0;
    if (obj_is_capture(type)) {
        const AdvGuard *g = type == OBJ_MINE ? advmap_guard(w, tile) : NULL;
        if (g && g->count)
            *mon = advmap_guard_monster(g->spell), *count = g->count;
    } else if ((t = tilestate_get(w, tile)) != NULL) {
        *mon = tilestate_monster(w, tile, type);
        *count = t->m0;
    }
    return monster_is_valid(*mon) && *count > 0; /* Troop::isValid */
}

static int capture_protected(const World *w, int tile, unsigned type) /* isCaptureObjectProtected */
{
    unsigned mon;
    uint32_t count;
    if (!obj_is_capture(type))
        return 0;
    if (type == OBJ_CASTLE) {
        int c = castle_find(w->castles, w->ncastles, tile % w->map.w, tile / w->map.w);
        return c >= 0 && !army_is_empty(&w->castles[c].army);
    }
    return troop_of(w, tile, type, &mon, &count);
}

static void guardians_info(const World *w, int tile, unsigned type, int owned, char *out, int n) /* showGuardiansInfo */
{
    unsigned mon;
    uint32_t count;
    if (type == OBJ_MINE)
        mine_info(w, tile, owned, out, n);
    else
        snprintf(out, (size_t)n, "%s", object_name(type));
    if (!troop_of(w, tile, type, &mon, &count))
        return;
    cat(out, n, "\n\n");
    if (owned) {
        cat(out, n, "guarded by ");
        num_cat(out, n, count);
        cat(out, n, " ");
        lower_cat(out, n, count == 1 ? monster_info(mon)->name : monster_info(mon)->plural);
    } else {
        char b[64];
        b[0] = 0;
        cat(out, n, "guarded by ");
        troop_size_cat(b, sizeof b, count, mon);
        lower_cat(out, n, b);
    }
}

static void monster_text(const World *w, int tile, int exact, char *out, int n) /* showMonsterInfo */
{
    const TileMeta *t = tilestate_get(w, tile);
    unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
    uint32_t count = t ? t->m0 : 0;
    out[0] = 0;
    if (exact) {
        num_cat(out, n, count);
        cat(out, n, " ");
        lower_cat(out, n, count == 1 ? monster_info(mon)->name : monster_info(mon)->plural);
    } else
        troop_size_cat(out, n, count, mon);
}

static void ground_text(const World *w, int focus, int tile, unsigned type, char *out, int n) /* showGroundInfo */
{
    static const struct {
        unsigned g;
        const char *s;
    } grounds[9] = { { G_DESERT, "Desert" }, { G_SNOW, "Snow" }, { G_SWAMP, "Swamp" }, { G_WASTELAND, "Wasteland" }, { G_BEACH, "Beach" },
                     { G_LAVA, "Lava" },     { G_DIRT, "Dirt" }, { G_GRASS, "Grass" }, { G_WATER, "Ocean" } };
    int road = tile_has_road(&w->map, tile), k;
    const AdvState *a = advmap_of(w);
    if (type == OBJ_COAST)
        snprintf(out, (size_t)n, "%s", object_name(type));
    else if (road)
        snprintf(out, (size_t)n, "Road");
    else {
        unsigned g = ground_of_terrain(w->map.tiles[tile].terrain);
        snprintf(out, (size_t)n, "Unknown");
        for (k = 0; k < 9; k++)
            if (grounds[k].g == g)
                snprintf(out, (size_t)n, "%s", grounds[k].s);
    }
    cat(out, n, "\n\n");
    cat(out, n, advmap_tile_diggable(w, tile) || (a && a->ultimate_tile == tile) ? "(digging ok)" : "(no digging)");
    if (focus >= 0) {
        unsigned cost = road ? GROUND_ROAD_PENALTY : ground_tile_penalty(&w->map, tile, herostats_skill_level(&w->heroes[focus].st, SK_PATHFINDING));
        if (cost > 0) {
            cat(out, n, "\npenalty: ");
            num_cat(out, n, cost);
        }
    }
}

static unsigned barrier_color(const World *w, int tile, unsigned type) /* getColorFromBarrierSprite / ...TravellerTentSprite */
{
    const MapPart *p = mp2_main_part(&w->map, &w->map.tiles[tile]);
    if (!p || p->icn_type != ICN_X_LOC3_TYPE)
        return 0;
    if (type == OBJ_BARRIER && p->index >= 60 && p->index <= 102)
        return (p->index - 60u) / 6 + 1;
    if (type == OBJ_TRAVELLER_TENT && p->index >= 110 && p->index <= 138)
        return (p->index - 110u) / 4 + 1;
    return 0;
}

static void visit_text(const char *name, int visited, char *out, int n) /* showObjectVisitInfo */
{
    snprintf(out, (size_t)n, "%s\n\n%s", name, visited ? "(already visited)" : "(not visited)");
}

static void quick_info_text(World *w, uint8_t viewer, int focus, int tile, char *out, int n)
{
    unsigned type = type_of(w, tile);
    const TileMeta *t = tilestate_get(w, tile);
    const Hero *fh = focus >= 0 ? &w->heroes[focus] : NULL;
    int owned = viewer < 6 && action_owner(w, tile) == viewer;

    if (type == OBJ_ABANDONED_MINE || capture_protected(w, tile, type)) {
        guardians_info(w, tile, type, owned, out, n);
        return;
    }
    switch (type) {
    case OBJ_MONSTER: {
        int cb = qinfo_crystal_ball(w, viewer, tile);
        if (cb)
            advmap_vision_add(w, viewer, tile);
        monster_text(w, tile, cb || advmap_vision_has(w, viewer, tile), out, n);
        return;
    }
    case OBJ_COAST:
    case OBJ_EVENT:
    case OBJ_NONE:
        ground_text(w, focus, tile, type, out, n);
        return;
    case OBJ_ARTESIAN_SPRING:
    case OBJ_DAEMON_CAVE:
    case OBJ_DERELICT_SHIP:
    case OBJ_GRAVEYARD:
    case OBJ_LEAN_TO:
    case OBJ_MAGIC_GARDEN:
    case OBJ_OBELISK:
    case OBJ_PYRAMID:
    case OBJ_SHIPWRECK:
    case OBJ_SKELETON:
    case OBJ_SPHINX:
    case OBJ_WAGON:
    case OBJ_WATER_WHEEL:
    case OBJ_WINDMILL:
        visit_text(object_name(type), kingdom_visited_tile(w, viewer, tile, type), out, n);
        return;
    case OBJ_MAGELLANS_MAPS:
        visit_text(object_name(type), kingdom_visited_type(w, viewer, type), out, n);
        return;
    case OBJ_RESOURCE:
        snprintf(out, (size_t)n, "%s", t && t->m0 >= 1 && t->m0 <= RS_COUNT ? resource_names[t->m0 - 1] : "Unknown");
        return;
    case OBJ_MINE:
        mine_info(w, tile, owned, out, n);
        return;
    case OBJ_ALCHEMIST_LAB:
    case OBJ_SAWMILL:
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (owned)
            mine_income_cat(out, n, mine_resource(w, tile, type));
        return;
    case OBJ_ARCHER_HOUSE: /* join army */
    case OBJ_CAVE:
    case OBJ_DWARF_COTTAGE:
    case OBJ_EXCAVATION:
    case OBJ_GOBLIN_HUT:
    case OBJ_HALFLING_HOLE:
    case OBJ_PEASANT_HUT:
    case OBJ_TREE_HOUSE:
    case OBJ_WATCH_TOWER:
    case OBJ_DESERT_TENT: /* recruit army */
    case OBJ_RUINS:
    case OBJ_TREE_CITY:
    case OBJ_WAGON_CAMP:
    case OBJ_AIR_ALTAR: /* battle and recruit army */
    case OBJ_BARROW_MOUNDS:
    case OBJ_CITY_OF_DEAD:
    case OBJ_DRAGON_CITY:
    case OBJ_EARTH_ALTAR:
    case OBJ_FIRE_ALTAR:
    case OBJ_TROLL_BRIDGE:
    case OBJ_WATER_ALTAR: { /* showDwellingInfo */
        unsigned mon;
        uint32_t count;
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (kingdom_visited_tile(w, viewer, tile, type)) {
            cat(out, n, "\n\n");
            if (troop_of(w, tile, type, &mon, &count)) {
                cat(out, n, "(available: ");
                num_cat(out, n, count);
                cat(out, n, ")");
            } else
                cat(out, n, "(empty)");
        }
        return;
    }
    case OBJ_FORT: /* showLocalVisitTileInfo */
    case OBJ_GAZEBO:
    case OBJ_MERCENARY_CAMP:
    case OBJ_STANDING_STONES:
    case OBJ_WITCH_DOCTORS_HUT:
    case OBJ_XANADU:
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (fh)
            cat(out, n, visit_is(w, focus, tile, type, 0) ? "\n\n(already visited)" : "\n\n(not visited)");
        return;
    case OBJ_ARENA: /* showLocalVisitObjectInfo */
    case OBJ_BLACK_CAT:
    case OBJ_BUOY:
    case OBJ_FAERIE_RING:
    case OBJ_FOUNTAIN:
    case OBJ_IDOL:
    case OBJ_MAGIC_WELL:
    case OBJ_MERMAID:
    case OBJ_OASIS:
    case OBJ_SIRENS:
    case OBJ_STABLES:
    case OBJ_TEMPLE:
    case OBJ_WATERING_HOLE:
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (fh)
            cat(out, n, visit_type(w, focus, type, 0) ? "\n\n(already visited)" : "\n\n(not visited)");
        return;
    case OBJ_SHRINE_FIRST_CIRCLE: /* showShrineInfo */
    case OBJ_SHRINE_SECOND_CIRCLE:
    case OBJ_SHRINE_THIRD_CIRCLE:
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (kingdom_visited_tile(w, viewer, tile, type) && t && t->m0 < ACTTEXT_SPELLS) {
            unsigned sp = t->m0;
            cat(out, n, "\n\n(");
            cat(out, n, acttext_spell[sp] ? acttext_spell[sp] : "");
            cat(out, n, ")");
            if (fh && (fh->st.spells[sp / 32] >> (sp % 32) & 1))
                cat(out, n, "\n(already learned)");
        }
        return;
    case OBJ_WITCHS_HUT: /* showWitchHutInfo */
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (kingdom_visited_tile(w, viewer, tile, type) && t) {
            int k, free_slot = 0;
            cat(out, n, "\n\n(");
            cat(out, n, skill_string(t->m0));
            cat(out, n, ")");
            if (fh) {
                for (k = 0; k < HERO_SEC_SKILLS; k++)
                    free_slot |= fh->st.sec_skill[k] == SK_NONE || fh->st.sec_level[k] == 0;
                if (herostats_skill_level(&fh->st, t->m0))
                    cat(out, n, "\n(already knows this skill)");
                else if (!free_slot)
                    cat(out, n, "\n(already has max skills)");
            }
        }
        return;
    case OBJ_BARRIER: { /* showBarrierInfo */
        unsigned c = barrier_color(w, tile, type);
        snprintf(out, (size_t)n, "%s Barrier", barrier_names[c]);
        if (viewer < 6 && (w->kingdoms[viewer].visited_tents & (1u << c)))
            cat(out, n, "\n\n(tent visited)");
        return;
    }
    case OBJ_TRAVELLER_TENT: { /* showTentInfo */
        unsigned c = barrier_color(w, tile, type);
        snprintf(out, (size_t)n, "%s Tent", barrier_names[c]);
        if (viewer < 6 && (w->kingdoms[viewer].visited_tents & (1u << c)))
            cat(out, n, "\n\n(already visited)");
        return;
    }
    case OBJ_TREE_OF_KNOWLEDGE: /* showTreeOfKnowledgeInfo */
        snprintf(out, (size_t)n, "%s", object_name(type));
        if (kingdom_visited_tile(w, viewer, tile, type)) {
            cat(out, n, "\n\n(");
            if (!t || !t->m0 || t->m0 > RS_COUNT)
                cat(out, n, "free");
            else {
                num_cat(out, n, t->m1);
                cat(out, n, " ");
                lower_cat(out, n, resource_names[t->m0 - 1]);
            }
            cat(out, n, ")");
            if (fh)
                cat(out, n, visit_is(w, focus, tile, type, 0) ? "\n(already claimed)" : "\n(not claimed)");
        } else if (fh)
            cat(out, n, visit_is(w, focus, tile, type, 0) ? "\n\n(already claimed)" : "\n\n(not claimed)");
        return;
    default:
        snprintf(out, (size_t)n, "%s", object_name(type));
        return;
    }
}

void qinfo_tile_text(World *w, const Fog *fog, uint8_t viewer, int focus, int tile, char *out, int n)
{
    int mt;
    if (viewer < 6 && fog && fog->bits && fog_is(fog, tile, viewer)) {
        snprintf(out, (size_t)n, "Uncharted Territory");
        return;
    }
    mt = qinfo_main_tile(w, tile);
    quick_info_text(w, viewer, focus, mt >= 0 ? mt : tile, out, n);
}

void qinfo_map(World *w, const Fog *fog, uint8_t viewer, int focus, int tile, QInfo *q)
{
    unsigned t = w->types[tile];
    memset(q, 0, sizeof *q);
    q->kind = QI_TILE;
    q->index = -1;
    q->tile = tile;
    if (!(viewer < 6 && fog && fog->bits && fog_is(fog, tile, viewer))) {
        if (t == OBJ_CASTLE || t == OBJ_NON_ACTION_CASTLE) {
            int c = castle_find(w->castles, w->ncastles, tile % w->map.w, tile / w->map.w);
            if (c >= 0) {
                q->kind = QI_CASTLE, q->index = c;
                return;
            }
        } else if (t == OBJ_HERO && w->hero_at[tile] > 0) {
            q->kind = QI_HERO, q->index = w->hero_at[tile] - 1;
            return;
        }
    }
    qinfo_tile_text(w, fog, viewer, focus, tile, q->text, sizeof q->text);
}
