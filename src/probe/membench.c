/* Memory speeds under the game's display (make membenchtest).
 *
 * The map's display (PAL hires interlace or DblPAL as display_select picks it: HOMM2SCREEN=dblpal;
 * 8 planes, FMODE 3, the early 704-pixel fetch) is put
 * up from a ring-sized chip bitmap, then the CPU's access patterns of the drawing code are
 * timed: chip writes (long and word, along a row and down a column of 88-byte rows), copies
 * from fast RAM into chip RAM, fast RAM copies and reads; then the same with the bitplane DMA
 * off, for comparison. Results in MB/s and ns per access (stdout). */
#include <dos/dos.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../amiga/assets.h"
#include "../amiga/display.h"

#define W 88
#define ROWS 528
#define PLANE ((ULONG)W * ROWS)
#define N 32768UL /* bytes per test */

static UBYTE *chip;
static UBYTE *fast, *fast2;
static UWORD *lists[2];

static void build(UWORD *l, int field, BOOL planes_on)
{
    Cop c;
    int p;
    cop_init(&c, l, 256);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, planes_on ? DISP_BPLCON0 : DISP_BPLCON0_OFF);
    cop_move(&c, R_BPLCON1, 0);
    cop_move(&c, R_BPLCON2, 0x0224);
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, disp.early_ddfstrt);
    cop_move(&c, R_DDFSTOP, disp.early_ddfstop);
    cop_move(&c, R_BPL1MOD, DISP_MOD(W, W));
    cop_move(&c, R_BPL2MOD, DISP_MOD(W, W));
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, chip + p * PLANE + DISP_ROW0(field) * W);
    cop_end(&c);
}

static void report(const char *what, ULONG us, ULONG bytes, ULONG accesses)
{
    ULONG kbs = us ? (ULONG)((bytes * 1000ULL) / us) : 0; /* KB/s */
    Printf("  %-44s %5ld us  %4ld.%02ld MB/s  %5ld ns per access\n", (ULONG)what, us, kbs / 1000, (kbs % 1000) / 10,
           accesses ? (ULONG)(us * 1000ULL / accesses) : 0);
}

static void run_tests(void)
{
    ULONG t, i, us;
    volatile ULONG *cl = (volatile ULONG *)chip;
    volatile UWORD *cw = (volatile UWORD *)chip;
    const ULONG *fl = (const ULONG *)fast;
    ULONG *fl2 = (ULONG *)fast2;
    ULONG sum = 0;

    Forbid();
    t = now();
    for (i = 0; i < N / 4; i++)
        cl[i] = i;
    report("chip long writes along a row", us_since(t), N, N / 4);

    t = now();
    {
        ULONG col, r;
        for (col = 0, i = 0; i < N / 4; col++)
            for (r = 0; r < ROWS && i < N / 4; r++, i++)
                cl[r * (W / 4) + col] = i;
    }
    us = us_since(t);
    report("chip long writes down a column (stride 88)", us, N, N / 4);

    t = now();
    {
        ULONG col, r;
        for (col = 0, i = 0; i < N / 2; col++)
            for (r = 0; r < ROWS && i < N / 2; r++, i++)
                cw[r * (W / 2) + col] = (UWORD)i;
    }
    report("chip word writes down a column", us_since(t), N, N / 2);

    t = now();
    {
        UBYTE *d = chip;
        const ULONG *s = fl;
        ULONG k, n;
        for (k = 0; k < N / 4 / 32; k++)
            for (n = 0, d = chip + (k % 22) * 4; n < 32; n++, d += W)
                *(volatile ULONG *)d = *s++;
    }
    report("fast -> chip long copy, 32-row columns", us_since(t), N, N / 4);

    t = now();
    for (i = 0; i < N / 4; i++)
        cl[i] = fl[i];
    report("fast -> chip long copy along a row", us_since(t), N, N / 4);

    t = now();
    CopyMem((APTR)fast, chip, N);
    report("CopyMem fast -> chip", us_since(t), N, N / 4);

    t = now();
    for (i = 0; i < N / 4; i++)
        sum += cl[i];
    report("chip long reads", us_since(t), N, N / 4);

    t = now();
    for (i = 0; i < N / 4; i++)
        fl2[i] = fl[i];
    report("fast -> fast long copy", us_since(t), N, N / 4);

    t = now();
    CopyMem((APTR)fast, fast2, N);
    report("CopyMem fast -> fast", us_since(t), N, N / 4);

    t = now();
    for (i = 0; i < N / 4; i++)
        sum += fl[i];
    report("fast long reads", us_since(t), N, N / 4);

    t = now();
    for (i = 0; i < N / 4; i++)
        fl2[i] = (fl2[i] & ~fl[i]) | (fl[i] & 0x5555AAAAUL);
    report("fast masked merge (read 2, write 1)", us_since(t), N, N / 4);
    Permit();
    if (sum == 1)
        PutStr("");
}

int main(void)
{
    int rc = RETURN_FAIL;
    if (!timer_open())
        return RETURN_FAIL;
    display_select(-1);
    chip = AllocMem(8 * PLANE + 64, MEMF_CHIP | MEMF_CLEAR);
    fast = AllocVec(N, MEMF_FAST | MEMF_CLEAR);
    fast2 = AllocVec(N, MEMF_FAST | MEMF_CLEAR);
    lists[0] = AllocMem(512, MEMF_CHIP);
    lists[1] = AllocMem(512, MEMF_CHIP);
    if (chip && fast && fast2 && lists[0] && lists[1] && display_open()) {
        int k;
        for (k = 0; k < 2; k++) {
            build(lists[0], 0, k == 0);
            build(lists[1], 1, k == 0);
            display_show(lists[0], lists[1]);
            display_wait_frame();
            display_wait_frame();
            Printf("%s:\n", (ULONG)(k == 0 ? (disp.mode == DISP_MODE_DBLPAL ? "map display on (DblPAL super hires 8 planes, FMODE 3, 704-px fetch)"
                                                                         : "map display on (hires lace 8 planes, FMODE 3, 704-px fetch)")
                                            : "bitplane DMA off"));
            run_tests();
        }
        display_blank();
        display_close();
        rc = RETURN_OK;
    }
    if (lists[0])
        FreeMem(lists[0], 512);
    if (lists[1])
        FreeMem(lists[1], 512);
    if (chip)
        FreeMem(chip, 8 * PLANE + 64);
    FreeVec(fast);
    FreeVec(fast2);
    timer_close();
    return rc;
}
