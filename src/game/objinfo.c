#include "objinfo.h"

#include "../conv/mp2.h"

static unsigned type_flags(unsigned type)
{
    return obj_type_flags(type);
}

uint16_t objtab_direct[64 * 256];
int objtab_direct_ok;

void objtab_direct_init(void)
{
    unsigned icn, r, index;
    /* every ICN's runs of equal type over its 256 indices: each from its start to the next
     * run's (the last one starting at or before an index is its type; the first starts at 0) */
    for (icn = 0; icn < 64; icn++) {
        unsigned lo = objtab_icn_first[icn], hi = objtab_icn_first[icn + 1];
        uint16_t *d = objtab_direct + icn * 256;
        index = 0;
        for (r = lo; r < hi; r++) {
            unsigned end = r + 1 < hi ? objtab_run_start[r + 1] : 256;
            for (; index < end; index++)
                d[index] = objtab_run_type[r];
        }
    }
    objtab_direct_ok = 1;
}

unsigned obj_action_direction(unsigned type)
{
    unsigned f = type_flags(type);
    if (f & OF_DIR_ALL)
        return 0x1FF;              /* DIRECTION_ALL */
    if (f & OF_DIR_CENTER_BOTTOM)
        return 0x80 | 0x100 | 0x08 | 0x40 | 0x20 | 0x10; /* DIRECTION_CENTER_ROW | DIRECTION_BOTTOM_ROW */
    return 0;
}
