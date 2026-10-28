/* The RTG build's screen mode, as the game (rtgdisplay.c), the launcher (launch.c) and HoMM2-Prefs
 * (prefs.c) choose it: a graphics card's mode (outside the chipset's monitors: P96 does not set
 * DIPF_IS_FOREIGN) with 256 colours and at least 640 x 480; HOMM2RTGMODE (hex) first, then the
 * settings' rtg_mode (HoMM2-Prefs), then the smallest such mode. A bigger mode shows the game's
 * 640 x 480 in its middle. */
#ifndef H2_RTGMODE_H
#define H2_RTGMODE_H

#include <dos/var.h>
#include <graphics/displayinfo.h>
#include <proto/dos.h>
#include <proto/graphics.h>

#define RTG_MIN_W 640
#define RTG_MIN_H 480

/* Is id such a mode? Its size in *w, *h (may be NULL). */
static inline BOOL rtg_mode_ok(ULONG id, UWORD *w, UWORD *h)
{
    struct DimensionInfo dim;
    DisplayInfoHandle hd;
    ULONG mw, mh;
    if (id == INVALID_ID || id < 0x00100000UL || ModeNotAvailable(id) || !(hd = FindDisplayInfo(id)) ||
        !GetDisplayInfoData(hd, (UBYTE *)&dim, sizeof dim, DTAG_DIMS, 0))
        return FALSE;
    mw = dim.Nominal.MaxX - dim.Nominal.MinX + 1;
    mh = dim.Nominal.MaxY - dim.Nominal.MinY + 1;
    if (mw < RTG_MIN_W || mh < RTG_MIN_H || dim.MaxDepth != 8)
        return FALSE;
    if (w)
        *w = (UWORD)mw;
    if (h)
        *h = (UWORD)mh;
    return TRUE;
}

/* The mode to use: HOMM2RTGMODE, else wanted (the settings'; INVALID_ID: none), else the
 * smallest; INVALID_ID if the machine has none. */
static inline ULONG rtg_mode_pick(ULONG wanted)
{
    ULONG id = INVALID_ID, best = INVALID_ID, best_area = 0xFFFFFFFFUL;
    char v[16];
    UWORD w, h;
    if (GetVar((STRPTR) "HOMM2RTGMODE", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0) {
        ULONG m = 0;
        const char *p = v;
        for (; *p; p++)
            m = m << 4 | (ULONG)(*p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10);
        if (rtg_mode_ok(m, NULL, NULL))
            return m;
    }
    if (rtg_mode_ok(wanted, NULL, NULL))
        return wanted;
    while ((id = NextDisplayInfo(id)) != INVALID_ID)
        if (rtg_mode_ok(id, &w, &h) && (ULONG)w * h < best_area)
            best = id, best_area = (ULONG)w * h;
    return best;
}

#endif
