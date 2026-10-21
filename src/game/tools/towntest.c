/* towntest: the castle screen's town rules on an original map (host test tool for
 * src/game/mageguild.c and townrules.c).
 *
 *   towntest [-s seed] MAPFILE...
 *
 * For each map (world_load): every castle's mage guild (all five levels as fixed at load, and
 * what the built levels teach), the heroes for hire of each playing kingdom and their stats, a
 * hire into the human player's first castle (gold paid, the hero on the entrance, the guild's
 * spells learnt, a new offer), the same again (refused: a hero is in the castle), the week's
 * rumour, the marketplace rates for 1..3 marketplaces, the shipyard's boat tile, a town turned
 * into a castle (the map parts that change), a save and load of all that (offers, the hired
 * hero, the boat and the castle's map parts must come back), and the guilds and offers after
 * world_load again with the same seed (they must be the same) and after a new week (offers
 * chosen anew).
 * Checks (non-zero exit when one fails): every guild has 3/3/2/2/1 spells of the right levels
 * (+1 each for the wizards' library), no spell twice, at most one adventure spell per level,
 * a damage and a cancellation spell; offers differ, are hireable and marked HP_RECRUIT.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -o build/host/towntest src/game/tools/towntest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "../acttext.h"
#include "../battle.h"
#include "../mageguild.h"
#include "../objinfo.h"
#include "../save.h"
#include "../townrules.h"
#include "../world.h"

static int failures;

static void fail(const char *map, const char *what)
{
    printf("  FAIL %s: %s\n", map, what);
    failures++;
}

static const char *spell_name(unsigned sp) { return sp < ACTTEXT_SPELLS ? acttext_spell[sp] : "?"; }

static void check_guild(const char *map, const Castle *c)
{
    int lvl, i, j, counts[6] = { 0 }, adv[6] = { 0 }, damage = 0, cancel = 0, lib = castle_has_library_capability(c);
    for (i = 0; i < GUILD_SLOTS; i++) {
        unsigned sp = c->guild[i];
        if (!sp)
            continue;
        lvl = spell_info(sp)->level;
        if (lvl < 1 || lvl > 5 || (i >= GUILD_GENERAL && lvl != i - GUILD_GENERAL + 1)) {
            fail(map, "a spell of the wrong level");
            continue;
        }
        counts[lvl]++;
        if (!(spell_info(sp)->flags & SPF_COMBAT))
            adv[lvl]++;
        for (j = 0; j < i; j++)
            if (c->guild[j] == sp)
                fail(map, "a spell twice");
        damage |= sp == SPELL_ARROW || sp == SPELL_LIGHTNINGBOLT || sp == SPELL_FIREBALL || sp == SPELL_COLDRAY || sp == SPELL_COLDRING;
        cancel |= sp == SPELL_DISPEL || sp == SPELL_MASSDISPEL || sp == SPELL_ANTIMAGIC || sp == SPELL_CURE;
    }
    for (lvl = 1; lvl <= 5; lvl++) {
        if (counts[lvl] != mageguild_max_spells(lvl, lib))
            fail(map, "a guild level not full");
        if (adv[lvl] > 1)
            fail(map, "two adventure spells on one level");
    }
    if (!damage || !cancel)
        fail(map, "no guaranteed damage / cancellation spell");
}

static void print_guild(const Castle *c)
{
    int lvl, i;
    printf("    guild (built %d%s):", castle_mage_guild_level(c), castle_library_built(c) ? ", library" : "");
    for (lvl = 1; lvl <= 5; lvl++) {
        printf(" L%d", lvl);
        for (i = 0; i < GUILD_GENERAL; i++)
            if (c->guild[i] && spell_info(c->guild[i])->level == lvl)
                printf(" %s,", spell_name(c->guild[i]));
        if (c->guild[GUILD_GENERAL + lvl - 1])
            printf(" [%s],", spell_name(c->guild[GUILD_GENERAL + lvl - 1]));
    }
    printf("\n");
}

static int spells_known(const HeroStats *s)
{
    int n = 0, sp;
    for (sp = 1; sp < SPELL_COUNT; sp++)
        n += herostats_knows_spell(s, (unsigned)sp);
    return n;
}

static void run(const char *path, uint32_t seed)
{
    static World w, w2;
    size_t len;
    uint8_t *data = load_file(path, &len);
    const char *name = strrchr(path, '/') ? strrchr(path, '/') + 1 : path, *ext = strrchr(path, '.');
    int pol = ext && (ext[2] == 'x' || ext[2] == 'X'), k, c, home = -1;
    char text[256];
    if (!data || world_load(&w, data, len, pol, seed) != 0) {
        fail(name, "cannot load");
        free(data);
        return;
    }
    printf("%s: %d castles, %d heroes, %d map rumours\n", name, w.ncastles, w.nheroes, w.nrumours);
    for (k = 0; k < w.ncastles; k++) {
        const Castle *cs = &w.castles[k];
        uint8_t row[4];
        int lvl, n = 0;
        check_guild(name, cs);
        if (k < 3) {
            printf("  #%d %s (race %d):\n", k, cs->name, cs->race);
            print_guild(cs);
        }
        for (lvl = 1; lvl <= 5; lvl++)
            n += castle_guild_spells(cs, lvl, row);
        if (n > 11 + (castle_library_built(cs) ? 5 : 0))
            fail(name, "too many spells taught");
        if (home < 0 && cs->color == w.human)
            home = k;
    }
    for (c = 0; c < 6; c++) {
        uint8_t r[2];
        if (!w.kingdoms[c].playing)
            continue;
        kingdom_recruits(&w, (uint8_t)c, r);
        printf("  kingdom %d (race %d): for hire %s / %s\n", c, w.kingdoms[c].race, hero_name(r[0]), hero_name(r[1]));
        if (r[0] && r[0] == r[1])
            fail(name, "the same hero offered twice");
        if ((r[0] && !(w.taken[r[0]] & HP_RECRUIT)) || (r[1] && !(w.taken[r[1]] & HP_RECRUIT)))
            fail(name, "an offer not marked HP_RECRUIT");
    }
    world_rumour(&w, text, sizeof text);
    printf("  rumour: %s\n", text);
    for (k = 0; k < w.nrumours; k++)
        printf("  map rumour %d: %.70s\n", k, (const char *)w.map.blob + w.map.blocks[w.rumour[k]].offset + 8);
    printf("  trade 1/2/3 markets: wood->ore %u/%u/%u, wood->gems %u/%u/%u, gems->wood %u/%u/%u, ore->gold %u/%u/%u, "
           "gold->ore %u/%u/%u, gold->gems %u/%u/%u\n",
           trade_cost(1, RS_WOOD, RS_ORE), trade_cost(2, RS_WOOD, RS_ORE), trade_cost(3, RS_WOOD, RS_ORE),
           trade_cost(1, RS_WOOD, RS_GEMS), trade_cost(2, RS_WOOD, RS_GEMS), trade_cost(3, RS_WOOD, RS_GEMS),
           trade_cost(1, RS_GEMS, RS_WOOD), trade_cost(2, RS_GEMS, RS_WOOD), trade_cost(3, RS_GEMS, RS_WOOD),
           trade_cost(1, RS_ORE, RS_GOLD), trade_cost(2, RS_ORE, RS_GOLD), trade_cost(3, RS_ORE, RS_GOLD),
           trade_cost(1, RS_GOLD, RS_ORE), trade_cost(2, RS_GOLD, RS_ORE), trade_cost(3, RS_GOLD, RS_ORE),
           trade_cost(1, RS_GOLD, RS_GEMS), trade_cost(2, RS_GOLD, RS_GEMS), trade_cost(3, RS_GOLD, RS_GEMS));
    if (home >= 0) {
        Castle *cs = &w.castles[home];
        uint8_t r[2];
        int g = castle_guest_hero(&w, home), h, st, ntiles;
        int32_t changed[48];
        HeroStats s;
        int32_t gold;
        printf("  home %s: hire status %d (guest %d), heroes %d, gold %ld, boat tile %d%s\n", cs->name,
               castle_hire_status(&w, home), g, kingdom_hero_count(&w, cs->color), (long)w.kingdoms[cs->color].res[RS_GOLD],
               castle_boat_tile(&w, home), castle_has_boat(&w, home) ? " (a boat there)" : "");
        if (g >= 0) { /* move the guest away for the test: off the map */
            world_remove_hero(&w, g);
            w.taken[w.heroes[g].st.id] |= HP_TAKEN; /* not for hire again in this test */
        }
        cs->buildings |= BUILD_MAGEGUILD1 | BUILD_MAGEGUILD2 | BUILD_MAGEGUILD3;
        w.kingdoms[cs->color].res[RS_GOLD] += 10000;
        kingdom_recruits(&w, cs->color, r);
        recruit_stats(&w, r[0], &s);
        gold = w.kingdoms[cs->color].res[RS_GOLD];
        h = castle_hire_hero(&w, home, r[0]);
        if (h < 0 && kingdom_hero_count(&w, cs->color) >= KINGDOM_HEROES_MAX)
            printf("  no hire: %d heroes already\n", kingdom_hero_count(&w, cs->color));
        else if (h < 0)
            fail(name, "the hire failed");
        else {
            const Hero *hh = &w.heroes[h];
            printf("  hired %s (level %u, %d spells known, was offered with %d): index %d at (%d,%d), mp %lu, gold %ld -> %ld; "
                   "now for hire %s / %s\n",
                   hh->name, hh->st.level, spells_known(&hh->st), spells_known(&s), h, hh->x, hh->y, (unsigned long)hh->move_points,
                   (long)gold, (long)w.kingdoms[cs->color].res[RS_GOLD], hero_name(w.kingdoms[cs->color].recruit[0]),
                   hero_name(w.kingdoms[cs->color].recruit[1]));
            if (hh->st.experience != s.experience || hh->st.attack != s.attack)
                fail(name, "the hired hero's stats are not the offered ones");
            if (w.hero_at[world_index(&w, cs->x, cs->y)] != h + 1 || w.kingdoms[cs->color].res[RS_GOLD] != gold - RECRUIT_HERO_COST)
                fail(name, "hero not placed or not paid");
            if (herostats_has_spell_book(&hh->st) && spells_known(&hh->st) <= spells_known(&s) && castle_mage_guild_level(cs))
                printf("    (learnt nothing new: wisdom / known)\n");
        }
        st = castle_hire_status(&w, home);
        if (h >= 0 && (st != HIRE_GUEST || castle_hire_hero(&w, home, w.kingdoms[cs->color].recruit[1]) >= 0))
            fail(name, "a second hire into an occupied castle");
        if (!castle_is_castle(cs)) {
            ntiles = castle_update_map_sprite(&w, home, changed, 48);
            printf("  town -> castle: %d map tiles changed\n", ntiles);
            if (ntiles < 10)
                fail(name, "too few castle tiles changed");
        }
    }
    /* a boat from the first castle by the sea */
    for (k = 0; k < w.ncastles; k++) {
        Castle *cs = &w.castles[k];
        int32_t ch[4];
        int t;
        if (!(cs->flags & CF_SEA) || cs->color >= 6)
            continue;
        cs->buildings |= BUILD_SHIPYARD;
        w.kingdoms[cs->color].res[RS_GOLD] += 2000;
        w.kingdoms[cs->color].res[RS_WOOD] += 20;
        t = castle_boat_tile(&w, k);
        printf("  shipyard %s: boat tile %d, boat there %d", cs->name, t, castle_has_boat(&w, k));
        if (t >= 0 && !castle_has_boat(&w, k)) {
            int n = castle_buy_boat(&w, k, ch, 4);
            printf(", bought: %d tile(s), type %u, boat there now %d, again %d", n, (unsigned)w.types[t], castle_has_boat(&w, k),
                   castle_buy_boat(&w, k, ch, 4));
            if (n != 1 || w.types[t] != OBJ_BOAT || !castle_has_boat(&w, k))
                fail(name, "the boat is not there");
        }
        printf("\n");
        break;
    }
    /* the offers, the hired hero and the boat survive a save */
    {
        SaveMapFile mf;
        uint8_t *buf;
        uint32_t blen;
        static World r;
        mf.name = path, mf.mp2 = data, mf.len = (uint32_t)len, mf.expansion = pol;
        if (save_write_mem(&w, NULL, &mf, &buf, &blen) != SAVE_OK)
            fail(name, "save");
        else {
            if (save_read(&r, NULL, buf, blen, data, (uint32_t)len) != SAVE_OK)
                fail(name, "load");
            else {
                for (c = 0; c < 6; c++)
                    if (memcmp(r.kingdoms[c].recruit, w.kingdoms[c].recruit, 2))
                        fail(name, "the offers differ after loading");
                if (r.nheroes != w.nheroes || memcmp(r.taken, w.taken, sizeof r.taken))
                    fail(name, "the heroes differ after loading");
                for (k = 0; k < w.map.w * w.map.h; k++) {
                    const MapTile *ta = &w.map.tiles[k], *tb = &r.map.tiles[k];
                    int differ = w.types[k] != r.types[k] || w.hero_at[k] != r.hero_at[k] || ta->num_parts != tb->num_parts, q;
                    for (q = 0; !differ && q < ta->num_parts; q++) {
                        const MapPart *pa = &w.map.parts[ta->first_part + q], *pb = &r.map.parts[tb->first_part + q];
                        differ = pa->icn_type != pb->icn_type || pa->index != pb->index || pa->layer != pb->layer;
                    }
                    if (differ) {
                        fail(name, "the map differs after loading (boat, hero, castle sprite)");
                        break;
                    }
                }
                for (k = 0; k < w.ncastles; k++)
                    if (memcmp(r.castles[k].guild, w.castles[k].guild, sizeof r.castles[k].guild))
                        fail(name, "the guilds differ after loading the save");
                world_free(&r);
            }
            free(buf);
        }
    }
    /* the same game loaded again: the same guilds */
    if (world_load(&w2, data, len, pol, seed) == 0) {
        for (k = 0; k < w.ncastles; k++)
            if (memcmp(w.castles[k].guild, w2.castles[k].guild, sizeof w.castles[k].guild))
                fail(name, "the guilds differ after loading again");
        for (k = 0; k < 7; k++)
            world_new_day(&w2);
        for (c = 0; c < 6; c++)
            if (w2.kingdoms[c].recruit[0] || w2.kingdoms[c].recruit[1])
                fail(name, "offers not reset at the new week");
        world_free(&w2);
    }
    world_free(&w);
    free(data);
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345u;
    int i = 1;
    if (argc > 2 && !strcmp(argv[1], "-s")) {
        seed = (uint32_t)strtoul(argv[2], NULL, 0);
        i = 3;
    }
    if (i >= argc) {
        fprintf(stderr, "usage: towntest [-s seed] MAPFILE...\n");
        return 2;
    }
    for (; i < argc; i++)
        run(argv[i], seed);
    printf(failures ? "%d failures\n" : "all fine\n", failures);
    return failures != 0;
}
