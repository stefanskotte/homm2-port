/* The adventure map screens' graphics (h2conv -step adventure): each ICN below as an H2OB bank
 * <ICN>.obj (format: banks.h), as fheroes2 draws them (GPL-2.0-or-later):
 *   ADVBORD            the adventure screen's border, behind the view world and the puzzle
 *   VIEWWRLD VIEW_ALL VIEWMINE VIEWRSRC VIEWRTFX VIEWTWNS VIEWHROS
 *                      the view world's panel for each mode (kingdom/view_world.cpp)
 *   (LGNDXTRA, its zoom and exit buttons and the small exit button of the puzzle and Dimension
 *   Door, and VIEWDDOR, the radar's place while Dimension Door picks a tile, are BANK_* banks of
 *   the objects step: mp2.h)
 *   MISC4 MISC6 MISC12 LETTER4 LETTER6 LETTER12 VWFLAG4 VWFLAG6 VWFLAG12
 *                      the view world's markers (heroes, mines, resources, artifacts, town flags)
 *   VIEWPUZL PUZZLE    the puzzle's panel and its 48 pieces (kingdom/puzzle.cpp)
 *   APANBKG APANEL     the adventure options dialog and its buttons (dialog/dialog_adventure.cpp)
 * and tan.bin: 256 bytes, our palette index -> the index the puzzle map's TAN palette
 * (PAL::PaletteType::TAN) gives it. */
#ifndef H2_ADVENTURE_H
#define H2_ADVENTURE_H

#include "agg.h"
#include "quant.h"

/* pal6: the original palette (6-bit components). */
void adventure_write(Agg *const *aggs, int naggs, const uint8_t *pal6, const Quant *q, const char *(*outpath)(const char *name));

#endif
