/* English texts for the adventure map actions, generated from fheroes2 (GPL-2.0-or-later) by
 * tools/gen_acttext/gen.py into acttext.c: MP2::StringObject (maps/mp2.cpp), artifact names,
 * discovery texts and descriptions (resource/artifact_info.cpp), spell names (spell/spell.cpp)
 * and Spell::Level. */
#ifndef H2_ACTTEXT_H
#define H2_ACTTEXT_H

#define ACTTEXT_ARTIFACTS 104 /* fheroes2 Artifact ids 0..103 (ART_* in herodata.h) */
#define ACTTEXT_SPELLS 66     /* fheroes2 Spell ids 0 (none) .. 65 SETWGUARDIAN */

/* MP2::StringObject by object type (an action type has its base type's name); NULL if none. */
extern const char *const acttext_object[256];
/* Artifact::GetName; Artifact::getDiscoveryDescription (NULL if none). */
extern const char *const acttext_artifact[ACTTEXT_ARTIFACTS];
extern const char *const acttext_artifact_found[ACTTEXT_ARTIFACTS];
/* Artifact::GetDescription: the name and the bonus value filled in; the Spell Scroll keeps
 * "%{spell}". */
extern const char *const acttext_artifact_desc[ACTTEXT_ARTIFACTS];
/* Spell::GetName, Spell::Level (0 for none). */
extern const char *const acttext_spell[ACTTEXT_SPELLS];
extern const unsigned char acttext_spell_level[ACTTEXT_SPELLS];

#endif
