#include "route.h"

#include "pass.h"

/* fheroes2 Route::Path::GetIndexSprite: the ROUTE.ICN mark for a step in direction from
 * followed by one in direction to, over a tile costing cost (the arrow's size shows it). */
unsigned route_mark_index(unsigned from, unsigned to, unsigned cost)
{
    /* ICN::ROUTE */
    /* start index 1, 25, 49, 73, 97, 121 (path arrow size) */
    unsigned index = 1;

    switch (cost) {
    case 200:
        index = 121;
        break;
    case 175:
        index = 97;
        break;
    case 150:
        index = 73;
        break;
    case 125:
        index = 49;
        break;
    case 100:
        index = 25;
        break;

    default:
        break;
    }

    switch (from) {
    case D_TOP:
        switch (to) {
        case D_TOP:
            index += 8;
            break;
        case D_TOP_RIGHT:
            index += 17;
            break;
        case D_RIGHT:
            index += 18;
            break;
        case D_LEFT:
            index += 6;
            break;
        case D_TOP_LEFT:
            index += 7;
            break;
        case D_BOTTOM_LEFT:
            index += 5;
            break;
        case D_BOTTOM_RIGHT:
            index += 19;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_TOP_RIGHT:
        switch (to) {
        case D_TOP:
            index += 0;
            break;
        case D_TOP_RIGHT:
            index += 9;
            break;
        case D_RIGHT:
            index += 18;
            break;
        case D_BOTTOM_RIGHT:
            index += 19;
            break;
        case D_TOP_LEFT:
            index += 7;
            break;
        case D_BOTTOM:
            index += 20;
            break;
        case D_LEFT:
            index += 6;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_RIGHT:
        switch (to) {
        case D_TOP:
            index += 0;
            break;
        case D_BOTTOM:
            index += 20;
            break;
        case D_BOTTOM_RIGHT:
            index += 19;
            break;
        case D_RIGHT:
            index += 10;
            break;
        case D_TOP_RIGHT:
            index += 1;
            break;
        case D_TOP_LEFT:
            index += 7;
            break;
        case D_BOTTOM_LEFT:
            index += 21;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_BOTTOM_RIGHT:
        switch (to) {
        case D_TOP_RIGHT:
            index += 1;
            break;
        case D_RIGHT:
            index += 2;
            break;
        case D_BOTTOM_RIGHT:
            index += 11;
            break;
        case D_BOTTOM:
            index += 20;
            break;
        case D_BOTTOM_LEFT:
            index += 21;
            break;
        case D_TOP:
            index += 0;
            break;
        case D_LEFT:
            index += 22;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_BOTTOM:
        switch (to) {
        case D_RIGHT:
            index += 2;
            break;
        case D_BOTTOM_RIGHT:
            index += 3;
            break;
        case D_BOTTOM:
            index += 12;
            break;
        case D_BOTTOM_LEFT:
            index += 21;
            break;
        case D_LEFT:
            index += 22;
            break;
        case D_TOP_LEFT:
            index += 16;
            break;
        case D_TOP_RIGHT:
            index += 1;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_BOTTOM_LEFT:
        switch (to) {
        case D_BOTTOM_RIGHT:
            index += 3;
            break;
        case D_BOTTOM:
            index += 4;
            break;
        case D_BOTTOM_LEFT:
            index += 13;
            break;
        case D_LEFT:
            index += 22;
            break;
        case D_TOP_LEFT:
            index += 23;
            break;
        case D_TOP:
            index += 16;
            break;
        case D_RIGHT:
            index += 2;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_LEFT:
        switch (to) {
        case D_TOP:
            index += 16;
            break;
        case D_BOTTOM:
            index += 4;
            break;
        case D_BOTTOM_LEFT:
            index += 5;
            break;
        case D_LEFT:
            index += 14;
            break;
        case D_TOP_LEFT:
            index += 23;
            break;
        case D_TOP_RIGHT:
            index += 17;
            break;
        case D_BOTTOM_RIGHT:
            index += 3;
            break;
        default:
            index = 0;
            break;
        }
        break;

    case D_TOP_LEFT:
        switch (to) {
        case D_TOP:
            index += 16;
            break;
        case D_TOP_RIGHT:
            index += 17;
            break;
        case D_BOTTOM_LEFT:
            index += 5;
            break;
        case D_LEFT:
            index += 6;
            break;
        case D_TOP_LEFT:
            index += 15;
            break;
        case D_BOTTOM:
            index += 4;
            break;
        case D_RIGHT:
            index += 18;
            break;
        default:
            index = 0;
            break;
        }
        break;

    default:
        index = 0;
        break;
    }

    return index;
}
