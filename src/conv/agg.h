/* Reader for the original game's AGG resource archives (HEROES2.AGG, HEROES2X.AGG).
 *
 * Layout (little-endian): u16 count; count x {u32 hash, u32 offset, u32 size};
 * file data; count x 15-byte NUL-padded file names at the very end.
 * Entries are read on demand so the 43 MB archive never has to fit in memory. */
#ifndef H2_AGG_H
#define H2_AGG_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    char name[16];
    uint32_t offset, size;
} AggEntry;

typedef struct {
    FILE *f;
    unsigned count;
    AggEntry *ent;
} Agg;

int agg_open(Agg *a, const char *path); /* 0 on success */
void agg_close(Agg *a);
const AggEntry *agg_find(const Agg *a, const char *name); /* case-insensitive */
uint8_t *agg_load(const Agg *a, const AggEntry *e);        /* caller frees */

/* Look a name up in several archives in order (expansion first, so it overrides). */
uint8_t *agg_load_any(Agg *const *aggs, int n, const char *name, size_t *len);

#endif
