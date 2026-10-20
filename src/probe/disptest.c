/* Display geometry test for the engine's own copper lists.
 *
 * Shows a coordinate test pattern from a non-interleaved 704-pixel-wide bitmap with several
 * fetch/scroll settings and 8 AGA 64-pixel-wide sprites, and asks the rig for a screenshot of
 * each. Answers: which DDFSTRT/DDFSTOP/modulo give a clean picture with a 64-pixel early
 * fetch for fine scrolling, and which sprites survive that early fetch.
 *
 * usage: disptest CONF/M   each CONF is ddfstrt,ddfstop,modulo,scroll,split,label (hex for DDF)
 *   split: 0 none; otherwise how the copper switches to a second bitmap at field line 120:
 *   1 bitplanes off for one line (BPU 0), 2 bitplanes off for one line via DMACON-less
 *   DIW close/reopen, 3 straight pointer rewrite in the horizontal blank (no blank line). */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

#include "../amiga/display.h"

#define W 88 /* bytes per plane row: 704 pixels */
#define ROWS 480
#define NSPR 8
#define SPR_LINES 40

static UBYTE *plane[8], *plane2[8];
static UWORD *sprdata[NSPR];
static UWORD *null_sprite;
static UWORD *lists[2];
static UBYTE pal[768];

static void pattern(void)
{
    int p, y, bx;
    for (y = 0; y < ROWS; y++)
        for (bx = 0; bx < W; bx++) {
            /* 64-pixel blocks: hue by block, brightness by 32-row band; white grid lines. */
            int c = 32 + (bx >> 3) + 11 * ((y >> 5) & 7);
            if ((bx & 7) == 0 && (bx >> 3) != 0)
                c = 255; /* white 8-pixel line at the left of every 64-pixel block but the first */
            if ((y & 31) == 0)
                c = 254; /* grey line every 32 rows */
            if ((bx >> 3) == 0)
                c = 253; /* the first 64-pixel block is red: it must be hidden when scrolled to 0 */
            for (p = 0; p < 8; p++) {
                plane[p][y * W + bx] = (c >> p) & 1 ? 0xFF : 0x00;
                plane2[p][y * W + bx] = ((c ^ 0x0F) >> p) & 1 ? 0xFF : 0x00; /* other hues, same grid */
            }
        }
}

static void make_palette(void)
{
    int i;
    for (i = 0; i < 256; i++) {
        int blk = (i - 32) % 11, band = (i - 32) / 11;
        pal[i * 3] = (UBYTE)(blk * 23);
        pal[i * 3 + 1] = (UBYTE)(60 + band * 24);
        pal[i * 3 + 2] = (UBYTE)(255 - blk * 23);
    }
    /* Sprite colours 16..31 (BPLCON4 = 0x11): pair n uses 16 + 4n .. 19 + 4n. */
    for (i = 16; i < 32; i++) {
        pal[i * 3] = (UBYTE)((i & 1) ? 255 : 0);
        pal[i * 3 + 1] = (UBYTE)((i & 2) ? 255 : 0);
        pal[i * 3 + 2] = (UBYTE)((i & 4) ? 255 : 128);
    }
    memset(pal, 0, 3);
    pal[253 * 3] = 255, pal[253 * 3 + 1] = 0, pal[253 * 3 + 2] = 0;
    memset(pal + 254 * 3, 128, 3);
    memset(pal + 255 * 3, 255, 3);
}

/* 64-bit-wide sprite (FMODE sprite 4x): control words at byte 0 and 8, then per line
 * 8 bytes DATA + 8 bytes DATB, then 16 zero bytes. */
static void make_sprite(int n, UWORD x, UWORD vstart)
{
    UWORD *s = sprdata[n];
    UWORD vstop = vstart + SPR_LINES;
    ULONG h = 0x80 * 4 + 2 * x; /* 35 ns units; hires pixel = 2 units */
    int y, k;
    memset(s, 0, 16 + SPR_LINES * 16 + 16);
    s[0] = (UWORD)(((vstart & 0xFF) << 8) | ((h >> 3) & 0xFF));
    s[4] = (UWORD)(((vstop & 0xFF) << 8) | ((vstart & 0x200) ? 0x40 : 0) | ((vstop & 0x200) ? 0x20 : 0) |
                   ((h & 2) ? 0x10 : 0) | ((h & 1) ? 0x08 : 0) | ((vstart & 0x100) ? 4 : 0) | ((vstop & 0x100) ? 2 : 0) |
                   ((h & 4) ? 1 : 0));
    for (y = 0; y < SPR_LINES; y++)
        for (k = 0; k < 4; k++) {
            s[8 + y * 8 + k] = 0xFFFF;                         /* DATA */
            s[8 + y * 8 + 4 + k] = (UWORD)(y & 8 ? 0xFFFF : 0); /* DATB: colour 3 / colour 1 bands */
        }
}

static void build(int field, UWORD ddfstrt, UWORD ddfstop, WORD mod, UWORD scroll, int split)
{
    Cop c;
    int p, n;
    UWORD sh = (UWORD)(scroll * 2); /* hires pixels -> 35 ns units */
    UWORD con1 = (UWORD)(((sh >> 2) & 15) | ((sh & 3) << 8) | ((sh >> 6) & 3) << 10);
    con1 |= (UWORD)(con1 << 4) & 0x00F0;
    con1 |= (UWORD)((sh & 3) << 12) | (UWORD)(((sh >> 6) & 3) << 14);

    cop_init(&c, lists[field], 512);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    cop_move(&c, R_BPLCON1, con1);
    cop_move(&c, R_BPLCON2, 0x0224);
    cop_move(&c, R_BPLCON3, 0x0C80); /* hires sprites */
    cop_move(&c, R_BPLCON4, 0x0011);
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, ddfstrt);
    cop_move(&c, R_DDFSTOP, ddfstop);
    cop_move(&c, R_BPL1MOD, (UWORD)mod);
    cop_move(&c, R_BPL2MOD, (UWORD)mod);
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, plane[p] + field * W);
    for (n = 0; n < NSPR; n++)
        cop_ptr(&c, R_SPRPT + 4 * n, sprdata[n]);
    if (split == 1) {
        cop_wait(&c, DISP_FIRST_LINE + 120, 0x00);
        cop_move(&c, R_BPLCON0, DISP_BPLCON0_OFF);
        for (p = 0; p < 8; p++)
            cop_ptr(&c, R_BPLPT + 4 * p, plane2[p] + (242 + field) * W);
        cop_wait(&c, DISP_FIRST_LINE + 121, 0x00);
        cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    } else if (split == 2) {
        cop_wait(&c, DISP_FIRST_LINE + 120, 0x00);
        cop_move(&c, R_DIWSTOP, (UWORD)((((DISP_FIRST_LINE + 120) & 0xFF) << 8) | 0xC1));
        cop_move(&c, R_DIWHIGH, 0x2000);
        for (p = 0; p < 8; p++)
            cop_ptr(&c, R_BPLPT + 4 * p, plane2[p] + (242 + field) * W);
        cop_move(&c, R_DIWSTRT, (UWORD)((((DISP_FIRST_LINE + 121) & 0xFF) << 8) | 0x81));
        cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
        cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    } else if (split == 3) {
        cop_wait(&c, DISP_FIRST_LINE + 119, 0xDA);
        for (p = 0; p < 8; p++)
            cop_ptr(&c, R_BPLPT + 4 * p, plane2[p] + (240 + field) * W);
    }
    cop_end(&c);
}

static void touch(const char *path, const char *text)
{
    BPTR fh = Open(path, MODE_NEWFILE);
    if (fh) {
        FPuts(fh, text);
        Close(fh);
    }
}

static BOOL exists(const char *path)
{
    BPTR l = Lock(path, ACCESS_READ);
    if (l)
        UnLock(l);
    return l != 0;
}

int main(void)
{
    static const char tmpl[] = "CONF/M";
    LONG args[1] = { 0 };
    struct RDArgs *rda = ReadArgs(tmpl, args, NULL);
    char **conf;
    int p, n, rc = RETURN_FAIL;

    if (!rda)
        return RETURN_FAIL;
    for (p = 0; p < 8; p++)
        if (!(plane[p] = AllocMem(W * ROWS + 64, MEMF_CHIP)) || !(plane2[p] = AllocMem(W * ROWS + 64, MEMF_CHIP)))
            goto out;
    for (n = 0; n < NSPR; n++)
        if (!(sprdata[n] = AllocMem(32 + SPR_LINES * 16 + 16, MEMF_CHIP)))
            goto out;
    lists[0] = AllocMem(2048, MEMF_CHIP);
    lists[1] = AllocMem(2048, MEMF_CHIP);
    if (!lists[0] || !lists[1])
        goto out;
    pattern();
    make_palette();
    for (n = 0; n < NSPR; n++)
        make_sprite(n, (UWORD)(n * 80), (UWORD)(DISP_FIRST_LINE + 20 + n * 8));

    if (!display_open())
        goto out;
    display_palette(pal);

    for (conf = (char **)args[0]; conf && *conf; conf++) {
        char *s = *conf, label[32], path[64];
        UWORD ddfstrt = (UWORD)strtol(s, &s, 16), ddfstop = (UWORD)strtol(s + 1, &s, 16);
        WORD mod = (WORD)strtol(s + 1, &s, 10);
        UWORD scroll = (UWORD)strtol(s + 1, &s, 10);
        int split = (int)strtol(s + 1, &s, 10);
        int t;
        strncpy(label, s + 1, sizeof label - 1);
        label[sizeof label - 1] = 0;
        build(0, ddfstrt, ddfstop, mod, scroll, split);
        build(1, ddfstrt, ddfstop, mod, scroll, split);
        display_show(lists[0], lists[1]);
        display_wait_frame();
        display_wait_frame();
        strcpy(path, "HOMM2:out/shot.");
        strcat(path, label);
        touch(path, "1");
        strcpy(path, "HOMM2:out/taken.");
        strcat(path, label);
        for (t = 0; t < 300 && !exists(path); t++)
            Delay(5);
    }
    rc = RETURN_OK;
out:
    display_show(NULL, NULL);
    display_close();
    for (p = 0; p < 8; p++) {
        if (plane[p])
            FreeMem(plane[p], W * ROWS + 64);
        if (plane2[p])
            FreeMem(plane2[p], W * ROWS + 64);
    }
    for (n = 0; n < NSPR; n++)
        if (sprdata[n])
            FreeMem(sprdata[n], 32 + SPR_LINES * 16 + 16);
    for (p = 0; p < 2; p++)
        if (lists[p])
            FreeMem(lists[p], 2048);
    FreeArgs(rda);
    return rc;
}
