/* Writes the castle (town) screen's graphics banks: each ICN below as an H2OB bank
 * <ICN>.obj (format: banks.h), as fheroes2's Castle::OpenDialog and its dialogs use them
 * (castle/castle_dialog.cpp, castle_building.cpp, castle_town.cpp, buildinginfo.cpp,
 * dialog/dialog_recruit.cpp; GPL-2.0-or-later):
 *   TOWNBKG0..5          the town views per race (640 x 256)
 *   TWN*                 every building, its animation frames, the bays, rivers and boats
 *   CSTLKNGT..CSTLNECR   the build menu's building pictures; CSTLCAPK.. the captain's
 *   STRIP CREST SMALLBAR TOWNNAME TREASURY   the bottom bar, crests, status bar, castle
 *                        name plate, resource panel frame and EXIT button
 *   CASLWIND CASLXTRA BLDGXTRA TOWNWIND STONEBAK   the build menu window and its pieces
 *   RECRBKG RECRUIT      the recruit dialog and its buttons
 *   MAGEGLDK..MAGEGLDN   the mage guild buildings of its screen (castle_mageguild.cpp)
 *   WELLBKG WELLXTRA     the well's screen and the guild's / well's EXIT button
 *   TAVWIN TRADPOST BOATWIND   the tavern, marketplace and shipyard dialogs' pictures
 *   MONH0000..0065       the monster portraits of the army bars
 *   PORT00xx             the big hero (and captain) portraits */
#ifndef H2_TOWN_H
#define H2_TOWN_H

#include "agg.h"
#include "quant.h"

void town_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));

#endif
