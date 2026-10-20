/* fogtile.h: fheroes2 drawFog's image selection (GPL-2.0-or-later), the if-chain ported as
 * is and evaluated once into a table per neighbour pattern and tile parity. */
#include "fogtile.h"

#include "pass.h"

#define DIRECTION_LEFT_COL (D_TOP_LEFT | D_LEFT | D_BOTTOM_LEFT)
#define DIRECTION_CENTER_COL (D_TOP | D_CENTER | D_BOTTOM)
#define DIRECTION_RIGHT_COL (D_TOP_RIGHT | D_RIGHT | D_BOTTOM_RIGHT)
#define DIRECTION_TOP_RIGHT_CORNER (D_TOP | D_TOP_RIGHT | D_RIGHT)
#define DIRECTION_TOP_LEFT_CORNER (D_TOP | D_TOP_LEFT | D_LEFT)
#define DIRECTION_BOTTOM_RIGHT_CORNER (D_BOTTOM | D_BOTTOM_RIGHT | D_RIGHT)
#define DIRECTION_BOTTOM_LEFT_CORNER (D_BOTTOM | D_BOTTOM_LEFT | D_LEFT)

#define T_FULL 0x80 /* CLOF32 (x + y) % 4 */
#define T_FLIP 0x40

static int contains(int base, int value) { return (base & value) == value; }

/* drawFog for fogDirection f (D_CENTER set) on a tile with odd = tile index % 2. */
static uint8_t select_fog(int f, int odd)
{
    int index, revert = 0;
    if (f == DIRECTION_ALL)
        return T_FULL;
    if (!(f & (D_TOP | D_BOTTOM | D_LEFT | D_RIGHT)))
        index = 10;
    else if (contains(f, D_TOP) && !(f & (D_BOTTOM | D_LEFT | D_RIGHT)))
        index = 6;
    else if (contains(f, D_RIGHT) && !(f & (D_TOP | D_BOTTOM | D_LEFT)))
        index = 7;
    else if (contains(f, D_LEFT) && !(f & (D_TOP | D_BOTTOM | D_RIGHT)))
        index = 7, revert = 1;
    else if (contains(f, D_BOTTOM) && !(f & (D_TOP | D_LEFT | D_RIGHT)))
        index = 8;
    else if (contains(f, DIRECTION_CENTER_COL) && !(f & (D_LEFT | D_RIGHT)))
        index = 9;
    else if (contains(f, DIRECTION_CENTER_ROW) && !(f & (D_TOP | D_BOTTOM)))
        index = 29;
    else if (f == (DIRECTION_ALL & ~D_TOP_RIGHT))
        index = 15;
    else if (f == (DIRECTION_ALL & ~D_TOP_LEFT))
        index = 15, revert = 1;
    else if (f == (DIRECTION_ALL & ~D_BOTTOM_RIGHT))
        index = 22;
    else if (f == (DIRECTION_ALL & ~D_BOTTOM_LEFT))
        index = 22, revert = 1;
    else if (f == (DIRECTION_ALL & ~(D_TOP_RIGHT | D_BOTTOM_RIGHT)))
        index = 16;
    else if (f == (DIRECTION_ALL & ~(D_TOP_LEFT | D_BOTTOM_LEFT)))
        index = 16, revert = 1;
    else if (f == (DIRECTION_ALL & ~(D_TOP_RIGHT | D_BOTTOM_LEFT)))
        index = 17;
    else if (f == (DIRECTION_ALL & ~(D_TOP_LEFT | D_BOTTOM_RIGHT)))
        index = 17, revert = 1;
    else if (f == (DIRECTION_ALL & ~(D_TOP_LEFT | D_TOP_RIGHT)))
        index = 18;
    else if (f == (DIRECTION_ALL & ~(D_BOTTOM_LEFT | D_BOTTOM_RIGHT)))
        index = 23;
    else if (f == (DIRECTION_ALL & ~DIRECTION_TOP_RIGHT_CORNER))
        index = 13;
    else if (f == (DIRECTION_ALL & ~DIRECTION_TOP_LEFT_CORNER))
        index = 13, revert = 1;
    else if (f == (DIRECTION_ALL & ~DIRECTION_BOTTOM_RIGHT_CORNER))
        index = 14;
    else if (f == (DIRECTION_ALL & ~DIRECTION_BOTTOM_LEFT_CORNER))
        index = 14, revert = 1;
    else if (contains(f, D_LEFT | D_BOTTOM_LEFT | D_BOTTOM) && !(f & (D_TOP | D_RIGHT)))
        index = 11;
    else if (contains(f, D_RIGHT | D_BOTTOM_RIGHT | D_BOTTOM) && !(f & (D_TOP | D_LEFT)))
        index = 11, revert = 1;
    else if (contains(f, D_LEFT | D_TOP_LEFT | D_TOP) && !(f & (D_BOTTOM | D_RIGHT)))
        index = 12;
    else if (contains(f, D_RIGHT | D_TOP_RIGHT | D_TOP) && !(f & (D_BOTTOM | D_LEFT)))
        index = 12, revert = 1;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_TOP | D_TOP_LEFT) && !(f & (D_BOTTOM_LEFT | D_BOTTOM_RIGHT | D_TOP_RIGHT)))
        index = 19;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_TOP | D_TOP_RIGHT) && !(f & (D_BOTTOM_LEFT | D_BOTTOM_RIGHT | D_TOP_LEFT)))
        index = 19, revert = 1;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_TOP | D_BOTTOM_LEFT) && !(f & (D_TOP_RIGHT | D_BOTTOM_RIGHT | D_TOP_LEFT)))
        index = 20;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_TOP | D_BOTTOM_RIGHT) && !(f & (D_TOP_RIGHT | D_BOTTOM_LEFT | D_TOP_LEFT)))
        index = 20, revert = 1;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_TOP) && !(f & (D_TOP_RIGHT | D_BOTTOM_RIGHT | D_BOTTOM_LEFT | D_TOP_LEFT)))
        index = 21;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_BOTTOM_LEFT) && !(f & (D_TOP | D_BOTTOM_RIGHT)))
        index = 24;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM | D_BOTTOM_RIGHT) && !(f & (D_TOP | D_BOTTOM_LEFT)))
        index = 24, revert = 1;
    else if (contains(f, DIRECTION_CENTER_COL | D_LEFT | D_TOP_LEFT) && !(f & (D_RIGHT | D_BOTTOM_LEFT)))
        index = 25;
    else if (contains(f, DIRECTION_CENTER_COL | D_RIGHT | D_TOP_RIGHT) && !(f & (D_LEFT | D_BOTTOM_RIGHT)))
        index = 25, revert = 1;
    else if (contains(f, DIRECTION_CENTER_COL | D_BOTTOM_LEFT | D_LEFT) && !(f & (D_RIGHT | D_TOP_LEFT)))
        index = 26;
    else if (contains(f, DIRECTION_CENTER_COL | D_BOTTOM_RIGHT | D_RIGHT) && !(f & (D_LEFT | D_TOP_RIGHT)))
        index = 26, revert = 1;
    else if (contains(f, DIRECTION_CENTER_ROW | D_TOP_LEFT | D_TOP) && !(f & (D_BOTTOM | D_TOP_RIGHT)))
        index = 30;
    else if (contains(f, DIRECTION_CENTER_ROW | D_TOP_RIGHT | D_TOP) && !(f & (D_BOTTOM | D_TOP_LEFT)))
        index = 30, revert = 1;
    else if (contains(f, D_BOTTOM | D_LEFT) && !(f & (D_TOP | D_RIGHT | D_BOTTOM_LEFT)))
        index = 27;
    else if (contains(f, D_BOTTOM | D_RIGHT) && !(f & (D_TOP | D_LEFT | D_BOTTOM_RIGHT)))
        index = 27, revert = 1;
    else if (contains(f, D_LEFT | D_TOP) && !(f & (D_TOP_LEFT | D_RIGHT | D_BOTTOM)))
        index = 28;
    else if (contains(f, D_RIGHT | D_TOP) && !(f & (D_TOP_RIGHT | D_LEFT | D_BOTTOM)))
        index = 28, revert = 1;
    else if (contains(f, DIRECTION_CENTER_ROW | D_TOP) && !(f & (D_BOTTOM | D_TOP_LEFT | D_TOP_RIGHT)))
        index = 31;
    else if (contains(f, DIRECTION_CENTER_COL | D_RIGHT) && !(f & (D_LEFT | D_TOP_RIGHT | D_BOTTOM_RIGHT)))
        index = 32;
    else if (contains(f, DIRECTION_CENTER_COL | D_LEFT) && !(f & (D_RIGHT | D_TOP_LEFT | D_BOTTOM_LEFT)))
        index = 32, revert = 1;
    else if (contains(f, DIRECTION_CENTER_ROW | D_BOTTOM) && !(f & (D_TOP | D_BOTTOM_LEFT | D_BOTTOM_RIGHT)))
        index = 33;
    else if (contains(f, DIRECTION_CENTER_ROW | DIRECTION_BOTTOM_ROW) && !(f & D_TOP))
        index = odd ? 0 : 1;
    else if (contains(f, DIRECTION_CENTER_ROW | DIRECTION_TOP_ROW) && !(f & D_BOTTOM))
        index = odd ? 4 : 5;
    else if (contains(f, DIRECTION_CENTER_COL | DIRECTION_LEFT_COL) && !(f & D_RIGHT))
        index = odd ? 2 : 3;
    else if (contains(f, DIRECTION_CENTER_COL | DIRECTION_RIGHT_COL) && !(f & D_LEFT))
        index = odd ? 2 : 3, revert = 1;
    else
        return T_FULL; /* "Invalid direction for fog": fheroes2 draws the full tile */
    return (uint8_t)(index | (revert ? T_FLIP : 0));
}

static uint8_t table[2][256]; /* [tile parity][neighbour bits] */
static int built;

int fog_tile_for(uint16_t fog_dir, int x, int y, int *flip)
{
    uint8_t t;
    if (!(fog_dir & D_CENTER)) {
        *flip = 0;
        return -1;
    }
    if (!built) {
        int n;
        for (n = 0; n < 256; n++) {
            table[0][n] = select_fog(n | D_CENTER, 0);
            table[1][n] = select_fog(n | D_CENTER, 1);
        }
        built = 1;
    }
    t = table[x & 1][fog_dir & 0xFF];
    if (t & T_FULL) {
        *flip = 0;
        return FOG_CLOF_BASE + (x + y) % 4;
    }
    *flip = (t & T_FLIP) != 0;
    return FOG_CLOP_BASE + (t & 0x3F);
}
