/* The hero screen's rules and texts (see heroinfo.h). */
#include "heroinfo.h"

#include <string.h>

#include "acttext.h"
#include "action.h"
#include "advmap.h"
#include "battle.h"
#include "castle.h"
#include "monster.h"
#include "objinfo.h"
#include "rnd.h"

/* ---------------------------------------------------------------- small helpers */

static void scopy(char *d, int n, const char *s)
{
    int i;
    if (n <= 0)
        return;
    for (i = 0; i < n - 1 && s[i]; i++)
        d[i] = s[i];
    d[i] = 0;
}

static void scat(char *d, int n, const char *s)
{
    int l = (int)strlen(d);
    if (l < n)
        scopy(d + l, n - l, s);
}

static void scat_u(char *d, int n, unsigned long v)
{
    char b[12];
    int k = 11;
    b[k] = 0;
    do
        b[--k] = (char)('0' + v % 10);
    while ((v /= 10) && k);
    scat(d, n, b + k);
}

/* fheroes2::appendModifierToString: " +2" / " -1" */
static void scat_mod(char *d, int n, int v)
{
    scat(d, n, v < 0 ? " -" : " +");
    scat_u(d, n, (unsigned long)(v < 0 ? -v : v));
}

/* d with every key replaced by val (in place, up to n bytes) */
static void subst(char *d, int n, const char *key, const char *val)
{
    char tmp[600];
    const char *p = d;
    int o = 0, kl = (int)strlen(key);
    while (*p && o < (int)sizeof tmp - 1) {
        if (!strncmp(p, key, (size_t)kl)) {
            const char *v = val;
            while (*v && o < (int)sizeof tmp - 1)
                tmp[o++] = *v++;
            p += kl;
        } else
            tmp[o++] = *p++;
    }
    tmp[o] = 0;
    scopy(d, n, tmp);
}

static void subst_u(char *d, int n, const char *key, unsigned long v)
{
    char b[16];
    b[0] = 0;
    scat_u(b, sizeof b, v);
    subst(d, n, key, b);
}

/* ---------------------------------------------------------------- level-ups */

static LevelUpFn level_hook;
static void *level_user;

void world_set_level_up_hook(LevelUpFn fn, void *user)
{
    level_hook = fn;
    level_user = user;
}

typedef struct {
    const World *w;
    int hero;
} LevelCtx;

static unsigned choose(void *user, const HeroStats *s, unsigned primary, unsigned sec1, unsigned sec2)
{
    const LevelCtx *c = (const LevelCtx *)user;
    (void)s;
    return level_hook ? level_hook(level_user, c->w, c->hero, primary, sec1, sec2) : sec1;
}

void world_hero_add_experience(World *w, int hero, uint32_t amount)
{
    Hero *h;
    LevelCtx c;
    if (hero < 0 || hero >= w->nheroes)
        return;
    h = &w->heroes[hero];
    c.w = w;
    c.hero = hero;
    /* Heroes::IncreaseExperience(exp, autoselect = isControlAI()) */
    if (level_hook && h->color < 6 && w->kingdoms[h->color].control == CONTROL_HUMAN)
        herostats_add_experience_choose(&h->st, amount, &w->seed, choose, &c);
    else
        herostats_add_experience(&h->st, amount, &w->seed);
}

/* ---------------------------------------------------------------- names */

const char *race_string(unsigned race)
{
    static const char *const n[6] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard", "Necromancer" };
    return race < 6 ? n[race] : "Neutral";
}

const char *primary_string(unsigned ps)
{
    switch (ps) {
    case PS_ATTACK: return "Attack Skill";
    case PS_DEFENSE: return "Defense Skill";
    case PS_POWER: return "Spell Power";
    case PS_KNOWLEDGE: return "Knowledge";
    default: return "Unknown";
    }
}

const char *skill_string(unsigned skill)
{
    static const char *const n[SK_COUNT] = { "Unknown",  "Pathfinding", "Archery",    "Logistics", "Scouting",
                                             "Diplomacy", "Navigation", "Leadership", "Wisdom",    "Mysticism",
                                             "Luck",      "Ballistics", "Eagle Eye",  "Necromancy", "Estates" };
    return skill < SK_COUNT ? n[skill] : n[0];
}

const char *skill_level_string(unsigned level)
{
    switch (level) {
    case SKL_BASIC: return "Basic";
    case SKL_ADVANCED: return "Advanced";
    case SKL_EXPERT: return "Expert";
    default: return "None";
    }
}

void skill_full_string(unsigned skill, unsigned level, char *out, int n)
{
    scopy(out, n, skill_level_string(level));
    scat(out, n, " ");
    scat(out, n, skill_string(skill));
}

void skill_description(unsigned skill, unsigned level, char *out, int n)
{
    unsigned count = skill_value_at(skill, level);
    char name[32];
    skill_full_string(skill, level, name, sizeof name);
    switch (skill) {
    case SK_PATHFINDING:
        scopy(out, n, level == SKL_EXPERT ? "%{skill} eliminates the movement penalty for rough terrain."
                                          : "%{skill} reduces the movement penalty for rough terrain by %{count} percent.");
        break;
    case SK_ARCHERY:
        scopy(out, n, "%{skill} increases the damage done by the hero's range attacking creatures by %{count} percent, and "
                      "eliminates the 50 percent penalty when shooting past obstacles (e.g. castle walls).");
        break;
    case SK_LOGISTICS: scopy(out, n, "%{skill} increases the hero's movement points by %{count} percent."); break;
    case SK_SCOUTING:
        scopy(out, n, count == 1 ? "%{skill} increases the hero's viewable area by one square."
                                 : "%{skill} increases the hero's viewable area by %{count} squares.");
        break;
    case SK_DIPLOMACY:
        scopy(out, n, "%{skill} allows the hero to negotiate with monsters who are weaker than their army, and reduces the cost "
                      "of surrender.\n\n");
        scat(out, n, level == SKL_EXPERT ? "All of the creatures may offer to join the hero."
                                         : "Approximately %{count} percent of the creatures may offer to join the hero.");
        scat(out, n, "\n\nThe cost of surrender is reduced to %{percent} percent of the total cost of troops in the army.");
        subst_u(out, n, "%{percent}", level == SKL_BASIC ? 40 : level == SKL_ADVANCED ? 30 : 20);
        break;
    case SK_NAVIGATION: scopy(out, n, "%{skill} increases the hero's movement points over water by %{count} percent."); break;
    case SK_LEADERSHIP: scopy(out, n, "%{skill} increases the hero's troops morale by %{count}."); break;
    case SK_WISDOM:
        scopy(out, n, level == SKL_BASIC      ? "%{skill} allows the hero to learn third level spells."
                      : level == SKL_ADVANCED ? "%{skill} allows the hero to learn fourth level spells."
                                              : "%{skill} allows the hero to learn fifth level spells.");
        break;
    case SK_MYSTICISM:
        scopy(out, n, count == 1 ? "%{skill} regenerates one additional spell point per day to the hero."
                                 : "%{skill} regenerates %{count} additional spell points per day to the hero.");
        break;
    case SK_LUCK: scopy(out, n, "%{skill} increases the hero's luck by %{count}."); break;
    case SK_BALLISTICS:
        scopy(out, n, level == SKL_BASIC ? "%{skill} gives the hero's catapult shots a greater chance to hit and do damage to castle walls."
                      : level == SKL_ADVANCED
                          ? "%{skill} gives the hero's catapult an extra shot, and each shot has a greater chance to hit and do damage to "
                            "castle walls."
                          : "%{skill} gives the hero's catapult an extra shot, and each shot automatically destroys any wall, except a "
                            "fortified wall in a Knight castle.");
        break;
    case SK_EAGLE_EYE:
        scopy(out, n, level == SKL_BASIC
                          ? "%{skill} gives the hero a %{count} percent chance to learn any given 1st or 2nd level spell that was cast "
                            "by an enemy during combat."
                      : level == SKL_ADVANCED
                          ? "%{skill} gives the hero a %{count} percent chance to learn any given 3rd level spell (or below) that was "
                            "cast by an enemy during combat."
                          : "%{skill} gives the hero a %{count} percent chance to learn any given 4th level spell (or below) that was "
                            "cast by an enemy during combat.");
        break;
    case SK_NECROMANCY: /* SIMPLIFIED: without the shrines' and the Spade's bonus */
        scopy(out, n, "%{skill} allows %{count} percent of the creatures killed in combat to be brought back from the dead as "
                      "Skeletons.");
        break;
    case SK_ESTATES: scopy(out, n, "The hero produces %{count} gold pieces per day as tax revenue from estates."); break;
    default: scopy(out, n, "unknown"); break;
    }
    subst(out, n, "%{skill}", name);
    subst_u(out, n, "%{count}", count);
}

int primary_value(const HeroStats *s, unsigned ps)
{
    switch (ps) {
    case PS_ATTACK: return herostats_attack(s);
    case PS_DEFENSE: return herostats_defense(s);
    case PS_POWER: return herostats_power(s);
    case PS_KNOWLEDGE: return herostats_knowledge(s);
    default: return 0;
    }
}

void primary_description(const HeroStats *s, unsigned ps, char *out, int n)
{
    char ext[400];
    int i;
    switch (ps) {
    case PS_ATTACK: scopy(out, n, "The hero's attack skill is a bonus added to each unit's attack skill."); break;
    case PS_DEFENSE: scopy(out, n, "The hero's defense skill is a bonus added to each unit's defense skill."); break;
    case PS_POWER: scopy(out, n, "The hero's spell power determines the duration or power of a spell."); break;
    case PS_KNOWLEDGE:
        scopy(out, n, "The hero's knowledge determines how many spell points the hero may have. Under normal circumstances, a hero "
                      "is limited to 10 spell points per level of knowledge.");
        break;
    default: scopy(out, n, ""); return;
    }
    /* GetAttack(&ext): each artifact's bonus, one line each */
    ext[0] = 0;
    for (i = 0; s && i < HERO_ARTIFACTS; i++) {
        int b = artifact_primary_bonus(s->artifacts[i], ps);
        if (b && artifact_is_valid(s->artifacts[i])) {
            scat(ext, sizeof ext, artifact_string(s->artifacts[i]));
            scat_mod(ext, sizeof ext, b);
            scat(ext, sizeof ext, "\n");
        }
    }
    if (ext[0]) {
        ext[strlen(ext) - 1] = 0;
        scat(out, n, "\n\nCurrent Modifiers:\n\n");
        scat(out, n, ext);
    }
}

/* ---------------------------------------------------------------- morale and luck */

static int clamp3(int v) { return v < -3 ? -3 : v > 3 ? 3 : v; }

const char *morale_string(int m)
{
    static const char *const s[7] = { "Treason", "Awful", "Poor", "Normal", "Good", "Great", "Blood!" };
    return s[clamp3(m) + 3];
}

const char *luck_string(int l)
{
    static const char *const s[7] = { "Cursed", "Awful", "Bad", "Normal", "Good", "Great", "Irish" };
    return s[clamp3(l) + 3];
}

void morale_description(int m, char *out, int n)
{
    m = clamp3(m);
    scopy(out, n, m < 0    ? "%{morale-type} morale may cause the hero's units to freeze in combat."
                  : m == 0 ? "%{morale-type} morale means the hero's units will never be blessed with extra attacks or freeze in combat."
                           : "%{morale-type} morale may give the hero's units extra attacks in combat.");
    subst(out, n, "%{morale-type}", m == 3 ? "Blood" : morale_string(m));
}

void luck_description(int l, char *out, int n)
{
    l = clamp3(l);
    scopy(out, n, l < 0    ? "%{luck-type} luck sometimes falls on the hero's units in combat, causing their attacks to only do half damage."
                  : l == 0 ? "%{luck-type} luck means the hero's units will never get lucky or unlucky attacks on the enemy."
                           : "%{luck-type} luck sometimes lets the hero's units get lucky attacks (double strength) in combat.");
    subst(out, n, "%{luck-type}", luck_string(l));
}

int army_undead_only(const Army *a)
{
    int i, any = 0;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i])) {
            if (!monster_has(a->t[i].monster, MF_UNDEAD))
                return 0;
            any = 1;
        }
    return any;
}

int hero_in_castle(const World *w, int hero)
{
    const Hero *h = &w->heroes[hero];
    int c;
    if (h->gone || h->under != OBJ_CASTLE)
        return -1;
    for (c = 0; c < w->ncastles; c++)
        if (w->castles[c].x == h->x && w->castles[c].y == h->y)
            return c;
    return -1;
}

/* one "name +v" line of the modifier list */
static void mod_line(char *mods, int n, const char *name, int v)
{
    if (!mods)
        return;
    scat(mods, n, name);
    scat_mod(mods, n, v);
    scat(mods, n, "\n");
}

/* Army::GetMoraleModificator with the castle's (Castle::GetMoraleModificator) first. */
static int army_morale(const World *w, int hero, char *mods, int n)
{
    const Hero *h = &w->heroes[hero];
    const Army *a = &h->st.army;
    int races[8], nr = 0, i, j, undead = 0, same = 1, first = -1, r = 0, c = hero_in_castle(w, hero);
    if (c >= 0) {
        const Castle *cs = &w->castles[c];
        if (cs->buildings & BUILD_TAVERN)
            mod_line(mods, n, "Tavern", 1), r++;
        if (cs->race == R_BARBARIAN && (cs->buildings & BUILD_SPEC))
            mod_line(mods, n, "Coliseum", 2), r += 2;
    }
    for (i = 0; i < ARMY_SLOTS; i++) {
        const Troop *t = &a->t[i];
        int race;
        if (!troop_is_valid(t))
            continue;
        race = monster_info(t->monster)->race;
        for (j = 0; j < nr && races[j] != race; j++)
            ;
        if (j == nr)
            races[nr++] = race;
        if (monster_has(t->monster, MF_UNDEAD))
            undead = 1;
        if (first < 0)
            first = t->monster;
        else if (t->monster != first)
            same = 0;
    }
    if (herostats_has_artifact(&h->st, ART_ARM_MARTYR))
        undead = 1;
    if (nr == 1 && !undead && !same) {
        char line[48];
        scopy(line, sizeof line, "All ");
        scat(line, sizeof line, races[0] < 6 ? race_string((unsigned)races[0]) : "Neutral");
        scat(line, sizeof line, " troops");
        mod_line(mods, n, line, 1);
        r++;
    } else if (nr > 2) {
        if (mods) {
            scat(mods, n, "Troops of ");
            scat_u(mods, n, (unsigned long)nr);
            scat(mods, n, " alignments");
            scat_mod(mods, n, -(nr - 2));
            scat(mods, n, "\n");
        }
        r -= nr - 2;
    }
    if (undead) {
        if (mods)
            scat(mods, n, "Some undead in army -1\n");
        r--;
    }
    return r;
}

/* artifacts with a bonus, each instance (getTotalArtifactEffectValue with the text) */
static int arts_sum(const HeroStats *s, const uint8_t *arts, int na, int v, char *mods, int n)
{
    int i, k, sum = 0;
    for (k = 0; k < na; k++)
        for (i = 0; i < HERO_ARTIFACTS; i++)
            if (s->artifacts[i] == arts[k]) {
                mod_line(mods, n, artifact_string(arts[k]), v);
                sum += v;
                break; /* unique bonus: one copy counts */
            }
    return sum;
}

/* the visited objects' terms */
static int objects_sum(const World *w, int hero, int luck, char *mods, int n)
{
    unsigned types[16];
    int eff[16], k, sum = 0, cnt = luck ? action_luck_terms(w, hero, types, eff, 16) : action_morale_terms(w, hero, types, eff, 16);
    for (k = 0; k < cnt; k++) {
        mod_line(mods, n, action_object_name(types[k]), eff[k]);
        sum += eff[k];
    }
    return sum;
}

static void trim(char *mods)
{
    size_t l = mods ? strlen(mods) : 0;
    if (l && mods[l - 1] == '\n')
        mods[l - 1] = 0;
}

/* SEA_BATTLE_MORALE_BOOST / SEA_BATTLE_LUCK_BOOST: the Masthead counts while the hero is on a boat */
static int masthead(const World *w, int hero, char *mods, int n)
{
    if (!hero_on_boat(w, &w->heroes[hero]) || !herostats_has_artifact(&w->heroes[hero].st, ART_MASTHEAD))
        return 0;
    mod_line(mods, n, artifact_string(ART_MASTHEAD), 1);
    return 1;
}

int hero_morale_mods(const World *w, int hero, char *mods, int n)
{
    static const uint8_t medals[4] = { ART_MEDAL_VALOR, ART_MEDAL_COURAGE, ART_MEDAL_HONOR, ART_MEDAL_DISTINCTION };
    const HeroStats *s = &w->heroes[hero].st;
    int r = 0, v;
    char name[32];
    if (mods && n > 0)
        mods[0] = 0;
    if ((v = (int)herostats_skill_value(s, SK_LEADERSHIP)) != 0) {
        skill_full_string(SK_LEADERSHIP, herostats_skill_level(s, SK_LEADERSHIP), name, sizeof name);
        mod_line(mods, n, name, v);
        r += v;
    }
    r += objects_sum(w, hero, 0, mods, n);
    r += army_morale(w, hero, mods, n);
    r += arts_sum(s, medals, 4, 1, mods, n);
    if (herostats_has_artifact(s, ART_FIZBIN_MISFORTUNE)) {
        mod_line(mods, n, artifact_string(ART_FIZBIN_MISFORTUNE), -2);
        r -= 2;
    }
    r += masthead(w, hero, mods, n);
    if (herostats_has_artifact(s, ART_BATTLE_GARB)) {
        if (mods) {
            scat(mods, n, artifact_string(ART_BATTLE_GARB));
            scat(mods, n, " gives you maximum morale");
        }
        return 3;
    }
    trim(mods);
    return clamp3(r);
}

int hero_luck_mods(const World *w, int hero, char *mods, int n)
{
    static const uint8_t charms[4] = { ART_RABBIT_FOOT, ART_GOLDEN_HORSESHOE, ART_GAMBLER_LUCKY_COIN, ART_FOUR_LEAF_CLOVER };
    const HeroStats *s = &w->heroes[hero].st;
    int r = 0, v, c = hero_in_castle(w, hero);
    char name[32];
    if (mods && n > 0)
        mods[0] = 0;
    if ((v = (int)herostats_skill_value(s, SK_LUCK)) != 0) {
        skill_full_string(SK_LUCK, herostats_skill_level(s, SK_LUCK), name, sizeof name);
        mod_line(mods, n, name, v);
        r += v;
    }
    r += objects_sum(w, hero, 1, mods, n);
    if (c >= 0 && w->castles[c].race == R_SORCERESS && (w->castles[c].buildings & BUILD_SPEC)) {
        mod_line(mods, n, "Rainbow", 2); /* Castle::GetLuckModificator */
        r += 2;
    }
    r += arts_sum(s, charms, 4, 1, mods, n);
    r += masthead(w, hero, mods, n);
    if (herostats_has_artifact(s, ART_BATTLE_GARB)) {
        if (mods) {
            scat(mods, n, artifact_string(ART_BATTLE_GARB));
            scat(mods, n, " gives you maximum luck");
        }
        return 3;
    }
    trim(mods);
    return clamp3(r);
}

/* ---------------------------------------------------------------- artifacts, monsters */

const char *artifact_string(unsigned art)
{
    return art < ACTTEXT_ARTIFACTS ? acttext_artifact[art] : "";
}

void artifact_description(unsigned art, char *out, int n)
{
    scopy(out, n, art < ACTTEXT_ARTIFACTS ? acttext_artifact_desc[art] : "");
    subst(out, n, "%{spell}", "a"); /* SIMPLIFIED: a scroll's spell is not kept */
}

void monster_unit_cost(unsigned monster, int32_t cost[7])
{
    const MonsterInfo *mi = monster_info(monster);
    memset(cost, 0, 7 * sizeof *cost);
    cost[RS_GOLD] = mi->gold;
    if (mi->res != RES_NONE)
        cost[mi->res - 1] = mi->res_amount; /* RES_WOOD.. = RS_WOOD + 1.. */
}

void speed_text(unsigned speed, char *out, int n)
{
    static const char *const s[10] = { "Standing", "Crawling", "Very Slow", "Slow", "Average",
                                       "Fast", "Very Fast", "Ultra Fast", "Blazing", "Instant" };
    scopy(out, n, speed < 10 ? s[speed] : "Unknown");
    scat(out, n, " (");
    scat_u(out, n, speed);
    scat(out, n, ")");
}

void monster_properties(unsigned monster, char *out, int n)
{
    /* getMonsterAbilityDescription(ability, ignoreBasicAbilities = true), in flag order */
    static const struct {
        uint32_t flag;
        const char *text;
    } ab[] = {
        { MF_DOUBLE_SHOOTING, "Double shot." },
        { MF_DOUBLE_MELEE_ATTACK, "Double strike." },
        { MF_DOUBLE_DAMAGE_TO_UNDEAD, "Double damage to Undead." },
        { MF_MIND_SPELL_IMMUNITY, "Immune to Mind spells." },
        { MF_ELEMENTAL_SPELL_IMMUNITY, "Immune to Elemental spells." },
        { MF_FIRE_SPELL_IMMUNITY, "Immune to Fire spells." },
        { MF_COLD_SPELL_IMMUNITY, "Immune to Cold spells." },
        { MF_HP_REGENERATION, "HP regeneration." },
        { MF_TWO_CELL_MELEE_ATTACK, "Two hexes attack." },
        { MF_UNLIMITED_RETALIATION, "Unlimited retaliation." },
        { MF_ALL_ADJACENT_CELL_MELEE_ATTACK, "Attacks all adjacent enemies." },
        { MF_NO_MELEE_PENALTY, "No melee penalty." },
        { MF_UNDEAD, "Undead." },
        { MF_NO_ENEMY_RETALIATION, "No enemy retaliation." },
        { MF_HP_DRAIN, "HP drain." },
        { MF_AREA_SHOT, "Cloud attack." },
        { MF_MORAL_DECREMENT, "Decreases enemy's morale by 1." },
        { MF_SOUL_EATER, "Soul Eater." },
        { MF_ELEMENTAL, "No Morale." },
    };
    const MonsterInfo *mi = monster_info(monster);
    unsigned k;
    out[0] = 0;
#define ADD(t) (out[0] ? scat(out, n, " ") : (void)0, scat(out, n, (t)))
    for (k = 0; k < sizeof ab / sizeof *ab; k++)
        if (mi->flags & ab[k].flag)
            ADD(ab[k].text);
    if (mi->flags & MF_MAGIC_RESISTANCE) {
        char t[40];
        t[0] = 0;
        scat_u(t, sizeof t, mi->magic_resist);
        scat(t, sizeof t, "% magic resistance.");
        ADD(t);
    }
    if (mi->flags & MF_ELEMENTAL_SPELL_DAMAGE_REDUCTION)
        ADD("50% damage from Elemental spells.");
    if (mi->flags & MF_SPELL_CASTER) {
        char t[48];
        t[0] = 0;
        scat_u(t, sizeof t, mi->spell_chance);
        scat(t, sizeof t, mi->spell == SPELL_DISPEL     ? "% chance to Dispel beneficial spells."
                          : mi->spell == SPELL_PARALYZE ? "% chance to Paralyze."
                          : mi->spell == SPELL_PETRIFY  ? "% chance to Petrify."
                          : mi->spell == SPELL_BLIND    ? "% chance to Blind."
                          : mi->spell == SPELL_CURSE    ? "% chance to Curse."
                                                        : "% chance to cast a spell.");
        ADD(t);
    }
    if (mi->flags & MF_ENEMY_HALVING)
        ADD("10% chance to halve enemy.");
    /* the monsters with certain spells (monster_info.cpp, after replaceMassSpells) */
    switch (monster) {
    case MON_CRUSADER: ADD("Immune to Curse."); break;
    case MON_IRON_GOLEM:
    case MON_STEEL_GOLEM: ADD("50% damage from Armageddon."); break;
    case MON_AIR_ELEMENT: ADD("Immune to Meteor Shower."); ADD("200% damage from Lightning, Elemental Storm."); break;
    case MON_EARTH_ELEMENT: ADD("Immune to Lightning, Elemental Storm."); ADD("200% damage from Meteor Shower."); break;
    default: break;
    }
    if (mi->weak & MW_DOUBLE_DAMAGE_FROM_FIRE_SPELLS)
        ADD("Double damage from Fire spells.");
    if (mi->weak & MW_DOUBLE_DAMAGE_FROM_COLD_SPELLS)
        ADD("Double damage from Cold spells.");
#undef ADD
}

/* ---------------------------------------------------------------- the hero */

int hero_can_dismiss(const World *w, int hero)
{
    return hero >= 0 && hero < w->nheroes && !w->heroes[hero].gone && hero_in_castle(w, hero) < 0;
}

void world_dismiss_hero(World *w, int hero)
{
    Hero *h = &w->heroes[hero];
    if (h->gone)
        return;
    army_hero_default(&h->st.army, h->st.race, &w->seed); /* Army::Reset(true) */
    h->st.modes = 0;
    world_remove_hero(w, hero);
}

int kingdom_heroes(const World *w, uint8_t color, int *out, int max)
{
    int i, n = 0;
    for (i = 0; i < w->nheroes && n < max; i++)
        if (w->heroes[i].color == color && !w->heroes[i].gone)
            out[n++] = i;
    return n;
}

/* ---------------------------------------------------------------- troops */

int army_last_troop(const Army *a)
{
    return army_troop_count(a) == 1;
}

static unsigned free_slots(const Army *a)
{
    return ARMY_SLOTS - army_troop_count(a);
}

static void troop_set(Troop *t, unsigned monster, unsigned long count)
{
    t->monster = (uint8_t)(count ? monster : MON_UNKNOWN);
    t->count = (uint16_t)(count > 65535 ? 65535 : count);
}

int army_redistribute_simple(Army *from, int fs, Army *to, int ts, int from_hero)
{
    Troop *f = &from->t[fs], *t = &to->t[ts];
    int save_last = from_hero && from != to && army_last_troop(from);
    int same = troop_is_valid(t) && t->monster == f->monster;
    unsigned long overall = same ? (unsigned long)f->count + t->count : f->count;
    if (!troop_is_valid(f) || (troop_is_valid(t) && !same))
        return 1;
    if (overall == 1) {
        Troop tmp;
        if (save_last)
            return 1;
        tmp = *t, *t = *f, *f = tmp;
        return 1;
    }
    if (!troop_is_valid(t) && f->count == 2) {
        f->count = 1;
        troop_set(t, f->monster, 1);
        return 1;
    }
    if (same && f->count == 1 && t->count == 1) {
        if (save_last)
            return 1;
        troop_set(f, MON_UNKNOWN, 0);
        t->count = 2;
        return 1;
    }
    return 0;
}

void army_split_limits(const Army *from, int fs, const Army *to, int ts, int from_hero, SplitLimits *l)
{
    const Troop *f = &from->t[fs], *t = &to->t[ts];
    int save_last = from_hero && from != to && army_last_troop(from);
    int same = troop_is_valid(t) && t->monster == f->monster;
    unsigned long overall = same ? (unsigned long)f->count + t->count : f->count;
    int fs_n = (int)(1 + free_slots(to)) + (same ? 1 : 0);
    l->free_slots = (unsigned long)fs_n > overall ? (int)overall : fs_n;
    l->max = save_last ? f->count - 1u : f->count;
    l->min = l->max < 1 ? l->max : 1;
    l->count = same ? (l->max < 1 ? l->max : 1) : f->count / 2u;
    l->fast = !same;
}

void army_redistribute(Army *from, int fs, Army *to, int ts, unsigned count, int slots, int fast)
{
    Troop *f = &from->t[fs], *t = &to->t[ts];
    int same = troop_is_valid(t) && t->monster == f->monster;
    unsigned mon = f->monster;
    unsigned long total = f->count;
    if (slots < 2 || slots > 6 || !troop_is_valid(f))
        return;
    if (!fast && slots == 2) {
        if (count > f->count)
            count = f->count;
        if (same)
            troop_set(t, mon, (unsigned long)t->count + count);
        else
            troop_set(t, mon, count);
        troop_set(f, mon, total - count);
        return;
    }
    {
        unsigned long fsplit, tsplit;
        if (same)
            total += t->count;
        fsplit = (total + (unsigned long)slots - 1) / (unsigned long)slots;
        tsplit = (total + (unsigned long)slots - 2) / (unsigned long)slots;
        troop_set(f, mon, fsplit);
        troop_set(t, mon, tsplit);
        total -= fsplit + tsplit;
        if (slots > 2 && total) {
            /* SplitTroopIntoFreeSlots -> addNewTroopsToFreeSlots(troop, slots - 2) */
            unsigned long maxs = (unsigned long)slots - 2, chunk, rem;
            int k;
            if (maxs > free_slots(to))
                maxs = free_slots(to);
            if (!maxs)
                return;
            chunk = total / maxs;
            rem = total % maxs;
            for (k = 0; k < ARMY_SLOTS && maxs; k++)
                if (!troop_is_valid(&to->t[k])) {
                    troop_set(&to->t[k], mon, rem ? chunk + 1 : chunk);
                    maxs--;
                    if (rem)
                        rem--;
                }
        }
    }
}

/* Troops::MergeSameMonsterTroops */
static void merge_same(Army *a)
{
    int s, o;
    for (s = 0; s < ARMY_SLOTS; s++) {
        if (!troop_is_valid(&a->t[s]))
            continue;
        for (o = s + 1; o < ARMY_SLOTS; o++)
            if (troop_is_valid(&a->t[o]) && a->t[o].monster == a->t[s].monster) {
                troop_set(&a->t[s], a->t[s].monster, (unsigned long)a->t[s].count + a->t[o].count);
                troop_set(&a->t[o], MON_UNKNOWN, 0);
            }
    }
}

void army_move_troops(Army *to, Army *from, unsigned keep, int from_hero)
{
    int pass;
    merge_same(to);
    if (keep != MON_UNKNOWN) {
        int ki = -1, xi = -1, k;
        for (k = 0; k < ARMY_SLOTS && ki < 0; k++)
            if (troop_is_valid(&to->t[k]) && to->t[k].monster == keep)
                ki = k;
        for (k = 0; k < ARMY_SLOTS && xi < 0; k++)
            if (troop_is_valid(&from->t[k]) && from->t[k].monster != keep)
                xi = k;
        if (ki >= 0 && xi >= 0) {
            unsigned cnt = to->t[ki].count;
            troop_set(&to->t[ki], MON_UNKNOWN, 0);
            army_add(to, from->t[xi].monster, from->t[xi].count);
            troop_set(&from->t[xi], MON_UNKNOWN, 0);
            army_add(from, keep, cnt);
        }
    }
    for (pass = 0; pass < 2; pass++) { /* the others first, then the monsters to keep */
        unsigned left = army_troop_count(from);
        int k;
        for (k = 0; k < ARMY_SLOTS; k++) {
            Troop *t = &from->t[k];
            if (!troop_is_valid(t) || (pass == 0 && t->monster == keep))
                continue;
            if (from_hero && left == 1) {
                if (t->count > 1 && army_add(to, t->monster, t->count - 1u))
                    t->count = 1;
                break;
            }
            if (army_add(to, t->monster, t->count)) {
                troop_set(t, MON_UNKNOWN, 0);
                left--;
            }
        }
    }
}

void army_join_type(Army *a, int s)
{
    unsigned long total = 0;
    unsigned mon = a->t[s].monster;
    int k;
    if (!troop_is_valid(&a->t[s]))
        return;
    for (k = 0; k < ARMY_SLOTS; k++)
        if (troop_is_valid(&a->t[k]) && a->t[k].monster == mon) {
            total += a->t[k].count;
            if (k != s)
                troop_set(&a->t[k], MON_UNKNOWN, 0);
        }
    troop_set(&a->t[s], mon, total);
}

int hero_upgrade_cost(const World *w, int hero, int s, int32_t cost[7])
{
    const Troop *t = &w->heroes[hero].st.army.t[s];
    int c = hero_in_castle(w, hero), k;
    const MonsterInfo *a, *b;
    uint32_t bit;
    memset(cost, 0, 7 * sizeof *cost);
    if (c < 0 || !troop_is_valid(t))
        return 0;
    a = monster_info(t->monster);
    b = monster_info(a->upgrade);
    if (a->upgrade == t->monster || a->race != w->castles[c].race)
        return 0;
    for (bit = DWELLING_UPGRADE2, k = 0; bit && !(bit & DWELLING_MONSTERS); bit <<= 1)
        if ((w->castles[c].buildings & bit) && dwelling_monster(w->castles[c].race, bit) == a->upgrade)
            k = 1;
    if (!k)
        return 0;
    cost[RS_GOLD] = (int32_t)((b->gold - (int32_t)a->gold) * (int32_t)t->count);
    if (b->res != RES_NONE)
        cost[b->res - 1] += (int32_t)(b->res_amount * t->count);
    if (a->res != RES_NONE)
        cost[a->res - 1] -= (int32_t)(a->res_amount * t->count);
    for (k = 0; k < 7; k++)
        if (cost[k] < 0)
            cost[k] = 0;
    return 1;
}

/* ---------------------------------------------------------------- artifacts */

int bag_assemble(HeroStats *s)
{
    static const uint8_t parts[3] = { ART_HELMET_ANDURAN, ART_SWORD_ANDURAN, ART_BREASTPLATE_ANDURAN };
    int made = 0, k, i;
    while (herostats_has_artifact(s, ART_HELMET_ANDURAN) && herostats_has_artifact(s, ART_SWORD_ANDURAN) &&
           herostats_has_artifact(s, ART_BREASTPLATE_ANDURAN)) {
        for (k = 0; k < 3; k++) /* one of each part */
            for (i = 0; i < HERO_ARTIFACTS; i++)
                if (s->artifacts[i] == parts[k]) {
                    s->artifacts[i] = ART_UNKNOWN;
                    break;
                }
        herostats_add_artifact(s, ART_BATTLE_GARB);
        made = 1;
    }
    return made;
}

int bag_move_all(HeroStats *from, HeroStats *to)
{
    int fi, ti = 0;
    for (fi = 0; fi < HERO_ARTIFACTS; fi++) {
        if (!artifact_is_valid(from->artifacts[fi]) || from->artifacts[fi] == ART_MAGIC_BOOK)
            continue;
        while (ti < HERO_ARTIFACTS && artifact_is_valid(to->artifacts[ti]))
            ti++;
        if (ti == HERO_ARTIFACTS)
            break;
        to->artifacts[ti] = from->artifacts[fi];
        from->artifacts[fi] = ART_UNKNOWN;
    }
    return bag_assemble(to) | bag_assemble(from);
}
