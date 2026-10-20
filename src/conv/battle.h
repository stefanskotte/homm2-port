/* Writes the battle screen's graphics banks (formats and names: battledef.h). */
#ifndef H2_BATTLE_H
#define H2_BATTLE_H

#include "agg.h"
#include "quant.h"

void battle_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));

#endif
