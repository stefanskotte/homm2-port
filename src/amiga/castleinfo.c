/* The castle screen's building tables (see castleinfo.h), transcribed from fheroes2
 * (GPL-2.0-or-later) castle/castle_building_info.cpp, castle/castle.cpp and agg/icn.cpp. */
#include "castleinfo.h"

#include <string.h>

#include "../game/castle.h"
#include "../game/monster.h"

typedef struct {
    int8_t race;
    uint32_t b;
    CiRect r[2];
} BArea;

typedef struct {
    int8_t race; /* -1: every race */
    uint32_t b;
    const char *s;
} BName;

typedef struct {
    int8_t race;
    uint32_t b;
    const char *icn;
} BIcn;

/* per race (R_* order): building, up to two click rectangles {x, y, w, h} */
static const BArea areas[] = {
    { 0, BUILD_THIEVESGUILD, { { 0, 130, 53, 63 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_TAVERN, { { 345, 114, 83, 62 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_SHIPYARD, { { 531, 211, 108, 45 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_WELL, { { 188, 214, 39, 42 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_STATUE, { { 478, 204, 46, 52 }, { 493, 193, 14, 11 } } },
    { 0, BUILD_MARKETPLACE, { { 219, 138, 120, 30 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_WEL2, { { 241, 102, 141, 24 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_MOAT, { { 0, 146, 311, 30 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_SPEC, { { 0, 78, 251, 22 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_CASTLE, { { 0, 49, 286, 116 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_CAPTAIN, { { 293, 107, 59, 35 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_MAGEGUILD1, { { 397, 150, 84, 32 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_MAGEGUILD2, { { 397, 128, 84, 54 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_MAGEGUILD3, { { 397, 105, 84, 77 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_MAGEGUILD4, { { 397, 85, 84, 97 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_MAGEGUILD5, { { 397, 55, 84, 127 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_TENT, { { 69, 108, 67, 55 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_MONSTER1, { { 192, 163, 69, 52 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_MONSTER2, { { 135, 149, 73, 32 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_UPGRADE2, { { 135, 149, 73, 32 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_MONSTER3, { { 240, 166, 91, 66 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_UPGRADE3, { { 240, 166, 91, 66 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_MONSTER4, { { 323, 174, 74, 74 }, { 397, 185, 28, 63 } } },
    { 0, DWELLING_UPGRADE4, { { 323, 174, 74, 74 }, { 397, 185, 58, 71 } } },
    { 0, DWELLING_MONSTER5, { { 0, 198, 152, 58 }, { 44, 176, 29, 22 } } },
    { 0, DWELLING_UPGRADE5, { { 0, 198, 152, 58 }, { 44, 176, 91, 22 } } },
    { 0, DWELLING_MONSTER6, { { 445, 50, 195, 157 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_UPGRADE6, { { 445, 50, 195, 157 }, { 0, 0, 0, 0 } } },
    { 0, DWELLING_UPGRADE7, { { 445, 50, 195, 157 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_LEFTTURRET, { { 7, 33, 0, 0 }, { 0, 0, 0, 0 } } },
    { 0, BUILD_RIGHTTURRET, { { 134, 37, 0, 0 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_THIEVESGUILD, { { 466, 94, 87, 47 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_TAVERN, { { 0, 161, 136, 90 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_SHIPYARD, { { 505, 199, 134, 56 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_WELL, { { 268, 189, 50, 58 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_STATUE, { { 463, 154, 38, 81 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MARKETPLACE, { { 217, 166, 67, 43 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_WEL2, { { 240, 106, 73, 34 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MOAT, { { 115, 138, 182, 42 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_SPEC, { { 210, 80, 197, 61 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_CASTLE, { { 0, 0, 214, 175 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_CAPTAIN, { { 206, 99, 46, 42 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MAGEGUILD1, { { 348, 118, 50, 25 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MAGEGUILD2, { { 348, 94, 50, 49 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MAGEGUILD3, { { 348, 72, 50, 72 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MAGEGUILD4, { { 348, 48, 50, 96 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_MAGEGUILD5, { { 348, 20, 50, 124 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_TENT, { { 44, 109, 87, 52 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_MONSTER1, { { 290, 138, 58, 45 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_MONSTER2, { { 145, 195, 76, 52 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_UPGRADE2, { { 145, 195, 76, 52 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_MONSTER3, { { 557, 48, 83, 83 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_UPGRADE3, { { 557, 48, 83, 83 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_MONSTER4, { { 496, 136, 138, 64 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_UPGRADE4, { { 496, 136, 138, 64 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_MONSTER5, { { 318, 174, 131, 54 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_UPGRADE5, { { 318, 174, 131, 54 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_MONSTER6, { { 407, 0, 113, 106 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_UPGRADE6, { { 407, 0, 113, 106 }, { 0, 0, 0, 0 } } },
    { 1, DWELLING_UPGRADE7, { { 407, 0, 113, 106 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_LEFTTURRET, { { 5, 50, 0, 0 }, { 0, 0, 0, 0 } } },
    { 1, BUILD_RIGHTTURRET, { { 118, 45, 0, 0 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_THIEVESGUILD, { { 423, 167, 87, 50 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_TAVERN, { { 490, 141, 148, 91 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_SHIPYARD, { { 0, 208, 178, 48 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_WELL, { { 335, 205, 45, 29 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_STATUE, { { 152, 163, 28, 65 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MARKETPLACE, { { 404, 122, 69, 45 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_WEL2, { { 131, 185, 71, 53 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MOAT, { { 0, 171, 272, 23 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_SPEC, { { 152, 0, 236, 84 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_CASTLE, { { 0, 0, 201, 179 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_CAPTAIN, { { 223, 122, 37, 52 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MAGEGUILD1, { { 280, 21, 60, 143 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MAGEGUILD2, { { 280, 0, 60, 164 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MAGEGUILD3, { { 280, 0, 60, 164 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MAGEGUILD4, { { 280, 0, 60, 164 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_MAGEGUILD5, { { 280, 0, 60, 164 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_TENT, { { 104, 130, 59, 42 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_MONSTER1, { { 472, 59, 111, 92 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_MONSTER2, { { 338, 146, 93, 61 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_UPGRADE2, { { 338, 146, 93, 61 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_MONSTER3, { { 51, 164, 106, 40 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_UPGRADE3, { { 51, 164, 106, 40 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_MONSTER4, { { 198, 178, 143, 71 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_UPGRADE4, { { 198, 178, 143, 71 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_MONSTER5, { { 263, 226, 296, 30 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_UPGRADE5, { { 263, 226, 296, 30 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_MONSTER6, { { 179, 0, 84, 119 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_UPGRADE6, { { 179, 0, 84, 119 }, { 0, 0, 0, 0 } } },
    { 2, DWELLING_UPGRADE7, { { 179, 0, 84, 119 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_LEFTTURRET, { { 98, 99, 0, 0 }, { 0, 0, 0, 0 } } },
    { 2, BUILD_RIGHTTURRET, { { 151, 98, 0, 0 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_THIEVESGUILD, { { 520, 103, 64, 54 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_TAVERN, { { 476, 96, 82, 55 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_SHIPYARD, { { 517, 200, 122, 56 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_WELL, { { 342, 205, 67, 42 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_STATUE, { { 478, 161, 37, 63 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MARKETPLACE, { { 386, 171, 71, 40 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_WEL2, { { 60, 32, 63, 186 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MOAT, { { 211, 166, 301, 21 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_SPEC, { { 0, 160, 59, 95 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_CASTLE, { { 241, 18, 181, 150 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_CAPTAIN, { { 418, 83, 53, 84 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MAGEGUILD1, { { 590, 135, 50, 35 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MAGEGUILD2, { { 590, 108, 50, 60 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MAGEGUILD3, { { 590, 77, 50, 90 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MAGEGUILD4, { { 590, 45, 50, 125 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_MAGEGUILD5, { { 590, 14, 50, 155 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_TENT, { { 298, 135, 72, 31 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_MONSTER1, { { 0, 64, 48, 50 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_MONSTER2, { { 237, 168, 78, 79 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_UPGRADE2, { { 237, 168, 78, 79 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_MONSTER3, { { 492, 50, 53, 39 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_UPGRADE3, { { 492, 50, 53, 39 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_MONSTER4, { { 139, 163, 190, 83 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_UPGRADE4, { { 139, 163, 190, 83 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_MONSTER5, { { 82, 92, 178, 68 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_UPGRADE5, { { 82, 92, 178, 68 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_MONSTER6, { { 92, 0, 64, 255 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_UPGRADE6, { { 92, 0, 64, 255 }, { 0, 0, 0, 0 } } },
    { 3, DWELLING_UPGRADE7, { { 92, 0, 64, 255 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_LEFTTURRET, { { 311, 84, 0, 0 }, { 0, 0, 0, 0 } } },
    { 3, BUILD_RIGHTTURRET, { { 359, 83, 0, 0 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_THIEVESGUILD, { { 505, 50, 51, 49 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_TAVERN, { { 0, 149, 118, 76 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_SHIPYARD, { { 0, 206, 206, 49 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_WELL, { { 249, 139, 28, 33 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_STATUE, { { 464, 45, 24, 72 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MARKETPLACE, { { 255, 163, 108, 53 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_WEL2, { { 237, 208, 137, 39 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MOAT, { { 0, 90, 223, 14 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_SPEC, { { 297, 95, 109, 78 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_CASTLE, { { 0, 0, 200, 99 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_CAPTAIN, { { 210, 52, 28, 35 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MAGEGUILD1, { { 585, 73, 54, 48 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MAGEGUILD2, { { 585, 69, 54, 50 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MAGEGUILD3, { { 585, 44, 54, 78 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MAGEGUILD4, { { 585, 20, 54, 102 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_MAGEGUILD5, { { 585, 0, 54, 122 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_TENT, { { 58, 60, 49, 42 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_MONSTER1, { { 467, 181, 38, 30 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_MONSTER2, { { 231, 68, 192, 36 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_UPGRADE2, { { 231, 68, 192, 36 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_MONSTER3, { { 152, 130, 96, 60 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_UPGRADE3, { { 152, 130, 96, 60 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_MONSTER4, { { 593, 184, 46, 31 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_UPGRADE4, { { 593, 184, 46, 31 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_MONSTER5, { { 411, 0, 49, 167 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_UPGRADE5, { { 411, 0, 49, 167 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_MONSTER6, { { 160, 0, 178, 67 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_UPGRADE6, { { 160, 0, 178, 67 }, { 0, 0, 0, 0 } } },
    { 4, DWELLING_UPGRADE7, { { 160, 0, 178, 67 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_LEFTTURRET, { { 30, 17, 0, 0 }, { 0, 0, 0, 0 } } },
    { 4, BUILD_RIGHTTURRET, { { 127, 17, 0, 0 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_THIEVESGUILD, { { 275, 124, 62, 77 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_SHRINE, { { 455, 39, 51, 103 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_SHIPYARD, { { 500, 220, 139, 36 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_WELL, { { 215, 213, 29, 39 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_STATUE, { { 365, 154, 41, 93 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MARKETPLACE, { { 412, 214, 20, 28 }, { 432, 195, 78, 58 } } },
    { 5, BUILD_WEL2, { { 263, 181, 90, 65 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MOAT, { { 258, 171, 193, 19 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_SPEC, { { 0, 0, 640, 63 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_CASTLE, { { 289, 10, 134, 164 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_CAPTAIN, { { 441, 77, 22, 99 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MAGEGUILD1, { { 565, 131, 73, 74 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MAGEGUILD2, { { 568, 102, 62, 104 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MAGEGUILD3, { { 570, 79, 56, 130 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MAGEGUILD4, { { 570, 61, 60, 146 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_MAGEGUILD5, { { 570, 45, 61, 162 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_TENT, { { 333, 115, 47, 70 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_MONSTER1, { { 396, 177, 71, 35 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_MONSTER2, { { 110, 174, 141, 45 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_UPGRADE2, { { 110, 174, 141, 45 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_MONSTER3, { { 0, 28, 241, 142 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_UPGRADE3, { { 0, 28, 241, 142 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_MONSTER4, { { 0, 107, 140, 129 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_UPGRADE4, { { 0, 107, 140, 129 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_MONSTER5, { { 221, 127, 66, 84 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_UPGRADE5, { { 221, 127, 66, 84 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_MONSTER6, { { 464, 72, 105, 124 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_UPGRADE6, { { 464, 72, 105, 124 }, { 0, 0, 0, 0 } } },
    { 5, DWELLING_UPGRADE7, { { 464, 72, 105, 124 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_LEFTTURRET, { { 330, 47, 0, 0 }, { 0, 0, 0, 0 } } },
    { 5, BUILD_RIGHTTURRET, { { 360, 46, 0, 0 }, { 0, 0, 0, 0 } } },
};

/* race-specific names (-1: any race) */
static const BName names[] = {
    { -1, BUILD_THIEVESGUILD, "Thieves' Guild" },
    { -1, BUILD_TAVERN, "Tavern" },
    { -1, BUILD_SHIPYARD, "Shipyard" },
    { -1, BUILD_WELL, "Well" },
    { -1, BUILD_STATUE, "Statue" },
    { -1, BUILD_LEFTTURRET, "Left Turret" },
    { -1, BUILD_RIGHTTURRET, "Right Turret" },
    { -1, BUILD_MARKETPLACE, "Marketplace" },
    { -1, BUILD_MOAT, "Moat" },
    { -1, BUILD_CASTLE, "Castle" },
    { -1, BUILD_TENT, "Tent" },
    { -1, BUILD_CAPTAIN, "Captain's Quarters" },
    { -1, BUILD_MAGEGUILD1, "Mage Guild, Level 1" },
    { -1, BUILD_MAGEGUILD2, "Mage Guild, Level 2" },
    { -1, BUILD_MAGEGUILD3, "Mage Guild, Level 3" },
    { -1, BUILD_MAGEGUILD4, "Mage Guild, Level 4" },
    { -1, BUILD_MAGEGUILD5, "Mage Guild, Level 5" },
    { 0, BUILD_SPEC, "Fortifications" },
    { 0, BUILD_WEL2, "Farm" },
    { 0, DWELLING_MONSTER1, "Thatched Hut" },
    { 0, DWELLING_MONSTER2, "Archery Range" },
    { 0, DWELLING_UPGRADE2, "Upg. Archery Range" },
    { 0, DWELLING_MONSTER3, "Blacksmith" },
    { 0, DWELLING_UPGRADE3, "Upg. Blacksmith" },
    { 0, DWELLING_MONSTER4, "Armory" },
    { 0, DWELLING_UPGRADE4, "Upg. Armory" },
    { 0, DWELLING_MONSTER5, "Jousting Arena" },
    { 0, DWELLING_UPGRADE5, "Upg. Jousting Arena" },
    { 0, DWELLING_MONSTER6, "Cathedral" },
    { 0, DWELLING_UPGRADE6, "Upg. Cathedral" },
    { 1, BUILD_SPEC, "Coliseum" },
    { 1, BUILD_WEL2, "Garbage Heap" },
    { 1, DWELLING_MONSTER1, "Hut" },
    { 1, DWELLING_MONSTER2, "Stick Hut" },
    { 1, DWELLING_UPGRADE2, "Upg. Stick Hut" },
    { 1, DWELLING_MONSTER3, "Den" },
    { 1, DWELLING_MONSTER4, "Adobe" },
    { 1, DWELLING_UPGRADE4, "Upg. Adobe" },
    { 1, DWELLING_MONSTER5, "Bridge" },
    { 1, DWELLING_UPGRADE5, "Upg. Bridge" },
    { 1, DWELLING_MONSTER6, "Pyramid" },
    { 2, BUILD_SPEC, "Rainbow" },
    { 2, BUILD_WEL2, "Crystal Garden" },
    { 2, DWELLING_MONSTER1, "Treehouse" },
    { 2, DWELLING_MONSTER2, "Cottage" },
    { 2, DWELLING_UPGRADE2, "Upg. Cottage" },
    { 2, DWELLING_MONSTER3, "Archery Range" },
    { 2, DWELLING_UPGRADE3, "Upg. Archery Range" },
    { 2, DWELLING_MONSTER4, "Stonehenge" },
    { 2, DWELLING_UPGRADE4, "Upg. Stonehenge" },
    { 2, DWELLING_MONSTER5, "Fenced Meadow" },
    { 2, DWELLING_MONSTER6, "Red Tower" /* fheroes2 "sorceress|Red Tower": a translation context */ },
    { 3, BUILD_SPEC, "Dungeon" },
    { 3, BUILD_WEL2, "Waterfall" },
    { 3, DWELLING_MONSTER1, "Cave" },
    { 3, DWELLING_MONSTER2, "Crypt" },
    { 3, DWELLING_MONSTER3, "Nest" },
    { 3, DWELLING_MONSTER4, "Maze" },
    { 3, DWELLING_UPGRADE4, "Upg. Maze" },
    { 3, DWELLING_MONSTER5, "Swamp" },
    { 3, DWELLING_MONSTER6, "Green Tower" },
    { 3, DWELLING_UPGRADE6, "Red Tower" /* "warlock|Red Tower" */ },
    { 3, DWELLING_UPGRADE7, "Black Tower" },
    { 4, BUILD_SPEC, "Library" },
    { 4, BUILD_WEL2, "Orchard" },
    { 4, DWELLING_MONSTER1, "Habitat" },
    { 4, DWELLING_MONSTER2, "Pen" },
    { 4, DWELLING_MONSTER3, "Foundry" },
    { 4, DWELLING_UPGRADE3, "Upg. Foundry" },
    { 4, DWELLING_MONSTER4, "Cliff Nest" },
    { 4, DWELLING_MONSTER5, "Ivory Tower" },
    { 4, DWELLING_UPGRADE5, "Upg. Ivory Tower" },
    { 4, DWELLING_MONSTER6, "Cloud Castle" },
    { 4, DWELLING_UPGRADE6, "Upg. Cloud Castle" },
    { 5, BUILD_SPEC, "Storm" },
    { 5, BUILD_WEL2, "Skull Pile" },
    { 5, DWELLING_MONSTER1, "Excavation" },
    { 5, DWELLING_MONSTER2, "Graveyard" },
    { 5, DWELLING_UPGRADE2, "Upg. Graveyard" },
    { 5, DWELLING_MONSTER3, "Pyramid" },
    { 5, DWELLING_UPGRADE3, "Upg. Pyramid" },
    { 5, DWELLING_MONSTER4, "Mansion" },
    { 5, DWELLING_UPGRADE4, "Upg. Mansion" },
    { 5, DWELLING_MONSTER5, "Mausoleum" },
    { 5, DWELLING_UPGRADE5, "Upg. Mausoleum" },
    { 5, DWELLING_MONSTER6, "Laboratory" },
    { 5, BUILD_SHRINE, "Shrine" },
};

static const BName descriptions[] = {
    { -1, BUILD_SHRINE, "The Shrine increases the necromancy skill of all your necromancers by 10 percent." },
    { -1, BUILD_THIEVESGUILD, "The Thieves' Guild provides information on enemy players. Thieves' Guilds can also provide scouting information on enemy towns. Additional Guilds provide more information." },
    { -1, BUILD_TAVERN, "The Tavern increases morale for troops defending the castle." },
    { -1, BUILD_SHIPYARD, "The Shipyard allows ships to be built." },
    { -1, BUILD_WELL, "The Well increases the growth rate of all dwellings by %{count} creatures per week." },
    { -1, BUILD_STATUE, "The Statue increases the town's income by %{count} gold per day." },
    { -1, BUILD_LEFTTURRET, "The Left Turret provides extra firepower during castle combat." },
    { -1, BUILD_RIGHTTURRET, "The Right Turret provides extra firepower during castle combat." },
    { -1, BUILD_MARKETPLACE, "The Marketplace can be used to convert one type of resource into another. The more marketplaces you control, the better the exchange rate." },
    { -1, BUILD_MOAT, "The Moat slows and weakens attacking units. Any walking unit entering the moat must end its turn there and can only move within the moat one hex at a time. Any creature present in the moat will have its defense skill reduced by %{count}." },
    { -1, BUILD_CASTLE, "The Castle improves the town's defense and increases its income to %{count} gold per day." },
    { -1, BUILD_TENT, "The Tent provides workers to build a castle, provided the materials and the gold are available." },
    { -1, BUILD_CAPTAIN, "The Captain's Quarters provides a captain to assist in the castle's defense when no hero is present." },
    { -1, BUILD_MAGEGUILD1, "The Mage Guild allows heroes to learn spells and replenish their spell points." },
    { -1, BUILD_MAGEGUILD2, "The Mage Guild allows heroes to learn spells and replenish their spell points." },
    { -1, BUILD_MAGEGUILD3, "The Mage Guild allows heroes to learn spells and replenish their spell points." },
    { -1, BUILD_MAGEGUILD4, "The Mage Guild allows heroes to learn spells and replenish their spell points." },
    { -1, BUILD_MAGEGUILD5, "The Mage Guild allows heroes to learn spells and replenish their spell points." },
    { 0, BUILD_SPEC, "The Fortifications increase the toughness of the walls, increasing the number of turns it takes to knock them down." },
    { 0, BUILD_WEL2, "The Farm increases production of Peasants by %{count} per week." },
    { 1, BUILD_SPEC, "The Coliseum provides inspiring spectacles to defending troops, raising their morale by two during combat." },
    { 1, BUILD_WEL2, "The Garbage Heap increases production of Goblins by %{count} per week." },
    { 2, BUILD_SPEC, "The Rainbow increases the luck of the defending units by two." },
    { 2, BUILD_WEL2, "The Crystal Garden increases production of Sprites by %{count} per week." },
    { 3, BUILD_SPEC, "The Dungeon increases the income of the town by %{count} gold per day." },
    { 3, BUILD_WEL2, "The Waterfall increases production of Centaurs by %{count} per week." },
    { 4, BUILD_SPEC, "The Library increases the number of spells in the Guild by one for each level of the guild." },
    { 4, BUILD_WEL2, "The Orchard increases production of Halflings by %{count} per week." },
    { 5, BUILD_SPEC, "The Storm adds +2 to the power of spells of a defending spell caster." },
    { 5, BUILD_WEL2, "The Skull Pile increases production of Skeletons by %{count} per week." },
};

/* getBuildingDrawingPriorities, per race; ends with BUILD_NOTHING */
static const uint32_t priorities[6][32] = {
    { BUILD_TENT, BUILD_WEL2, BUILD_CASTLE, BUILD_SPEC, BUILD_CAPTAIN, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT, BUILD_MARKETPLACE, DWELLING_MONSTER2, DWELLING_UPGRADE2, BUILD_THIEVESGUILD, BUILD_TAVERN, BUILD_MAGEGUILD1, BUILD_MAGEGUILD2, BUILD_MAGEGUILD3, BUILD_MAGEGUILD4, BUILD_MAGEGUILD5, DWELLING_MONSTER5, DWELLING_UPGRADE5, DWELLING_MONSTER6, DWELLING_UPGRADE6, DWELLING_MONSTER1, DWELLING_MONSTER3, DWELLING_UPGRADE3, DWELLING_MONSTER4, DWELLING_UPGRADE4, BUILD_WELL, BUILD_SHIPYARD, BUILD_STATUE, BUILD_NOTHING },
    { BUILD_SPEC, BUILD_WEL2, DWELLING_MONSTER6, BUILD_MAGEGUILD1, BUILD_MAGEGUILD2, BUILD_MAGEGUILD3, BUILD_MAGEGUILD4, BUILD_MAGEGUILD5, BUILD_CAPTAIN, BUILD_TENT, BUILD_CASTLE, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT, DWELLING_MONSTER3, BUILD_THIEVESGUILD, DWELLING_MONSTER1, BUILD_MARKETPLACE, DWELLING_MONSTER2, DWELLING_UPGRADE2, BUILD_TAVERN, DWELLING_MONSTER4, DWELLING_UPGRADE4, DWELLING_MONSTER5, DWELLING_UPGRADE5, BUILD_WELL, BUILD_STATUE, BUILD_SHIPYARD, BUILD_NOTHING },
    { BUILD_SPEC, DWELLING_MONSTER6, BUILD_MAGEGUILD1, BUILD_MAGEGUILD2, BUILD_MAGEGUILD3, BUILD_MAGEGUILD4, BUILD_MAGEGUILD5, BUILD_CAPTAIN, BUILD_TENT, BUILD_CASTLE, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT, DWELLING_MONSTER3, DWELLING_UPGRADE3, BUILD_SHIPYARD, BUILD_MARKETPLACE, DWELLING_MONSTER2, DWELLING_UPGRADE2, BUILD_THIEVESGUILD, DWELLING_MONSTER1, BUILD_TAVERN, BUILD_STATUE, BUILD_WEL2, DWELLING_MONSTER4, DWELLING_UPGRADE4, BUILD_WELL, DWELLING_MONSTER5, BUILD_NOTHING },
    { DWELLING_MONSTER5, DWELLING_MONSTER3, BUILD_TENT, BUILD_CASTLE, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT, BUILD_CAPTAIN, BUILD_SHIPYARD, BUILD_MAGEGUILD1, BUILD_MAGEGUILD2, BUILD_MAGEGUILD3, BUILD_MAGEGUILD4, BUILD_MAGEGUILD5, BUILD_TAVERN, BUILD_THIEVESGUILD, BUILD_MARKETPLACE, BUILD_STATUE, DWELLING_MONSTER1, BUILD_WEL2, BUILD_SPEC, DWELLING_MONSTER4, DWELLING_UPGRADE4, DWELLING_MONSTER2, DWELLING_MONSTER6, DWELLING_UPGRADE6, DWELLING_UPGRADE7, BUILD_WELL, BUILD_NOTHING },
    { DWELLING_MONSTER6, DWELLING_UPGRADE6, BUILD_TENT, BUILD_CASTLE, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT, BUILD_CAPTAIN, DWELLING_MONSTER2, BUILD_THIEVESGUILD, BUILD_TAVERN, BUILD_SHIPYARD, BUILD_WELL, DWELLING_MONSTER3, DWELLING_UPGRADE3, DWELLING_MONSTER5, DWELLING_UPGRADE5, BUILD_MAGEGUILD1, BUILD_MAGEGUILD2, BUILD_MAGEGUILD3, BUILD_MAGEGUILD4, BUILD_MAGEGUILD5, BUILD_SPEC, BUILD_STATUE, DWELLING_MONSTER1, DWELLING_MONSTER4, BUILD_MARKETPLACE, BUILD_WEL2, BUILD_NOTHING },
    { BUILD_SPEC, BUILD_SHRINE, BUILD_TENT, BUILD_CASTLE, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT, BUILD_CAPTAIN, DWELLING_MONSTER6, DWELLING_MONSTER1, BUILD_THIEVESGUILD, DWELLING_MONSTER3, DWELLING_UPGRADE3, DWELLING_MONSTER5, DWELLING_UPGRADE5, DWELLING_MONSTER2, DWELLING_UPGRADE2, DWELLING_MONSTER4, DWELLING_UPGRADE4, BUILD_MAGEGUILD1, BUILD_MAGEGUILD2, BUILD_MAGEGUILD3, BUILD_MAGEGUILD4, BUILD_MAGEGUILD5, BUILD_SHIPYARD, BUILD_WEL2, BUILD_MARKETPLACE, BUILD_STATUE, BUILD_WELL, BUILD_NOTHING },
};

/* Castle::GetICNBuilding */
static const BIcn icns[] = {
    { 1, BUILD_CASTLE, "TWNBCSTL" },
    { 1, BUILD_TENT, "TWNBTENT" },
    { 1, BUILD_SPEC, "TWNBSPEC" },
    { 1, BUILD_CAPTAIN, "TWNBCAPT" },
    { 1, BUILD_WEL2, "TWNBWEL2" },
    { 1, BUILD_LEFTTURRET, "TWNBLTUR" },
    { 1, BUILD_RIGHTTURRET, "TWNBRTUR" },
    { 1, BUILD_MOAT, "TWNBMOAT" },
    { 1, BUILD_MARKETPLACE, "TWNBMARK" },
    { 1, BUILD_THIEVESGUILD, "TWNBTHIE" },
    { 1, BUILD_TAVERN, "TWNBTVRN" },
    { 1, BUILD_WELL, "TWNBWELL" },
    { 1, BUILD_STATUE, "TWNBSTAT" },
    { 1, BUILD_SHIPYARD, "TWNBDOCK" },
    { 1, BUILD_MAGEGUILD1, "TWNBMAGE" },
    { 1, BUILD_MAGEGUILD2, "TWNBMAGE" },
    { 1, BUILD_MAGEGUILD3, "TWNBMAGE" },
    { 1, BUILD_MAGEGUILD4, "TWNBMAGE" },
    { 1, BUILD_MAGEGUILD5, "TWNBMAGE" },
    { 1, DWELLING_MONSTER1, "TWNBDW_0" },
    { 1, DWELLING_MONSTER2, "TWNBDW_1" },
    { 1, DWELLING_UPGRADE2, "TWNBUP_1" },
    { 1, DWELLING_MONSTER3, "TWNBDW_2" },
    { 1, DWELLING_MONSTER4, "TWNBDW_3" },
    { 1, DWELLING_UPGRADE4, "TWNBUP_3" },
    { 1, DWELLING_MONSTER5, "TWNBDW_4" },
    { 1, DWELLING_UPGRADE5, "TWNBUP_4" },
    { 1, DWELLING_MONSTER6, "TWNBDW_5" },
    { 0, BUILD_CASTLE, "TWNKCSTL" },
    { 0, BUILD_TENT, "TWNKTENT" },
    { 0, BUILD_SPEC, "TWNKSPEC" },
    { 0, BUILD_CAPTAIN, "TWNKCAPT" },
    { 0, BUILD_WEL2, "TWNKWEL2" }, /* fheroes2 recolours a few pixels: KNIGHT_CASTLE_RIGHT_FARM */
    { 0, BUILD_LEFTTURRET, "TWNKLTUR" },
    { 0, BUILD_RIGHTTURRET, "TWNKRTUR" },
    { 0, BUILD_MOAT, "TWNKMOAT" },
    { 0, BUILD_MARKETPLACE, "TWNKMARK" },
    { 0, BUILD_THIEVESGUILD, "TWNKTHIE" },
    { 0, BUILD_TAVERN, "TWNKTVRN" },
    { 0, BUILD_WELL, "TWNKWELL" },
    { 0, BUILD_STATUE, "TWNKSTAT" },
    { 0, BUILD_SHIPYARD, "TWNKDOCK" },
    { 0, BUILD_MAGEGUILD1, "TWNKMAGE" },
    { 0, BUILD_MAGEGUILD2, "TWNKMAGE" },
    { 0, BUILD_MAGEGUILD3, "TWNKMAGE" },
    { 0, BUILD_MAGEGUILD4, "TWNKMAGE" },
    { 0, BUILD_MAGEGUILD5, "TWNKMAGE" },
    { 0, DWELLING_MONSTER1, "TWNKDW_0" },
    { 0, DWELLING_MONSTER2, "TWNKUP_1" },
    { 0, DWELLING_UPGRADE2, "TWNKDW_1" },
    { 0, DWELLING_MONSTER3, "TWNKDW_2" },
    { 0, DWELLING_UPGRADE3, "TWNKUP_2" },
    { 0, DWELLING_MONSTER4, "TWNKDW_3" },
    { 0, DWELLING_UPGRADE4, "TWNKUP_3" },
    { 0, DWELLING_MONSTER5, "TWNKDW_4" },
    { 0, DWELLING_UPGRADE5, "TWNKUP_4" },
    { 0, DWELLING_MONSTER6, "TWNKDW_5" },
    { 0, DWELLING_UPGRADE6, "TWNKUP_5" },
    { 5, BUILD_CASTLE, "TWNNCSTL" },
    { 5, BUILD_TENT, "TWNNTENT" },
    { 5, BUILD_SPEC, "TWNNSPEC" },
    { 5, BUILD_CAPTAIN, "TWNNCAPT" }, /* fheroes2 crops the bridge: NECROMANCER_CASTLE_STANDALONE_CAPTAIN_QUARTERS */
    { 5, BUILD_WEL2, "TWNNWEL2" },
    { 5, BUILD_LEFTTURRET, "TWNNLTUR" },
    { 5, BUILD_RIGHTTURRET, "TWNNRTUR" },
    { 5, BUILD_MOAT, "TWNNMOAT" },
    { 5, BUILD_MARKETPLACE, "TWNNMARK" },
    { 5, BUILD_THIEVESGUILD, "TWNNTHIE" },
    { 5, BUILD_SHRINE, "TWNNTVRN" },
    { 5, BUILD_WELL, "TWNNWELL" },
    { 5, BUILD_STATUE, "TWNNSTAT" },
    { 5, BUILD_SHIPYARD, "TWNNDOCK" },
    { 5, BUILD_MAGEGUILD1, "TWNNMAGE" },
    { 5, BUILD_MAGEGUILD2, "TWNNMAGE" },
    { 5, BUILD_MAGEGUILD3, "TWNNMAGE" },
    { 5, BUILD_MAGEGUILD4, "TWNNMAGE" },
    { 5, BUILD_MAGEGUILD5, "TWNNMAGE" },
    { 5, DWELLING_MONSTER1, "TWNNDW_0" },
    { 5, DWELLING_MONSTER2, "TWNNDW_1" },
    { 5, DWELLING_UPGRADE2, "TWNNUP_1" },
    { 5, DWELLING_MONSTER3, "TWNNDW_2" },
    { 5, DWELLING_UPGRADE3, "TWNNUP_2" },
    { 5, DWELLING_MONSTER4, "TWNNDW_3" },
    { 5, DWELLING_UPGRADE4, "TWNNUP_3" },
    { 5, DWELLING_MONSTER5, "TWNNDW_4" },
    { 5, DWELLING_UPGRADE5, "TWNNUP_4" },
    { 5, DWELLING_MONSTER6, "TWNNDW_5" },
    { 2, BUILD_CASTLE, "TWNSCSTL" },
    { 2, BUILD_TENT, "TWNSTENT" },
    { 2, BUILD_SPEC, "TWNSSPEC" },
    { 2, BUILD_CAPTAIN, "TWNSCAPT" },
    { 2, BUILD_WEL2, "TWNSWEL2" },
    { 2, BUILD_LEFTTURRET, "TWNSLTUR" },
    { 2, BUILD_RIGHTTURRET, "TWNSRTUR" },
    { 2, BUILD_MOAT, "TWNSMOAT" },
    { 2, BUILD_MARKETPLACE, "TWNSMARK" },
    { 2, BUILD_THIEVESGUILD, "TWNSTHIE" },
    { 2, BUILD_TAVERN, "TWNSTVRN" },
    { 2, BUILD_WELL, "TWNSWELL" },
    { 2, BUILD_STATUE, "TWNSSTAT" },
    { 2, BUILD_SHIPYARD, "TWNSDOCK" },
    { 2, BUILD_MAGEGUILD1, "TWNSMAGE" },
    { 2, BUILD_MAGEGUILD2, "TWNSMAGE" },
    { 2, BUILD_MAGEGUILD3, "TWNSMAGE" },
    { 2, BUILD_MAGEGUILD4, "TWNSMAGE" },
    { 2, BUILD_MAGEGUILD5, "TWNSMAGE" },
    { 2, DWELLING_MONSTER1, "TWNSDW_0" },
    { 2, DWELLING_MONSTER2, "TWNSDW_1" },
    { 2, DWELLING_UPGRADE2, "TWNSUP_1" },
    { 2, DWELLING_MONSTER3, "TWNSDW_2" },
    { 2, DWELLING_UPGRADE3, "TWNSUP_2" },
    { 2, DWELLING_MONSTER4, "TWNSDW_3" },
    { 2, DWELLING_UPGRADE4, "TWNSUP_3" },
    { 2, DWELLING_MONSTER5, "TWNSDW_4" },
    { 2, DWELLING_MONSTER6, "TWNSDW_5" },
    { 3, BUILD_CASTLE, "TWNWCSTL" },
    { 3, BUILD_TENT, "TWNWTENT" },
    { 3, BUILD_SPEC, "TWNWSPEC" },
    { 3, BUILD_CAPTAIN, "TWNWCAPT" },
    { 3, BUILD_WEL2, "TWNWWEL2" },
    { 3, BUILD_LEFTTURRET, "TWNWLTUR" },
    { 3, BUILD_RIGHTTURRET, "TWNWRTUR" },
    { 3, BUILD_MOAT, "TWNWMOAT" },
    { 3, BUILD_MARKETPLACE, "TWNWMARK" },
    { 3, BUILD_THIEVESGUILD, "TWNWTHIE" },
    { 3, BUILD_TAVERN, "TWNWTVRN" },
    { 3, BUILD_WELL, "TWNWWELL" },
    { 3, BUILD_STATUE, "TWNWSTAT" },
    { 3, BUILD_SHIPYARD, "TWNWDOCK" },
    { 3, BUILD_MAGEGUILD1, "TWNWMAGE" },
    { 3, BUILD_MAGEGUILD2, "TWNWMAGE" },
    { 3, BUILD_MAGEGUILD3, "TWNWMAGE" },
    { 3, BUILD_MAGEGUILD4, "TWNWMAGE" },
    { 3, BUILD_MAGEGUILD5, "TWNWMAGE" },
    { 3, DWELLING_MONSTER1, "TWNWDW_0" },
    { 3, DWELLING_MONSTER2, "TWNWDW_1" },
    { 3, DWELLING_MONSTER3, "TWNWDW_2" },
    { 3, DWELLING_MONSTER4, "TWNWDW_3" },
    { 3, DWELLING_UPGRADE4, "TWNWUP_3" },
    { 3, DWELLING_MONSTER5, "TWNWDW_4" },
    { 3, DWELLING_MONSTER6, "TWNWDW_5" },
    { 3, DWELLING_UPGRADE6, "TWNWUP_5" },
    { 3, DWELLING_UPGRADE7, "TWNWUP5B" },
    { 4, BUILD_CASTLE, "TWNZCSTL" },
    { 4, BUILD_TENT, "TWNZTENT" },
    { 4, BUILD_SPEC, "TWNZSPEC" },
    { 4, BUILD_CAPTAIN, "TWNZCAPT" },
    { 4, BUILD_WEL2, "TWNZWEL2" },
    { 4, BUILD_LEFTTURRET, "TWNZLTUR" },
    { 4, BUILD_RIGHTTURRET, "TWNZRTUR" },
    { 4, BUILD_MOAT, "TWNZMOAT" },
    { 4, BUILD_MARKETPLACE, "TWNZMARK" },
    { 4, BUILD_THIEVESGUILD, "TWNZTHIE" },
    { 4, BUILD_TAVERN, "TWNZTVRN" },
    { 4, BUILD_WELL, "TWNZWELL" },
    { 4, BUILD_STATUE, "TWNZSTAT" },
    { 4, BUILD_SHIPYARD, "TWNZDOCK" },
    { 4, BUILD_MAGEGUILD1, "TWNZMAGE" },
    { 4, BUILD_MAGEGUILD2, "TWNZMAGE" },
    { 4, BUILD_MAGEGUILD3, "TWNZMAGE" },
    { 4, BUILD_MAGEGUILD4, "TWNZMAGE" },
    { 4, BUILD_MAGEGUILD5, "TWNZMAGE" },
    { 4, DWELLING_MONSTER1, "TWNZDW_0" },
    { 4, DWELLING_MONSTER2, "TWNZDW_1" },
    { 4, DWELLING_MONSTER3, "TWNZDW_2" },
    { 4, DWELLING_UPGRADE3, "TWNZUP_2" },
    { 4, DWELLING_MONSTER4, "TWNZDW_3" },
    { 4, DWELLING_MONSTER5, "TWNZDW_4" },
    { 4, DWELLING_UPGRADE5, "TWNZUP_4" },
    { 4, DWELLING_MONSTER6, "TWNZDW_5" },
    { 4, DWELLING_UPGRADE6, "TWNZUP_5" },
};

int ci_areas(int race, uint32_t b, CiRect out[2])
{
    unsigned i;
    int n = 0;
    for (i = 0; i < sizeof areas / sizeof *areas; i++)
        if (areas[i].race == race && areas[i].b == b) {
            out[n++] = areas[i].r[0];
            if (areas[i].r[1].w)
                out[n++] = areas[i].r[1];
            break;
        }
    return n;
}

static const char *lookup(const BName *t, unsigned n, int race, uint32_t b)
{
    unsigned i;
    for (i = 0; i < n; i++)
        if (t[i].b == b && (t[i].race < 0 || t[i].race == race))
            return t[i].s;
    return "";
}

const char *ci_name(int race, uint32_t b) { return lookup(names, sizeof names / sizeof *names, race, b); }

/* s with %{key} replaced by v, into out */
static void subst(char *out, int n, const char *s, const char *key, const char *v)
{
    const char *p = strstr(s, key);
    int o = 0;
    if (!p) {
        strncpy(out, s, (size_t)n - 1);
        out[n - 1] = 0;
        return;
    }
    while (s < p && o < n - 1)
        out[o++] = *s++;
    while (*v && o < n - 1)
        out[o++] = *v++;
    s += strlen(key);
    while (*s && o < n - 1)
        out[o++] = *s++;
    out[o] = 0;
}

static void num(char *s, long v)
{
    char t[12];
    int k = 0, o = 0;
    if (v < 0)
        s[o++] = '-', v = -v;
    do
        t[k++] = (char)('0' + v % 10);
    while ((v /= 10) && k < 11);
    while (k)
        s[o++] = t[--k];
    s[o] = 0;
}

void ci_description(int race, uint32_t b, char *out, int n)
{
    char tmp[256], v[48];
    if (b & (DWELLING_MONSTERS | DWELLING_UPGRADES)) {
        const MonsterInfo *m = monster_info(dwelling_monster(race, b));
        int i;
        for (i = 0; m->plural[i] && i < (int)sizeof v - 1; i++)
            v[i] = (char)(m->plural[i] >= 'A' && m->plural[i] <= 'Z' ? m->plural[i] + 32 : m->plural[i]);
        v[i] = 0;
        subst(tmp, sizeof tmp, "The %{building} produces %{monster}.", "%{building}", ci_name(race, b));
        subst(out, n, tmp, "%{monster}", v);
        return;
    }
    switch (b) {
    case BUILD_WELL: num(v, 2); break;  /* Castle::GetGrownWell */
    case BUILD_WEL2: num(v, 8); break;  /* GetGrownWel2 */
    case BUILD_MOAT: num(v, 3); break;  /* GameStatic::GetBattleMoatReduceDefense */
    default: num(v, building_profit(b, race)); break;
    }
    subst(out, n, lookup(descriptions, sizeof descriptions / sizeof *descriptions, race, b), "%{count}", v);
}

const uint32_t *ci_priorities(int race) { return priorities[race >= 0 && race < 6 ? race : 0]; }

const char *ci_icn(int race, uint32_t b)
{
    unsigned i;
    if (b & BUILD_MAGEGUILD)
        b = BUILD_MAGEGUILD1;
    for (i = 0; i < sizeof icns / sizeof *icns; i++)
        if (icns[i].race == race && icns[i].b == b)
            return icns[i].icn;
    return NULL;
}

/* redrawCastleBuilding's image index: the mage guild levels */
unsigned ci_index(int race, uint32_t b)
{
    int k;
    for (k = 1; k < 5; k++)
        if (b == BUILD_MAGEGUILD1 << k)
            return (unsigned)(race == R_NECROMANCER ? 6 * k : k);
    return 0;
}

static const char *const race_letter = "KBSWZN";

const char *ci_bay_icn(int race)
{
    static char s[9];
    strcpy(s, "TWNKEXT0");
    s[3] = race_letter[race >= 0 && race < 6 ? race : 0];
    return s; /* TODO: the wizard's bay is WIZARD_CASTLE_BAY, painted by fheroes2 */
}

const char *ci_boat_icn(int race)
{
    static char s[9];
    strcpy(s, "TWNKBOAT");
    s[3] = race_letter[race >= 0 && race < 6 ? race : 0];
    return s;
}

/* ICN::getAnimatedIcnIndex's town cases */
unsigned ci_anim_index(const char *icn, unsigned start, unsigned f)
{
    static const char *const five[] = {
        "TWNBDOCK", "TWNKDOCK", "TWNNDOCK", "TWNSDOCK", "TWNWDOCK", "TWNZDOCK", "TWNBEXT0", "TWNKEXT0", "TWNNEXT0",
        "TWNSEXT0", "TWNWEXT0", "TWNZEXT0", "TWNBCAPT", "TWNBDW_3", "TWNBDW_4", "TWNBDW_5", "TWNBEXT1", "TWNBMOAT",
        "TWNBUP_3", "TWNBUP_4", "TWNKCSTL", "TWNKDW_0", "TWNKLTUR", "TWNKRTUR", "TWNKTHIE", "TWNKTVRN", "TWNNCSTL",
        "TWNNDW_2", "TWNNUP_2", "TWNSCAPT", "TWNSCSTL", "TWNSDW_0", "TWNSDW_1", "TWNSEXT1", "TWNSTHIE", "TWNSTVRN",
        "TWNSUP_1", "TWNSWEL2", "TWNWCAPT", "TWNWCSTL", "TWNWMOAT", "TWNZCSTL", "TWNZDW_0", "TWNZDW_2", "TWNZTHIE",
        "TWNZUP_2"
    };
    static const char *const six[] = { "TWNBCSTL", "TWNKDW_2", "TWNKUP_2", "TWNNDW_5", "TWNNWEL2", "TWNWDW_0", "TWNWWEL2",
                                       "TWNZTVRN" };
    unsigned i;
    if (!strncmp(icn, "TWN", 3) && !strcmp(icn + 4, "BOAT"))
        return 1 + f % 9;
    for (i = 0; i < sizeof five / sizeof *five; i++)
        if (!strcmp(icn, five[i]))
            return 1 + f % 5;
    for (i = 0; i < sizeof six / sizeof *six; i++)
        if (!strcmp(icn, six[i]))
            return 1 + f % 6;
    if (!strcmp(icn, "TWNKDW_4") || !strcmp(icn, "TWNKUP_4"))
        return 1 + f % 7;
    if (!strcmp(icn, "TAVWIN")) /* the tavern's window (castle_tavern.cpp) */
        return 2 + f % 20;
    if (!strcmp(icn, "TWNNMAGE"))
        return start + 1 + f % 5;
    if (!strcmp(icn, "TWNBMAGE"))
        return start == 4 ? start + 1 + f % 8 : 0;
    return 0;
}

unsigned ci_picture(uint32_t b)
{
    static const struct {
        uint32_t b;
        uint8_t i;
    } t[] = {
        { DWELLING_MONSTER1, 19 }, { DWELLING_MONSTER2, 20 }, { DWELLING_MONSTER3, 21 }, { DWELLING_MONSTER4, 22 },
        { DWELLING_MONSTER5, 23 }, { DWELLING_MONSTER6, 24 }, { DWELLING_UPGRADE2, 25 }, { DWELLING_UPGRADE3, 26 },
        { DWELLING_UPGRADE4, 27 }, { DWELLING_UPGRADE5, 28 }, { DWELLING_UPGRADE6, 29 }, { DWELLING_UPGRADE7, 30 },
        { BUILD_THIEVESGUILD, 1 }, { BUILD_SHRINE, 2 }, { BUILD_TAVERN, 2 }, { BUILD_SHIPYARD, 3 }, { BUILD_WELL, 4 },
        { BUILD_CASTLE, 6 }, { BUILD_STATUE, 7 }, { BUILD_LEFTTURRET, 8 }, { BUILD_RIGHTTURRET, 9 },
        { BUILD_MARKETPLACE, 10 }, { BUILD_WEL2, 11 }, { BUILD_MOAT, 12 }, { BUILD_SPEC, 13 }, { BUILD_CAPTAIN, 15 }
    };
    unsigned i;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (t[i].b == b)
            return t[i].i;
    return 0; /* the mage guilds */
}

const char *ci_picture_icn(int race)
{
    static const char *const n[6] = { "CSTLKNGT", "CSTLBARB", "CSTLSORC", "CSTLWRLK", "CSTLWZRD", "CSTLNECR" };
    return n[race >= 0 && race < 6 ? race : 0];
}

const char *ci_captain_icn(int race)
{
    static char s[9];
    strcpy(s, "CSTLCAPK");
    s[7] = race_letter[race >= 0 && race < 6 ? race : 0];
    return s;
}
