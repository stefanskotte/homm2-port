/* mkicon -- writes the launcher's icon (Heroes2.info): a plain WBTOOL icon in the OS 2.x
 * format, a shield drawn here (no game art), stack 65536.
 *
 * usage: mkicon <out.info>
 *
 * Layout (big-endian): struct DiskObject (magic 0xE310, version 1, the Gadget, type WBTOOL,
 * no default tool or tool types, no position, stack), then the Image struct and its two
 * bitplanes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 48
#define H 30
#define ROW (((W + 15) / 16) * 2)

static unsigned char buf[4096];
static size_t n;

static void u8(unsigned v) { buf[n++] = (unsigned char)v; }
static void u16(unsigned v) { u8(v >> 8); u8(v & 0xFF); }
static void u32(unsigned long v) { u16((unsigned)(v >> 16)); u16((unsigned)(v & 0xFFFF)); }

/* Colour 0 background, 1 black, 2 white, 3 blue (the Workbench pens). */
static int pixel(int x, int y)
{
    double cx = (W - 1) / 2.0, dx = x - cx;
    double half = y < 18 ? 17.0 : 17.0 * (1.0 - (y - 18) / 12.0); /* straight top, pointed bottom */
    if (y < 1 || y > H - 2 || dx * dx > half * half)
        return 0;
    if ((dx + 1.6) * (dx + 1.6) > half * half || y < 3 || (dx - 1.6) * (dx - 1.6) > half * half)
        return 1; /* the rim */
    if ((x - (int)cx == 0 || x - (int)cx == -1) && y > 5 && y < 24)
        return 2; /* a sword */
    if (y >= 9 && y <= 10 && dx > -7 && dx < 6)
        return 2; /* its guard */
    return 3;
}

int main(int argc, char **argv)
{
    FILE *f;
    int p, x, y;
    if (argc != 2) {
        fprintf(stderr, "usage: mkicon <out.info>\n");
        return 10;
    }
    u16(0xE310); u16(1);                                    /* magic, version */
    u32(0); u16(0); u16(0); u16(W); u16(H + 1);             /* Gadget: next, left, top, width, height */
    u16(0x0004); u16(0x0003); u16(1);                       /* GFLG_GADGIMAGE, RELVERIFY | GADGIMMEDIATE, BOOLGADGET */
    u32(1); u32(0); u32(0); u32(0); u32(0); u16(0); u32(1); /* render (an image follows) .. UserData: OS 2.x */
    u8(3); u8(0);                                           /* WBTOOL */
    u32(0); u32(0);                                         /* no default tool, no tool types */
    u32(0x80000000UL); u32(0x80000000UL);                   /* NO_ICON_POSITION */
    u32(0); u32(0); u32(65536);                             /* drawer data, tool window, stack */
    u16(0); u16(0); u16(W); u16(H); u16(2); u32(1); u8(3); u8(0); u32(0); /* Image */
    for (p = 0; p < 2; p++)
        for (y = 0; y < H; y++)
            for (x = 0; x < ROW * 8; x += 8) {
                unsigned b = 0;
                int k;
                for (k = 0; k < 8; k++)
                    b = (b << 1) | (x + k < W ? (pixel(x + k, y) >> p) & 1 : 0);
                u8(b);
            }
    if (!(f = fopen(argv[1], "wb")) || fwrite(buf, 1, n, f) != n) {
        fprintf(stderr, "mkicon: cannot write %s\n", argv[1]);
        return 10;
    }
    fclose(f);
    return 0;
}
