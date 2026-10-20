/* Writes the battle screen's graphics banks (formats and names: battledef.h). */
#ifndef H2_BATTLE_H
#define H2_BATTLE_H

#include "agg.h"
#include "quant.h"

/* <base>.ICN of the archives as the H2OB bank <base>.obj (banks.h); returns its size, 0 if the
 * ICN is missing (with a warning). */
unsigned long icn_write_obj(Agg *const *aggs, int naggs, const Quant *q, const char *base,
                            const char *(*outpath)(const char *name));

void battle_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name));

#endif
