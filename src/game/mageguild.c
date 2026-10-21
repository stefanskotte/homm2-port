#include "mageguild.h"

#include <string.h>

#include "battle.h"
#include "rnd.h"

static const uint8_t guild_max[GUILD_LEVELS] = { 3, 3, 2, 2, 1 }; /* guildMaxSpellsCount */

int mageguild_max_spells(int level, int has_library)
{
    return level >= 1 && level <= GUILD_LEVELS ? guild_max[level - 1] + (has_library ? 1 : 0) : 0;
}

static int spell_level(unsigned sp) { return sp && sp < SPELL_COUNT ? spell_info(sp)->level : 0; }
static int is_adventure(unsigned sp) { return !(spell_info(sp)->flags & SPF_COMBAT); }

/* Spell::weightForRace */
static unsigned weight_for_race(unsigned sp, int race)
{
    switch (sp) {
    case SPELL_HOLYWORD: case SPELL_HOLYSHOUT: return race == R_NECROMANCER ? 0 : 10;
    case SPELL_DEATHRIPPLE: case SPELL_DEATHWAVE: return race != R_NECROMANCER ? 0 : 10;
    case SPELL_SUMMONEELEMENT: case SPELL_SUMMONAELEMENT: case SPELL_SUMMONFELEMENT: case SPELL_SUMMONWELEMENT:
    case SPELL_TOWNPORTAL: case SPELL_VISIONS: case SPELL_HAUNT: case SPELL_SETEGUARDIAN: case SPELL_SETAGUARDIAN:
    case SPELL_SETFGUARDIAN: case SPELL_SETWGUARDIAN:
        return 0;
    default: return 10;
    }
}

typedef struct {
    uint8_t *out;
    int ngeneral;
    int has_library;
    int free_slots[GUILD_LEVELS];
    uint8_t has_adventure[GUILD_LEVELS];
} Init;

/* initialize's addSpell */
static void add_spell(Init *g, unsigned sp)
{
    int lvl = spell_level(sp), i;
    if (lvl < 1 || lvl > GUILD_LEVELS || g->free_slots[lvl - 1] <= 0)
        return;
    for (i = 0; i < GUILD_SLOTS; i++)
        if (g->out[i] == sp)
            return; /* duplicates */
    if (g->has_library && g->free_slots[lvl - 1] == 1)
        g->out[GUILD_GENERAL + lvl - 1] = (uint8_t)sp;
    else if (g->ngeneral < GUILD_GENERAL)
        g->out[g->ngeneral++] = (uint8_t)sp;
    g->free_slots[lvl - 1]--;
    if (is_adventure(sp))
        g->has_adventure[lvl - 1] = 1;
}

void mageguild_init(uint8_t out[GUILD_SLOTS], int race, int has_library, uint32_t *seed)
{
    static const uint8_t damage[5] = { SPELL_ARROW, SPELL_LIGHTNINGBOLT, SPELL_FIREBALL, SPELL_COLDRAY, SPELL_COLDRING };
    static const uint8_t cancel[4] = { SPELL_DISPEL, SPELL_MASSDISPEL, SPELL_ANTIMAGIC, SPELL_CURE };
    Init g;
    int lvl;
    unsigned r;

    memset(out, 0, GUILD_SLOTS);
    memset(&g, 0, sizeof g);
    g.out = out;
    g.has_library = has_library;
    for (lvl = 1; lvl <= GUILD_LEVELS; lvl++)
        g.free_slots[lvl - 1] = mageguild_max_spells(lvl, has_library);
    /* A guild always has one of these damage spells (20 % each)... */
    r = rnd_range(seed, 0, 99);
    add_spell(&g, damage[r < 80 ? r / 20 : 4]);
    /* ... and one of these cancellation spells (25 % each). */
    r = rnd_range(seed, 0, 99);
    add_spell(&g, cancel[r / 25]);
    for (lvl = 1; lvl <= GUILD_LEVELS; lvl++) {
        uint8_t all[SPELL_COUNT];
        int n = 0;
        unsigned sp;
        /* getAllSpellIdsSuitableForSpellBook(level) */
        for (sp = SPELL_NONE + 1; sp < SPELL_COUNT; sp++)
            if (spell_level(sp) == lvl)
                all[n++] = (uint8_t)sp;
        while (g.free_slots[lvl - 1] > 0 && n > 0) {
            unsigned k = rnd_range(seed, 0, (uint32_t)(n - 1));
            sp = all[k];
            /* some spells are rarer in the guilds of some races */
            if (rnd_range(seed, 0, 10) > weight_for_race(sp, race))
                continue;
            /* one adventure spell per level at most */
            if (!g.has_adventure[lvl - 1] || !is_adventure(sp))
                add_spell(&g, sp);
            all[k] = all[--n]; /* erase (the order of the rest does not matter for the draws' ranges) */
        }
    }
}

int castle_has_library_capability(const Castle *c) { return c->race == R_WIZARD; }

int castle_library_built(const Castle *c) { return c->race == R_WIZARD && (c->buildings & BUILD_SPEC); }

int castle_guild_spells(const Castle *c, int lvl, uint8_t out[4])
{
    int n = 0, i;
    if (lvl < 1 || lvl > castle_mage_guild_level(c))
        return 0;
    for (i = 0; i < GUILD_GENERAL && n < 4; i++)
        if (c->guild[i] && spell_level(c->guild[i]) == lvl)
            out[n++] = c->guild[i];
    if (castle_library_built(c) && c->guild[GUILD_GENERAL + lvl - 1] && n < 4)
        out[n++] = c->guild[GUILD_GENERAL + lvl - 1];
    return n;
}

int herostats_can_learn_spell(const HeroStats *s, unsigned sp)
{
    int lvl = spell_level(sp);
    unsigned w = herostats_skill_level(s, SK_WISDOM);
    return lvl < 3 || (lvl == 3 && w >= SKL_BASIC) || (lvl == 4 && w >= SKL_ADVANCED) || (lvl > 4 && w == SKL_EXPERT);
}

int herostats_knows_spell(const HeroStats *s, unsigned sp)
{
    return sp < 32 * HERO_SPELL_WORDS && (s->spells[sp / 32] >> (sp % 32) & 1);
}

int castle_train_hero(const Castle *c, HeroStats *s)
{
    int lvl, k, n, learnt = 0;
    uint8_t sp[4];
    if (!herostats_has_spell_book(s))
        return 0;
    for (lvl = 1; lvl <= GUILD_LEVELS; lvl++) {
        n = castle_guild_spells(c, lvl, sp);
        for (k = 0; k < n; k++)
            if (herostats_can_learn_spell(s, sp[k]) && !herostats_knows_spell(s, sp[k]) && sp[k] < 32 * HERO_SPELL_WORDS) {
                s->spells[sp[k] / 32] |= 1ul << (sp[k] % 32);
                learnt++;
            }
    }
    return learnt;
}

int castle_give_spell_book(const Castle *c, HeroStats *s)
{
    if (herostats_has_spell_book(s) || castle_mage_guild_level(c) < 1 || !herostats_add_artifact(s, ART_MAGIC_BOOK))
        return 0;
    castle_train_hero(c, s);
    return 1;
}

/* Spell::GetDescription (spell/spell.cpp), by fheroes2 Spell id. */
static const char *const descriptions[SPELL_COUNT] = {
    "Unknown spell.", /* Unknown */
    "Causes a giant fireball to strike the selected area, damaging all nearby creatures.", /* Fireball */
    "An improved version of fireball, fireblast affects two hexes around the center point of the spell, rather than one.", /* Fireblast */
    "Causes a bolt of electrical energy to strike the selected creature.", /* Lightning Bolt */
    "Causes a bolt of electrical energy to strike a selected creature, then strike the nearest creature with half damage, then strike the NEXT nearest creature with half again damage, and so on, until it becomes too weak to be harmful. Warning: This spell can hit your own creatures!", /* Chain Lightning */
    "Teleports the creature you select to any open position on the battlefield.", /* Teleport */
    "Removes all negative spells cast upon one of your units, and restores up to %{count} HP per level of spell power.", /* Cure */
    "Removes all negative spells cast upon your forces, and restores up to %{count} HP per level of spell power, per creature.", /* Mass Cure */
    "Resurrects creatures from a damaged or dead unit until end of combat.", /* Resurrect */
    "Resurrects creatures from a damaged or dead unit permanently.", /* Resurrect True */
    "Increases the speed of any creature by %{count}.", /* Haste */
    "Increases the speed of all of your creatures by %{count}.", /* Mass Haste */
    "Slows target to half movement rate.", /* spell|Slow */
    "Slows all enemies to half movement rate.", /* Mass Slow */
    "Clouds the affected creatures' eyes, preventing them from moving and reduces the damage when retaliating by %{count} percent.", /* Blind */
    "Causes the selected creatures to inflict maximum damage.", /* Bless */
    "Causes all of your units to inflict maximum damage.", /* Mass Bless */
    "Magically increases the defense skill of the selected creatures.", /* Stoneskin */
    "Increases the defense skill of the targeted creatures. This is an improved version of Stoneskin.", /* Steelskin */
    "Causes the selected creatures to inflict minimum damage.", /* Curse */
    "Causes all enemy troops to inflict minimum damage.", /* Mass Curse */
    "Damages all undead in the battle.", /* Holy Word */
    "Damages all undead in the battle. This is an improved version of Holy Word.", /* Holy Shout */
    "Prevents any magic against the selected creatures.", /* Anti-Magic */
    "Removes all magic spells from a single target.", /* Dispel Magic */
    "Removes all magic spells from all creatures.", /* Mass Dispel */
    "Causes a magic arrow to strike the selected target.", /* Magic Arrow */
    "Causes a creature to attack its nearest neighbor.", /* Berserker */
    "Holy terror strikes the battlefield, causing severe damage to all creatures.", /* Armageddon */
    "Magical elements pour down on the battlefield, damaging all creatures.", /* Elemental Storm */
    "A rain of rocks strikes an area of the battlefield, damaging all nearby creatures.", /* Meteor Shower */
    "The targeted creatures are paralyzed, unable to move or retaliate.", /* Paralyze */
    "Brings a single enemy unit under your control if its hits are less than %{count} times the caster's spell power.", /* Hypnotize */
    "Drains body heat from a single enemy unit.", /* Cold Ray */
    "Drains body heat from all units surrounding the center point, but not including the center point.", /* Cold Ring */
    "Reduces the defense rating of an enemy unit by three.", /* Disrupting Ray */
    "Damages all living (non-undead) units in the battle.", /* Death Ripple */
    "Damages all living (non-undead) units in the battle. This spell is an improved version of Death Ripple.", /* Death Wave */
    "Greatly increases a unit's attack skill vs. Dragons.", /* Dragon Slayer */
    "Increases a unit's attack skill by 3. The effect lasts for 3 rounds of combat, regardless of spell power.", /* Blood Lust */
    "Resurrects creatures from a damaged or dead undead unit permanently.", /* Animate Dead */
    "Creates an illusionary unit that duplicates one of your existing units. This illusionary unit does the same damages as the original, but will vanish if it takes any damage.", /* Mirror Image */
    "Halves damage received from ranged attacks for a single unit. Does not affect damage received from Turrets or Ballistae.", /* Shield */
    "Halves damage received from ranged attacks for all of your units. Does not affect damage received from Turrets or Ballistae.", /* Mass Shield */
    "Summons Earth Elementals to fight for your army.", /* Summon Earth Elemental */
    "Summons Air Elementals to fight for your army.", /* Summon Air Elemental */
    "Summons Fire Elementals to fight for your army.", /* Summon Fire Elemental */
    "Summons Water Elementals to fight for your army.", /* Summon Water Elemental */
    "Damages castle walls.", /* Earthquake */
    "Causes all mines across the land to become visible.", /* View Mines */
    "Causes all resources across the land to become visible.", /* View Resources */
    "Causes all artifacts across the land to become visible.", /* View Artifacts */
    "Causes all towns and castles across the land to become visible.", /* View Towns */
    "Causes all Heroes across the land to become visible.", /* View Heroes */
    "Causes the entire land to become visible.", /* View All */
    "Allows the caster to view detailed information on enemy Heroes.", /* Identify Hero */
    "Summons the nearest unoccupied and either friendly or neutral boat to an adjacent shore location. A friendly boat is one which you just built or were the most recent player to occupy. A neutral boat is one which no player has occupied yet.", /* Summon Boat */
    "Allows the caster to magically transport to a nearby location.", /* Dimension Door */
    "Returns the caster to the nearest town or castle currently owned. This spell cannot be cast if the hero is already in a town or a castle.", /* Town Gate */
    "Returns the hero to the town or castle of choice, provided it is controlled by you.", /* Town Portal */
    "Visions predicts the likely outcome of an encounter with a neutral army camp.", /* Visions */
    "Haunts a mine you control with Ghosts. This mine stops producing resources. (If I can't keep it, nobody will!)", /* Haunt */
    "Sets Earth Elementals to guard a mine against enemy armies.", /* Set Earth Guardian */
    "Sets Air Elementals to guard a mine against enemy armies.", /* Set Air Guardian */
    "Sets Fire Elementals to guard a mine against enemy armies.", /* Set Fire Guardian */
    "Sets Water Elementals to guard a mine against enemy armies.", /* Set Water Guardian */
    "Randomly selected spell of any level.", /* Random Spell */
    "Randomly selected 1st level spell.", /* Random 1st Level Spell */
    "Randomly selected 2nd level spell.", /* Random 2nd Level Spell */
    "Randomly selected 3rd level spell.", /* Random 3rd Level Spell */
    "Randomly selected 4th level spell.", /* Random 4th Level Spell */
    "Randomly selected 5th level spell.", /* Random 5th Level Spell */
    "Turns the affected creature into stone. A petrified creature receives half damage from a direct attack.", /* Petrification */
};

const char *spell_description(unsigned spell) { return descriptions[spell < SPELL_COUNT ? spell : 0]; }
