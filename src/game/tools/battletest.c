/* battletest: battles between armies, both sides played by the battle AI (battle*.c), with the
 * event log and the result; damage formula checks; AI decision timing.
 *
 *   battletest                 the standard matchups, 20 seeds each, summary per matchup
 *   battletest -v [-s SEED]    ... and the full event log of the first battle of each
 *   battletest -n N            N seeds per matchup
 *   battletest -m K            only matchup K (1-based)
 *   battletest -d              damage checks only (soft double vs double, hand-computed cases)
 *   battletest -S [-n N] [-v]  sieges: rule checks (towers, captain, catapult, moat, walls,
 *                              Earthquake), siege matchups and N random sieges per castle
 *                              configuration with invariants checked after every command
 *   battletest A D             a custom matchup: armies as "Peasant:50,Archer:10" (monster
 *                              names as in monster.c, singular or plural, case-insensitive)
 *
 * Build (from the project root):
 *   cc -std=c99 -O2 -Wall -Wextra -Isrc/game -o build/host/battletest src/game/tools/battletest.c \
 *      src/game/battle.c src/game/battle_board.c src/game/battle_unit.c src/game/battle_path.c \
 *      src/game/battle_spell.c src/game/battle_ai.c src/game/battle_siege.c src/game/monster.c src/game/army.c \
 *      src/game/herodata.c src/game/rnd.c
 * For the Amiga add -DNO_DOUBLE_CHECK to leave out the double precision reference (it needs
 * floating point) and build with tools/m68k-gcc m68k-amigaos-gcc -noixemul -m68030 -msoft-float.
 * To run it under vamos add -DNO_STACK_SWAP -DNO_CLOCK; the battle log must then be identical
 * to the host build (the rules are deterministic integer code). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef NO_CLOCK /* vamos (host Amiga emulation) has no timer.device */
#undef clock
#define clock() ((clock_t)0)
#endif

#include "battle.h"
#include "battle_int.h"
#include "castle.h"
#include "ground.h"
#include "herodata.h"
#include "monster.h"
#include "rnd.h"

#if defined(__amigaos__) && !defined(NO_STACK_SWAP)
unsigned long __stack = 65536; /* libnix: the default 4 KB shell stack is too small */
#endif

static int verbose;
static clock_t ai_clock, ai_max;
static unsigned long ai_calls;

/* --- printing --- */

static const char *uname(const Battle *b, int i)
{
    static char buf[4][48];
    static int k;
    char *s;

    if (i < 0)
        return "-";
    s = buf[k++ & 3];
    snprintf(s, 48, "%c%d:%s", b->u[i].side ? 'D' : 'A', i, monster_info(b->u[i].monster)->name);
    return s;
}

static const char *structure_name(int t)
{
    static const char *const n[BS_COUNT] = { "nothing", "wall 1", "wall 2", "wall 3", "wall 4", "top tower", "bottom tower",
                                             "bridge", "keep", "top bridge tower", "bottom bridge tower" };
    return t >= 0 && t < BS_COUNT ? n[t] : "?";
}

static void print_event(const Battle *b, const BattleEvent *e)
{
    int i;

    switch (e->type) {
    case BE_ROUND: printf("  -- round %d --\n", e->a); break;
    case BE_TURN: printf("  %s (%u) turn\n", uname(b, e->unit), b->u[e->unit].count); break;
    case BE_MORALE_GOOD: printf("    %s: good morale, acts again\n", uname(b, e->unit)); break;
    case BE_MORALE_BAD: printf("    %s: bad morale, loses its turn\n", uname(b, e->unit)); break;
    case BE_LUCK_GOOD: printf("    %s: good luck\n", uname(b, e->unit)); break;
    case BE_LUCK_BAD: printf("    %s: bad luck\n", uname(b, e->unit)); break;
    case BE_MOVE:
        printf("    %s walks", uname(b, e->unit));
        for (i = 0; i < e->npath; i++)
            printf(" %d", e->path[i]);
        printf(" -> %d/%d\n", e->a, e->b);
        break;
    case BE_FLY: printf("    %s flies to %d/%d\n", uname(b, e->unit), e->a, e->b); break;
    case BE_FACE: printf("    %s faces %s\n", uname(b, e->unit), e->a ? "left" : "right"); break;
    case BE_ATTACK:
        printf("    %s %s %s at %d%s%s\n", uname(b, e->unit), (e->flags & BEF_RANGED) ? "shoots" : "attacks",
               uname(b, e->target), e->a, (e->flags & BEF_RETALIATION) ? " (retaliation)" : "",
               (e->flags & BEF_DOUBLE) ? " (second strike)" : "");
        break;
    case BE_DAMAGE:
        printf("      %s takes %lu damage, %lu killed%s\n", uname(b, e->unit), (unsigned long)e->value,
               (unsigned long)e->value2, (e->flags & BEF_DIED) ? ", stack destroyed" : "");
        break;
    case BE_HALVING: printf("      %s destroys half of %s\n", uname(b, e->unit), uname(b, e->target)); break;
    case BE_DRAIN: printf("      %s regains %lu\n", uname(b, e->unit), (unsigned long)e->value2); break;
    case BE_SPELL:
        if (e->unit >= 0)
            printf("    %s casts %s on %s\n", uname(b, e->unit), spell_info((unsigned)e->a)->name, uname(b, e->target));
        else
            printf("    hero %c casts %s at %d\n", e->side ? 'D' : 'A', spell_info((unsigned)e->a)->name, e->b);
        break;
    case BE_RESIST: printf("      %s resists %s\n", uname(b, e->unit), spell_info((unsigned)e->a)->name); break;
    case BE_SPELL_APPLY:
        printf("      %s: %s", uname(b, e->unit), spell_info((unsigned)e->a)->name);
        if (e->value2)
            printf(", %lu raised", (unsigned long)e->value2);
        printf("\n");
        break;
    case BE_TELEPORT: printf("      %s teleported to %d/%d\n", uname(b, e->unit), e->a, e->b); break;
    case BE_SUMMON: printf("      %s summoned (%u)\n", uname(b, e->unit), b->u[e->unit].initial); break;
    case BE_DIED: printf("      %s dies\n", uname(b, e->unit)); break;
    case BE_SKIP: printf("    %s skips\n", uname(b, e->unit)); break;
    case BE_EXPIRE: printf("    %s: spell %08lx ends\n", uname(b, e->unit), (unsigned long)e->value); break;
    case BE_RETREAT: printf("    hero %c retreats\n", e->side ? 'D' : 'A'); break;
    case BE_SURRENDER: printf("    hero %c surrenders (%lu gold)\n", e->side ? 'D' : 'A', (unsigned long)e->value); break;
    case BE_OVER: printf("  == over, winner %s ==\n", e->side == 0 ? "attacker" : e->side == 1 ? "defender" : "none"); break;
    case BE_CATAPULT:
        printf("    catapult shoots at %s: %s, damage %lu, condition now %lu%s\n", structure_name(e->a), e->b ? "hit" : "miss",
               (unsigned long)e->value, (unsigned long)e->value2, (e->flags & BEF_DESTROYED) ? ", destroyed" : "");
        break;
    case BE_TOWER:
        printf("    %s tower shoots %s: %lu damage, %lu killed%s\n", e->a == BT_LEFT ? "left" : e->a == BT_RIGHT ? "right" : "central",
               uname(b, e->unit), (unsigned long)e->value, (unsigned long)e->value2, (e->flags & BEF_DIED) ? ", stack destroyed" : "");
        break;
    case BE_EARTHQUAKE:
        printf("      earthquake hits %s: damage %lu, condition now %lu%s\n", structure_name(e->a), (unsigned long)e->value,
               (unsigned long)e->value2, (e->flags & BEF_DESTROYED) ? ", destroyed" : "");
        break;
    case BE_DESTROYED: printf("      %s destroyed\n", structure_name(e->a)); break;
    case BE_BRIDGE:
        printf("    bridge %s for %s (step %lu)\n", e->a == BRIDGE_DOWN ? "lowered" : e->a == BRIDGE_UP ? "raised" : "destroyed",
               uname(b, e->unit), (unsigned long)e->value);
        break;
    default: printf("    event %d\n", e->type); break;
    }
}

static void print_events(const Battle *b, const BattleEvents *ev)
{
    int i;

    for (i = 0; i < ev->n; i++)
        print_event(b, &ev->ev[i]);
    if (ev->lost)
        printf("    (%d events lost)\n", ev->lost);
}

void log_fn(const Battle *b, const BattleCommand *cmd, const BattleEvents *ev, void *ctx);
void log_fn(const Battle *b, const BattleCommand *cmd, const BattleEvents *ev, void *ctx)
{
    (void)cmd;
    (void)ctx;
    if (verbose)
        print_events(b, ev);
}

static void print_board(const Battle *b)
{
    int y, x;

    for (y = 0; y < BATTLE_H; y++) {
        printf("   %s", (y & 1) ? "" : "  ");
        for (x = 0; x < BATTLE_W; x++) {
            int c = y * BATTLE_W + x, o = b->at[c];
            if (o >= 0)
                printf(" %c%-2d", b->u[o].side ? 'D' : 'A', o);
            else if (b->siege.active && (c == 8 || c == 29 || c == 73 || c == 96))
                printf(" W%d%s", b->siege.cond[c == 8 ? 1 : c == 29 ? 2 : c == 73 ? 3 : 4], b->obj[c] ? " " : "_");
            else if (b->siege.active && c == SIEGE_CELL_GATE)
                printf(" G%c ", b->siege.bridge == BRIDGE_UP ? 'u' : b->siege.bridge == BRIDGE_DOWN ? 'd' : 'x');
            else if (b->siege.active && !b->obj[c] && battle_is_moat_cell(b, c))
                printf("  ~ ");
            else if (b->obj[c] & 0x80)
                printf(" #%-2d", b->obj[c] & 0x7F);
            else if (b->obj[c])
                printf(" ## ");
            else
                printf("  . ");
        }
        printf("\n");
    }
    printf("   cover COVR%04d, obstacles:", b->covr);
    for (y = 0; y < b->nobst; y++)
        printf(" COBJ%04d@%d", b->obst[y].cobj, b->obst[y].cell);
    printf("\n");
}

/* --- armies --- */

static unsigned monster_by_name(const char *s, size_t n)
{
    unsigned id;

    for (id = MON_PEASANT; id <= MON_WATER_ELEMENT; id++) {
        const MonsterInfo *m = monster_info(id);
        if ((strlen(m->name) == n && !strncasecmp(m->name, s, n)) || (strlen(m->plural) == n && !strncasecmp(m->plural, s, n)))
            return id;
    }
    return MON_UNKNOWN;
}

static int parse_army(const char *s, Army *a)
{
    army_clear(a);
    while (*s) {
        const char *c = strchr(s, ':'), *e;
        unsigned id, n;
        if (!c)
            return 0;
        id = monster_by_name(s, (size_t)(c - s));
        n = (unsigned)strtoul(c + 1, (char **)&e, 10);
        if (id == MON_UNKNOWN || !army_add(a, id, n)) {
            fprintf(stderr, "bad troop near \"%s\"\n", s);
            return 0;
        }
        s = *e == ',' ? e + 1 : e;
    }
    return 1;
}

static void hero_learn(HeroStats *h, const unsigned *spells)
{
    if (!herostats_has_spell_book(h))
        herostats_add_artifact(h, ART_MAGIC_BOOK);
    for (; *spells; spells++)
        h->spells[*spells / 32] |= 1u << (*spells % 32);
}

/* --- matchups --- */

typedef struct {
    const char *name;
    const char *att, *def;
    int hero_a, hero_d; /* HERO_* or 0 */
    void (*setup)(HeroStats *a, HeroStats *d);
    uint16_t ground;
} Matchup;

static void setup_knight_archery(HeroStats *a, HeroStats *d)
{
    static const unsigned sp[] = { SPELL_BLESS, SPELL_ARROW, SPELL_HASTE, SPELL_SHIELD, 0 };
    (void)d;
    herostats_add_skill(a, SK_ARCHERY, SKL_EXPERT);
    herostats_add_skill(a, SK_LEADERSHIP, SKL_ADVANCED);
    a->attack = 4;
    a->defense = 4;
    a->power = 3;
    a->knowledge = 3;
    hero_learn(a, sp);
    a->spell_points = (uint16_t)herostats_max_spell_points(a);
}

static void setup_mages(HeroStats *a, HeroStats *d)
{
    static const unsigned spa[] = { SPELL_LIGHTNINGBOLT, SPELL_SLOW, SPELL_HASTE, SPELL_CURE, SPELL_FIREBALL, SPELL_DISPEL, 0 };
    static const unsigned spd[] = { SPELL_COLDRAY, SPELL_CURSE, SPELL_BLIND, SPELL_STONESKIN, SPELL_BLOODLUST, SPELL_CHAINLIGHTNING, 0 };
    a->power = 8;
    a->knowledge = 6;
    d->power = 7;
    d->knowledge = 6;
    hero_learn(a, spa);
    hero_learn(d, spd);
    herostats_add_skill(d, SK_WISDOM, SKL_EXPERT);
    a->spell_points = (uint16_t)herostats_max_spell_points(a);
    d->spell_points = (uint16_t)herostats_max_spell_points(d);
}

static void setup_mirror(HeroStats *a, HeroStats *d)
{
    static const unsigned spa[] = { SPELL_MIRRORIMAGE, SPELL_HASTE, SPELL_ARROW, 0 };
    static const unsigned spd[] = { SPELL_MIRRORIMAGE, SPELL_FIREBALL, SPELL_COLDRAY, SPELL_BLESS, 0 };
    a->power = 6;
    a->knowledge = 15;
    d->power = 6;
    d->knowledge = 15;
    hero_learn(a, spa);
    hero_learn(d, spd);
    herostats_add_skill(a, SK_EAGLE_EYE, SKL_EXPERT);
    herostats_add_skill(d, SK_EAGLE_EYE, SKL_EXPERT);
    a->spell_points = (uint16_t)herostats_max_spell_points(a);
    d->spell_points = (uint16_t)herostats_max_spell_points(d);
}

static void setup_necro(HeroStats *a, HeroStats *d)
{
    static const unsigned sp[] = { SPELL_ANIMATEDEAD, SPELL_CURSE, SPELL_DEATHRIPPLE, 0 };
    (void)d;
    herostats_add_skill(a, SK_NECROMANCY, SKL_EXPERT);
    hero_learn(a, sp);
    a->power = 4;
    a->spell_points = (uint16_t)herostats_max_spell_points(a);
}

static const Matchup matchups[] = {
    { "50 Peasants vs 5 Wolves", "Peasant:50", "Wolf:5", 0, 0, NULL, G_GRASS },
    { "10 Archers vs 10 Goblins", "Archer:10", "Goblin:10", 0, 0, NULL, G_GRASS },
    { "Black Dragon vs 30 Cavalries", "Black Dragon:1", "Cavalry:30", 0, 0, NULL, G_DIRT },
    { "20 Swordsmen vs 20 Skeletons", "Swordsman:20", "Skeleton:20", 0, 0, NULL, G_SNOW },
    { "5 Liches vs 30 Pikemen (area shot)", "Lich:5", "Pikeman:30", 0, 0, NULL, G_WASTELAND },
    { "Hydra vs 25 Goblins (all-adjacent)", "Hydra:1", "Goblin:25", 0, 0, NULL, G_SWAMP },
    { "10 Vampire Lords vs 60 Peasants (drain)", "Vampire Lord:10", "Peasant:60", 0, 0, NULL, G_LAVA },
    { "3 Genies vs 6 Paladins (halving)", "Genie:3", "Paladin:6", 0, 0, NULL, G_DESERT },
    { "8 Unicorns vs 4 Cyclopes (blind/paralyze)", "Unicorn:8", "Cyclops:4", 0, 0, NULL, G_GRASS },
    { "6 Trolls vs 10 Ogres (regeneration)", "Troll:6", "Ogre:10", 0, 0, NULL, G_DIRT },
    { "Knight hero (archery, spells) vs neutral orcs", "Archer:20,Pikeman:10,Swordsman:6", "Orc:25,Ogre:8,Wolf:6",
      HERO_LORDKILBURN, 0, setup_knight_archery, G_GRASS },
    { "Wizard hero vs Warlock hero (spells)", "Iron Golem:10,Mage:6,Roc:4,Halfling:30", "Centaur:20,Gargoyle:10,Griffin:6,Minotaur:4",
      HERO_MYRA, HERO_ARIE, setup_mages, G_DIRT },
    { "Necromancer hero vs 80 Peasants (necromancy)", "Skeleton:30,Zombie:10,Lich:2", "Peasant:80", HERO_SANDRO, 0, setup_necro,
      G_SWAMP },
    { "Sorceress vs Wizard (Mirror Image, Eagle Eye)", "Archer:30,Elf:20,Druid:8,Unicorn:4", "Ranger:25,Dwarf:20,Mage:6,Roc:5",
      HERO_ARIE, HERO_MYRA, setup_mirror, G_GRASS },
    { "Mixed big armies", "Titan:2,Archmage:5,Giant:3,Steel Golem:20,Roc:8", "Bone Dragon:2,Power Lich:6,Vampire Lord:10,Royal Mummy:15,Mutant Zombie:20",
      0, 0, NULL, G_WASTELAND },
};

typedef struct {
    int wins[3];
    unsigned long rounds, cmds;
    unsigned long left[2];
} Stats;

static unsigned long mirror_bad, mirrors_made, spells_learned;

/* Mirror Image links: an owner (alive, CAP_MIRROROWNER) and its image point at each other; an
 * image on the board has a living owner. */
static void check_mirrors(const Battle *b)
{
    int i;

    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i], *m;
        if (u->modes & BU_MIRROR_OWNER) {
            m = u->mirror >= 0 ? &b->u[(int)u->mirror] : NULL;
            if (!u->count || !m || m->mirror != i || !(m->modes & BU_MIRROR_IMAGE) || !m->count) {
                if (mirror_bad++ < 5)
                    printf("  BAD mirror owner %d (mirror %d)\n", i, u->mirror);
            }
        }
        if ((u->modes & BU_MIRROR_IMAGE) && u->count) {
            m = u->mirror >= 0 ? &b->u[(int)u->mirror] : NULL;
            if (!m || !m->count || m->mirror != i || !(m->modes & BU_MIRROR_OWNER) || b->at[(int)u->head] != i) {
                if (mirror_bad++ < 5)
                    printf("  BAD mirror image %d (owner %d)\n", i, u->mirror);
            }
        }
        if ((u->modes & BU_MIRROR_IMAGE) && !u->count && u->head >= 0 && b->at[(int)u->head] == i) {
            if (mirror_bad++ < 5)
                printf("  BAD dead mirror image %d on the board\n", i);
        }
    }
}

static void run_one(const Battle *proto, Battle *b, BattleResult *r, Stats *st, int log)
{
    BattleEvents *ev = malloc(sizeof *ev);
    BattleCommand cmd;
    unsigned long n = 0;

    *b = *proto;
    if (log) {
        print_board(b);
    }
    while (!b->over) {
        clock_t t0 = clock(), dt;
        battle_ai_command(b, &cmd);
        dt = clock() - t0;
        ai_clock += dt;
        ai_calls++;
        if (dt > ai_max)
            ai_max = dt;
        if (battle_command(b, &cmd, ev) != BATTLE_OK) {
            if (log)
                printf("    (AI command type %d rejected: skip)\n", cmd.type);
            memset(&cmd, 0, sizeof cmd);
            cmd.type = BC_SKIP;
            if (battle_command(b, &cmd, ev) != BATTLE_OK)
                break;
        }
        if (log)
            print_events(b, ev);
        {
            int k;
            for (k = 0; k < ev->n; k++)
                mirrors_made += ev->ev[k].type == BE_SUMMON && ev->ev[k].target >= 0;
        }
        check_mirrors(b);
        n++;
    }
    battle_over(b, r);
    {
        int k;
        for (k = 0; k < 96; k++)
            spells_learned += r->learned[k / 32] >> (k % 32) & 1;
    }
    st->wins[r->winner == 0 ? 0 : r->winner == 1 ? 1 : 2]++;
    st->rounds += b->round;
    st->cmds += n;
    free(ev);
}

static void print_result(const BattleResult *r)
{
    int s, i;

    printf("  result: %s; flags A %02x D %02x; exp A %lu D %lu; necro dead %lu raised %u; gold %lu\n",
           r->winner == 0 ? "attacker wins" : r->winner == 1 ? "defender wins" : "no winner", r->res[0], r->res[1],
           (unsigned long)r->exp[0], (unsigned long)r->exp[1], (unsigned long)r->necro_dead, r->raised,
           (unsigned long)r->surrender_gold);
    for (s = 0; s < 2; s++) {
        printf("    %s left:", s ? "defender" : "attacker");
        for (i = 0; i < ARMY_SLOTS; i++)
            if (troop_is_valid(&r->army[s].t[i]))
                printf(" %u %s", r->army[s].t[i].count, monster_info(r->army[s].t[i].monster)->plural);
        printf("  (lost");
        for (i = 0; i < ARMY_SLOTS; i++)
            if (r->killed[s][i])
                printf(" %u", r->killed[s][i]);
        printf(")%s\n", r->hero_lost[s] ? " hero lost" : "");
    }
}

static int run_matchup(const Matchup *m, int games, uint32_t seed0)
{
    BattleSetup s;
    HeroStats ha, hd;
    Battle *proto = malloc(sizeof *proto), *b = malloc(sizeof *b);
    BattleResult r;
    Stats st;
    int g;
    uint32_t hs = 12345;

    memset(&s, 0, sizeof s);
    memset(&st, 0, sizeof st);
    if (!parse_army(m->att, &s.side[0].army) || !parse_army(m->def, &s.side[1].army))
        return 1;
    if (m->hero_a) {
        herostats_new(&ha, (unsigned)m->hero_a, &hs);
        ha.army = s.side[0].army;
    }
    if (m->hero_d) {
        herostats_new(&hd, (unsigned)m->hero_d, &hs);
        hd.army = s.side[1].army;
    }
    if (m->setup)
        m->setup(&ha, &hd);
    s.side[0].hero = m->hero_a ? &ha : NULL;
    s.side[1].hero = m->hero_d ? &hd : NULL;
    s.side[0].spread = s.side[1].spread = 1;
    s.side[0].color = C_BLUE;
    s.side[1].color = m->hero_d ? C_RED : C_NONE;
    s.side[0].gold = s.side[1].gold = 5000;
    s.side[0].can_rehire = s.side[1].can_rehire = 1;
    s.ground = m->ground;
    s.difficulty = DIFF_NORMAL;
    printf("== %s ==\n   %s  vs  %s\n", m->name, m->att, m->def);
    for (g = 0; g < games; g++) {
        uint32_t seed = seed0 + (uint32_t)g * 7919u;
        s.obstacle_seed = 0;
        if (battle_init(proto, &s, &seed, NULL) != BATTLE_OK) {
            printf("  battle_init failed\n");
            break;
        }
        run_one(proto, b, &r, &st, verbose && g == 0);
        if (g == 0)
            print_result(&r);
    }
    printf("  %d games: attacker %d, defender %d, none %d; avg rounds %lu.%lu, avg commands %lu.%lu\n\n", games,
           st.wins[0], st.wins[1], st.wins[2], st.rounds / games, st.rounds * 10 / games % 10, st.cmds / games,
           st.cmds * 10 / games % 10);
    free(proto);
    free(b);
    return 0;
}

/* --- damage checks --- */

#ifndef NO_DOUBLE_CHECK
/* Unit::CalculateDamageUnit exactly as fheroes2 writes it, in double precision */
static uint32_t ref_damage(const Battle *b, const BattleUnit *a, const BattleUnit *e, uint32_t base)
{
    double dmg = base;
    int r;

    if (u_archer(a)) {
        if (!u_hand_fighting(b, a) && !u_hand_fighting2(a, e)) {
            const HeroStats *h = u_commander(b, a);
            if (h)
                dmg += (dmg * herostats_skill_value(h, SK_ARCHERY) / 100);
            if (e->modes & BU_SHIELD)
                dmg /= 2u;
        } else if (!u_has(a, MF_NO_MELEE_PENALTY)) {
            dmg /= 2;
        }
    }
    if (a->blind_ret)
        dmg = dmg * (100 - 50u) / 100;
    if (e->modes & BU_STONE)
        dmg /= 2;
    if ((u_has(a, MF_DOUBLE_DAMAGE_TO_UNDEAD) && u_has(e, MF_UNDEAD))
        || (u_has(a, MF_EARTH_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_EARTH_CREATURES))
        || (u_has(a, MF_AIR_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_AIR_CREATURES))
        || (u_has(a, MF_FIRE_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_FIRE_CREATURES))
        || (u_has(a, MF_WATER_CREATURE) && (um(e)->weak & MW_DOUBLE_DAMAGE_FROM_WATER_CREATURES)))
        dmg *= 2;
    r = (int)u_attack(b, a) - (int)u_defense(b, e);
    if (u_has(e, MF_DRAGON) && (a->modes & BU_DRAGONSLAYER))
        r += 5;
    dmg *= 1 + (0 < r ? 0.1 * (r < 20 ? r : 20) : 0.05 * (r > -16 ? r : -16));
    return dmg >= 1 ? (uint32_t)dmg : 1;
}

static int sd_selftest(void)
{
    uint32_t s = 777;
    int i, bad = 0;

    for (i = 0; i < 200000; i++) {
        uint32_t x = rnd_next(&s) % 5000000u + 1, v = rnd_next(&s) % 101, d = rnd_next(&s) % 200 + 1;
        double dx = x, r1 = dx + dx * v / 100, r2 = dx * (100 - 50u) / 100, r3 = (dx + dx * v / 100) / d;
        SDbl sx = sd_from_u(x);
        SDbl s1 = sd_add(sx, sd_div_u(sd_mul_u(sx, v), 100)), s2 = sd_div_u(sd_mul_u(sx, 50), 100), s3 = sd_div_u(s1, d);
        if ((uint32_t)r1 != sd_trunc_u32(s1) || (uint32_t)r2 != sd_trunc_u32(s2) || (uint32_t)r3 != sd_trunc_u32(s3)) {
            if (bad < 5)
                printf("  soft double mismatch x=%u v=%u d=%u\n", x, v, d);
            bad++;
        }
        {
            double f = 1 + 0.05 * -(double)(i % 17), p = r3 * f; /* chains of rounded ops */
            SDbl sf = sd_from_u(1);
            uint64_t bits;
            memcpy(&bits, &f, 8);
            sf = sd_from_bits(bits);
            if ((uint32_t)p != sd_trunc_u32(sd_mul(s3, sf))) {
                if (bad < 5)
                    printf("  soft double mul mismatch x=%u i=%d\n", x, i);
                bad++;
            }
        }
    }
    printf("soft double vs double: %d mismatches in 1000000 operations\n", bad);
    return bad;
}
#endif

/* hand-computed cases: base damage = count * dmg, factor 1 + 0.1 * (att - def) or 1 + 0.05 * (att - def) */
static int hand_checks(void)
{
    static const struct {
        const char *what;
        unsigned am, ac, dm, dc, archery;
        uint32_t lo, hi;
    } cases[] = {
        /* 10 Archers (att 5, 2-3) shoot 10 Goblins (def 1): r = 4, x1.4: 20 * 1.4 = 28, 30 * 1.4 = 42 */
        { "10 Archers shoot Goblins", MON_ARCHER, 10, MON_GOBLIN, 10, 0, 28, 42 },
        /* 50 Peasants (att 1, 1-1) hit Wolves (def 2): r = -1, x0.95: 47.5 -> 47 */
        { "50 Peasants vs Wolves", MON_PEASANT, 50, MON_WOLF, 5, 0, 47, 47 },
        /* 5 Wolves (att 6, 3-5) vs Peasants (def 1): r = 5, x1.5: 22.5 -> 22, 37.5 -> 37 */
        { "5 Wolves vs Peasants", MON_WOLF, 5, MON_PEASANT, 50, 0, 22, 37 },
        /* Black Dragon (att 14, 25-50) vs Cavalry (def 9): r = 5, x1.5: 37.5 -> 37, 75 */
        { "Black Dragon vs Cavalry", MON_BLACK_DRAGON, 1, MON_CAVALRY, 30, 0, 37, 75 },
        /* 30 Cavalries (att 10, 5-10) vs Black Dragon (def 14): r = -4, x0.8: 120, 240 */
        { "30 Cavalries vs Black Dragon", MON_CAVALRY, 30, MON_BLACK_DRAGON, 1, 0, 120, 240 },
        /* 20 Skeletons (att 4, 2-3) vs Swordsmen (def 9): r = -5, x0.75: 30, 45 */
        { "20 Skeletons vs Swordsmen", MON_SKELETON, 20, MON_SWORDSMAN, 20, 0, 30, 45 },
        /* 100 Peasants vs Titan (def 15): r = -14, x0.3 (double 0.29999999999999993): 30 -> 29 (fheroes2 rounds down) */
        { "100 Peasants vs Titan (FP case)", MON_PEASANT, 100, MON_TITAN, 1, 0, 29, 29 },
        /* 20 Archers + expert archery (+50%): 40 * 1.5 = 60, 60 * 1.5 = 90; r = 5 - 1 = 4, x1.4 (double
         * 1.3999999999999999): 84, and 125.99999999999999 -> 125 (exact: 126) */
        { "20 Archers, expert archery, shoot Goblins", MON_ARCHER, 20, MON_GOBLIN, 10, 1, 84, 125 },
    };
    BattleSetup s;
    Battle *b = malloc(sizeof *b);
    HeroStats h;
    uint32_t seed = 1, hs = 5;
    int i, bad = 0;

    for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
        uint32_t lo, hi;
        memset(&s, 0, sizeof s);
        army_add(&s.side[0].army, cases[i].am, cases[i].ac);
        army_add(&s.side[1].army, cases[i].dm, cases[i].dc);
        s.side[0].spread = s.side[1].spread = 1;
        if (cases[i].archery) {
            herostats_new(&h, HERO_LORDKILBURN, &hs);
            h.attack = h.defense = 0;
            memset(h.artifacts, 0, sizeof h.artifacts);
            memset(h.sec_skill, 0, sizeof h.sec_skill);
            herostats_add_skill(&h, SK_ARCHERY, SKL_EXPERT);
            s.side[0].hero = &h;
        }
        s.ground = G_GRASS;
        battle_init(b, &s, &seed, NULL);
        lo = u_min_damage(b, &b->u[0], &b->u[1]);
        hi = u_max_damage(b, &b->u[0], &b->u[1]);
        printf("  %-44s %4lu-%-4lu expected %4lu-%-4lu %s\n", cases[i].what, (unsigned long)lo, (unsigned long)hi,
               (unsigned long)cases[i].lo, (unsigned long)cases[i].hi, lo == cases[i].lo && hi == cases[i].hi ? "ok" : "MISMATCH");
        bad += !(lo == cases[i].lo && hi == cases[i].hi);
    }
#ifndef NO_DOUBLE_CHECK
    { /* every monster pair, several counts, with and without archery/shield/stone/bless */
        unsigned am, dm, n = 0, diff = 0;
        for (am = MON_PEASANT; am <= MON_WATER_ELEMENT; am++)
            for (dm = MON_PEASANT; dm <= MON_WATER_ELEMENT; dm += 3) {
                int variant;
                for (variant = 0; variant < 4; variant++) {
                    static const unsigned counts[] = { 1, 7, 33, 250, 4000 };
                    int c;
                    memset(&s, 0, sizeof s);
                    army_add(&s.side[0].army, am, 1);
                    army_add(&s.side[1].army, dm, 1);
                    s.side[0].spread = s.side[1].spread = 1;
                    if (variant & 1) {
                        herostats_new(&h, HERO_LORDKILBURN, &hs);
                        herostats_add_skill(&h, SK_ARCHERY, (unsigned)(1 + variant / 2));
                        h.attack = (uint8_t)(variant * 3);
                        s.side[0].hero = &h;
                    }
                    battle_init(b, &s, &seed, NULL);
                    if (variant & 2)
                        b->u[1].modes |= (am & 1) ? BU_SHIELD : BU_STONE;
                    for (c = 0; c < 5; c++) {
                        uint32_t base;
                        b->u[0].count = (uint16_t)counts[c];
                        for (base = counts[c] * monster_info(am)->dmg_min; base <= counts[c] * monster_info(am)->dmg_max; base++) {
                            n++;
                            if (u_calc_damage(b, &b->u[0], &b->u[1], base) != ref_damage(b, &b->u[0], &b->u[1], base)) {
                                if (diff < 5)
                                    printf("    %s -> %s base %u: %u, double %u\n", monster_info(am)->name,
                                           monster_info(dm)->name, base, u_calc_damage(b, &b->u[0], &b->u[1], base),
                                           ref_damage(b, &b->u[0], &b->u[1], base));
                                diff++;
                            }
                            if (counts[c] > 33)
                                base += counts[c] / 7;
                        }
                    }
                }
            }
        printf("  damage formula vs double reference: %u of %u differ\n", diff, n);
        bad += diff != 0;
    }
#endif
    free(b);
    return bad;
}


/* --- sieges --- */

static int fails;

#define CHECK(cond, ...)                                                                          \
    do {                                                                                          \
        if (!(cond)) {                                                                            \
            if (fails < 20) {                                                                     \
                printf("  FAIL: ");                                                               \
                printf(__VA_ARGS__);                                                              \
                printf("\n");                                                                     \
            }                                                                                     \
            fails++;                                                                              \
        }                                                                                         \
    } while (0)

static unsigned count_buildings(uint32_t bl, unsigned race)
{
    uint32_t v = bl & (BUILD_THIEVESGUILD | (race == R_NECROMANCER ? 0 : BUILD_TAVERN) | BUILD_SHIPYARD | BUILD_WELL | BUILD_STATUE
                       | BUILD_LEFTTURRET | BUILD_RIGHTTURRET | BUILD_MARKETPLACE | BUILD_WEL2 | BUILD_MOAT | BUILD_SPEC
                       | BUILD_CAPTAIN | BUILD_CASTLE | BUILD_MAGEGUILD1 | DWELLING_MONSTERS);
    unsigned n = 0;
    for (; v; v >>= 1)
        n += v & 1;
    return n;
}

static HeroStats sg_att, sg_cap;

/* a siege setup: attacker hero (ballistics level, archery level, power, spells) vs a castle */
static void siege_setup_case(BattleSetup *s, const Army *att, const Army *def, uint32_t bl, unsigned race, int captain,
                             unsigned ballistics, unsigned archery, unsigned power, int earthquake, int ballista)
{
    uint32_t hs = 99;
    memset(s, 0, sizeof *s);
    herostats_new(&sg_att, HERO_LORDKILBURN, &hs);
    memset(sg_att.sec_skill, 0, sizeof sg_att.sec_skill);
    memset(sg_att.sec_level, 0, sizeof sg_att.sec_level);
    memset(sg_att.artifacts, 0, sizeof sg_att.artifacts);
    if (ballistics)
        herostats_add_skill(&sg_att, SK_BALLISTICS, ballistics);
    if (archery)
        herostats_add_skill(&sg_att, SK_ARCHERY, archery);
    if (ballista)
        herostats_add_artifact(&sg_att, ART_BALLISTA);
    sg_att.attack = sg_att.defense = 0;
    sg_att.power = (uint8_t)power;
    sg_att.knowledge = 5;
    if (earthquake) {
        static const unsigned sp[] = { SPELL_EARTHQUAKE, SPELL_LIGHTNINGBOLT, 0 };
        hero_learn(&sg_att, sp);
    }
    sg_att.spell_points = (uint16_t)herostats_max_spell_points(&sg_att);
    sg_att.army = *att;
    s->side[0].hero = &sg_att;
    s->side[0].army = *att;
    s->side[0].color = C_BLUE;
    s->side[0].spread = 1;
    s->side[0].gold = 5000;
    s->side[0].can_rehire = 1;
    s->side[1].army = *def;
    s->side[1].color = C_RED;
    s->side[1].spread = 1;
    s->side[1].in_castle = 1;
    if (captain) {
        battle_captain_stats(&sg_cap, race, "Testburg");
        s->side[1].hero = &sg_cap;
        s->side[1].captain = 1;
    }
    s->siege = 1;
    s->town = 1;
    s->castle_buildings = bl | BUILD_CASTLE;
    s->castle_race = (uint8_t)race;
    s->castle_count = (uint8_t)count_buildings(s->castle_buildings, race);
    s->ground = G_GRASS;
    s->difficulty = DIFF_NORMAL;
}

static int blocked_castle_cell(const Battle *b, int c)
{
    if (c == SIEGE_CELL_CATAPULT || c == 19 || c == 85 || c == 40 || c == 62)
        return 1;
    if (c == 8 || c == 29 || c == 73 || c == 96)
        return b->siege.cond[c == 8 ? BS_WALL1 : c == 29 ? BS_WALL2 : c == 73 ? BS_WALL3 : BS_WALL4] > 0;
    return 0;
}

static void siege_invariants(const Battle *b, const char *when)
{
    const BattleSiege *g = &b->siege;
    int i, k;

    for (k = 0; k < 4; k++) {
        int c = k == 0 ? 8 : k == 1 ? 29 : k == 2 ? 73 : 96;
        CHECK(g->cond[BS_WALL1 + k] <= g->wall_max, "%s: wall %d condition %u > %u", when, k + 1, g->cond[BS_WALL1 + k], g->wall_max);
        CHECK((b->obj[c] != 0) == (g->cond[BS_WALL1 + k] != 0), "%s: wall %d object %02x vs condition %u", when, k + 1, b->obj[c],
              g->cond[BS_WALL1 + k]);
    }
    CHECK(b->obj[77] && b->obj[19] && b->obj[85] && b->obj[40] && b->obj[62], "%s: a castle tower cell became passable", when);
    CHECK(g->cond[BS_TOWER1] >= 1 && g->cond[BS_TOWER1] <= 2 && g->cond[BS_TOWER2] >= 1 && g->cond[BS_TOWER2] <= 2, "%s: tower cells", when);
    CHECK(g->cond[BS_TOP_BRIDGE_TOWER] >= 1 && g->cond[BS_BOTTOM_BRIDGE_TOWER] >= 1, "%s: gate towers", when);
    CHECK(g->bridge <= BRIDGE_DESTROYED, "%s: bridge state %u", when, g->bridge);
    if (g->bridge == BRIDGE_DESTROYED)
        CHECK(b->obj[SIEGE_CELL_GATE] == 0, "%s: destroyed bridge blocks the gate", when);
    for (k = 0; k < 3; k++)
        CHECK(g->tower[k] <= BTS_DESTROYED && g->tu[k].count == g->tower_count[k], "%s: tower %d", when, k);
    CHECK(g->tower[BT_CENTER] != BTS_NONE, "%s: no keep", when);
    for (i = 0; i < b->nunits; i++) {
        const BattleUnit *u = &b->u[i];
        int cells[2], j;
        if (!u->count)
            continue;
        cells[0] = u->head;
        cells[1] = u->tail;
        for (j = 0; j < 2; j++) {
            int c = cells[j];
            if (j == 1 && c < 0)
                continue;
            CHECK(c >= 0 && c < BATTLE_CELLS && b->at[c] == i, "%s: unit %d cell %d not on the board", when, i, c);
            if (c < 0 || c >= BATTLE_CELLS)
                continue;
            CHECK(!blocked_castle_cell(b, c), "%s: unit %d (%s) on castle cell %d", when, i, monster_info(u->monster)->name, c);
            if (c == SIEGE_CELL_GATE && u->side == 0)
                CHECK(g->bridge != BRIDGE_UP, "%s: attacker unit %d in the closed gate", when, i);
        }
    }
}

/* a walk that enters the moat ends there (narrow units; wide ones are skipped when they start in
 * the moat), and nobody walks through the walls or (an attacker) a closed gate */
static void check_moves(const Battle *before, const Battle *b, const BattleEvents *ev)
{
    int i, k;

    for (i = 0; i < ev->n; i++) {
        const BattleEvent *e = &ev->ev[i];
        const BattleUnit *u0;
        if (e->type != BE_MOVE || e->unit < 0)
            continue;
        u0 = &before->u[(int)e->unit];
        for (k = 0; k < e->npath; k++) {
            int c = e->path[k];
            CHECK(!blocked_castle_cell(before, c), "unit %d walks over castle cell %d", e->unit, c);
            if (k + 1 < e->npath && c != SIEGE_CELL_BRIDGE && b->siege.moat && !u_wide(u0) && siege_moat(b, c, u0))
                CHECK(0, "unit %d walks on through the moat at %d (path step %d of %d)", e->unit, c, k + 1, e->npath);
        }
    }
}

typedef struct {
    unsigned long games, rounds, cmds, wins[3], walls_down, towers_down, bridges_down, shots, hits, doubles, quakes,
        tower_shots, tower_kills, bridge_moves, moat_stops, us_total, us_max;
} SiegeStats;

static void siege_one(const BattleSetup *s, uint32_t seed, SiegeStats *st, int log)
{
    static Battle b, before;
    static BattleEvents ev;
    BattleResult r;
    BattleCommand cmd;
    unsigned long n = 0;
    int i, guard = 0;
    clock_t t0 = clock(), dt;

    if (battle_init(&b, s, &seed, &ev) != BATTLE_OK) {
        CHECK(0, "battle_init failed");
        return;
    }
    if (log) {
        print_board(&b);
        print_events(&b, &ev);
    }
    siege_invariants(&b, "init");
    while (!b.over && guard++ < 20000) {
        before = b;
        battle_ai_command(&b, &cmd);
        if (battle_command(&b, &cmd, &ev) != BATTLE_OK) {
            CHECK(0, "AI command type %d (spell %d) rejected", cmd.type, cmd.spell);
            memset(&cmd, 0, sizeof cmd);
            cmd.type = BC_SKIP;
            if (battle_command(&b, &cmd, &ev) != BATTLE_OK)
                break;
        }
        CHECK(ev.lost == 0, "%d events lost", ev.lost);
        for (i = 0; i < ev.n; i++) {
            const BattleEvent *e = &ev.ev[i];
            switch (e->type) {
            case BE_CATAPULT:
                st->shots++;
                st->hits += e->b != 0;
                st->doubles += e->value == 2;
                break;
            case BE_DESTROYED:
                if (e->a >= BS_WALL1 && e->a <= BS_WALL4)
                    st->walls_down++;
                else if (e->a == BS_BRIDGE)
                    st->bridges_down++;
                else
                    st->towers_down++;
                break;
            case BE_EARTHQUAKE: st->quakes++; break;
            case BE_TOWER:
                st->tower_shots++;
                st->tower_kills += e->value2;
                break;
            case BE_BRIDGE: st->bridge_moves++; break;
            case BE_MOVE:
                if (e->npath && b.siege.moat && siege_moat(&b, e->path[e->npath - 1], &before.u[(int)e->unit]))
                    st->moat_stops++;
                break;
            default: break;
            }
        }
        if (log)
            print_events(&b, &ev);
        siege_invariants(&b, "after a command");
        check_moves(&before, &b, &ev);
        n++;
    }
    dt = clock() - t0;
    CHECK(b.over, "the siege does not end");
    battle_over(&b, &r);
    if (log) {
        print_board(&b);
        print_result(&r);
    }
    /* the result: one winner whose army survived, killed counts add up */
    CHECK(r.winner == 0 || r.winner == 1 || r.winner == 0xFF, "winner %u", r.winner);
    if (r.winner <= 1)
        CHECK(!army_is_empty(&r.army[r.winner]), "the winner has no army");
    if (r.winner == 0 && !(r.res[1] & (BR_RETREAT | BR_SURRENDER)))
        CHECK(army_is_empty(&r.army[1]), "the defender lost but has troops left");
    for (i = 0; i < 2; i++) {
        int k;
        for (k = 0; k < ARMY_SLOTS; k++) {
            const Troop *t0p = &s->side[i].army.t[k];
            unsigned left = troop_is_valid(&r.army[i].t[k]) ? r.army[i].t[k].count : 0;
            if (!troop_is_valid(t0p))
                continue;
            CHECK(left + r.killed[i][k] == t0p->count || (left > t0p->count && r.killed[i][k] == 0),
                  "side %d slot %d: %u left + %u killed != %u", i, k, left, r.killed[i][k], t0p->count);
        }
    }
    CHECK(!r.hero_lost[1] || !s->side[1].captain, "a captain was lost");
    CHECK(r.exp[0] >= 500, "a won or lost siege gives the attacker the town bonus");
    st->games++;
    st->rounds += b.round;
    st->cmds += n;
    st->wins[r.winner == 0 ? 0 : r.winner == 1 ? 1 : 2]++;
    {
        unsigned long us = (unsigned long)((unsigned long long)dt * 1000000u / CLOCKS_PER_SEC);
        st->us_total += us;
        if (us > st->us_max)
            st->us_max = us;
    }
}

static void random_army(Army *a, uint32_t *rs, int strong)
{
    int k, n = (int)rnd_range(rs, 1, 5);
    army_clear(a);
    for (k = 0; k < n; k++) {
        unsigned m = rnd_range(rs, MON_PEASANT, MON_BLACK_DRAGON);
        const MonsterInfo *mi = monster_info(m);
        unsigned cnt = (unsigned)(strong ? 4000 : 1500) / (mi->hp + 5) + rnd_range(rs, 1, 10);
        if (!monster_is_valid(m))
            continue;
        army_add(a, m, cnt);
    }
    if (army_is_empty(a))
        army_add(a, MON_PEASANT, 50);
}

/* rule checks against fheroes2's formulas */
static void siege_rules(void)
{
    static Battle b;
    BattleSetup s;
    Army att, def;
    uint32_t seed = 3;
    uint32_t lo, hi;

    printf("== siege rule checks ==\n");
    army_clear(&att);
    army_clear(&def);
    army_add(&att, MON_PEASANT, 100);
    army_add(&att, MON_ARCHER, 20);
    army_add(&def, MON_PEASANT, 50);
    army_add(&def, MON_ARCHER, 10);
    /* captain stats (Captain::LoadDefaults) */
    battle_captain_stats(&sg_cap, R_KNIGHT, NULL);
    CHECK(sg_cap.attack == 1 && sg_cap.defense == 1 && sg_cap.power == 1 && sg_cap.knowledge == 1 && sg_cap.spell_points == 10
              && herostats_has_spell_book(&sg_cap),
          "knight captain %u/%u/%u/%u sp %u", sg_cap.attack, sg_cap.defense, sg_cap.power, sg_cap.knowledge, sg_cap.spell_points);
    battle_captain_stats(&sg_cap, R_SORCERESS, NULL);
    CHECK(sg_cap.attack == 0 && sg_cap.power == 2 && sg_cap.knowledge == 2 && sg_cap.spell_points == 20
              && (sg_cap.spells[0] & (1u << SPELL_BLESS)),
          "sorceress captain");
    battle_captain_stats(&sg_cap, R_NECROMANCER, NULL);
    CHECK(sg_cap.spells[0] & (1u << SPELL_HASTE), "necromancer captain knows Haste");
    printf("  captains: knight 1/1/1/1 10 sp, sorceress 0/0/2/2 20 sp + Bless, necromancer Haste\n");

    /* towers: 10 buildings (castle, moat, turrets, tavern, the guild once, 4 dwellings) */
    siege_setup_case(&s, &att, &def,
                     BUILD_LEFTTURRET | BUILD_RIGHTTURRET | BUILD_MOAT | BUILD_TAVERN | BUILD_MAGEGUILD1 | BUILD_MAGEGUILD2
                         | BUILD_MAGEGUILD3 | DWELLING_MONSTER1 | DWELLING_MONSTER2 | DWELLING_MONSTER3 | DWELLING_MONSTER4,
                     R_KNIGHT, 0, 0, 0, 1, 0, 0);
    battle_init(&b, &s, &seed, NULL);
    printf("  towers: %u buildings -> keep %u archers, turrets %u + %u, attack bonus %u (guild 3)\n", s.castle_count,
           b.siege.tower_count[BT_CENTER], b.siege.tower_count[BT_LEFT], b.siege.tower_count[BT_RIGHT], b.siege.tower_bonus);
    CHECK(s.castle_count == 10 && b.siege.tower_count[BT_CENTER] == 10 && b.siege.tower_count[BT_LEFT] == 5 && b.siege.tower_bonus == 3,
          "tower counts");
    /* the keep's damage to 100 Peasants (defense 1): 10 Archers, attack 5 + 3 = 8: r = 7, x1.7
     * (double 1.7000000000000002): 2 * 10 = 20 -> 34, 3 * 10 = 30 -> 51 */
    lo = u_min_damage(&b, &b.siege.tu[BT_CENTER], &b.u[0]);
    hi = u_max_damage(&b, &b.siege.tu[BT_CENTER], &b.u[0]);
    printf("  keep (10 archers, att 8) vs Peasants (def 1): %lu-%lu, expected 34-51\n", (unsigned long)lo, (unsigned long)hi);
    CHECK(lo == 34 && hi == 51, "keep damage %u-%u", lo, hi);
    /* a turret (5 archers): 10 -> 17, 15 -> 25.5 -> 25 */
    lo = u_min_damage(&b, &b.siege.tu[BT_LEFT], &b.u[0]);
    hi = u_max_damage(&b, &b.siege.tu[BT_LEFT], &b.u[0]);
    printf("  turret (5 archers) vs Peasants: %lu-%lu, expected 17-25\n", (unsigned long)lo, (unsigned long)hi);
    CHECK(lo == 17 && hi == 25, "turret damage %u-%u", lo, hi);
    /* the Shield spell does not reduce a tower's damage */
    b.u[0].modes |= BU_SHIELD;
    CHECK(u_min_damage(&b, &b.siege.tu[BT_CENTER], &b.u[0]) == 34, "Shield against a tower");
    b.u[0].modes &= ~BU_SHIELD;
    /* the wall penalty: 20 Archers (att 5, 2-3) outside shoot 10 Archers (def 3) inside: r = 2,
     * x1.2: 40 * 0.5 * 1.2 = 24, 60 * 0.5 * 1.2 = 36 (without the walls 48-72) */
    lo = u_min_damage(&b, &b.u[1], &b.u[3]);
    hi = u_max_damage(&b, &b.u[1], &b.u[3]);
    printf("  20 Archers shoot over the walls at 10 Archers: %lu-%lu, expected 24-36 (half)\n", (unsigned long)lo, (unsigned long)hi);
    CHECK(lo == 24 && hi == 36 && siege_shooting_penalty(&b, &b.u[1], &b.u[3]), "wall penalty");
    CHECK(!siege_shooting_penalty(&b, &b.u[3], &b.u[1]), "a defender inside shoots without penalty");
    /* the moat: defense - 3 in a moat cell */
    {
        int was = b.u[2].head;
        unsigned d0;
        b.f[0].defense = 5;
        d0 = u_defense(&b, &b.u[0]);
        unit_set_pos(&b, 0, 39, -1);
        printf("  Peasant defense %u, in the moat %u\n", d0, u_defense(&b, &b.u[0]));
        CHECK(u_defense(&b, &b.u[0]) == d0 - 3, "moat defense");
        unit_set_pos(&b, 0, 0, -1);
        b.f[0].defense = 0;
        d0 = u_defense(&b, &b.u[2]);
        unit_set_pos(&b, 2, 28, -1);
        printf("  Peasant defense %u, in the moat %u (moat built: %u)\n", d0, u_defense(&b, &b.u[2]), b.siege.moat);
        CHECK(u_defense(&b, &b.u[2]) == (d0 > 3 ? d0 - 3 : 1), "moat defense");
        unit_set_pos(&b, 2, was, -1);
    }
    /* destroying wall 2 (cell 29) opens the line from (row 4) to the castle archer at row 4? */
    {
        int k, open = 0;
        b.siege.cond[BS_WALL1] = b.siege.cond[BS_WALL2] = b.siege.cond[BS_WALL3] = b.siege.cond[BS_WALL4] = 0;
        for (k = 0; k < 4; k++)
            b.obj[k == 0 ? 8 : k == 1 ? 29 : k == 2 ? 73 : 96] = 0;
        unit_set_pos(&b, 1, 33, -1); /* attacker archers at row 3 */
        unit_set_pos(&b, 3, 30, -1); /* defender archers right behind wall 2 */
        open = !siege_shooting_penalty(&b, &b.u[1], &b.u[3]);
        printf("  with the walls down, the shot from 33 at 30 %s\n", open ? "has no penalty" : "still has the penalty");
        CHECK(open, "broken wall still gives the penalty");
    }
    /* archery skill: no penalty */
    siege_setup_case(&s, &att, &def, 0, R_BARBARIAN, 1, 0, SKL_BASIC, 1, 0, 0);
    battle_init(&b, &s, &seed, NULL);
    CHECK(!siege_shooting_penalty(&b, &b.u[1], &b.u[3]), "archery removes the wall penalty");
    CHECK(b.siege.wall_max == 2 && b.siege.tower[BT_LEFT] == BTS_NONE && !b.siege.moat, "plain castle");
    CHECK(b.f[1].captain && b.f[1].has_hero && !can_retreat_side(&b, 1) && !can_surrender_side(&b, 1) && can_surrender_side(&b, 0),
          "captain retreat/surrender rules");
    /* Knight fortifications */
    siege_setup_case(&s, &att, &def, BUILD_SPEC, R_KNIGHT, 0, 0, 0, 1, 0, 0);
    battle_init(&b, &s, &seed, NULL);
    CHECK(b.siege.wall_max == 3 && b.siege.cond[BS_WALL1] == 3, "fortifications");
    /* catapult: shots and accuracy by Ballistics */
    {
        static const unsigned exp_shots[5] = { 1, 1, 2, 2, 3 };
        unsigned lvl;
        for (lvl = 0; lvl <= 4; lvl++) {
            unsigned bal = lvl == 4 ? SKL_EXPERT : lvl;
            siege_setup_case(&s, &att, &def, BUILD_SPEC, R_KNIGHT, 0, bal, 0, 1, 0, lvl == 4);
            battle_init(&b, &s, &seed, NULL);
            printf("  ballistics %u%s: %u shots, double damage %u%%, %s\n", bal, lvl == 4 ? " + Ballista" : "", b.siege.catapult,
                   b.siege.cat_double, b.siege.cat_miss ? "can miss" : "never misses");
            CHECK(b.siege.catapult == exp_shots[lvl], "catapult shots %u", b.siege.catapult);
        }
    }
    /* Earthquake damage ranges */
    {
        unsigned p, l, h;
        static const struct { unsigned p, l, h; } er[] = { { 1, 0, 1 }, { 2, 0, 1 }, { 3, 0, 2 }, { 5, 0, 2 }, { 6, 0, 3 }, { 9, 0, 3 }, { 10, 1, 3 }, { 40, 1, 3 } };
        for (p = 0; p < sizeof er / sizeof er[0]; p++) {
            siege_earthquake_range(er[p].p, &l, &h);
            CHECK(l == er[p].l && h == er[p].h, "earthquake range power %u: %u-%u", er[p].p, l, h);
        }
        printf("  earthquake ranges by power checked\n");
    }
    printf("  %d failures\n\n", fails);
}

static void siege_report(const char *name, const SiegeStats *st)
{
    printf("  %-44s %4lu games A %3lu D %3lu -: rounds %lu.%lu cmds %lu; walls down %lu, towers %lu, bridges %lu; "
           "catapult %lu shots %lu%% hit %lu%% double; towers %lu shots %lu killed; quakes %lu; bridge moves %lu, moat stops %lu; "
           "%lu us avg %lu max\n",
           name, st->games, st->wins[0], st->wins[1], st->rounds / (st->games ? st->games : 1),
           st->rounds * 10 / (st->games ? st->games : 1) % 10, st->cmds / (st->games ? st->games : 1), st->walls_down,
           st->towers_down, st->bridges_down, st->shots, st->shots ? st->hits * 100 / st->shots : 0,
           st->hits ? st->doubles * 100 / st->hits : 0, st->tower_shots, st->tower_kills, st->quakes, st->bridge_moves, st->moat_stops,
           st->us_total / (st->games ? st->games : 1), st->us_max);
}

static int siege_tests(int games, uint32_t seed0)
{
    static const struct {
        const char *name;
        uint32_t bl;
        unsigned race;
        int captain;
        unsigned ballistics, archery, power;
        int quake;
    } cfg[] = {
        { "castle only, no ballistics", 0, R_BARBARIAN, 0, 0, 0, 1, 0 },
        { "turrets + moat", BUILD_LEFTTURRET | BUILD_RIGHTTURRET | BUILD_MOAT, R_WARLOCK, 0, 0, 0, 1, 0 },
        { "fortifications + moat, basic ballistics", BUILD_SPEC | BUILD_MOAT | BUILD_LEFTTURRET, R_KNIGHT, 0, SKL_BASIC, 0, 2, 0 },
        { "full castle + captain, expert ballistics", BUILD_LEFTTURRET | BUILD_RIGHTTURRET | BUILD_MOAT | BUILD_CAPTAIN | BUILD_MAGEGUILD1
              | BUILD_MAGEGUILD2 | DWELLING_MONSTERS | BUILD_TAVERN | BUILD_WELL | BUILD_STATUE, R_SORCERESS, 1, SKL_EXPERT, 0, 3, 0 },
        { "captain + moat, attacker archery", BUILD_CAPTAIN | BUILD_MOAT | BUILD_MAGEGUILD1, R_WIZARD, 1, SKL_ADVANCED, SKL_EXPERT, 4, 0 },
        { "Earthquake hero (power 12) vs moat castle", BUILD_MOAT | BUILD_LEFTTURRET | BUILD_SPEC, R_KNIGHT, 0, 0, 0, 12, 1 },
        { "Earthquake hero (power 4) vs captain", BUILD_CAPTAIN | BUILD_RIGHTTURRET, R_NECROMANCER, 1, SKL_BASIC, 0, 4, 1 },
    };
    SiegeStats all;
    int c, g;
    uint32_t rs = seed0 * 2654435761u + 1;

    memset(&all, 0, sizeof all);
    siege_rules();
    printf("== sieges: %d random armies per castle configuration ==\n", games);
    for (c = 0; c < (int)(sizeof cfg / sizeof cfg[0]); c++) {
        SiegeStats st;
        memset(&st, 0, sizeof st);
        for (g = 0; g < games; g++) {
            BattleSetup s;
            Army att, def;
            random_army(&att, &rs, 1);
            random_army(&def, &rs, g & 1);
            siege_setup_case(&s, &att, &def, cfg[c].bl, cfg[c].race, cfg[c].captain, cfg[c].ballistics, cfg[c].archery,
                             cfg[c].power, cfg[c].quake, 0);
            siege_one(&s, seed0 + (uint32_t)g * 7919u + (uint32_t)c, &st, verbose && g == 0);
        }
        siege_report(cfg[c].name, &st);
        all.games += st.games;
        all.us_total += st.us_total;
        if (st.us_max > all.us_max)
            all.us_max = st.us_max;
    }
    printf("  %lu sieges, %lu us per siege on average, worst %lu us; %d failures\n", all.games,
           all.us_total / (all.games ? all.games : 1), all.us_max, fails);
    return fails != 0;
}

int main(int argc, char **argv)
{
    int games = 20, only = 0, dmg_only = 0, siege = 0, i, k = 0, nmatch = (int)(sizeof matchups / sizeof matchups[0]);
    uint32_t seed = 1;
    const char *custom[2] = { NULL, NULL };

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-v"))
            verbose = 1;
        else if (!strcmp(argv[i], "-d"))
            dmg_only = 1;
        else if (!strcmp(argv[i], "-S"))
            siege = 1;
        else if (!strcmp(argv[i], "-n") && i + 1 < argc)
            games = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-m") && i + 1 < argc)
            only = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (k < 2)
            custom[k++] = argv[i];
    }
    printf("sizeof(Battle) %u, sizeof(BattleEvents) %u, sizeof(BattleUnit) %u\n\n", (unsigned)sizeof(Battle),
           (unsigned)sizeof(BattleEvents), (unsigned)sizeof(BattleUnit));
    if (siege)
        return siege_tests(games, seed);
    printf("== damage checks ==\n");
#ifndef NO_DOUBLE_CHECK
    sd_selftest();
#endif
    hand_checks();
    printf("\n");
    if (dmg_only)
        return 0;
    if (k == 2) {
        Matchup m = { "custom", custom[0], custom[1], 0, 0, NULL, G_GRASS };
        run_matchup(&m, games, seed);
    } else {
        for (i = 0; i < nmatch; i++)
            if (!only || only == i + 1)
                run_matchup(&matchups[i], games, seed);
    }
    if (ai_calls) /* microseconds, integer arithmetic (no floating point on the Amiga build) */
        printf("AI: %lu decisions, average %lu us, max %lu us (clock resolution %lu us)\n", ai_calls,
               (unsigned long)((unsigned long long)ai_clock * 1000000u / CLOCKS_PER_SEC / ai_calls),
               (unsigned long)((unsigned long long)ai_max * 1000000u / CLOCKS_PER_SEC),
               (unsigned long)(1000000u / CLOCKS_PER_SEC));
    printf("Mirror images made %lu, link errors %lu; spells learned by Eagle Eye %lu\n", mirrors_made, mirror_bad, spells_learned);
    return mirror_bad != 0;
}
