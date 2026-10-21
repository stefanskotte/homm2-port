#include "display.h"

#include <exec/interrupts.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/view.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>

#undef CUSTOM
#define CUSTOM ((volatile struct Custom *)0xdff000)

extern struct GfxBase *GfxBase;

/* ---------------------------------------------------------------- copper list building */

void cop_init(Cop *c, UWORD *buf, ULONG words)
{
    c->start = c->p = buf;
    c->end = buf + words - 2; /* room for the end marker */
    c->past255 = FALSE;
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
    if (vpos > 255 && !c->past255) {
        /* The WAIT compares only 8 bits of the line: get past line 255 first. */
        if (c->p < c->end) {
            *c->p++ = 0xFFDF;
            *c->p++ = 0xFFFE;
        }
        c->past255 = TRUE;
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
} VblState;

static VblState vbl;
static struct Interrupt vbl_int;
static BOOL vbl_added;
static BYTE vbl_sig = -1;
static struct View *old_view;
static struct Screen *scr;
static struct Window *win;
static UWORD *blank_list; /* display_blank */

/* Vertical-blank server: alternate long and short frames and run the matching list.
 * With no View loaded graphics.library treats the display as non-interlaced and keeps
 * every frame long, so the field is driven here: the LOF bit written to VPOSW decides
 * the frame that has just started. Runs after the system's own servers. */
static ULONG vbl_code(register VblState *s __asm("a1"))
{
    UWORD v = CUSTOM->vposr;
    const UWORD *l;
    if (v & 0x8000)
        s->seen_lof++;
    s->field ^= 1;
    CUSTOM->vposw = (UWORD)((v & 0x7FFF) | (s->field ? 0x8000 : 0));
    l = s->field ? s->lof : s->shf;
    s->frames++;
    if (l) {
        CUSTOM->cop1lc = (ULONG)l;
        CUSTOM->copjmp1 = 0;
    }
    Signal(s->task, s->sigmask);
    return 0; /* Z set: let the other servers run */
}

BOOL display_open(void)
{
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

void display_show(const UWORD *lof, const UWORD *shf)
{
    Disable();
    vbl.lof = lof;
    vbl.shf = shf;
    Enable();
}

void display_palette(const UBYTE *rgb)
{
    int bank, i;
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
}

ULONG display_wait_frame(void)
{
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
