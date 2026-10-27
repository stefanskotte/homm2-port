#include "display.h"

#include <exec/interrupts.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <graphics/view.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#undef CUSTOM
#define CUSTOM ((volatile struct Custom *)0xdff000)

extern struct GfxBase *GfxBase;

/* ---------------------------------------------------------------- the mode */

/* PAL hires interlaced: BPLCON0 hires, colour, 8 planes, interlace; hires sprite pixels. */
#define MODE_PAL                                                                                                   \
    {                                                                                                              \
        DISP_MODE_PAL, 1, 2, 2, 4, 1, 0x2C81, 0x1CC1, 0x2100, 0x0038, 0x00D8, 0x0028, 0x00C8, 0, 0x8214, 0x8204,  \
            0x0C80, 0x2C, 240, 0x80 * 4, 0xDA, 50, 0xDE,                                                           \
    }
static const DispMode mode_pal = MODE_PAL;
/* DblPAL 640x480 (DBLPALHIRESFF_KEY): the OS's lines 42..522, DDF 20..70 (the fetch ends at 78
 * of a 130-colour-clock line), BPLCON0 super hires, colour, 8 planes, ECSENA. Here the bitplane
 * delay counts only to 63 pixels (it wraps at 64): with the OS's window (5B..FB) its 0x00AA puts
 * the fetch's first pixel at the left edge, and no delay reaches the 64..127 a fine scroll from
 * one block early needs, an earlier fetch (18) would leave only sprite 0 its DMA slots anyway.
 * So the window starts 24 pixels later (61..101, still inside the line): with no delay it shows
 * the fetch from pixel 64 on, with a delay d from 64 - d. Every picture is fetched from one
 * block before its left edge (fetch_off), and the scroller's "early" fetch is the standard one;
 * sprites 0..2 keep their slots. */
static const DispMode mode_dblpal = {
    DISP_MODE_DBLPAL, 0, 1, 1, 0, 2, 0x2A61, 0x0A01, 0x2200, 0x0020, 0x0070, 0x0020, 0x0070, 8,
    0x0251, 0x0241, 0x0CC0 /* super hires sprites: a sprite pixel is a screen pixel */,
    0x2A, 480, 0x60 * 4, 0x7A, 48, 0x7C,
};
DispMode disp = MODE_PAL;
static BOOL selected;

/* DblPAL's programmable beam registers (HTOTAL .. BEAMCON0), as graphics.library loads them
 * for a DblPAL view (from its MonitorSpec): LoadView(NULL) puts the PAL timing back, so the
 * vertical-blank server writes these every frame while the display is taken over. */
static UWORD beam[11];
static const UWORD beam_reg[11] = { 0x1C0 /* HTOTAL */, 0x1C2 /* HSSTOP */, 0x1C4 /* HBSTRT */, 0x1C6 /* HBSTOP */,
                                    0x1C8 /* VTOTAL */, 0x1CA /* VSSTOP */, 0x1CC /* VBSTRT */, 0x1CE /* VBSTOP */,
                                    0x1DE /* HSSTRT */, 0x1E0 /* VSSTRT */, 0x1E2 /* HCENTER */ };
static UWORD beamcon0;

#define DBLPAL_ID DBLPALHIRESFF_KEY /* DBLPAL_MONITOR_ID | HIRES_KEY, "no flicker": 512 lines */

BOOL display_dblpal_available(void)
{
    return ModeNotAvailable(DBLPAL_ID) == 0;
}

/* The beam values from the DblPAL MonitorSpec, as graphics.library computes them (checked
 * against the registers it wrote for a DblPAL screen, in WinUAE): the vertical sync and
 * blank intervals are given in colour clocks from the top of the frame. */
static BOOL dblpal_beam(void)
{
    struct MonitorInfo mi;
    struct MonitorSpec *m;
    struct SpecialMonitor *sp;
    UWORD clocks;
    if (!GetDisplayInfoData(NULL, (UBYTE *)&mi, sizeof mi, DTAG_MNTR, DBLPAL_ID) || !(m = mi.Mspc) || !(sp = m->ms_Special) ||
        !(clocks = m->total_colorclocks) || !(m->BeamCon0 & 0x0080 /* VARBEAMEN */))
        return FALSE;
    beam[0] = clocks;
    beam[1] = sp->hsync.asi_Stop;
    beam[2] = sp->hblank.asi_Start;
    beam[3] = sp->hblank.asi_Stop;
    beam[4] = m->total_rows;
    beam[5] = (UWORD)(sp->vsync.asi_Stop / clocks);
    beam[6] = (UWORD)(m->total_rows + 1 + sp->vblank.asi_Start / clocks);
    beam[7] = (UWORD)(sp->vblank.asi_Stop / clocks - 1);
    beam[8] = sp->hsync.asi_Start;
    beam[9] = (UWORD)(sp->vsync.asi_Start / clocks);
    beam[10] = (UWORD)(sp->hsync.asi_Start + clocks / 2);
    beamcon0 = m->BeamCon0;
    return TRUE;
}

int display_select(int want)
{
    char v[8];
    if (GetVar((STRPTR)"HOMM2SCREEN", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0)
        want = (v[0] | 0x20) == 'd' ? DISP_MODE_DBLPAL : DISP_MODE_PAL;
    disp = mode_pal;
    if (want == DISP_MODE_DBLPAL) {
        if (display_dblpal_available() && dblpal_beam()) {
            disp = mode_dblpal;
            disp.hz = (UWORD)((3546895UL / (beam[0] + 1UL) + (beam[4] + 1UL) / 2) / (beam[4] + 1UL));
        } else
            PutStr("display: no DblPAL monitor (DEVS:Monitors/DblPAL), PAL interlaced instead\n");
    }
    selected = TRUE;
    return disp.mode;
}

UWORD display_bplcon1(UWORD d)
{
    UWORD sh = (UWORD)(d * disp.px35); /* 35 ns units, both playfields */
    UWORD v = (UWORD)(((sh >> 2) & 15) | ((sh & 3) << 8) | (((sh >> 6) & 3) << 10));
    return (UWORD)(v | ((v & 15) << 4) | ((sh & 3) << 12) | (((sh >> 6) & 3) << 14));
}

void display_diw(UWORD v0, UWORD v1, UWORD *strt, UWORD *stop, UWORD *high)
{
    *strt = (UWORD)(((v0 & 0xFF) << 8) | (disp.diwstrt & 0xFF));
    *stop = (UWORD)(((v1 & 0xFF) << 8) | (disp.diwstop & 0xFF));
    *high = (UWORD)((disp.diwhigh & 0x3838) | ((v1 >> 8) & 7) << 8 | ((v0 >> 8) & 7));
}

/* ---------------------------------------------------------------- copper list building */

void cop_init(Cop *c, UWORD *buf, ULONG words)
{
    c->start = c->p = buf;
    c->end = buf + words - 2; /* room for the end marker */
    c->page = 0;
}

void cop_move(Cop *c, UWORD reg, UWORD val)
{
    if (c->p < c->end) {
        *c->p++ = reg;
        *c->p++ = val;
    }
}

void cop_wait(Cop *c, UWORD vpos, UWORD hpos)
{
    while (c->page < vpos >> 8) {
        /* The WAIT compares only 8 bits of the line: get past the page's last line first
         * (the next instruction is fetched in the next line). */
        if (c->p < c->end) {
            *c->p++ = (UWORD)(0xFF01 | disp.page_hpos);
            *c->p++ = 0xFFFE;
        }
        c->page++;
    }
    if (c->p < c->end) {
        *c->p++ = (UWORD)(((vpos & 0xFF) << 8) | (hpos & 0xFE) | 1);
        *c->p++ = 0xFFFE;
    }
}

void cop_ptr(Cop *c, UWORD reg, const void *p)
{
    cop_move(c, reg, (UWORD)((ULONG)p >> 16));
    cop_move(c, reg + 2, (UWORD)(ULONG)p);
}

void cop_end(Cop *c)
{
    *c->p++ = 0xFFFF;
    *c->p++ = 0xFFFE;
}

/* ---------------------------------------------------------------- takeover */

typedef struct {
    const UWORD *volatile lof, *volatile shf;
    volatile ULONG frames;
    volatile ULONG seen_lof; /* frames that came in as long frames by themselves */
    struct Task *task;
    ULONG sigmask;
    UWORD field;
    UWORD lace;
    UWORD safe_line;      /* the copper may be restarted above this line (the display window's top) */
    UWORD worst_line;     /* the latest line the server ran at */
    volatile ULONG late;  /* servers run below safe_line (counted only: the copper is never restarted) */
} VblState;

static VblState vbl;
static struct Interrupt vbl_int;
static BOOL vbl_added;
static BYTE vbl_sig = -1;
static struct View *old_view;
static struct Screen *scr;
static struct Window *win;
static UWORD *blank_list; /* display_blank */

/* Vertical-blank server: alternate long and short frames and set up the next frame's list.
 * With no View loaded graphics.library treats the display as non-interlaced and keeps
 * every frame long, so the field is driven here: the LOF bit written to VPOSW decides
 * the frame that has just started. Runs after the system's own servers.
 * The copper is never restarted by the CPU (COPJMP1): the hardware restarts it from COP1LC at
 * every vertical blank, so COP1LC is always the next frame's list (written here and by
 * display_show). A COPJMP1 strobe while the blitter runs sent the blit on to where the copper
 * had stopped on the real A4000D (battle pictures over the memory after the copper lists, exec's
 * free list damaged, copies that did not land); WinUAE does not show it. */
static ULONG vbl_code(register VblState *s __asm("a1"))
{
    UWORD v = CUSTOM->vposr;
    const UWORD *l;
    if (v & 0x8000)
        s->seen_lof++;
    if (s->lace) {
        s->field ^= 1;
        CUSTOM->vposw = (UWORD)((v & 0x7FFF) | (s->field ? 0x8000 : 0));
        l = s->field ? s->shf : s->lof; /* the next frame's field is the other one */
    } else {
        /* DblPAL: the monitor's beam timing (graphics.library's is PAL with no View) */
        volatile UWORD *r = (volatile UWORD *)0xdff000;
        int i;
        for (i = 0; i < 11; i++)
            r[beam_reg[i] >> 1] = beam[i];
        CUSTOM->beamcon0 = beamcon0;
        l = s->lof;
    }
    s->frames++;
    {
        UWORD line = (UWORD)((*(volatile ULONG *)&CUSTOM->vposr >> 8) & 0x7FF);
        if (line > s->worst_line)
            s->worst_line = line;
        if (line >= s->safe_line)
            s->late++; /* (only counted: the frame has its list from the hardware's restart) */
    }
    if (l)
        CUSTOM->cop1lc = (ULONG)l;
    Signal(s->task, s->sigmask);
    return 0; /* Z set: let the other servers run */
}

BOOL display_open(void)
{
    if (!selected)
        display_select(-1);
    /* A one-plane screen of the same size: it is never seen (it opens behind the others, so
     * what was in front stays until the display is taken over), it only owns the input. */
    scr = OpenScreenTags(NULL, SA_DisplayID, PAL_MONITOR_ID | HIRESLACE_KEY, SA_Width, 640, SA_Height, 480, SA_Depth, 1,
                         SA_Behind, TRUE, SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Exclusive, TRUE, SA_Draggable,
                         FALSE, TAG_END);
    if (!scr)
        return FALSE;
    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Backdrop, TRUE, WA_Borderless, TRUE, WA_Activate, TRUE,
                         WA_RMBTrap, TRUE, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, TRUE, WA_ReportMouse, TRUE,
                         WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_MOUSEMOVE, TAG_END);
    if (!win)
        return FALSE;
    if ((vbl_sig = AllocSignal(-1)) < 0)
        return FALSE;
    if (!(blank_list = AllocMem(16, MEMF_CHIP)))
        return FALSE;
    blank_list[0] = 0x0100, blank_list[1] = 0x0200; /* BPLCON0: no planes */
    blank_list[2] = 0x0180, blank_list[3] = 0x0000; /* COLOR00 */
    blank_list[4] = 0xFFFF, blank_list[5] = 0xFFFE;

    vbl.task = FindTask(NULL);
    vbl.sigmask = 1UL << vbl_sig;
    vbl.frames = 0; /* lists shown before (display_show) run from the first frame */
    vbl.lace = disp.lace;
    vbl.safe_line = (UWORD)(DISP_FIRST_LINE > 8 ? DISP_FIRST_LINE - 4 : 4);
    vbl.worst_line = 0, vbl.late = 0;

    /* Intuition's front screen gets the mouse: this one (still blank), or the clicks would go to
     * the Workbench behind the game's display and take this window's input away. */
    ScreenToFront(scr);
    ActivateWindow(win);
    old_view = GfxBase->ActiView;
    LoadView(NULL);
    WaitTOF();
    WaitTOF();

    vbl_int.is_Node.ln_Type = NT_INTERRUPT;
    vbl_int.is_Node.ln_Pri = -60;
    vbl_int.is_Node.ln_Name = "homm2 display";
    vbl_int.is_Data = &vbl;
    vbl_int.is_Code = (void (*)(void))vbl_code;
    AddIntServer(INTB_VERTB, &vbl_int);
    vbl_added = TRUE;
    CUSTOM->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_RASTER | DMAF_COPPER | DMAF_SPRITE;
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
    if (vbl_added)
        LoadView(NULL);
}

void display_blank(void)
{
    if (!vbl_added)
        return;
    display_show(blank_list, blank_list);
    WaitTOF();
    WaitTOF();
    CUSTOM->dmacon = DMAF_SPRITE; /* the sprite pointers may point into freed memory */
}

void display_close(void)
{
    if (vbl_added) {
        RemIntServer(INTB_VERTB, &vbl_int);
        vbl_added = FALSE;
        LoadView(old_view);
        WaitTOF();
        WaitTOF();
        CUSTOM->cop1lc = (ULONG)GfxBase->copinit;
        RethinkDisplay();
        CUSTOM->dmacon = DMAF_SETCLR | DMAF_SPRITE; /* display_blank's */
    }
    if (blank_list)
        FreeMem(blank_list, 16);
    blank_list = NULL;
    if (vbl_sig >= 0)
        FreeSignal(vbl_sig);
    vbl_sig = -1;
    if (win)
        CloseWindow(win);
    if (scr)
        CloseScreen(scr);
    win = NULL;
    scr = NULL;
}

/* The lists run from the next frame on (COP1LC: the hardware restarts the copper there). */
void display_show(const UWORD *lof, const UWORD *shf)
{
    Disable();
    vbl.lof = lof;
    vbl.shf = shf;
    if (vbl_added)
        CUSTOM->cop1lc = (ULONG)(vbl.lace && vbl.field ? shf : lof);
    Enable();
}

static UWORD beam_line(void)
{
    return (UWORD)((*(volatile ULONG *)&CUSTOM->vposr >> 8) & 0x7FF);
}

/* The 256 colours go in through BPLCON3's bank select, and every copper list writes BPLCON3 at
 * its start: a copper write between the CPU's bank select and its colours sent the rest of the
 * bank to bank 0 (a scrambled palette now and then, at the real speed only). So the colours go
 * in after the lists' start, above the picture, with the copper held for those few lines. */
void display_palette(const UBYTE *rgb)
{
    UWORD lo = 12, hi = DISP_FIRST_LINE > lo + 8 ? DISP_FIRST_LINE : lo + 24, v;
    int bank, i, tries;
    for (tries = 0; tries < 3; tries++) {
        v = beam_line();
        if (v >= lo && v < hi)
            break;
        if (v >= hi) { /* to the next frame's start */
            if (vbl_added)
                display_wait_frame();
            else
                while (beam_line() >= lo)
                    ;
        }
        while ((v = beam_line()) < lo)
            ;
        if (v < hi)
            break;
    }
    Disable();
    if (vbl_added) /* the game's lists (the system's copper is left alone) */
        CUSTOM->dmacon = DMAF_COPPER;
    for (bank = 0; bank < 8; bank++) {
        const UBYTE *c = rgb + bank * 32 * 3;
        CUSTOM->bplcon3 = (UWORD)(0x0C40 | (bank << 13));
        for (i = 0; i < 32; i++)
            CUSTOM->color[i] = (UWORD)(((c[i * 3] & 0xF0) << 4) | (c[i * 3 + 1] & 0xF0) | (c[i * 3 + 2] >> 4));
        CUSTOM->bplcon3 = (UWORD)(0x0C40 | (bank << 13) | 0x0200);
        for (i = 0; i < 32; i++)
            CUSTOM->color[i] = (UWORD)(((c[i * 3] & 0x0F) << 8) | ((c[i * 3 + 1] & 0x0F) << 4) | (c[i * 3 + 2] & 0x0F));
    }
    CUSTOM->bplcon3 = 0x0C40;
    if (vbl_added)
        CUSTOM->dmacon = DMAF_SETCLR | DMAF_COPPER;
    Enable();
}

void (*display_frame_hook)(void);

ULONG display_wait_frame(void)
{
    if (display_frame_hook)
        display_frame_hook();
    SetSignal(0, vbl.sigmask);
    Wait(vbl.sigmask);
    return vbl.frames;
}

ULONG display_frames(void)
{
    return vbl.frames;
}

ULONG display_long_frames_seen(void)
{
    return vbl.seen_lof;
}

struct Window *display_window(void)
{
    return win;
}

ULONG display_late_frames(UWORD *worst_line)
{
    if (worst_line)
        *worst_line = vbl.worst_line;
    return vbl.late;
}
