/* campaigntest: the campaigns' rules and state (host test tool for src/game/campaign.c).
 *
 *   campaigntest [-v] [MAPDIR]
 *
 * MAPDIR holds the user's campaign maps (.H2C / .HXC; default orig/gog/MAPS). Checks:
 *  1. The tables: every campaign's scenarios, their maps present and loadable (world_load),
 *     the scenarios after each one, the starting, last and betrayal scenarios as fheroes2 has
 *     them, three bonuses per scenario with their names and descriptions (fheroes2's texts for
 *     a sample), the awards per scenario.
 *  2. Every campaign played through, scenario by scenario (the first next scenario each time;
 *     Roland's betrayal branch into Archibald's campaign too), each scenario loaded as the game
 *     does (campaign_setup, world_load_setup, campaign_start_scenario) with each of its three
 *     bonuses in turn: the bonus applied (resources, the hero's artifact / troops / spell /
 *     skills, the starting race, Dragon Master's army), the awards obtained before applied
 *     (artifacts, spells, the carried-over army, Corlagon gone), the scenario's difficulty,
 *     then "won" (campaign_complete): finished, days, awards, the next scenario current.
 *  3. The rules' campaign parts: alliances (dwarves join, or let the hero pass), the Dwarfbane,
 *     the PoL wood bonus in the income, a hireable hero offered in the first week, Corlagon's
 *     award from a battle, the Ultimate Crown / Sphere of Negation placed, the Dragon City
 *     victory and its doubled guards, the sorceress villages' loss, the computer players allied
 *     in the final scenarios.
 *  4. Saved campaign games: save -> load restores the campaign state and the game (the save's
 *     bytes again after the load), a standard game's save leaves no campaign active; the state's
 *     own serialization round trip; the final score and its rating monster.
 * Deterministic. Exit status 1 on any FAIL. -v prints the bonuses and awards.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -O2 -o build/host/campaigntest src/game/tools/campaigntest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c
 * Run:
 *   build/host/campaigntest orig/gog/MAPS */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../action.h"
#include "../campaign.h"
#include "../gameover.h"
#include "../heroinfo.h"
#include "../kingdom.h"
#include "../mapinfo.h"
#include "../monster.h"
#include "../objinfo.h"
#include "../save.h"
#include "../tilestate.h"
#include "../townrules.h"
#include "../world.h"

static int verbose;
static unsigned long fails, checks;
static const char *mapdir = "orig/gog/MAPS";
static char where[64];

static void expect(const char *what, long got, long want)
{
    checks++;
    if (got != want) {
        fails++;
        printf("FAIL %s: %s (got %ld, want %ld)\n", where, what, got, want);
    }
}

static void expect_str(const char *what, const char *got, const char *want)
{
    checks++;
    if (strcmp(got, want)) {
        fails++;
        printf("FAIL %s: %s (got \"%s\", want \"%s\")\n", where, what, got, want);
    }
}

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    uint8_t *d;
    long n;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    d = malloc((size_t)n + 1);
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) {
        free(d);
        d = NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return d;
}

static void map_path(char *out, size_t n, const char *file)
{
    snprintf(out, n, "%s/%s", mapdir, file);
}

static int map_exists(const char *file, void *user)
{
    char p[512];
    FILE *f;
    (void)user;
    map_path(p, sizeof p, file);
    if ((f = fopen(p, "rb")))
        fclose(f);
    return f != NULL;
}

static int is_hxc(const char *file)
{
    size_t n = strlen(file);
    return n > 3 && (file[n - 2] == 'X' || file[n - 2] == 'x');
}

static World world, ref;
static uint8_t *mapdata;
static size_t maplen;

/* The scenario current in `campaign` loaded as the game does. 0 on success. */
static int load_scenario(World *w, int restart)
{
    const CampScenario *sc = campaign_scenario(campaign.current);
    char p[512];
    WorldSetup st;
    free(mapdata);
    map_path(p, sizeof p, sc->file);
    if (!(mapdata = read_file(p, &maplen)))
        return -1;
    campaign.active = 1; /* before the load: the Ultimate Artifact, the alliances */
    campaign_setup(&campaign, mapdata, &st);
    if (world_load_setup(w, mapdata, maplen, is_hxc(sc->file), 0x2F6B1D3u, &st) != 0)
        return -1;
    campaign_start_scenario(&campaign, w, restart);
    return 0;
}

static int human_heroes(const World *w, int *first)
{
    int i, n = 0;
    *first = -1;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].color == w->human) {
            if (*first < 0)
                *first = i;
            n++;
        }
    return n;
}

static int find_hero(const World *w, unsigned id)
{
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].st.id == id)
            return i;
    return -1;
}

static int has_spell(const HeroStats *s, unsigned sp)
{
    return (s->spells[sp / 32] >> (sp % 32)) & 1;
}

/* ---------------------------------------------------------------- 1. the tables */

static void test_tables(void)
{
    static const struct {
        int camp, starting, last[2], nlast, betrayal;
    } t[CAMP_COUNT] = {
        { CAMP_ROLAND, 0, { 9, -1 }, 1, 10 },     { CAMP_ARCHIBALD, 0, { 10, -1 }, 1, 11 },
        { CAMP_POL, 0, { 7, -1 }, 1, -1 },        { CAMP_DESCENDANTS, 0, { 7, -1 }, 1, -1 },
        { CAMP_WIZARDS_ISLE, 0, { 3, -1 }, 1, -1 }, { CAMP_VOYAGE_HOME, 0, { 2, 3 }, 2, -1 },
    };
    static const int counts[CAMP_COUNT] = { 11, 12, 8, 8, 4, 4 };
    int c, i, k;
    char name[96], desc[400];
    for (c = 0; c < CAMP_COUNT; c++) {
        CampId st[4];
        int n = campaign_starting(c, st), nlast = 0;
        snprintf(where, sizeof where, "%s tables", campaign_name(c));
        expect("scenario count", campaign_scenario_count(c), counts[c]);
        expect("starting scenarios", n, 1);
        expect("starting scenario", n ? st[0].scenario : -1, t[c].starting);
        expect("maps present", campaign_maps_present(c, map_exists, NULL), 1);
        for (i = 0; i < campaign_scenario_count(c); i++) {
            const CampScenario *sc = campaign_scenario(camp_id(c, i));
            CampId next[2];
            int nn = campaign_after(camp_id(c, i), next);
            char p[512];
            size_t len;
            uint8_t *d;
            MapInfo mi;
            snprintf(where, sizeof where, "%s %d %s", campaign_name(c), i + 1, sc->file);
            for (k = 0; k < nn; k++)
                expect("next scenario valid", campaign_scenario(next[k]) != NULL, 1);
            if (campaign_is_last(camp_id(c, i))) {
                expect("last scenario", i == t[c].last[0] || i == t[c].last[1], 1);
                nlast++;
            }
            expect("betrayal", campaign_is_betrayal(camp_id(c, i)), i == t[c].betrayal);
            expect("three bonuses", sc->nbonus, 3);
            for (k = 0; k < sc->nbonus; k++) {
                campaign_bonus_name(&sc->bonus[k], name, sizeof name);
                campaign_bonus_desc(&sc->bonus[k], desc, sizeof desc);
                expect("bonus name", name[0] != 0 && strcmp(name, "Unknown") != 0, 1);
                expect("bonus description", desc[0] != 0, 1);
                if (verbose)
                    printf("  %s %2d bonus %d: %-20s %s\n", campaign_name(c), i + 1, k + 1, name, desc);
            }
            map_path(p, sizeof p, sc->file);
            d = read_file(p, &len);
            expect("map read", d != NULL, 1);
            if (d) {
                World *w = malloc(sizeof *w);
                expect("map header", mapinfo_read(d, len, &mi), 0);
                expect("map loads", world_load(w, d, len, is_hxc(sc->file), 1), 0);
                world_free(w);
                free(w);
                free(d);
            }
        }
        snprintf(where, sizeof where, "%s tables", campaign_name(c));
        expect("last scenarios", nlast, t[c].nlast);
    }
    /* fheroes2's names for a sample */
    snprintf(where, sizeof where, "bonus names");
    {
        static const struct {
            int c, s, b;
            const char *name;
        } names[] = {
            { CAMP_ROLAND, 0, 0, "2000 Gold" },         { CAMP_ROLAND, 0, 1, "Thunder Mace" },       { CAMP_ROLAND, 0, 2, "Gauntlets" },
            { CAMP_ROLAND, 1, 0, "Wizard" },            { CAMP_ROLAND, 5, 1, "Summon Earth" },       { CAMP_ROLAND, 6, 2, "Breastplate" },
            { CAMP_ARCHIBALD, 7, 0, "Basic Logistics" }, { CAMP_ARCHIBALD, 6, 0, "Necromancer" },    { CAMP_POL, 5, 1, "3 Crusaders" },
            { CAMP_POL, 4, 2, "2 Defense Skill" },            { CAMP_POL, 6, 2, "Animate Dead" },          { CAMP_POL, 7, 2, "Advanced Estates" },
            { CAMP_DESCENDANTS, 5, 0, "-1000 Gold" },   { CAMP_VOYAGE_HOME, 0, 0, "Nomad Boots" },
        };
        size_t j;
        for (j = 0; j < sizeof names / sizeof *names; j++) {
            campaign_bonus_name(&campaign_scenario(camp_id(names[j].c, names[j].s))->bonus[names[j].b], name, sizeof name);
            expect_str("bonus name", name, names[j].name);
        }
        campaign_bonus_desc(&campaign_scenario(camp_id(CAMP_DESCENDANTS, 5))->bonus[0], desc, sizeof desc);
        expect_str("negative resource", desc, "The kingdom will have 1000 less Gold at the start of the scenario.");
        campaign_bonus_desc(&campaign_scenario(camp_id(CAMP_POL, 5))->bonus[1], desc, sizeof desc);
        expect_str("troop", desc, "The main hero will have 3 crusaders at the start of the scenario.");
    }
    snprintf(where, sizeof where, "award names");
    {
        CampAward a[3];
        campaign_reset(&campaign);
        expect("awards Archibald 4", campaign_scenario_awards(camp_id(CAMP_ARCHIBALD, 3), a), 2);
        campaign_award_name(&a[1], name, sizeof name);
        expect_str("Dwarfbane", name, "Dwarfbane");
        campaign_award_desc(&campaign, &a[1], desc, sizeof desc);
        expect_str("Dwarfbane", desc, "Dwarves, Battle Dwarves will always run away from your army.");
        campaign_scenario_awards(camp_id(CAMP_ROLAND, 8), a);
        campaign_award_name(&a[0], name, sizeof name);
        expect_str("Corlagon", name, "Lord Corlagon defeated");
        campaign_scenario_awards(camp_id(CAMP_POL, 2), a);
        campaign_award_name(&a[1], name, sizeof name);
        expect_str("wood bonus", name, "Wood bonus");
        campaign_award_desc(&campaign, &a[1], desc, sizeof desc);
        expect_str("wood bonus", desc, "The kingdom will have +2 Wood each day.");
    }
}

/* ---------------------------------------------------------------- 2. playing through */

/* Checks one scenario with bonus b against the same map loaded without a bonus. */
static void check_bonus(const CampScenario *sc, int b)
{
    const CampBonus *bn = &sc->bonus[b];
    CampaignState keep = campaign;
    int i, h0, hero = -1, ref_hero;
    campaign.bonus = -1;
    load_scenario(&ref, 0);
    campaign = keep;
    if (load_scenario(&world, 0) != 0) {
        expect("scenario loads", 0, 1);
        return;
    }
    human_heroes(&world, &h0);
    /* the bonus hero: compare with the reference */
    for (i = 0; i < world.nheroes; i++)
        if (memcmp(&world.heroes[i].st, &ref.heroes[i].st, sizeof world.heroes[i].st) && world.heroes[i].color == world.human)
            hero = i;
    ref_hero = hero >= 0 ? hero : h0;
    switch (bn->type) {
    case CB_RESOURCES: {
        long want = ref.kingdoms[ref.human].res[bn->sub] + bn->amount;
        expect("resources", world.kingdoms[world.human].res[bn->sub], want < 0 ? 0 : want);
        break;
    }
    case CB_ARTIFACT:
        expect("bonus artifact", hero >= 0 && herostats_has_artifact(&world.heroes[hero].st, bn->sub), 1);
        if (bn->spell)
            expect("scroll's spell", hero >= 0 && has_spell(&world.heroes[hero].st, bn->spell), 1);
        break;
    case CB_TROOP: {
        unsigned n = 0;
        for (i = 0; hero >= 0 && i < ARMY_SLOTS; i++)
            if (world.heroes[hero].st.army.t[i].monster == bn->sub)
                n += world.heroes[hero].st.army.t[i].count;
        expect("bonus troops", (long)n >= bn->amount, 1);
        break;
    }
    case CB_SPELL:
        expect("bonus spell", hero >= 0 && has_spell(&world.heroes[hero].st, bn->sub), 1);
        break;
    case CB_STARTING_RACE:
        expect("starting race", world.race[world.human], bn->sub);
        break;
    case CB_STARTING_RACE_AND_ARMY:
        expect("starting race", world.race[world.human], bn->sub);
        expect("5000 experience", hero >= 0 && world.heroes[hero].st.experience >= 5000, 1);
        expect("three stacks", hero >= 0 ? (long)army_troop_count(&world.heroes[hero].st.army) : 0, 3);
        break;
    case CB_SKILL_PRIMARY: {
        const HeroStats *s = &world.heroes[ref_hero].st, *r = &ref.heroes[ref_hero].st;
        int d = bn->sub == PS_ATTACK ? s->attack - r->attack : bn->sub == PS_DEFENSE ? s->defense - r->defense
                : bn->sub == PS_POWER ? s->power - r->power : s->knowledge - r->knowledge;
        expect("primary skill", d, bn->amount);
        break;
    }
    case CB_SKILL_SECONDARY:
        expect("secondary skill", (long)herostats_skill_level(&world.heroes[ref_hero].st, bn->sub) >= bn->amount, 1);
        break;
    default:
        break;
    }
    world_free(&ref);
}

/* The awards obtained before applied to this scenario (from fheroes2's tables). */
static void check_awards(void)
{
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n = campaign_obtained_awards(&campaign, a, CAMP_MAX_AWARDS + 1), i, h, k;
    for (i = 0; i < n; i++) {
        if (campaign.current.scenario < a[i].start)
            continue;
        human_heroes(&world, &h);
        switch (a[i].type) {
        case CA_GET_ARTIFACT: {
            int got = 0;
            for (k = 0; k < world.nheroes; k++)
                if (!world.heroes[k].gone && world.heroes[k].color == world.human && herostats_has_artifact(&world.heroes[k].st, a[i].sub))
                    got = 1;
            expect("award artifact carried over", got, 1);
            break;
        }
        case CA_GET_SPELL: {
            int got = 0;
            for (k = 0; k < world.nheroes; k++)
                if (!world.heroes[k].gone && world.heroes[k].color == world.human && has_spell(&world.heroes[k].st, a[i].sub))
                    got = 1;
            expect("award spell carried over", got, 1);
            break;
        }
        case CA_DEFEAT_ENEMY_HERO:
            expect("defeated hero gone", find_hero(&world, a[i].sub) < 0, 1);
            break;
        case CA_CARRY_OVER_FORCES: {
            int got = 0;
            for (k = 0; k < world.nheroes; k++)
                if (!world.heroes[k].gone && world.heroes[k].color == world.human &&
                    !memcmp(world.heroes[k].st.army.t, campaign.carry, sizeof campaign.carry))
                    got = 1;
            expect("army carried over", got, 1);
            break;
        }
        default:
            break;
        }
    }
}

/* The "victory": a known army in the first hero (the carried-over forces), then complete. */
static int win(void)
{
    int h;
    if (human_heroes(&world, &h) && h >= 0) {
        army_clear(&world.heroes[h].st.army);
        army_add(&world.heroes[h].st.army, MON_PALADIN, 10 + campaign.current.scenario);
        army_add(&world.heroes[h].st.army, MON_PEASANT, 100);
    }
    world.day = 20 + campaign.current.scenario;
    return campaign_complete(&campaign, &world);
}

static void play(int camp, const int *path_choice, const char *label)
{
    int steps = 0, done = 0;
    unsigned days = 0;
    CampId st[4];
    campaign_reset(&campaign);
    campaign_starting(camp, st);
    campaign_set_current(&campaign, st[0], -1);
    while (!done && steps < 20) {
        const CampScenario *sc = campaign_scenario(campaign.current);
        CampId was = campaign.current, next[2];
        int b, nn;
        snprintf(where, sizeof where, "%s %s %d", label, campaign_name(was.campaign), was.scenario + 1);
        for (b = 0; b < sc->nbonus; b++) {
            campaign.bonus = (int8_t)b;
            check_bonus(sc, b);
            world_free(&world);
        }
        campaign.bonus = (int8_t)(steps % sc->nbonus);
        if (load_scenario(&world, 0) != 0) {
            expect("scenario loads", 0, 1);
            return;
        }
        check_awards();
        expect("game difficulty", world.difficulty,
               campaign_game_difficulty(&campaign, (int)(world.map.info[4] | world.map.info[5] << 8)));
        if (verbose)
            printf("%s: %s (%s), bonus %d, difficulty %u\n", where, sc->name, sc->file, campaign.bonus + 1, world.difficulty);
        nn = campaign_after(was, next);
        days += 20 + was.scenario;
        done = win();
        world_free(&world);
        expect("finished", campaign.finished[campaign.nfinished - 1].scenario, was.scenario);
        expect("days", (long)campaign_days(&campaign), (long)days);
        expect("campaign over at the last", done, nn == 0);
        if (!done) {
            int k = path_choice ? path_choice[steps] : 0;
            if (k > 0 && k < nn) /* another of the next scenarios */
                campaign_set_current(&campaign, next[k], -1);
            expect("next current", camp_eq(campaign.current, next[k < nn ? k : 0]), 1);
        }
        steps++;
    }
    snprintf(where, sizeof where, "%s %s", label, campaign_name(camp));
    if (verbose) {
        CampAward a[CAMP_MAX_AWARDS + 1];
        int n = campaign_obtained_awards(&campaign, a, CAMP_MAX_AWARDS + 1), i;
        char name[64];
        printf("%s: %d scenarios, %u days, score %u (%s), awards:", where, campaign.nfinished, campaign_days(&campaign),
               campaign_score(&campaign), monster_info(campaign_day_monster(campaign_score(&campaign)))->name);
        for (i = 0; i < n; i++) {
            campaign_award_name(&a[i], name, sizeof name);
            printf(" [%s]", name);
        }
        printf("\n");
    }
}

/* ---------------------------------------------------------------- 3. the rules */

static int monster_tile(const World *w, unsigned mon)
{
    int i;
    for (i = 0; i < w->map.w * w->map.h; i++)
        if (w->types[i] == OBJ_MONSTER && tilestate_monster(w, i, OBJ_MONSTER) == mon)
            return i;
    return -1;
}

static void test_rules(void)
{
    const char *jt = NULL, *ft = NULL;
    int h, k, n;
    uint32_t cnt, gold, cond;
    int32_t inc[RS_COUNT], inc0[RS_COUNT];

    /* Roland: the Dwarven Alliance after "Save the Dwarves" */
    snprintf(where, sizeof where, "rules: dwarven alliance");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ROLAND, 2), 0);
    campaign_complete(&campaign, &world);
    load_scenario(&world, 0); /* Carator Mines */
    human_heroes(&world, &h);
    expect("alliance", campaign_join(&world, h, MON_DWARF, &jt, &ft), CJ_ALLIANCE);
    expect("alliance with the upgrade", campaign_join(&world, h, MON_BATTLE_DWARF, &jt, &ft), CJ_ALLIANCE);
    expect_str("joining", jt, "The dwarves recognize their allies and gladly join your forces.");
    expect("no alliance with elves", campaign_join(&world, h, MON_ELF, &jt, &ft), CJ_NONE);
    if ((k = monster_tile(&world, MON_DWARF)) >= 0 || (k = monster_tile(&world, MON_BATTLE_DWARF)) >= 0)
        expect("join solution on the map", action_join_solution(&world, h, k, &cnt, &gold), AJ_ALLIANCE);
    for (k = 0; k < 6; k++)
        if (world.kingdoms[k].control == CONTROL_AI) {
            int i;
            for (i = 0; i < world.nheroes; i++)
                if (!world.heroes[i].gone && world.heroes[i].color == k) {
                    expect("not for the computer", campaign_join(&world, i, MON_DWARF, &jt, &ft), CJ_NONE);
                    break;
                }
            break;
        }
    world_free(&world);

    /* Archibald: the Dwarfbane and the Ogre Alliance after "Slay the Dwarves" */
    snprintf(where, sizeof where, "rules: dwarfbane");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ARCHIBALD, 3), 0);
    campaign_complete(&campaign, &world);
    load_scenario(&world, 0);
    human_heroes(&world, &h);
    expect("bane", campaign_join(&world, h, MON_DWARF, &jt, &ft), CJ_BANE);
    expect_str("fleeing", ft, "\"The Dwarfbane!!!!, run for your lives.\"");
    expect("ogre alliance", campaign_join(&world, h, MON_OGRE_LORD, &jt, &ft), CJ_ALLIANCE);
    world_free(&world);

    /* The Price of Loyalty: +2 wood a day after "Island of Chaos"; the Elven Alliance */
    snprintf(where, sizeof where, "rules: wood bonus");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_POL, 2), 0);
    campaign_complete(&campaign, &world);
    load_scenario(&world, 0);
    world_kingdom_income(&world, world.human, inc);
    campaign.active = 0;
    world_kingdom_income(&world, world.human, inc0);
    campaign.active = 1;
    expect("wood income +2", inc[RS_WOOD] - inc0[RS_WOOD], 2);
    expect("gold income the same", inc[RS_GOLD] - inc0[RS_GOLD], 0);
    for (k = 0; k < 6; k++)
        if (world.kingdoms[k].control == CONTROL_AI) {
            world_kingdom_income(&world, (uint8_t)k, inc);
            campaign.active = 0;
            world_kingdom_income(&world, (uint8_t)k, inc0);
            campaign.active = 1;
            expect("no bonus for the computer", inc[RS_WOOD] - inc0[RS_WOOD], 0);
            break;
        }
    {
        int32_t w0 = world.kingdoms[world.human].res[RS_WOOD];
        world_new_day(&world);
        expect("wood the next day", world.kingdoms[world.human].res[RS_WOOD] - w0 >= 2, 1);
    }
    world_free(&world);

    /* Roland: Eliza for hire in the first week after "Defender" */
    snprintf(where, sizeof where, "rules: hireable hero");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ROLAND, 5), 0);
    campaign_complete(&campaign, &world);
    load_scenario(&world, 0); /* The Gauntlet */
    {
        uint8_t rec[2];
        kingdom_recruits(&world, world.human, rec);
        expect("Eliza offered", rec[0], HERO_ELIZA);
        expect("hireable", campaign_hireable(HERO_ELIZA), 1);
        expect("not Brax", campaign_hireable(HERO_BRAX), 0);
    }
    world_free(&world);

    /* Roland: Corlagon defeated in "Corlagon's Defense" -> gone in "Final Justice" */
    snprintf(where, sizeof where, "rules: Corlagon");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ROLAND, 8), 0);
    load_scenario(&world, 0);
    k = find_hero(&world, HERO_CORLAGON);
    expect("Corlagon on the map", k >= 0, 1);
    if (k >= 0) {
        campaign_hero_defeated(&world, k);
        expect("award", campaign.nawards, 1);
    }
    campaign_complete(&campaign, &world);
    world_free(&world);
    load_scenario(&world, 0);
    expect("Final Justice", campaign.current.scenario, 9);
    expect("Corlagon gone", find_hero(&world, HERO_CORLAGON), -1);
    /* all computer players allied */
    {
        uint8_t ai = 0;
        for (k = 0; k < 6; k++)
            if (world.kingdoms[k].control == CONTROL_AI)
                ai |= (uint8_t)(1u << k);
        for (k = 0, n = 0; k < 6; k++)
            if (ai & (1u << k)) {
                expect("allied", world.cond.friends[k], ai);
                n++;
            }
        expect("computer players", n >= 2, 1);
    }
    world_free(&world);

    /* The Crown and the Sphere of Negation as the Ultimate Artifact */
    snprintf(where, sizeof where, "rules: ultimate artifact");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ROLAND, 7), 0);
    load_scenario(&world, 0);
    {
        int tile;
        unsigned art;
        world_ultimate(&world, &tile, &art);
        expect("the Ultimate Crown", art, ART_ULTIMATE_CROWN);
    }
    world_free(&world);
    campaign_set_current(&campaign, camp_id(CAMP_WIZARDS_ISLE, 2), 0);
    load_scenario(&world, 0);
    {
        int tile;
        unsigned art;
        world_ultimate(&world, &tile, &art);
        expect("the Sphere of Negation", art, ART_SPHERE_NEGATION);
    }
    world_free(&world);

    /* Archibald: Dragon Master won by the Dragon City */
    snprintf(where, sizeof where, "rules: Dragon City");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ARCHIBALD, 6), 0);
    load_scenario(&world, 0);
    expect("guards doubled", campaign_dragon_city_count(), 2);
    expect("not won yet", gameover_kingdom_wins(&world, world.human), GO_NONE);
    {
        int t;
        for (t = 0; t < world.map.w * world.map.h && world.types[t] != OBJ_DRAGON_CITY; t++)
            ;
        expect("Dragon City on the map", t < world.map.w * world.map.h, 1);
        human_heroes(&world, &h);
        if (t < world.map.w * world.map.h && h >= 0) {
            char msg[200];
            visit_set(&world, h, t, OBJ_DRAGON_CITY, 1);
            expect("won", gameover_kingdom_wins(&world, world.human), GO_WINS_SIDE);
            gameover_win_message(&world, GO_WINS_SIDE, msg, sizeof msg);
            expect_str("the message", msg, "Dragon city has fallen! You are now the Master of the Dragons.");
        }
    }
    (void)cond;
    world_free(&world);
    campaign.active = 0;
    expect("one dragon each outside the campaign", campaign_dragon_city_count(), 1);

    /* Roland: "Save the Dwarves" lost with the sorceress villages */
    snprintf(where, sizeof where, "rules: sorceress villages");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ROLAND, 2), 0);
    load_scenario(&world, 0);
    expect("not lost", gameover_kingdom_loss(&world, world.human), GO_NONE);
    for (k = 0, n = 0; k < world.ncastles; k++)
        if (world.castles[k].color == world.human && !(world.castles[k].buildings & BUILD_CASTLE) && world.castles[k].race == R_SORCERESS) {
            world.castles[k].color = C_NONE;
            n++;
        }
    expect("sorceress villages", n > 0, 1);
    expect("lost", gameover_kingdom_loss(&world, world.human), GO_LOSS_ALL);
    world_free(&world);
}

/* ---------------------------------------------------------------- 4. saved games */

static void test_saves(void)
{
    uint8_t *buf = NULL, *buf2 = NULL, sb[CAMPAIGN_SAVE_MAX];
    uint32_t len = 0, len2 = 0;
    SaveMapFile mf;
    SaveInfo si;
    CampaignState keep, back;
    int n;
    snprintf(where, sizeof where, "saves");
    campaign_reset(&campaign);
    campaign_set_current(&campaign, camp_id(CAMP_ROLAND, 0), 1);
    campaign_complete(&campaign, &world); /* scenario 2 current, one finished */
    campaign_set_current(&campaign, campaign.current, 2);
    campaign_set_difficulty(&campaign, CDIFF_INCREASED, 0);
    load_scenario(&world, 0);
    keep = campaign;
    mf.name = "CAMPG02.H2C";
    mf.mp2 = mapdata;
    mf.len = (uint32_t)maplen;
    mf.expansion = 0;
    expect("save", save_write_mem(&world, NULL, &mf, &buf, &len), SAVE_OK);
    expect("peek", save_peek(buf, len, &si), SAVE_OK);
    expect("campaign flag", si.campaign, 1);
    campaign_reset(&campaign); /* another state meanwhile */
    world_free(&world);
    expect("load", save_read(&world, NULL, buf, len, mapdata, (uint32_t)maplen), SAVE_OK);
    expect("campaign active", campaign.active, 1);
    expect("state restored", memcmp(&campaign, &keep, sizeof keep), 0);
    expect("save again", save_write_mem(&world, NULL, &mf, &buf2, &len2), SAVE_OK);
    expect("same bytes", len == len2 && !memcmp(buf, buf2, len), 1);
    world_free(&world);
    free(buf);
    free(buf2);
    /* a standard game's save: no campaign afterwards */
    campaign.active = 0;
    world_load(&world, mapdata, maplen, 0, 7);
    expect("standard save", save_write_mem(&world, NULL, &mf, &buf, &len), SAVE_OK);
    expect("peek", save_peek(buf, len, &si), SAVE_OK);
    expect("no campaign flag", si.campaign, 0);
    campaign.active = 1;
    world_free(&world);
    expect("load", save_read(&world, NULL, buf, len, mapdata, (uint32_t)maplen), SAVE_OK);
    expect("campaign not active", campaign.active, 0);
    world_free(&world);
    free(buf);
    /* the state's serialization */
    keep.nawards = 3, keep.awards[0] = 2, keep.awards[1] = 5, keep.awards[2] = 10;
    keep.carry[0].monster = MON_TITAN, keep.carry[0].count = 1234;
    n = campaign_write(&keep, sb);
    expect("state size", n <= CAMPAIGN_SAVE_MAX, 1);
    expect("state read", campaign_read(&back, sb, n), 0);
    back.active = keep.active;
    expect("state round trip", memcmp(&back, &keep, sizeof keep), 0);
    expect("truncated state", campaign_read(&back, sb, n - 1), -1);
    /* score: days x difficulty percent; the rating monster by days */
    campaign_reset(&campaign);
    campaign.nfinished = 2, campaign.days[0] = 100, campaign.days[1] = 50;
    campaign_set_difficulty(&campaign, CDIFF_DECREASED, 1);
    expect("score decreased", campaign_score(&campaign), 187);
    campaign_set_difficulty(&campaign, CDIFF_INCREASED, 0);
    expect("min difficulty kept", campaign.min_difficulty, CDIFF_DECREASED);
    expect("monster 1 day", campaign_day_monster(1), MON_BLACK_DRAGON);
    expect("monster 300 days", campaign_day_monster(300), MON_BLACK_DRAGON);
    expect("monster 301 days", campaign_day_monster(301), MON_TITAN);
    expect("monster 10000 days", campaign_day_monster(10000), MON_PEASANT);
    campaign_reset(&campaign);
}

int main(int argc, char **argv)
{
    static const int betrayal_path[] = { 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }; /* Roland 4 -> Betrayal */
    static const int archibald_alt[] = { 0, 1, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    int c, i;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else
            mapdir = argv[i];
    }
    test_tables();
    for (c = 0; c < CAMP_COUNT; c++)
        play(c, NULL, "play");
    play(CAMP_ROLAND, betrayal_path, "betrayal");
    snprintf(where, sizeof where, "betrayal");
    expect("ends in Archibald's campaign", campaign.current.campaign, CAMP_ARCHIBALD);
    expect("Archibald's last", campaign.finished[campaign.nfinished - 1].scenario, 10);
    play(CAMP_ARCHIBALD, archibald_alt, "branches");
    test_rules();
    test_saves();
    free(mapdata);
    printf("campaigntest: %lu checks, %lu failures\n", checks, fails);
    return fails ? 1 : 0;
}
