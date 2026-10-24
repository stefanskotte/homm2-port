/* mkicon -- writes the release's icons in the OS 2.x format, drawn here (no game art): the
 * launcher's (Heroes2.info: a tool, a shield, stack 65536), the installer scripts' and the
 * ReadMe's (projects with a default tool and tool types) and the archive's drawer.
 *
 * usage: mkicon [-project TOOL | -drawer] [-shape shield|box|doc|drawer] [-stack N]
 *               [-tt TOOLTYPE]... <out.info>
 *
 * Layout (big-endian): struct DiskObject (magic 0xE310, version 1, the Gadget, the type,
 * default tool and tool types present or not, no position, stack), a drawer's DrawerData,
 * the Image struct and its two bitplanes, the default tool, the tool types, and a drawer's
 * OS 2.x DrawerData2. */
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

static char shape = 's'; /* shield, box, doc, drawer: the first letter */

/* Colour 0 background, 1 black, 2 white, 3 blue (the Workbench pens). */
static int shield(int x, int y)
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

/* The installer: a box with an arrow into it. */
static int box(int x, int y)
{
    int mx = x - W / 2;
    if (y >= 14 && y <= 28 && x >= 8 && x <= 39)
        return y == 14 || y == 28 || x == 8 || x == 39 ? 1 : 3;
    if (y >= 2 && y <= 9 && mx >= -2 && mx <= 1)
        return 2; /* the arrow's shaft */
    if (y >= 10 && y <= 15 && mx >= -7 + (y - 10) && mx <= 6 - (y - 10))
        return 2; /* its head */
    return 0;
}

/* The ReadMe: a page with lines of text and a folded corner. */
static int doc(int x, int y)
{
    if (x < 12 || x > 35 || y < 1 || y > 28)
        return 0;
    if (x - 28 > y - 1)
        return x - 28 == y - 1 + 1 ? 1 : 0; /* the folded corner */
    if (x == 12 || x == 35 || y == 1 || y == 28 || x - 28 == y - 1)
        return 1;
    if (y >= 8 && y <= 24 && y % 4 == 0 && x >= 15 && x <= 32 - (y == 24 ? 8 : 0))
        return 1; /* the text */
    return 2;
}

/* The drawer: a cabinet with a handle. */
static int drawer(int x, int y)
{
    if (x < 6 || x > 41 || y < 3 || y > 27)
        return 0;
    if (x == 6 || x == 41 || y == 3 || y == 27 || y == 15)
        return 1;
    if (x >= 20 && x <= 27 && (y == 8 || y == 20))
        return 1; /* the handles */
    return 3;
}

static int pixel(int x, int y)
{
    return shape == 'b' ? box(x, y) : shape == 'd' ? doc(x, y) : shape == 'r' ? drawer(x, y) : shield(x, y);
}

static void str(const char *t)
{
    size_t l = strlen(t) + 1;
    u32((unsigned long)l);
    memcpy(buf + n, t, l);
    n += l;
}

int main(int argc, char **argv)
{
    FILE *f;
    const char *tool = NULL, *tts[16];
    unsigned long stack = 65536;
    int p, x, y, i, ntt = 0, type = 3; /* WBTOOL; WBDRAWER 2, WBPROJECT 4 */
    for (i = 1; i < argc - 1; i++) {
        if (!strcmp(argv[i], "-project") && i + 1 < argc - 1)
            tool = argv[++i], type = 4;
        else if (!strcmp(argv[i], "-drawer"))
            type = 2;
        else if (!strcmp(argv[i], "-shape") && i + 1 < argc - 1)
            shape = argv[++i][0] == 'd' && argv[i][1] == 'r' ? 'r' : argv[i][0];
        else if (!strcmp(argv[i], "-stack") && i + 1 < argc - 1)
            stack = strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "-tt") && i + 1 < argc - 1 && ntt < 16)
            tts[ntt++] = argv[++i];
        else
            break;
    }
    if (i != argc - 1) {
        fprintf(stderr, "usage: mkicon [-project TOOL | -drawer] [-shape shield|box|doc|drawer] [-stack N] "
                        "[-tt TOOLTYPE]... <out.info>\n");
        return 10;
    }
    if (type == 2)
        stack = 0;
    u16(0xE310); u16(1);                                    /* magic, version */
    u32(0); u16(0); u16(0); u16(W); u16(H + 1);             /* Gadget: next, left, top, width, height */
    u16(0x0004); u16(0x0003); u16(1);                       /* GFLG_GADGIMAGE, RELVERIFY | GADGIMMEDIATE, BOOLGADGET */
    u32(1); u32(0); u32(0); u32(0); u32(0); u16(0); u32(1); /* render (an image follows) .. UserData: OS 2.x */
    u8((unsigned)type); u8(0);
    u32(tool ? 1 : 0); u32(ntt ? 1 : 0);                    /* default tool, tool types */
    u32(0x80000000UL); u32(0x80000000UL);                   /* NO_ICON_POSITION */
    u32(type == 2 ? 1 : 0); u32(0); u32(stack);             /* drawer data, tool window, stack */
    if (type == 2) {                                        /* DrawerData: its window (a NewWindow), then CurrentX/Y */
        u16(80); u16(40); u16(400); u16(150); u8(255); u8(255);
        u32(0); u32(0); u32(0); u32(0); u32(0); u32(0); u32(0);
        u16(90); u16(40); u16(0xFFFF); u16(0xFFFF); u16(1);  /* min/max size, WBENCHSCREEN */
        u32(0); u32(0);
    }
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
    if (tool)
        str(tool);
    if (ntt) {
        u32((unsigned long)(ntt + 1) * 4);
        for (i = 0; i < ntt; i++)
            str(tts[i]);
    }
    if (type == 2) {
        u32(0); u16(0);                                     /* DrawerData2: show icons, the default view */
    }
    if (!(f = fopen(argv[argc - 1], "wb")) || fwrite(buf, 1, n, f) != n) {
        fprintf(stderr, "mkicon: cannot write %s\n", argv[argc - 1]);
        return 10;
    }
    fclose(f);
    return 0;
}
