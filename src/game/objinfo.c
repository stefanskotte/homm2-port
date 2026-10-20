#include "objinfo.h"

#include "../conv/mp2.h"

/* objtab_type_flags bits, as written by tools/gen_objtab/h2ref.cpp. */
#define OF_SHORT 0x0001
#define OF_DETACHED 0x0002
#define OF_COMBINED 0x0004
#define OF_PICKUP 0x0008
#define OF_STAY_FRONT 0x0010
#define OF_CAN_ACTION 0x0020 /* getBaseActionObjectType(t) != t, i.e. t | 128 */
#define OF_INGAME 0x0040
#define OF_INGAME_WATER 0x0080
#define OF_DIR_ALL 0x0100
#define OF_DIR_CENTER_BOTTOM 0x0200
#define OF_EXT_META 0x0400
#define OF_CAPTURE 0x0800
#define OF_WATER_ACTION 0x1000

#define NO_PART 0xFFFFu /* run value: fheroes2 has no info for the sprite */

static unsigned type_flags(unsigned type)
{
    return type < OBJTAB_NTYPES ? objtab_type_flags[type] : 0;
}

static unsigned lookup(unsigned icn_type, unsigned index)
{
    unsigned lo, hi;
    if (icn_type >= 64 || index > 255)
        return NO_PART;
    /* Last run starting at or before index; every ICN's first run starts at 0. */
    lo = objtab_icn_first[icn_type];
    hi = objtab_icn_first[icn_type + 1];
    while (hi - lo > 1) {
        unsigned mid = (lo + hi) / 2;
        if (objtab_run_start[mid] <= index)
            lo = mid;
        else
            hi = mid;
    }
    return objtab_run_type[lo];
}

unsigned obj_type_by_icn(unsigned icn_type, unsigned index)
{
    unsigned v = lookup(icn_type, index);
    return v == NO_PART ? OBJ_NONE : v;
}

int obj_part_known(unsigned icn_type, unsigned index)
{
    return lookup(icn_type, index) != NO_PART;
}

int obj_part_is_shadow(unsigned icn_type, unsigned index)
{
    if (icn_type >= 64 || index > 255)
        return 0;
    return (objtab_shadow[icn_type][index >> 3] >> (index & 7)) & 1;
}

int obj_part_is_road(unsigned icn_type, unsigned index)
{
    /* ROAD: 0, 2-7, 9, 12-14, 16-21, 26, 28-48. */
    static const uint8_t road_bits[7] = { 0xFD, 0x72, 0x3F, 0xF4, 0xFF, 0xFF, 0x01 };
    switch (icn_type) {
    case ICN_ROAD:
        return index < 56 && ((road_bits[index >> 3] >> (index & 7)) & 1);
    case ICN_OBJNTOWN:
        /* 13, 29, ..., 189: the entrance of every town and castle sprite set. */
        return index <= 189 && (index & 15) == 13;
    case ICN_OBJNTWRD:
        return index == 13 || index == 29;
    default:
        return 0;
    }
}

int obj_is_action(unsigned type)
{
    return (type & OBJ_ACTION_OBJECT_TYPE) == OBJ_ACTION_OBJECT_TYPE;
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

unsigned obj_base_action_type(unsigned type)
{
    return (type_flags(type) & OF_CAN_ACTION) ? (type | OBJ_ACTION_OBJECT_TYPE) : type;
}

int obj_is_ingame_action(unsigned type, int from_water)
{
    return (type_flags(type) & (from_water ? OF_INGAME_WATER : OF_INGAME)) != 0;
}

int obj_is_water_action(unsigned type) { return (type_flags(type) & OF_WATER_ACTION) != 0; }
int obj_is_pickup(unsigned type) { return (type_flags(type) & OF_PICKUP) != 0; }
int obj_need_stay_front(unsigned type) { return (type_flags(type) & OF_STAY_FRONT) != 0; }
int obj_is_capture(unsigned type) { return (type_flags(type) & OF_CAPTURE) != 0; }
int obj_need_ext_metadata(unsigned type) { return (type_flags(type) & OF_EXT_META) != 0; }
int obj_is_short(unsigned type) { return (type_flags(type) & OF_SHORT) != 0; }
int obj_is_detached_type(unsigned type) { return (type_flags(type) & OF_DETACHED) != 0; }
int obj_is_combined(unsigned type) { return (type_flags(type) & OF_COMBINED) != 0; }
