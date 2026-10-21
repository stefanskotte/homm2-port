/* The mage guild of a castle: which spells it teaches and teaching them, ported from fheroes2
 * (GPL-2.0-or-later): castle/mageguild.cpp (MageGuild::initialize without map-set spells,
 * GetSpells, getMaxSpellsCount, trainHero), spell/spell.cpp (weightForRace,
 * getAllSpellIdsSuitableForSpellBook, isAdventure), heroes/heroes_base.cpp (CanLearnSpell,
 * AppendSpellToBook, SpellBookActivate), castle/castle.cpp (HaveLibraryCapability,
 * isLibraryBuilt, _trainGuestHeroAndCaptainInMageGuild) and heroes/heroes.cpp (BuySpellBook).
 *
 * The guild's spells are fixed for the game when the castle's race is known (Castle._postLoad):
 * Castle.guild holds them, built or not. The draws come from a seed of the caller's (world.c
 * derives one per castle from the world seed, so loading the map again gives the same guilds
 * and the game's own random sequence is not touched); fheroes2's ranges, not its sequences.
 *
 * Castle.guild layout: [0..GUILD_GENERAL) the guild's own spells (3, 3, 2, 2, 1 per level) in
 * the order fheroes2 appends them (guaranteed damage and cancellation spells first, then level
 * by level), [GUILD_GENERAL + level - 1] the wizards' library spell of each level (0 for the
 * other races). fheroes2 Spell ids (battle.h SPELL_*), 0 = none. */
#ifndef H2_MAGEGUILD_H
#define H2_MAGEGUILD_H

#include <stdint.h>

#include "castle.h"
#include "herodata.h"

#define GUILD_LEVELS 5
#define GUILD_GENERAL 11
#define GUILD_SLOTS (GUILD_GENERAL + GUILD_LEVELS)

#define SPELL_BOOK_GOLD 500 /* PaymentConditions::BuySpellBook */

/* MageGuild::initialize(race, hasLibrary) into out[GUILD_SLOTS]. */
void mageguild_init(uint8_t out[GUILD_SLOTS], int race, int has_library, uint32_t *seed);

/* MageGuild::getMaxSpellsCount for one spell level (1..5): 3 3 2 2 1, +1 with the library
 * capability (the wizard's castle). */
int mageguild_max_spells(int spell_level, int has_library);

/* HaveLibraryCapability: the race can build a library (wizard). isLibraryBuilt: it stands. */
int castle_has_library_capability(const Castle *c);
int castle_library_built(const Castle *c);

/* MageGuild::GetSpells(guildLevel, isLibraryBuilt, spell_level): the spells of one level the
 * castle's guild teaches now (none above its built level), library spell last. Returns the
 * count, out gets up to 4. */
int castle_guild_spells(const Castle *c, int spell_level, uint8_t out[4]);

/* HeroBase::CanLearnSpell: levels 1-2 always, 3 with basic, 4 with advanced, 5 with expert
 * Wisdom. */
int herostats_can_learn_spell(const HeroStats *s, unsigned spell);
int herostats_knows_spell(const HeroStats *s, unsigned spell);

/* Castle::trainHeroInMageGuild (MageGuild::trainHero): a hero with a spell book learns every
 * spell of the built guild levels it has the wisdom for. Returns the number of new spells. */
int castle_train_hero(const Castle *c, HeroStats *s);

/* Heroes::BuySpellBook without the dialog: 0 if the hero has a book, the castle has no guild,
 * or the bag is full (SpellBookActivate fails); else the book goes into the bag and the hero is
 * trained. The caller checks and pays the gold (SPELL_BOOK_GOLD). */
int castle_give_spell_book(const Castle *c, HeroStats *s);

/* Spell::GetDescription (English; "%{count}" stands for the spell's extra value). */
const char *spell_description(unsigned spell);

#endif
