/* The RTG build's display (display.h with H2_RTG): an Intuition screen on a graphics card's
 * 640x480 8-bit mode, which the game writes changed rectangles to (display_write) from its
 * chunky surfaces in fast RAM. The mouse pointer is drawn here in software, in full colour, over
 * whatever is written (what lies under it is read back from the card and put back before a write
 * that touches it). Only graphics.library calls are used: P96 and PrismRTG both serve them.
 * A vertical-blank server counts the frames, as display.c's does (the chipset still makes them).
 * The copper-list functions are here too, doing nothing, for code shared with the AGA build. */
#include "display.h"

#include <exec/interrupts.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <hardware/intbits.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <string.h>

/* The AGA modes' numbers stay defined (code shared with the AGA build reads them); RTG has one
 * frame row per line, no interlace. */
DispMode disp = { DISP_MODE_PAL, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 480, 0, 0, 50, 0 };

int display_select(int want)
{
    (void)want;
    return disp.mode;
}
UWORD display_bplcon1(UWORD d) { return (UWORD)(d & 0); }
BOOL display_dblpal_available(void) { return FALSE; }
void display_diw(UWORD v0, UWORD v1, UWORD *strt, UWORD *stop, UWORD *high)
{
    (void)v0, (void)v1;
    *strt = *stop = *high = 0;
}

void cop_init(Cop *c, UWORD *buf, ULONG words)
{
    c->start = c->p = c->end = buf;
    (void)words;
    c->page = 0;
}
void cop_move(Cop *c, UWORD reg, UWORD val) { (void)c, (void)reg, (void)val; }
void cop_wait(Cop *c, UWORD vpos, UWORD hpos) { (void)c, (void)vpos, (void)hpos; }
void cop_ptr(Cop *c, UWORD reg, const void *p) { (void)c, (void)reg, (void)p; }
void cop_end(Cop *c) { (void)c; }
void display_show(const UWORD *lof, const UWORD *shf) { (void)lof, (void)shf; }

/* ---------------------------------------------------------------- the screen */

typedef struct {
    volatile ULONG frames;
    struct Task *task;
    ULONG sigmask;
} VblState;

static VblState vbl;
static struct Interrupt vbl_int;
static BOOL vbl_added;
static BYTE vbl_sig = -1;
static struct Screen *scr;
static struct Window *win;
static UWORD *blank_pointer; /* Intuition's pointer hidden: the game draws its own */
static ULONG mode_id = INVALID_ID;

static ULONG vbl_code(register VblState *s __asm("a1"))
{
    s->frames++;
    Signal(s->task, s->sigmask);
    return 0;
}

/* The smallest RTG mode of at least 640 x 480 with 8 bits (modes outside the chipset's
 * monitors: P96 does not set DIPF_IS_FOREIGN); HOMM2RTGMODE (hex) chooses one. */
static ULONG find_mode(void)
{
    ULONG id = INVALID_ID, best = INVALID_ID, best_area = 0xFFFFFFFFUL;
    char v[16];
    if (GetVar((STRPTR)"HOMM2RTGMODE", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0) {
        ULONG m = 0;
        const char *p = v;
        for (; *p; p++)
            m = m << 4 | (ULONG)(*p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10);
        if (ModeNotAvailable(m) == 0)
            return m;
    }
    while ((id = NextDisplayInfo(id)) != INVALID_ID) {
        struct DimensionInfo dim;
        ULONG w, h;
        DisplayInfoHandle hd;
        if (id < 0x00100000UL || ModeNotAvailable(id) || !(hd = FindDisplayInfo(id)) ||
            !GetDisplayInfoData(hd, (UBYTE *)&dim, sizeof dim, DTAG_DIMS, 0))
            continue;
        w = dim.Nominal.MaxX - dim.Nominal.MinX + 1;
        h = dim.Nominal.MaxY - dim.Nominal.MinY + 1;
        if (w >= 640 && h >= 480 && dim.MaxDepth == 8 && w * h < best_area)
            best = id, best_area = w * h;
    }
    return best;
}

BOOL display_open(void)
{
    if ((mode_id = find_mode()) == INVALID_ID) {
        PutStr("display: no RTG screen mode of 640 x 480 with 256 colours\n");
        return FALSE;
    }
    scr = OpenScreenTags(NULL, SA_DisplayID, mode_id, SA_Width, 640, SA_Height, 480, SA_Depth, 8, SA_Quiet, TRUE,
                         SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Exclusive, TRUE, SA_Draggable, FALSE,
                         SA_Interleaved, FALSE, TAG_END);
    if (!scr)
        return FALSE;
    SetRast(&scr->RastPort, 0);
    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Backdrop, TRUE, WA_Borderless, TRUE, WA_Activate, TRUE,
                         WA_RMBTrap, TRUE, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE, WA_ReportMouse, TRUE,
                         WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_MOUSEMOVE, TAG_END);
    if (!win)
        return FALSE;
    if ((blank_pointer = AllocVec(16, MEMF_CHIP | MEMF_CLEAR)))
        SetPointer(win, blank_pointer, 1, 16, 0, 0);
    if ((vbl_sig = AllocSignal(-1)) < 0)
        return FALSE;
    vbl.task = FindTask(NULL);
    vbl.sigmask = 1UL << vbl_sig;
    vbl.frames = 0;
    ScreenToFront(scr);
    ActivateWindow(win);
    vbl_int.is_Node.ln_Type = NT_INTERRUPT;
    vbl_int.is_Node.ln_Pri = -60;
    vbl_int.is_Node.ln_Name = "homm2 display";
    vbl_int.is_Data = &vbl;
    vbl_int.is_Code = (void (*)(void))vbl_code;
    AddIntServer(INTB_VERTB, &vbl_int);
    vbl_added = TRUE;
    return TRUE;
}

const char *display_input_state(void)
{
    if (!scr || !win)
        return "no window";
    if (IntuitionBase->FirstScreen != scr)
        return IntuitionBase->ActiveWindow == win ? "active, but another screen in front" : "inactive, another screen in front";
    return IntuitionBase->ActiveWindow == win ? "front screen, active window" : "front screen, but inactive";
}

void display_retake(void)
{
    if (scr)
        ScreenToFront(scr);
}

void display_blank(void)
{
    if (scr)
        SetRast(&scr->RastPort, 0);
}

static void ptr_release(void);

void display_close(void)
{
    if (vbl_added) {
        RemIntServer(INTB_VERTB, &vbl_int);
        vbl_added = FALSE;
    }
    if (vbl_sig >= 0)
        FreeSignal(vbl_sig);
    vbl_sig = -1;
    ptr_release();
    if (win) {
        ClearPointer(win);
        CloseWindow(win);
    }
    FreeVec(blank_pointer);
    blank_pointer = NULL;
    if (scr)
        CloseScreen(scr);
    win = NULL;
    scr = NULL;
}

void display_palette(const UBYTE *rgb) { display_palette_range(rgb, 0, 256); }

void display_palette_range(const UBYTE *rgb, UWORD first, UWORD n)
{
    static ULONG tab[2 + 256 * 3];
    UWORD i;
    if (!scr || !n)
        return;
    tab[0] = (ULONG)n << 16 | first;
    for (i = 0; i < n * 3; i++)
        tab[1 + i] = rgb[first * 3 + i] * 0x01010101UL;
    tab[1 + n * 3] = 0;
    LoadRGB32(&scr->ViewPort, tab);
}

void (*display_frame_hook)(void);

ULONG display_wait_frame(void)
{
    if (display_frame_hook)
        display_frame_hook();
    if (!vbl_added) {
        WaitTOF();
        return vbl.frames;
    }
    SetSignal(0, vbl.sigmask);
    Wait(vbl.sigmask);
    return vbl.frames;
}

ULONG display_frames(void) { return vbl.frames; }
ULONG display_long_frames_seen(void) { return 0; }
struct Window *display_window(void) { return win; }

ULONG display_late_frames(UWORD *worst_line)
{
    if (worst_line)
        *worst_line = 0;
    return 0;
}

struct RastPort *display_rp(void) { return scr ? &scr->RastPort : NULL; }

static ULONG epoch = 1;
ULONG display_claim(void) { return ++epoch; }
ULONG display_epoch(void) { return epoch; }

/* ---------------------------------------------------------------- the pointer */

#define PTR_MAX 64

static UBYTE ptr_pix[PTR_MAX * PTR_MAX], ptr_kind[PTR_MAX * PTR_MAX]; /* kind: 0 clear, 1 opaque */
static UBYTE under[PTR_MAX * PTR_MAX], out[PTR_MAX * PTR_MAX];
static UWORD ptr_w, ptr_h;
static WORD ptr_hx, ptr_hy, ptr_x, ptr_y;
static BOOL ptr_on;      /* a pointer is set */
static BOOL ptr_hidden;  /* display_pointer_show(FALSE) */
static BOOL ptr_shown;   /* it is on the screen, under[] holds what it covers at (sx, sy, sw, sh) */
static WORD sx, sy, sw, sh;
static WORD shown_x, shown_y; /* its top left as drawn, before clipping */
static struct RastPort tmp_rp; /* ReadPixelArray8's */
static struct BitMap *tmp_bm;

static void ptr_release(void)
{
    if (tmp_bm)
        FreeBitMap(tmp_bm);
    tmp_bm = NULL;
    ptr_on = ptr_shown = FALSE;
}

/* What the pointer covers put back (the screen without it). */
static void pointer_remove(void)
{
    if (ptr_shown && scr)
        WriteChunkyPixels(&scr->RastPort, sx, sy, sx + sw - 1, sy + sh - 1, under, sw);
    ptr_shown = FALSE;
}

void display_pointer_set(const UBYTE *pix, const UBYTE *opaque, UWORD w, UWORD h, WORD hot_x, WORD hot_y)
{
    pointer_remove();
    ptr_on = pix && w && h;
    if (!ptr_on)
        return;
    if (w > PTR_MAX)
        w = PTR_MAX;
    if (h > PTR_MAX)
        h = PTR_MAX;
    ptr_w = w, ptr_h = h, ptr_hx = hot_x, ptr_hy = hot_y;
    {
        UWORD y;
        for (y = 0; y < h; y++) {
            CopyMem((APTR)(pix + (ULONG)y * w), ptr_pix + y * PTR_MAX, w);
            CopyMem((APTR)(opaque + (ULONG)y * w), ptr_kind + y * PTR_MAX, w);
        }
    }
}

void display_pointer_move(WORD x, WORD y)
{
    ptr_x = x, ptr_y = y;
}

void display_pointer_show(BOOL on) { ptr_hidden = !on; }

void display_pointer_update(void)
{
    WORD x0, y0, x1, y1, x, y;
    if (!scr)
        return;
    x0 = (WORD)(ptr_x - ptr_hx), y0 = (WORD)(ptr_y - ptr_hy);
    if (ptr_shown && (!ptr_on || ptr_hidden || x0 != shown_x || y0 != shown_y))
        pointer_remove();
    if (!ptr_on || ptr_hidden || ptr_shown)
        return;
    x1 = (WORD)(x0 + ptr_w), y1 = (WORD)(y0 + ptr_h);
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > 640)
        x1 = 640;
    if (y1 > 480)
        y1 = 480;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (!tmp_bm) {
        if (!(tmp_bm = AllocBitMap(PTR_MAX * 2, 1, 8, 0, scr->RastPort.BitMap)))
            return;
        InitRastPort(&tmp_rp);
        tmp_rp.BitMap = tmp_bm;
    }
    sx = x0, sy = y0, sw = (WORD)(x1 - x0), sh = (WORD)(y1 - y0);
    /* ReadPixelArray8 rounds the width up to 16: room for that in under[] */
    ReadPixelArray8(&scr->RastPort, sx, sy, sx + sw - 1, sy + sh - 1, under, &tmp_rp);
    {
        UWORD pitch = (UWORD)((sw + 15) & ~15);
        WORD dx = (WORD)(sx - (ptr_x - ptr_hx)), dy = (WORD)(sy - (ptr_y - ptr_hy));
        if (pitch != (UWORD)sw) /* closed up to sw per row */
            for (y = 0; y < sh; y++)
                memmove(under + y * sw, under + y * pitch, sw);
        for (y = 0; y < sh; y++) {
            const UBYTE *pp = ptr_pix + (y + dy) * PTR_MAX + dx, *pk = ptr_kind + (y + dy) * PTR_MAX + dx;
            const UBYTE *u = under + y * sw;
            UBYTE *o = out + y * sw;
            for (x = 0; x < sw; x++)
                o[x] = pk[x] ? pp[x] : u[x];
        }
    }
    WriteChunkyPixels(&scr->RastPort, sx, sy, sx + sw - 1, sy + sh - 1, out, sw);
    shown_x = (WORD)(ptr_x - ptr_hx), shown_y = (WORD)(ptr_y - ptr_hy);
    ptr_shown = TRUE;
}

/* ---------------------------------------------------------------- writes */

void display_write(const UBYTE *src, ULONG pitch, WORD x, WORD y, WORD w, WORD h)
{
    if (!scr || w <= 0 || h <= 0)
        return;
    if (ptr_shown && x < sx + sw && sx < x + w && y < sy + sh && sy < y + h)
        pointer_remove(); /* (drawn again by display_pointer_update) */
    WriteChunkyPixels(&scr->RastPort, x, y, x + w - 1, y + h - 1, (UBYTE *)src, pitch);
}

void display_scroll(WORD dx, WORD dy, WORD x0, WORD y0, WORD x1, WORD y1)
{
    if (!scr)
        return;
    if (ptr_shown && x0 < sx + sw && sx < x1 && y0 < sy + sh && sy < y1)
        pointer_remove();
    ScrollRaster(&scr->RastPort, dx, dy, x0, y0, x1 - 1, y1 - 1);
}
