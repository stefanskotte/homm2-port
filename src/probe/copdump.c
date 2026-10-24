/* Dumps the copper list graphics.library builds for the game's screen mode, so the
 * engine's own copper list can start from the same DIW/DDF/FMODE/BPLCON values.
 * "copdump <file> dblpal": the DblPAL 640x480 mode instead, with its MonitorSpec (the
 * programmable beam values; the DblPAL monitor driver must be loaded); "... dblpal hold [left]":
 * then a frame at the screen's edges for a screenshot, the screen at SA_Left left. */
#include <exec/types.h>
#include <graphics/copper.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <stdlib.h>

extern struct GfxBase *GfxBase;

static void dump(BPTR fh, const char *name, struct cprlist *c)
{
    UWORD *p;
    LONG i;
    FPrintf(fh, "%s (%ld words)\n", (ULONG)name, c ? (LONG)c->MaxCount : 0);
    if (!c)
        return;
    p = c->start;
    for (i = 0; i < 8000; i += 2) {
        FPrintf(fh, "%04lx %04lx\n", (ULONG)p[i], (ULONG)p[i + 1]);
        if (p[i] == 0xFFFF && p[i + 1] == 0xFFFE)
            break;
    }
}

static void asi(BPTR fh, const char *name, struct AnalogSignalInterval *a)
{
    FPrintf(fh, "%s %04lx %04lx\n", (ULONG)name, (ULONG)a->asi_Start, (ULONG)a->asi_Stop);
}

int main(int argc, char **argv)
{
    struct Screen *s;
    BOOL dbl = argc > 2;
    ULONG id = dbl ? DBLPALHIRESFF_KEY : PAL_MONITOR_ID | HIRESLACE_KEY;
    BPTR fh = Open(argc > 1 ? argv[1] : "copdump.txt", MODE_NEWFILE);
    if (!fh)
        return 20;
    FPrintf(fh, "mode %08lx available %08lx\n", id, ModeNotAvailable(id));
    if (dbl) {
        struct MonitorInfo mi;
        if (GetDisplayInfoData(NULL, (UBYTE *)&mi, sizeof mi, DTAG_MNTR, id) && mi.Mspc) {
            struct MonitorSpec *m = mi.Mspc;
            FPrintf(fh, "flags %04lx rows %ld clocks %ld denisemax %ld beamcon0 %04lx minrow %ld denisemin %ld\n",
                    (ULONG)m->ms_Flags, (LONG)m->total_rows, (LONG)m->total_colorclocks, (LONG)m->DeniseMaxDisplayColumn,
                    (ULONG)m->BeamCon0, (LONG)m->min_row, (LONG)m->DeniseMinDisplayColumn);
            FPrintf(fh, "ratio %ld %ld offset %ld %ld legal %ld %ld %ld %ld\n", m->ratioh, m->ratiov, (LONG)m->ms_xoffset,
                    (LONG)m->ms_yoffset, (LONG)m->ms_LegalView.MinX, (LONG)m->ms_LegalView.MinY, (LONG)m->ms_LegalView.MaxX,
                    (LONG)m->ms_LegalView.MaxY);
            FPrintf(fh, "info rows %ld clocks %ld minrow %ld viewpos %ld %ld res %ld %ld\n", (LONG)mi.TotalRows,
                    (LONG)mi.TotalColorClocks, (LONG)mi.MinRow, (LONG)mi.ViewPosition.x, (LONG)mi.ViewPosition.y,
                    (LONG)mi.ViewResolution.x, (LONG)mi.ViewResolution.y);
            if (m->ms_Special) {
                asi(fh, "hblank", &m->ms_Special->hblank);
                asi(fh, "vblank", &m->ms_Special->vblank);
                asi(fh, "hsync", &m->ms_Special->hsync);
                asi(fh, "vsync", &m->ms_Special->vsync);
            }
        }
    }
    s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Left, argc > 4 ? atoi(argv[4]) : 0, SA_Width, 640, SA_Height, 480, SA_Depth, 8,
                       SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Exclusive, TRUE, TAG_END);
    if (s) {
        struct View *v;
        Delay(25);
        v = GfxBase->ActiView;
        FPrintf(fh, "planes %08lx %08lx bpr %ld view %ld,%ld modes %04lx\n", (ULONG)s->RastPort.BitMap->Planes[0],
                (ULONG)s->RastPort.BitMap->Planes[1], (LONG)s->RastPort.BitMap->BytesPerRow, (LONG)v->DxOffset,
                (LONG)v->DyOffset, (ULONG)v->Modes);
        dump(fh, "LOF", v->LOFCprList);
        dump(fh, "SHF", v->SHFCprList);
        if (argc > 3) { /* a frame of lines at the edges, for a screenshot (the geometry to match) */
            struct RastPort *rp = &s->RastPort;
            BPTR m;
            LONG t;
            SetRast(rp, 1);
            SetAPen(rp, 2);
            Move(rp, 0, 0), Draw(rp, 639, 0), Draw(rp, 639, 479), Draw(rp, 0, 479), Draw(rp, 0, 0);
            SetAPen(rp, 3);
            Move(rp, 1, 1), Draw(rp, 638, 1), Draw(rp, 638, 478), Draw(rp, 1, 478), Draw(rp, 1, 1);
            RectFill(rp, 64, 64, 127, 127);
            m = Open("HOMM2:out/shot.os", MODE_NEWFILE);
            FPuts(m, "1");
            Close(m);
            for (t = 0; t < 300 && !(m = Lock("HOMM2:out/taken.os", ACCESS_READ)); t++)
                Delay(5);
            if (m)
                UnLock(m);
        }
        CloseScreen(s);
    } else
        FPrintf(fh, "no screen\n");
    Close(fh);
    return 0;
}
