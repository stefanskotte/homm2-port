/* randtest: resolve a map's random objects (randobj.c) and check them (host test tool).
 *
 *   randtest [-seed N] MAPFILE      summary of what was resolved, then the passability check
 *   randtest [-seed N] -s MAPFILE...  one line per map: counts and the passability check
 *
 * The passability check runs pass_compute_ex() on the map as loaded and on the resolved map and
 * requires identical pass[] and types[] on every tile. Kingdom races: the map's (info bytes
 * 38..43), random ones drawn from the seed. .MX2 / .HXC maps are resolved as Price of Loyalty maps.
 * Also counts placeholder sprites (random castle / monster / artifact / resource) left over.
 * Exit status 1 if any map fails the check.
 *
 * build: cc -std=c99 -O2 -Wall -Wextra -o build/host/randtest src/game/tools/randtest.c \
 *          src/game/randobj.c src/game/randtab.c src/game/rnd.c src/game/pass.c src/game/objinfo.c \
 *          src/game/objtab.c src/game/ground.c src/conv/mp2.c src/conv/io.c */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../conv/io.h"
#include "../../conv/mp2.h"
#include "../objinfo.h"
#include "../pass.h"
#include "../randobj.h"
#include "../randtab.h"
#include "../rnd.h"

static const char *const race_names[6] = { "knight", "barbarian", "sorceress", "warlock", "wizard", "necromancer" };

static const char *const monster_names[RT_MONSTERS] = {
    "Peasant", "Archer", "Ranger", "Pikeman", "Veteran Pikeman", "Swordsman", "Master Swordsman", "Cavalry", "Champion", "Paladin",
    "Crusader", "Goblin", "Orc", "Orc Chief", "Wolf", "Ogre", "Ogre Lord", "Troll", "War Troll", "Cyclops", "Sprite", "Dwarf",
    "Battle Dwarf", "Elf", "Grand Elf", "Druid", "Greater Druid", "Unicorn", "Phoenix", "Centaur", "Gargoyle", "Griffin", "Minotaur",
    "Minotaur King", "Hydra", "Green Dragon", "Red Dragon", "Black Dragon", "Halfling", "Boar", "Iron Golem", "Steel Golem", "Roc",
    "Mage", "Archmage", "Giant", "Titan", "Skeleton", "Zombie", "Mutant Zombie", "Mummy", "Royal Mummy", "Vampire", "Vampire Lord",
    "Lich", "Power Lich", "Bone Dragon", "Rogue", "Nomad", "Ghost", "Genie", "Medusa", "Earth Elemental", "Air Elemental",
    "Fire Elemental", "Water Elemental",
};

static const char *const artifact_names[RT_ARTIFACTS] = {
    "?", "ULTIMATE_BOOK", "ULTIMATE_SWORD", "ULTIMATE_CLOAK", "ULTIMATE_WAND", "ULTIMATE_SHIELD", "ULTIMATE_STAFF", "ULTIMATE_CROWN",
    "GOLDEN_GOOSE", "ARCANE_NECKLACE", "CASTER_BRACELET", "MAGE_RING", "WITCHES_BROACH", "MEDAL_VALOR", "MEDAL_COURAGE", "MEDAL_HONOR",
    "MEDAL_DISTINCTION", "FIZBIN_MISFORTUNE", "THUNDER_MACE", "ARMORED_GAUNTLETS", "DEFENDER_HELM", "GIANT_FLAIL", "BALLISTA",
    "STEALTH_SHIELD", "DRAGON_SWORD", "POWER_AXE", "DIVINE_BREASTPLATE", "MINOR_SCROLL", "MAJOR_SCROLL", "SUPERIOR_SCROLL",
    "FOREMOST_SCROLL", "ENDLESS_SACK_GOLD", "ENDLESS_BAG_GOLD", "ENDLESS_PURSE_GOLD", "NOMAD_BOOTS_MOBILITY", "TRAVELER_BOOTS_MOBILITY",
    "RABBIT_FOOT", "GOLDEN_HORSESHOE", "GAMBLER_LUCKY_COIN", "FOUR_LEAF_CLOVER", "TRUE_COMPASS_MOBILITY", "SAILORS_ASTROLABE_MOBILITY",
    "EVIL_EYE", "ENCHANTED_HOURGLASS", "GOLD_WATCH", "SKULLCAP", "ICE_CLOAK", "FIRE_CLOAK", "LIGHTNING_HELM", "EVERCOLD_ICICLE",
    "EVERHOT_LAVA_ROCK", "LIGHTNING_ROD", "SNAKE_RING", "ANKH", "BOOK_ELEMENTS", "ELEMENTAL_RING", "HOLY_PENDANT", "PENDANT_FREE_WILL",
    "PENDANT_LIFE", "SERENITY_PENDANT", "SEEING_EYE_PENDANT", "KINETIC_PENDANT", "PENDANT_DEATH", "WAND_NEGATION", "GOLDEN_BOW",
    "TELESCOPE", "STATESMAN_QUILL", "WIZARD_HAT", "POWER_RING", "AMMO_CART", "TAX_LIEN", "HIDEOUS_MASK", "ENDLESS_POUCH_SULFUR",
    "ENDLESS_VIAL_MERCURY", "ENDLESS_POUCH_GEMS", "ENDLESS_CORD_WOOD", "ENDLESS_CART_ORE", "ENDLESS_POUCH_CRYSTAL", "SPIKED_HELM",
    "SPIKED_SHIELD", "WHITE_PEARL", "BLACK_PEARL", "MAGIC_BOOK", "?", "?", "?", "?", "SPELL_SCROLL", "ARM_MARTYR",
    "BREASTPLATE_ANDURAN", "BROACH_SHIELDING", "BATTLE_GARB", "CRYSTAL_BALL", "HEART_FIRE", "HEART_ICE", "HELMET_ANDURAN",
    "HOLY_HAMMER", "LEGENDARY_SCEPTER", "MASTHEAD", "SPHERE_NEGATION", "STAFF_WIZARDRY", "SWORD_BREAKER", "SWORD_ANDURAN",
    "SPADE_NECROMANCY",
};

static const char *const resource_names[RT_RESOURCES] = { "wood", "mercury", "ore", "sulfur", "crystal", "gems", "gold" };

static int load(const char *path, Map *m)
{
    size_t len;
    uint8_t *d = load_file(path, &len);
    int r = mp2_load(d, len, m);
    free(d);
    if (r)
        fprintf(stderr, "%s: not a valid map\n", path);
    return r;
}

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n >= 4 && path[n - 4] == '.' && toupper((unsigned char)path[n - 3]) == 'M' && toupper((unsigned char)path[n - 2]) == 'X' &&
           path[n - 1] == '2';
}

static int is_hxc(const char *path)
{
    size_t n = strlen(path);
    return n >= 4 && path[n - 4] == '.' && toupper((unsigned char)path[n - 3]) == 'H' && toupper((unsigned char)path[n - 2]) == 'X' &&
           toupper((unsigned char)path[n - 1]) == 'C';
}

static const MapPart *part_with_icn(const Map *m, int ti, unsigned icn)
{
    const MapTile *t = &m->tiles[ti];
    int k;
    for (k = t->num_parts - 1; k >= 0; k--)
        if (m->parts[t->first_part + k].icn_type == icn && m->parts[t->first_part + k].layer != L_TOP)
            return &m->parts[t->first_part + k];
    return NULL;
}

static int run(const char *path, uint32_t seed, int verbose)
{
    Map orig, m;
    uint8_t kr[6];
    RandObjInfo info;
    uint16_t *p0, *t0, *p1, *t1;
    int i, n, c, diffs = 0, ncastles = 0, nrandc = 0, nmon = 0, nart = 0, nres = 0, nevent = 0;
    int pol = is_pol(path) || is_hxc(path), left = 0;

    if (load(path, &orig) || load(path, &m))
        return 1;
    n = m.w * m.h;
    for (c = 0; c < 6; c++)
        kr[c] = orig.info[38 + c] < 6 ? orig.info[38 + c] : (uint8_t)rnd_range(&seed, 0, 5);
    randobj_resolve_ex(&m, kr, pol, &seed, &info);

    p0 = xcalloc((size_t)n, 2), t0 = xcalloc((size_t)n, 2), p1 = xcalloc((size_t)n, 2), t1 = xcalloc((size_t)n, 2);
    pass_compute_ex(&orig, p0, t0);
    pass_compute_ex(&m, p1, t1);
    for (i = 0; i < n; i++)
        if (p0[i] != p1[i] || t0[i] != t1[i]) {
            if (diffs++ < 10)
                printf("  PASS DIFF tile %d (%d,%d): pass %04x -> %04x, type %u -> %u\n", i, i % m.w, i / m.w, p0[i], p1[i], t0[i], t1[i]);
        }

    if (verbose)
        printf("%s: %dx%d%s, kingdom races %u %u %u %u %u %u\n", path, m.w, m.h, pol ? " (PoL)" : "", kr[0], kr[1], kr[2], kr[3], kr[4], kr[5]);
    for (c = 0; c < 72; c++) {
        const MapPos *pp = &orig.castles[c];
        int e, rnd;
        if (pp->x == 0xFF && pp->y == 0xFF)
            continue;
        ncastles++;
        e = pp->y * m.w + pp->x;
        rnd = orig.tiles[e].object_type == OBJ_RANDOM_CASTLE || orig.tiles[e].object_type == OBJ_RANDOM_TOWN;
        nrandc += rnd;
        if (verbose)
            printf("  castle %2d at (%3d,%3d) type %02x %-7s race %-11s -> tile type %u%s\n", c, pp->x, pp->y, pp->type, rnd ? "RANDOM" : "",
                   info.castle_race[c] < 6 ? race_names[info.castle_race[c]] : "none", m.tiles[e].object_type,
                   rnd && m.tiles[e].object_type != OBJ_CASTLE ? "  UNRESOLVED" : "");
    }
    for (i = 0; i < n; i++) {
        unsigned ot = orig.tiles[i].object_type, nt = m.tiles[i].object_type;
        const MapPart *mp = mp2_main_part(&m, &m.tiles[i]);
        if (ot == OBJ_HERO)
            continue;
        if (nt == OBJ_MONSTER) {
            const MapPart *om = mp2_main_part(&orig, &orig.tiles[i]);
            int was_rnd = ot != OBJ_MONSTER || (om && om->icn_type == ICN_MONS32 && om->index >= 66);
            nmon++;
            if (verbose)
                printf("  monster at (%3d,%3d)%s: %-16s x%u%s\n", i % m.w, i / m.w, was_rnd ? " random" : "       ",
                       mp && mp->index < RT_MONSTERS ? monster_names[mp->index] : "?", m.tiles[i].quantity,
                       orig.tiles[i].quantity ? " (set count)" : "");
        } else if (ot != nt && nt == OBJ_ARTIFACT) {
            const MapPart *ap = part_with_icn(&m, i, ICN_OBJNARTI);
            unsigned id = ap ? (ap->index + 1u) / 2 : 0;
            nart++;
            if (verbose)
                printf("  artifact at (%3d,%3d): type %u -> %s (sprite %u)\n", i % m.w, i / m.w, ot, id < RT_ARTIFACTS ? artifact_names[id] : "?",
                       ap ? ap->index : 0);
        } else if (ot != nt && nt == OBJ_RESOURCE) {
            const MapPart *rp = part_with_icn(&m, i, ICN_OBJNRSRC);
            unsigned r = rp ? rp->index / 2u : 99;
            nres++;
            if (verbose)
                printf("  resource at (%3d,%3d): %s (sprite %u)\n", i % m.w, i / m.w, r < RT_RESOURCES ? resource_names[r] : "?", rp ? rp->index : 0);
        } else if (ot == OBJ_EVENT && orig.tiles[i].num_parts != m.tiles[i].num_parts) {
            nevent++;
        }
        /* Placeholder sprites left anywhere (random castle signs, MON balloons, ART / RES icons). */
        {
            int k;
            for (k = 0; k < m.tiles[i].num_parts; k++) {
                const MapPart *q = &m.parts[m.tiles[i].first_part + k];
                unsigned qt = obj_type_by_icn(q->icn_type, q->index) & ~128u;
                if ((qt >= OBJ_NON_ACTION_RANDOM_ULTIMATE_ARTIFACT && qt <= OBJ_NON_ACTION_RANDOM_MONSTER_VERY_STRONG && qt != OBJ_NON_ACTION_EYE_OF_MAGI) ||
                    (qt >= OBJ_NON_ACTION_RANDOM_ARTIFACT_TREASURE && qt <= OBJ_NON_ACTION_RANDOM_ARTIFACT_MAJOR) || q->icn_type == ICN_OBJNTWRD) {
                    if (left++ < 5)
                        printf("  placeholder part left at (%d,%d): icn %u index %u layer %u (object type %u)\n", i % m.w, i / m.w, q->icn_type,
                               q->index, q->layer, nt);
                }
            }
        }
        if (nt >= OBJ_RANDOM_ULTIMATE_ARTIFACT && nt <= OBJ_RANDOM_MONSTER_VERY_STRONG && nt != OBJ_RANDOM_ULTIMATE_ARTIFACT)
            printf("  UNRESOLVED random object type %u at (%d,%d)\n", nt, i % m.w, i / m.w);
        if (nt >= OBJ_RANDOM_ARTIFACT_TREASURE && nt <= OBJ_RANDOM_ARTIFACT_MAJOR)
            printf("  UNRESOLVED random artifact type %u at (%d,%d)\n", nt, i % m.w, i / m.w);
    }
    if (verbose && info.ultimate_tile >= 0)
        printf("  ultimate artifact: predefined at (%d,%d) radius %u, artifact %s\n", info.ultimate_tile % m.w, info.ultimate_tile / m.w,
               info.ultimate_radius, artifact_names[info.ultimate_artifact]);
    printf("%s: castles %d (random %d) monsters %d artifacts %d resources %d events hidden %d ultimate %s, parts %d -> %d, placeholders left %d: passability %s",
           path, ncastles, nrandc, nmon, nart, nres, nevent, info.ultimate_tile >= 0 ? "yes" : "no", orig.num_parts, m.num_parts, left,
           diffs ? "DIFFERS" : "identical");
    if (diffs)
        printf(" (%d tiles)", diffs);
    putchar('\n');
    free(p0), free(t0), free(p1), free(t1);
    mp2_free(&orig);
    mp2_free(&m);
    return diffs != 0;
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    int a = 1, summary = 0, fail = 0;
    if (a + 1 < argc && !strcmp(argv[a], "-seed")) {
        seed = (uint32_t)strtoul(argv[a + 1], NULL, 0);
        a += 2;
    }
    if (a < argc && !strcmp(argv[a], "-s")) {
        summary = 1;
        a++;
    }
    if (a >= argc || (!summary && a + 1 != argc)) {
        fprintf(stderr, "usage: randtest [-seed N] MAPFILE | randtest [-seed N] -s MAPFILE...\n");
        return 2;
    }
    for (; a < argc; a++)
        fail |= run(argv[a], seed, !summary);
    return fail;
}
