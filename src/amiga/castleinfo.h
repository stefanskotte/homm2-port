/* What the castle screen knows about the buildings of each race, ported from fheroes2
 * (GPL-2.0-or-later): the click areas, names, descriptions and drawing order of
 * castle/castle_building_info.cpp (getCastleBuildingArea, getBuildingName,
 * getBuildingDescription, getBuildingDrawingPriorities, getIndexBuildingSprite),
 * Castle::GetICNBuilding / GetICNBoat (castle/castle.cpp), the town ICN animations of
 * ICN::getAnimatedIcnIndex (agg/icn.cpp) and BuildingInfo::getBuildingDescription
 * (castle/buildinginfo.cpp). Races are R_*, buildings castle.h BUILD_* / DWELLING_*. */
#ifndef H2_CASTLEINFO_H
#define H2_CASTLEINFO_H

#include <stdint.h>

typedef struct {
    int16_t x, y, w, h;
} CiRect;

/* The town picture's click rectangles of a building (getCastleBuildingArea): 0..2. */
int ci_areas(int race, uint32_t b, CiRect out[2]);
/* getBuildingName; "" for BUILD_NOTHING or an unknown one. */
const char *ci_name(int race, uint32_t b);
/* BuildingInfo::getBuildingDescription: the counts filled in, dwellings "The X produces y."
 * (the monster's plural in lower case). Into out (n bytes). */
void ci_description(int race, uint32_t b, char *out, int n);
/* getBuildingDrawingPriorities (Succession Wars order, plus the shrine), ending with
 * BUILD_NOTHING. */
const uint32_t *ci_priorities(int race);
/* Castle::GetICNBuilding: the ICN (bank) name of a building, NULL if none. The mage guild
 * levels share one ICN: ci_index gives the image. */
const char *ci_icn(int race, uint32_t b);
unsigned ci_index(int race, uint32_t b);
/* The bay (TWN?EXT0) and boat (TWN?BOAT) ICNs of a race. */
const char *ci_bay_icn(int race);
const char *ci_boat_icn(int race);
/* ICN::getAnimatedIcnIndex for the town ICNs: the animation image over image start at
 * animation frame f, 0 if that ICN does not animate there. */
unsigned ci_anim_index(const char *icn, unsigned start, unsigned f);
/* getIndexBuildingSprite: the build menu picture (CSTL<race>.ICN) of a building. */
unsigned ci_picture(uint32_t b);
/* The build menu's picture ICN (ICN::getBuildingIcnId) and captain ICN (getCaptainIcnId). */
const char *ci_picture_icn(int race);
const char *ci_captain_icn(int race);

#endif
