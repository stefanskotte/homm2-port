/* advtest: the adventure map rules of advmap.c and advspell.c on original maps (host test tool).
 *
 *   advtest [-s seed] [-v] MAPFILE...
 *
 * For each map the first hero of a playing colour (its kingdom human) is put through what the
 * map offers:
 *  - boats: next to a boat it boards it (action_stay_in_front, action_visit: AE_BOARD_BOAT, the
 *    boat's part gone, the hero on the water, no points left), gets the water's movement points,
 *    finds a route on the water, goes ashore at a coast (AE_DISEMBARK: the boat back on its tile,
 *    in the hero's colour, facing the way it went) and boards it again;
 *  - a shipyard: a castle by the sea gets one and buys a boat (castle_buy_boat: OBJ_BOAT, the
 *    castle's colour);
 *  - the spells, each with CanCastSpell's refusals where the map gives one: the view spells,
 *    Identify Hero (once a day), Summon Boat (the boat moves next to the hero), Dimension Door,
 *    Town Gate, Town Portal (the hero arrives at the castle, spell and movement points spent),
 *    Visions (the monsters in reach and their dialogs), Haunt and Set Guardian on a mine (the
 *    guards, a battle for another colour's hero visiting it, the spell points);
 *  - the Hut of the Magi (the Eyes' event once a kingdom), the Eye of the Magi, Magellan's Maps
 *    (bought for 1000 gold once);
 *  - the obelisks: visiting k of n opens k * 48 / n pieces, the outer zone first;
 *  - digging: refusals, a hole on an empty tile, the Ultimate Artifact on its tile;
 *  - the new day gives spell points back (1 + Mysticism, all of them in a town with a guild);
 *  - the state survives a save and a load (save_write_mem, save_read: the same advmap state).
 * Prints a line per part and map and "FAIL ..." for each failed check; exit status 1 if any
 * failed. The output does not depend on timing.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -Isrc/game -o build/host/advtest src/game/tools/advtest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "action.h"
#include "advmap.h"
#include "advspell.h"
#include "battle.h"
#include "castle.h"
#include "fog.h"
#include "heroinfo.h"
#include "mageguild.h"
#include "monster.h"
#include "objinfo.h"
#include "pass.h"
#include "path.h"
#include "save.h"
#include "tilestate.h"
#include "townrules.h"

static int fails, verbose;
static const char *map_name;

#define CHECK(c, ...)                                                                                                            \
    do {                                                                                                                         \
        if (!(c)) {                                                                                                              \
            fails++;                                                                                                             \
            printf("FAIL %s: ", map_name);                                                                                       \
            printf(__VA_ARGS__);                                                                                                 \
            printf("\n");                                                                                                        \
        }                                                                                                                        \
    } while (0)

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n > 3 && (path[n - 2] == 'x' || path[n - 2] == 'X');
}

static const uint16_t dirs[8] = { D_TOP_LEFT, D_TOP, D_TOP_RIGHT, D_RIGHT, D_BOTTOM_RIGHT, D_BOTTOM, D_BOTTOM_LEFT, D_LEFT };

static int step(const World *w, int t, unsigned d)
{
    return dir_neighbour(&w->map, t, d);
}

/* The tile's boat part: a BOAT32 sprite, or the MP2 file's boat (OBJNWAT2 23) of the map's own. */
static int boat_part(const World *w, int t, unsigned *index)
{
    const MapPart *p = mp2_main_part(&w->map, &w->map.tiles[t]);
    if (!p || !(p->icn_type == ICN_BOAT32 || (p->icn_type == 40 && p->index == 23)))
        return 0;
    if (index)
        *index = p->icn_type == ICN_BOAT32 ? p->index : 18;
    return 1;
}

/* A free land tile to put a hero on (nothing there, passable). */
static int free_land(const World *w, int t)
{
    return t >= 0 && !tile_is_water(&w->map, t) && w->types[t] < 128 && w->hero_at[t] == 0 && (w->pass[t] & D_CENTER) &&
           w->types[t] != OBJ_EVENT;
}

static void give_spell(Hero *h, unsigned sp)
{
    if (!herostats_has_spell_book(&h->st))
        herostats_add_artifact(&h->st, ART_MAGIC_BOOK);
    h->st.spells[sp / 32] |= 1u << (sp % 32);
    h->st.knowledge = 30;
    h->st.spell_points = 300;
}

static void full_points(World *w, int i)
{
    w->heroes[i].move_points = world_max_move_points(w, &w->heroes[i]);
}

/* ---------------------------------------------------------------- boats */

static void test_boats(World *w, int hi)
{
    static ActionResult r;
    static Pathfinder pf;
    Hero *h = &w->heroes[hi];
    int n = w->map.w * w->map.h, b, k, land = -1, coast = -1, water = -1, steps = 0;
    unsigned idx = 0;
    /* a boat with a free land tile next to it from which it can be entered */
    for (b = 0; b < n && land < 0; b++) {
        if (w->types[b] != OBJ_BOAT)
            continue;
        for (k = 0; k < 8 && land < 0; k++) {
            int l = step(w, b, dirs[k]);
            if (free_land(w, l) && pass_can_move_ex(&w->map, w->pass, w->types, l, dir_reflect(dirs[k]), C_NONE))
                land = l;
        }
    }
    if (land < 0) {
        if (verbose)
            printf("  boats: no boat to board\n");
        return;
    }
    b--;
    advmap_move_hero(w, hi, land);
    full_points(w, hi);
    CHECK(action_stay_in_front(w, hi, b), "boat at %d: not visited from the shore", b);
    CHECK(action_visit(w, hi, b, &r) && r.event == AE_BOARD_BOAT && r.event_arg == land, "boarding at %d: event %d", b, r.event);
    CHECK(world_index(w, h->x, h->y) == b && hero_on_boat(w, h) && w->types[b] == OBJ_HERO && !boat_part(w, b, NULL),
          "boarded: hero at %d, type %u, part %d", world_index(w, h->x, h->y), w->types[b], boat_part(w, b, NULL));
    CHECK(h->move_points == 0 && h->path.dest == -1, "boarded: %lu points left", (unsigned long)h->move_points);
    CHECK(w->types[land] != OBJ_HERO && w->hero_at[land] == 0, "boarded: the shore tile still has the hero");
    full_points(w, hi);
    CHECK(h->move_points == herostats_max_move_points_ex(&h->st, 1, action_lighthouses_owned(w, h->color)),
          "on the water: %lu move points", (unsigned long)h->move_points);
    /* a route on the water, and a coast to go ashore */
    path_init(&pf, w);
    path_update(&pf, w, h);
    for (k = 0; k < n; k++) {
        static Path p;
        int d, s, x, y, bad = 0;
        if (k == b || !tile_is_water(&w->map, k) || w->types[k] != OBJ_NONE || !path_cost(&pf, k))
            continue;
        if (water < 0 && path_build(&pf, w, k, &p) >= 3) {
            x = b % w->map.w, y = b / w->map.w;
            for (s = 0; s < p.len; s++) {
                unsigned dd = p.steps[s].dir;
                x += (dd & (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT)) ? 1 : (dd & (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT)) ? -1 : 0;
                y += (dd & (D_BOTTOM_LEFT | D_BOTTOM | D_BOTTOM_RIGHT)) ? 1 : (dd & (D_TOP_LEFT | D_TOP | D_TOP_RIGHT)) ? -1 : 0;
                bad |= !tile_is_water(&w->map, y * w->map.w + x);
                bad |= p.steps[s].penalty != 100 && p.steps[s].penalty != 150 && s + 1 < p.len;
            }
            CHECK(!bad, "water route to %d: a step on land or a land penalty", k);
            water = k;
            steps = p.len;
        }
        for (d = 0; d < 8 && coast < 0; d++) {
            int c = step(w, k, dirs[d]);
            if (c >= 0 && advmap_can_disembark(w, hi, c) && free_land(w, c) && pass_can_move_ex(&w->map, w->pass, w->types, k, dirs[d], C_NONE)) {
                coast = c;
                water = water < 0 ? k : water;
                /* go there (teleported: the walk is the screen's) */
                advmap_move_hero(w, hi, k);
            }
        }
        if (coast >= 0)
            break;
    }
    path_free(&pf);
    if (coast < 0) {
        printf("  boats: boarded at (%d,%d), no coast reachable\n", b % w->map.w, b / w->map.w);
        return;
    }
    {
        int from = world_index(w, h->x, h->y);
        unsigned want;
        full_points(w, hi);
        CHECK(action_stay_in_front(w, hi, coast), "coast %d: not acted on from the boat", coast);
        CHECK(action_visit(w, hi, coast, &r) && r.event == AE_DISEMBARK && r.event_arg == from, "ashore at %d: event %d", coast, r.event);
        CHECK(world_index(w, h->x, h->y) == coast && !hero_on_boat(w, h) && h->move_points == 0, "ashore: hero at %d",
              world_index(w, h->x, h->y));
        CHECK(w->types[from] == OBJ_BOAT && boat_part(w, from, &idx) && advmap_boat_color(w, from) == h->color,
              "ashore: the boat at %d: type %u colour %u", from, w->types[from], advmap_boat_color(w, from));
        want = h->dir == D_LEFT ? 146 : h->dir == D_TOP_LEFT ? 137 : h->dir == D_BOTTOM_LEFT ? 155 : h->dir == D_TOP ? 0 : h->dir == D_TOP_RIGHT ? 9
             : h->dir == D_RIGHT ? 18 : h->dir == D_BOTTOM_RIGHT ? 27 : 36;
        CHECK(idx == want, "ashore: boat sprite %u, facing %u", idx, h->dir);
        /* and back on board */
        CHECK(action_visit(w, hi, from, &r) && r.event == AE_BOARD_BOAT && advmap_boat_color(w, from) == C_NONE && hero_on_boat(w, h),
              "boarding again at %d", from);
        CHECK(h->dir == (h->dir & 0xFF), "direction");
        printf("  boats: boarded at (%d,%d), %d steps on the water, ashore at (%d,%d), boat sprite %u, boarded again\n", b % w->map.w,
               b / w->map.w, steps, coast % w->map.w, coast / w->map.w, idx);
        /* off the boat for the rest */
        advmap_disembark(w, hi, coast, &r);
    }
}

static void test_shipyard(World *w, int hi)
{
    int c, n;
    int32_t ch[4];
    Hero *h = &w->heroes[hi];
    for (c = 0; c < w->ncastles; c++) {
        int t = castle_boat_tile(w, c);
        if (t < 0 || castle_has_boat(w, c))
            continue;
        w->castles[c].buildings |= BUILD_SHIPYARD;
        w->castles[c].color = h->color;
        w->kingdoms[h->color].res[RS_GOLD] += BOAT_COST_GOLD;
        w->kingdoms[h->color].res[RS_WOOD] += BOAT_COST_WOOD;
        n = castle_buy_boat(w, c, ch, 4);
        CHECK(n == 1 && ch[0] == t && w->types[t] == OBJ_BOAT && boat_part(w, t, NULL) && advmap_boat_color(w, t) == h->color,
              "shipyard of %s: bought %d, type %u", w->castles[c].name, n, w->types[t]);
        CHECK(castle_has_boat(w, c) && !castle_buy_boat(w, c, ch, 4), "shipyard of %s: a second boat", w->castles[c].name);
        printf("  shipyard: %s bought a boat at (%d,%d)\n", w->castles[c].name, t % w->map.w, t / w->map.w);
        return;
    }
}

/* ---------------------------------------------------------------- spells */

static int cast(World *w, int hi, unsigned sp, int32_t target, ActionResult *r)
{
    char why[400];
    Hero *h = &w->heroes[hi];
    unsigned pts = h->st.spell_points;
    uint32_t mp = h->move_points;
    int ok = advspell_can_cast(w, NULL, hi, sp, why, sizeof why);
    if (!ok) {
        if (verbose)
            printf("    %s: refused: %s\n", spell_info(sp)->name, why);
        return -1;
    }
    if (!advspell_cast(w, hi, sp, target, r))
        return 0;
    CHECK(h->st.spell_points == pts - spell_cost(sp, &h->st), "%s: spell points %u -> %u", spell_info(sp)->name, pts, h->st.spell_points);
    CHECK(h->move_points == mp - (advspell_move_cost(sp) < mp ? advspell_move_cost(sp) : mp), "%s: move points %lu -> %lu",
          spell_info(sp)->name, (unsigned long)mp, (unsigned long)h->move_points);
    return 1;
}

static void test_spells(World *w, int hi)
{
    static ActionResult r;
    Hero *h = &w->heroes[hi];
    char why[400], line[400];
    unsigned sp;
    int k, n = w->map.w * w->map.h, t, c;
    line[0] = 0;
    /* refusals: no book, no points, too tired */
    {
        HeroStats keep = h->st;
        uint32_t mp = h->move_points;
        memset(h->st.artifacts, 0, sizeof h->st.artifacts);
        CHECK(!advspell_can_cast(w, NULL, hi, SPELL_VIEWALL, why, sizeof why) && !strcmp(why, "No spell book is present."), "no book: %s", why);
        h->st = keep;
        give_spell(h, SPELL_TOWNPORTAL);
        h->st.spell_points = 0;
        CHECK(!advspell_can_cast(w, NULL, hi, SPELL_TOWNPORTAL, why, sizeof why) && strstr(why, "You have no spell points"), "no points: %s", why);
        h->st.spell_points = 300;
        h->move_points = 68;
        CHECK(!advspell_can_cast(w, NULL, hi, SPELL_TOWNPORTAL, why, sizeof why) && strstr(why, "too tired"), "tired: %s", why);
        h->move_points = mp;
    }
    for (sp = SPELL_VIEWMINES; sp <= SPELL_VIEWALL; sp++) {
        give_spell(h, sp);
        CHECK(cast(w, hi, sp, -1, &r) == 1 && r.event == AE_VIEW_WORLD, "%s: event %d", spell_info(sp)->name, r.event);
    }
    give_spell(h, SPELL_IDENTIFYHERO);
    if (cast(w, hi, SPELL_IDENTIFYHERO, -1, &r) == 1) {
        CHECK(advmap_of(w)->modes[h->color] & KM_IDENTIFYHERO, "identify: no mode");
        CHECK(!advspell_can_cast(w, NULL, hi, SPELL_IDENTIFYHERO, why, sizeof why) && !strcmp(why, "This spell is already in effect."),
              "identify twice: %s", why);
        strcat(line, " identify");
    }
    /* Summon Boat: from the shore of some water, with a boat elsewhere */
    give_spell(h, SPELL_SUMMONBOAT);
    for (t = 0; t < n; t++) {
        int src;
        if (!free_land(w, t))
            continue;
        advmap_move_hero(w, hi, t);
        if (!advspell_can_cast(w, NULL, hi, SPELL_SUMMONBOAT, why, sizeof why))
            continue;
        src = advspell_summonable_boat(w, hi);
        if (verbose)
            printf("    summon: src %d type %u part %d objtype %u parts %d\n", src, w->types[src], boat_part(w, src, NULL),
                   w->map.tiles[src].object_type, w->map.tiles[src].num_parts);
        {
            int dst = advspell_boat_position(w, hi);
            CHECK(cast(w, hi, SPELL_SUMMONBOAT, -1, &r) == 1, "summon boat");
            CHECK(w->types[src] != OBJ_BOAT && !boat_part(w, src, NULL) && w->types[dst] == OBJ_BOAT && boat_part(w, dst, NULL) &&
                      advmap_boat_color(w, dst) == h->color && advmap_boat_color(w, src) == C_NONE && r.nchanged >= 2,
                  "summon boat: %d -> %d: types %u %u, parts %d %d, colours %u %u, %d changed", src, dst, w->types[src], w->types[dst],
                  boat_part(w, src, NULL), boat_part(w, dst, NULL), advmap_boat_color(w, src), advmap_boat_color(w, dst), r.nchanged);
            snprintf(line + strlen(line), sizeof line - strlen(line), " summon-boat (%d,%d)->(%d,%d)", src % w->map.w, src / w->map.w,
                     dst % w->map.w, dst / w->map.w);
        }
        break;
    }
    /* Dimension Door: a valid tile 5 away */
    give_spell(h, SPELL_DIMENSIONDOOR);
    full_points(w, hi);
    for (t = 0; t < n; t++) {
        int dx = t % w->map.w - h->x, dy = t / w->map.w - h->y;
        if ((dx == 5 || dx == -5) && dy >= -5 && dy <= 5 && advspell_dd_ok(w, hi, t)) {
            int from = world_index(w, h->x, h->y);
            CHECK(cast(w, hi, SPELL_DIMENSIONDOOR, t, &r) == 1 && r.event == AE_HERO_MOVED && r.event_arg == from && world_index(w, h->x, h->y) == t,
                  "dimension door to %d", t);
            CHECK(!advspell_dd_ok(w, hi, world_index(w, h->x, h->y)), "dimension door: own tile valid");
            strcat(line, " dimension-door");
            break;
        }
    }
    /* Town Gate and Town Portal: the hero's kingdom gets a castle */
    for (c = 0; c < w->ncastles && castle_guest_hero(w, c) >= 0; c++)
        ;
    if (c < w->ncastles) {
        int ct = world_index(w, w->castles[c].x, w->castles[c].y), g;
        w->castles[c].color = h->color;
        give_spell(h, SPELL_TOWNGATE);
        give_spell(h, SPELL_TOWNPORTAL);
        full_points(w, hi);
        g = advspell_town_gate(w, hi);
        if (cast(w, hi, SPELL_TOWNGATE, -1, &r) == 1) {
            CHECK(world_index(w, h->x, h->y) == world_index(w, w->castles[g].x, w->castles[g].y) && h->under == OBJ_CASTLE,
                  "town gate: at %d", world_index(w, h->x, h->y));
            CHECK(!advspell_can_cast(w, NULL, hi, SPELL_TOWNGATE, why, sizeof why) && strstr(why, "already in a town"), "town gate again: %s", why);
            strcat(line, " town-gate");
        }
        full_points(w, hi);
        if (world_index(w, h->x, h->y) != ct && cast(w, hi, SPELL_TOWNPORTAL, c, &r) == 1) {
            CHECK(world_index(w, h->x, h->y) == ct, "town portal: at %d", world_index(w, h->x, h->y));
            CHECK(!advspell_portal_ok(w, hi, c), "town portal: occupied castle valid");
            strcat(line, " town-portal");
        }
    }
    /* Visions */
    give_spell(h, SPELL_VISIONS);
    for (t = 0; t < n; t++) {
        int32_t m[64];
        int nm;
        if (w->types[t] != OBJ_MONSTER)
            continue;
        for (k = 0; k < 8; k++) { /* two tiles away */
            int a = step(w, t, dirs[k]), b = a >= 0 ? step(w, a, dirs[k]) : -1;
            if (free_land(w, b)) {
                advmap_move_hero(w, hi, b);
                break;
            }
        }
        if (k == 8)
            continue;
        nm = advspell_visions(w, NULL, hi, m, 64);
        CHECK(nm > 0, "visions: none near %d", t);
        if (nm > 0) {
            ActMessage msg;
            advspell_vision_message(w, hi, m[0], &msg);
            CHECK(msg.title[0] && msg.text[0] && msg.nrewards == 1 && msg.rewards[0].kind == AR_MONSTER, "visions: message");
            if (verbose)
                printf("    visions: %d monsters, the first: %s: %s\n", nm, msg.title, msg.text);
            CHECK(cast(w, hi, SPELL_VISIONS, -1, &r) == 1, "visions");
            CHECK(advspell_visions_mark(w, NULL, hi) == (nm < ADV_VISION ? nm : ADV_VISION) && advmap_vision_has(w, h->color, m[0]) &&
                      !advmap_vision_has(w, (uint8_t)((h->color + 1) % 6), m[0]),
                  "visions: the monsters under vision");
            snprintf(line + strlen(line), sizeof line - strlen(line), " visions(%d)", nm);
        }
        break;
    }
    /* Haunt and the guardians on a mine of the hero's colour */
    for (t = 0; t < n; t++) {
        int other = -1, o;
        if (w->types[t] != OBJ_MINE || w->hero_at[t])
            continue;
        action_capture(w, t, h->color, NULL);
        advmap_move_hero(w, hi, t);
        give_spell(h, SPELL_SETFGUARDIAN);
        give_spell(h, SPELL_HAUNT);
        h->st.power = 3;
        CHECK(cast(w, hi, SPELL_SETFGUARDIAN, -1, &r) == 1, "fire guardian");
        CHECK(advmap_guard(w, t) && advmap_guard(w, t)->count == 4 * (unsigned)herostats_power(&h->st), "fire guardian: count");
        CHECK(!advspell_can_cast(w, NULL, hi, SPELL_SETFGUARDIAN, why, sizeof why) && strstr(why, "already at least as many"), "guardian again: %s", why);
        /* another colour's hero attacks it */
        for (o = 0; o < w->nheroes; o++)
            if (!w->heroes[o].gone && w->heroes[o].color < 6 && !world_friends(w, h->color, w->heroes[o].color))
                other = o;
        for (k = 0; k < 8 && other >= 0; k++) /* the caster steps off the mine for the visitor */
            if (free_land(w, step(w, t, dirs[k]))) {
                advmap_move_hero(w, hi, step(w, t, dirs[k]));
                int sl, fire = 0;
                CHECK(action_visit(w, other, t, &r) && r.battle.active, "guarded mine: no battle");
                for (sl = 0; sl < ARMY_SLOTS; sl++)
                    if (r.battle.army.t[sl].monster == MON_FIRE_ELEMENT)
                        fire += r.battle.army.t[sl].count;
                CHECK(fire == (int)(4 * herostats_power(&h->st)), "guarded mine: %d fire elementals", fire);
                action_battle_done(w, &r, 1, NULL);
                CHECK(!advmap_guard(w, t) && action_owner(w, t) == w->heroes[other].color, "guarded mine won: owner %u", action_owner(w, t));
                action_capture(w, t, h->color, NULL);
                advmap_move_hero(w, hi, t);
                break;
            }
        CHECK(cast(w, hi, SPELL_HAUNT, -1, &r) == 1 && advmap_guard(w, t) && advmap_guard_monster(advmap_guard(w, t)->spell) == MON_GHOST,
              "haunt");
        CHECK(!advspell_can_cast(w, NULL, hi, SPELL_SETFGUARDIAN, why, sizeof why) && strstr(why, "defeat the ghosts"), "after haunt: %s", why);
        CHECK(w->kingdoms[h->color].control != CONTROL_HUMAN || action_owner(w, t) == C_NONE, "haunt: owner %u", action_owner(w, t));
        snprintf(line + strlen(line), sizeof line - strlen(line), " guardians%s haunt", other >= 0 ? "+battle" : "");
        break;
    }
    printf("  spells: views%s\n", line);
}

/* ---------------------------------------------------------------- the magi, Magellan */

static void test_objects(World *w, int hi)
{
    static ActionResult r;
    Hero *h = &w->heroes[hi];
    TileState *s = tilestate_of(w);
    int32_t eyes[64];
    int k, neyes = advmap_eyes_of_magi(w, eyes, 64), huts = 0, maps = 0, seen = 0;
    char line[200] = "";
    for (k = 0; k < s->n; k++) {
        int t = s->meta[k].tile;
        unsigned type = s->meta[k].type;
        if (type == OBJ_HUT_OF_MAGI && !huts++) {
            CHECK(action_visit(w, hi, t, &r) && r.nmsg == 1 && r.event == (neyes ? AE_MAGI_EYES : AE_NONE), "hut of the magi: event %d", r.event);
            CHECK(action_visit(w, hi, t, &r) && r.event == AE_NONE, "hut of the magi again: event %d", r.event);
            snprintf(line + strlen(line), sizeof line - strlen(line), " hut-of-magi(%d eyes)", neyes);
        } else if (type == OBJ_EYE_OF_MAGI && !seen++) {
            CHECK(action_visit(w, hi, t, &r) && r.nmsg == 1 && !strcmp(r.msg[0].text, "This eye seems to be intently studying its surroundings."),
                  "eye of the magi");
            strcat(line, " eye-of-magi");
        } else if (type == OBJ_MAGELLANS_MAPS && !maps++) {
            int32_t gold = w->kingdoms[h->color].res[RS_GOLD] = 5000;
            CHECK(action_visit(w, hi, t, &r) && r.q.kind == AQ_YES_NO, "magellan: no offer");
            CHECK(action_answer(w, &r, 1) && r.event == AE_MAGELLAN && w->kingdoms[h->color].res[RS_GOLD] == gold - MAGELLAN_GOLD, "magellan: bought");
            CHECK(action_visit(w, hi, t, &r) && r.q.kind == AQ_NONE && r.msg[0].variant == 1, "magellan again");
            strcat(line, " magellans-maps");
        }
    }
    if (line[0])
        printf("  objects:%s\n", line);
}

/* ---------------------------------------------------------------- puzzle, digging */

static void test_puzzle(World *w, int hi)
{
    static ActionResult r;
    Hero *h = &w->heroes[hi];
    TileState *s = tilestate_of(w);
    unsigned total = advmap_obelisks(w), visited = 0;
    int k, i, outer = 1;
    for (k = 0; k < s->n; k++) {
        int t = s->meta[k].tile, open;
        if (s->meta[k].type != OBJ_OBELISK)
            continue;
        CHECK(action_visit(w, hi, t, &r) && r.event == AE_PUZZLE, "obelisk at %d: event %d", t, r.event);
        visited++;
        open = advmap_puzzle_open(w, h->color);
        CHECK((unsigned)open == visited * PUZZLE_PIECES / total, "obelisk %u of %u: %d pieces", visited, total, open);
        CHECK(action_visit(w, hi, t, &r) && r.event != AE_PUZZLE && advmap_puzzle_open(w, h->color) == open, "obelisk again");
    }
    /* the outer zone (24 pieces) opens before any other */
    for (i = 0; i < PUZZLE_PIECES; i++) {
        static const uint8_t z1[24] = { 0, 1, 2, 3, 4, 5, 6, 11, 12, 17, 18, 23, 24, 29, 30, 35, 36, 41, 42, 43, 44, 45, 46, 47 };
        int in1 = memchr(z1, i, 24) != NULL;
        if (!in1 && advmap_puzzle_piece(w, h->color, i) && advmap_puzzle_open(w, h->color) < 24)
            outer = 0;
    }
    CHECK(outer, "puzzle: inner piece before the outer zone is open");
    printf("  puzzle: %u obelisks (of %u), %d pieces open\n", visited, total, advmap_puzzle_open(w, h->color));
}

static void test_dig(World *w, int hi)
{
    static ActionResult r;
    Hero *h = &w->heroes[hi];
    AdvState *a = advmap_of(w);
    int n = w->map.w * w->map.h, t, res, parts;
    if (a->ultimate_tile < 0) {
        printf("  dig: no place for the Ultimate Artifact\n");
        return;
    }
    CHECK(a->ultimate_tile >= 0 && a->ultimate_art, "ultimate: tile %d art %u", a->ultimate_tile, a->ultimate_art);
    /* a diggable tile that is not the artifact's */
    for (t = 0; t < n; t++)
        if (t != a->ultimate_tile && free_land(w, t) && advmap_tile_diggable(w, t))
            break;
    if (t < n) {
        advmap_move_hero(w, hi, t);
        h->move_points = 10;
        CHECK(advmap_dig(w, hi, &r) < 0 && strstr(r.msg[0].text, "whole day"), "dig tired: %s", r.msg[0].text);
        full_points(w, hi);
        parts = w->map.tiles[t].num_parts;
        res = advmap_dig(w, hi, &r);
        CHECK(res == 0 && !strcmp(r.msg[0].text, "Nothing here. Where could it be?") && h->move_points == 0 &&
                  w->map.tiles[t].num_parts == parts + 1 && r.nchanged == 1,
              "dig empty: %d %s", res, r.msg[0].text);
        full_points(w, hi);
        CHECK(advmap_dig(w, hi, &r) < 0 && !strcmp(r.msg[0].text, "Try searching on clear ground."), "dig the hole again: %s", r.msg[0].text);
    }
    if (w->hero_at[a->ultimate_tile] == 0) {
        advmap_move_hero(w, hi, a->ultimate_tile);
        full_points(w, hi);
        while (h->st.artifacts[HERO_ARTIFACTS - 1] != ART_UNKNOWN) /* room in the bag */
            h->st.artifacts[HERO_ARTIFACTS - 1] = ART_UNKNOWN;
        res = advmap_dig(w, hi, &r);
        CHECK(res == 1 && a->ultimate_found && herostats_has_artifact(&h->st, a->ultimate_art) && !strcmp(r.msg[0].title, "Congratulations!"),
              "dig the ultimate: %d %s", res, r.msg[0].text);
        printf("  dig: hole at (%d,%d), the %s at (%d,%d) (puzzle centre %+d,%+d)\n", t % w->map.w, t / w->map.w,
               r.msg[0].rewards[0].kind == AR_ARTIFACT ? "artifact" : "?", a->ultimate_tile % w->map.w, a->ultimate_tile / w->map.w,
               a->ultimate_dx, a->ultimate_dy);
    }
}

static void test_new_day(World *w, int hi)
{
    Hero *h = &w->heroes[hi];
    int c = hero_in_castle(w, hi);
    unsigned max = herostats_max_spell_points(&h->st), want;
    h->st.spell_points = 0;
    want = c >= 0 && castle_mage_guild_level(&w->castles[c]) > 0 ? max : 1 + (herostats_has_artifact(&h->st, ART_POWER_RING) ? 2 : 0) +
                                                                       herostats_skill_value(&h->st, SK_MYSTICISM);
    if (want > max)
        want = max;
    world_new_day(w);
    CHECK(h->st.spell_points == want, "new day: %u spell points, want %u", h->st.spell_points, want);
    CHECK(!(advmap_of(w)->modes[h->color] & KM_IDENTIFYHERO), "new day: identify hero still on");
    CHECK(!advmap_of(w)->nvision[h->color], "new day: monsters still under vision");
}

/* ---------------------------------------------------------------- save */

static unsigned vlen(uint32_t v) /* bytes of a save.c variable-length number */
{
    unsigned n = 1;
    while (v >>= 7)
        n++;
    return n;
}

/* The kingdoms as versions before 7 wrote them (the visited tents u8, not u16; no handicap):
 * the 'K' section after the header and 'G' (save.c's layouts). Returns the bytes removed (12),
 * 0 if the layout is not the expected one. */
static uint32_t old_tents(uint8_t *b, uint32_t n)
{
    uint32_t p = 7, k;
    p += 1 + b[p] + 4 + 4 + 4 + 2 + 2 + 4; /* name, map CRC, length, seed, width, height, day */
    if (b[6] & 8)
        p += 1 + b[p]; /* the campaign's state */
    if (p >= n || b[p] != 'G')
        return 0;
    p += 1 + 4 + 4 + 6 + 1 + 1 + 4 + 1 + 1;
    p += 1 + b[p]; /* taken[HERO_COUNT] */
    if (p >= n || b[p] != 'K')
        return 0;
    p++;
    for (k = 0; k < 6; k++, p += 39) { /* u8 x 6, tents, u8 recruit[2], u32 res[7], i16 focus, u8 handicap */
        memmove(b + p + 6, b + p + 7, n - (p + 7)); /* the high byte goes */
        n--;
        memmove(b + p + 39, b + p + 40, n - (p + 40)); /* and the handicap (version 8) */
        n--;
    }
    return 12;
}

/* The same save as version 3 wrote it (no 'A' before the end): it loads, with the state the map
 * starts with. (The 'A' section's length is version 5's.) */
static void test_old_save(const uint8_t *s, uint32_t slen, const uint8_t *d, size_t len, const AdvState *a)
{
    static World x;
    Fog xf;
    uint32_t alen = 1 + 6 * (1 + PUZZLE_PIECES / 8) + 4 + 1 + 1 + 2 + vlen((uint32_t)a->nboats) + vlen((uint32_t)a->nguards), crc;
    uint8_t *old;
    int k, e;
    for (k = 0; k < a->nboats; k++)
        alen += vlen((uint32_t)a->boats[k].tile) + 1;
    for (k = 0; k < a->nguards; k++)
        alen += vlen((uint32_t)a->guards[k].tile) + 1 + vlen(a->guards[k].count);
    for (k = 0; k < 6; k++) {
        int j;
        alen += vlen(a->nvision[k]);
        for (j = 0; j < a->nvision[k]; j++)
            alen += vlen((uint32_t)a->vision[k][j]);
    }
    if (slen < alen + 5 || s[slen - 5] != 'E' || s[slen - 5 - alen] != 'A') {
        CHECK(0, "old save: the 'A' section is not where expected");
        return;
    }
    old = malloc(slen);
    memcpy(old, s, slen - 5 - alen);
    old[slen - 5 - alen] = 'E';
    old[4] = 0, old[5] = 3; /* version 3 */
    {
        uint32_t cut = old_tents(old, slen - 4 - alen);
        if (!cut) {
            CHECK(0, "old save: the 'K' section is not where expected");
            free(old);
            return;
        }
        alen += cut;
    }
    crc = save_crc32(0, old, slen - 4 - alen);
    old[slen - 4 - alen] = (uint8_t)(crc >> 24), old[slen - 3 - alen] = (uint8_t)(crc >> 16);
    old[slen - 2 - alen] = (uint8_t)(crc >> 8), old[slen - 1 - alen] = (uint8_t)crc;
    e = save_read(&x, &xf, old, slen - alen, d, (uint32_t)len);
    CHECK(e == SAVE_OK, "old save (version 3): %d", e);
    if (e == SAVE_OK) {
        const AdvState *b = advmap_of(&x);
        CHECK(b && b->nboats == 0 && b->nguards == 0 && !b->ultimate_found && b->ultimate_tile == a->ultimate_tile,
              "old save: the adventure state is not the map's");
        printf("  old save: version 3 (%lu bytes) loaded\n", (unsigned long)(slen - alen));
        world_free(&x);
        fog_free(&xf);
    }
    free(old);
}

static void test_save(World *w, const char *path, const uint8_t *d, size_t len)
{
    static World x;
    Fog fog, xf;
    SaveMapFile mf;
    uint8_t *s;
    uint32_t slen;
    int e;
    const AdvState *a = advmap_of(w), *b;
    memset(&fog, 0, sizeof fog);
    if (fog_init(&fog, w->map.w, w->map.h, w->human) != 0)
        return;
    advmap_vision_add(w, 1, 5), advmap_vision_add(w, 1, w->map.w * w->map.h - 1); /* the Visions list saved */
    mf.name = path;
    mf.mp2 = d;
    mf.len = (uint32_t)len;
    mf.expansion = is_pol(path);
    e = save_write_mem(w, &fog, &mf, &s, &slen);
    CHECK(e == SAVE_OK, "save: %d", e);
    if (e == SAVE_OK) {
        e = save_read(&x, &xf, s, slen, d, (uint32_t)len);
        CHECK(e == SAVE_OK, "load: %d", e);
        if (e == SAVE_OK) {
            b = advmap_of(&x);
            CHECK(b && !memcmp(a->modes, b->modes, sizeof a->modes) && !memcmp(a->puzzle, b->puzzle, sizeof a->puzzle) &&
                      a->ultimate_tile == b->ultimate_tile && a->ultimate_found == b->ultimate_found && a->nboats == b->nboats &&
                      !memcmp(a->boats, b->boats, sizeof a->boats[0] * (size_t)a->nboats) && a->nguards == b->nguards &&
                      !memcmp(a->guards, b->guards, sizeof a->guards[0] * (size_t)a->nguards) &&
                      !memcmp(a->nvision, b->nvision, sizeof a->nvision) && b->nvision[1] == 2 && b->vision[1][1] == a->vision[1][1],
                  "load: the adventure state differs");
            printf("  save: %lu bytes, %d boats with an owner, %d guarded mines, loaded the same\n", (unsigned long)slen, a->nboats, a->nguards);
            world_free(&x);
            fog_free(&xf);
            test_old_save(s, slen, d, len, a);
        }
        free(s);
    }
    fog_free(&fog);
}

static int run(const char *path, uint32_t seed)
{
    static World w;
    size_t len;
    uint8_t *d = load_file(path, &len);
    int hi, f0 = fails;
    map_name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    if (world_load(&w, d, len, is_pol(path), seed) != 0) {
        printf("%s: cannot load\n", map_name);
        free(d);
        return 1;
    }
    for (hi = 0; hi < w.nheroes && (w.heroes[hi].gone || w.heroes[hi].color >= 6 || !w.kingdoms[w.heroes[hi].color].playing); hi++)
        ;
    if (hi == w.nheroes) {
        printf("== %s: no hero\n", map_name);
        world_free(&w);
        free(d);
        return 0;
    }
    w.kingdoms[w.heroes[hi].color].control = CONTROL_HUMAN;
    if (hero_on_boat(&w, &w.heroes[hi])) { /* it starts on a boat: ashore first if it can */
        int k;
        static ActionResult r;
        for (k = 0; k < 8; k++) {
            int c = step(&w, world_index(&w, w.heroes[hi].x, w.heroes[hi].y), dirs[k]);
            if (c >= 0 && advmap_can_disembark(&w, hi, c)) {
                advmap_disembark(&w, hi, c, &r);
                break;
            }
        }
    }
    printf("== %s %dx%d: %s (colour %u), Ultimate Artifact at (%d,%d), %u obelisks\n", map_name, w.map.w, w.map.h, w.heroes[hi].name,
           w.heroes[hi].color, advmap_of(&w)->ultimate_tile % w.map.w, advmap_of(&w)->ultimate_tile / w.map.w, advmap_obelisks(&w));
    test_boats(&w, hi);
    test_shipyard(&w, hi);
    test_spells(&w, hi);
    test_objects(&w, hi);
    test_puzzle(&w, hi);
    test_dig(&w, hi);
    test_new_day(&w, hi);
    test_save(&w, path, d, len);
    world_free(&w);
    free(d);
    return fails != f0;
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    int i, rc = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else
            rc |= run(argv[i], seed);
    }
    printf("%d failed checks\n", fails);
    return rc || fails;
}
