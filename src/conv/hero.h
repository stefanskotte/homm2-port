/* The hero screens' graphics banks (h2conv -step hero): each ICN below as an H2OB bank
 * <ICN>.obj (format: banks.h), as fheroes2 draws the hero dialog (heroes/heroes_dialog.cpp,
 * heroes_indicator.cpp, gui/skill_bar.cpp, resource/artifact.cpp ArtifactsBar), the heroes'
 * meeting (heroes/heroes_meeting.cpp) and the monster info (dialog/dialog_armyinfo.cpp;
 * GPL-2.0-or-later):
 *   HEROBKG HEROEXTG   the hero screen and its side pieces (the good interface)
 *   HSICONS HSBTNS     its morale, luck, experience, spell point and formation icons; the
 *                      dismiss, exit, previous / next hero buttons and the status bar
 *   SWAPWIN SWAPBTN    the meeting screen and its EXIT button
 *   MINISS ARTFX       the small secondary skill and artifact icons of the meeting
 *   VIEWARMY           the monster info window and its buttons
 * The big skill, artifact and portrait pictures (SECSKILL, PRIMSKIL, ARTIFACT, PORT*, MONH*,
 * MONS32, STRIP, CREST, BOOK, SPELLS) come from the ui, objects, town and battle steps. */
#ifndef H2_HERO_H
#define H2_HERO_H

#include "agg.h"
#include "quant.h"

void hero_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));

#endif
