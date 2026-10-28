/* rtgprobe -- the RTG display back end's first test: lists the display database's RTG
 * modes, opens a 640x480x8 screen on the best one, loads a palette with LoadRGB32 and times
 * full-screen and strip writes from a chunky buffer in fast RAM with WriteChunkyPixels.
 *
 * usage: rtgprobe [SHOT/S]   (SHOT: asks the test rig for a screenshot and waits for it) */
#include <devices/timer.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include <string.h>

struct Device *TimerBase;
static struct TimeRequest tr;

static ULONG now(void)
{
    struct EClockVal e;
    ReadEClock(&e);
    return e.ev_lo;
}

/* The best RTG mode of at least 640 x 480 with 8 bits, INVALID_ID if none; logs them all. */
static ULONG find_mode(void)
{
    ULONG id = INVALID_ID, best = INVALID_ID, best_area = 0xFFFFFFFFUL;
    while ((id = NextDisplayInfo(id)) != INVALID_ID) {
        struct DisplayInfo di;
        struct DimensionInfo dim;
        struct NameInfo name;
        ULONG w, h, area;
        DisplayInfoHandle hd = FindDisplayInfo(id);
        if (!hd || !GetDisplayInfoData(hd, (UBYTE *)&di, sizeof di, DTAG_DISP, 0) ||
            !GetDisplayInfoData(hd, (UBYTE *)&dim, sizeof dim, DTAG_DIMS, 0))
            continue;
        if (!GetDisplayInfoData(hd, (UBYTE *)&name, sizeof name, DTAG_NAME, 0))
            strcpy((char *)name.Name, "?");
        w = dim.Nominal.MaxX - dim.Nominal.MinX + 1;
        h = dim.Nominal.MaxY - dim.Nominal.MinY + 1;
        if (id < 0x00100000UL) /* the chipset's monitors (P96 does not set DIPF_IS_FOREIGN) */
            continue;
        Printf("mode %08lx %4ld x %4ld depth %ld: %s\n", id, w, h, (ULONG)dim.MaxDepth, (ULONG)name.Name);
        area = w * h;
        if (w >= 640 && h >= 480 && dim.MaxDepth >= 8 && area < best_area)
            best = id, best_area = area;
    }
    return best;
}

int main(void)
{
    LONG args[1] = { 0 };
    struct RDArgs *rda = ReadArgs("SHOT/S", args, NULL);
    struct Screen *scr;
    UBYTE *buf;
    static ULONG pal[2 + 256 * 3];
    ULONG mode, t0, us, k, x, y, ticks;
    if (!rda) {
        PrintFault(IoErr(), "rtgprobe");
        return 20;
    }
    if (OpenDevice((STRPTR)TIMERNAME, UNIT_ECLOCK, (struct IORequest *)&tr, 0))
        return 20;
    TimerBase = tr.tr_node.io_Device;
    {
        struct EClockVal e;
        ticks = ReadEClock(&e);
    }
    mode = find_mode();
    if (mode == INVALID_ID) {
        Printf("rtgprobe: no RTG mode of 640 x 480 x 8\n");
        return 10;
    }
    Printf("rtgprobe: using mode %08lx\n", mode);
    scr = OpenScreenTags(NULL, SA_DisplayID, mode, SA_Width, 640, SA_Height, 480, SA_Depth, 8, SA_Quiet, TRUE,
                         SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Exclusive, TRUE, SA_Draggable, FALSE, TAG_END);
    if (!scr) {
        Printf("rtgprobe: OpenScreen failed\n");
        return 10;
    }
    Printf("rtgprobe: screen %ld x %ld, bitmap depth %ld, flags %lx, bytes per row %ld\n", (ULONG)scr->Width,
           (ULONG)scr->Height, GetBitMapAttr(scr->RastPort.BitMap, BMA_DEPTH),
           GetBitMapAttr(scr->RastPort.BitMap, BMA_FLAGS), (ULONG)scr->RastPort.BitMap->BytesPerRow);
    pal[0] = 256UL << 16;
    for (k = 0; k < 256; k++) {
        pal[1 + k * 3] = (k & 0xE0) * 0x01010101UL | 0x1F1F1F1FUL * ((k & 0xE0) != 0);
        pal[2 + k * 3] = ((k & 0x1C) << 3) * 0x01010101UL;
        pal[3 + k * 3] = ((k & 3) << 6) * 0x01010101UL;
    }
    pal[1 + 256 * 3] = 0;
    LoadRGB32(&scr->ViewPort, pal);
    if (!(buf = AllocVec(640 * 480, MEMF_ANY))) {
        CloseScreen(scr);
        return 10;
    }
    for (y = 0; y < 480; y++)
        for (x = 0; x < 640; x++)
            buf[y * 640 + x] = (UBYTE)((x >> 2) ^ (y >> 3));
    t0 = now();
    for (k = 0; k < 10; k++)
        WriteChunkyPixels(&scr->RastPort, 0, 0, 639, 479, buf, 640);
    us = (now() - t0) * 1000UL / (ticks / 1000UL) / 10;
    Printf("rtgprobe: WriteChunkyPixels 640 x 480: %ld us per screen\n", us);
    t0 = now();
    for (k = 0; k < 100; k++)
        WriteChunkyPixels(&scr->RastPort, 64, 100, 64 + 127, 100 + 63, buf + 100 * 640 + 64, 640);
    us = (now() - t0) * 1000UL / (ticks / 1000UL) / 100;
    Printf("rtgprobe: WriteChunkyPixels 128 x 64: %ld us each\n", us);
    t0 = now();
    for (k = 0; k < 10; k++)
        ScrollRaster(&scr->RastPort, 0, 32, 0, 0, 639, 479);
    us = (now() - t0) * 1000UL / (ticks / 1000UL) / 10;
    Printf("rtgprobe: ScrollRaster 640 x 480 by 32 rows: %ld us\n", us);
    WriteChunkyPixels(&scr->RastPort, 0, 0, 639, 479, buf, 640);
    if (args[0]) {
        BPTR f = Open("HOMM2:out/shot", MODE_NEWFILE);
        if (f) {
            FPuts(f, "1");
            Close(f);
        }
        for (k = 0; k < 15 * 50; k++) {
            BPTR l = Lock("HOMM2:out/shot-taken", ACCESS_READ);
            if (l) {
                UnLock(l);
                break;
            }
            WaitTOF();
        }
    }
    FreeVec(buf);
    CloseScreen(scr);
    CloseDevice((struct IORequest *)&tr);
    FreeArgs(rda);
    return 0;
}
