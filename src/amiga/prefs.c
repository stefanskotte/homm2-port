/* HoMM2-Prefs: the game's screen mode, chosen with the system's screen mode requester (ASL) and
 * written to the settings (PROGDIR:settings.txt, settings.h), in the game's drawer next to it.
 *
 * The requester lists the modes of the versions installed in the drawer: the AGA version's PAL
 * interlaced and DblPAL (Heroes2.game, data), the RTG version's graphics card modes with 256
 * colours and at least 640 x 480 (Heroes2-RTG.game, data-rtg; rtgmode.h), as the card's driver
 * names them, the user's own modes too. The mode chosen also chooses the version the launcher
 * starts: [amiga] display = aga with screen = aga | dblpal, or display = rtg with rtg_mode. The
 * game takes it at its next start.
 *
 * usage: HoMM2-Prefs [AUTO/S] [SETTINGS/K]
 *   AUTO      back to the automatic choice (RTG when installed, the smallest such mode), no requester
 *   SETTINGS  another settings file (tests) */
#include <dos/dos.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/modeid.h>
#include <libraries/asl.h>
#include <utility/hooks.h>
#include <workbench/startup.h>
#include <proto/asl.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>

#include "../common/version.h"
#include "rtgmode.h"
#include "settings.h"

H2_VERSTAG("HoMM2-Prefs");

struct Library *AslBase;
static BOOL has_aga, has_rtg;

#define AGA_PAL (PAL_MONITOR_ID | HIRESLACE_KEY)
#define AGA_DBLPAL DBLPALHIRESFF_KEY

/* settings.c's file access (the game's gamefiles.c brings the whole game with it) */
BOOL gf_exists(const char *path)
{
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    if (l)
        UnLock(l);
    return l != 0;
}

UBYTE *gf_read(const char *path, ULONG *len)
{
    BPTR fh = Open((STRPTR)path, MODE_OLDFILE);
    UBYTE *buf = NULL;
    LONG size;
    if (!fh)
        return NULL;
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    if (size >= 0 && (buf = AllocVec((ULONG)size + 1, MEMF_ANY)) && Read(fh, buf, size) != size) {
        FreeVec(buf);
        buf = NULL;
    }
    Close(fh);
    *len = (ULONG)(size > 0 ? size : 0);
    return buf;
}

/* ASLSM_FilterFunc: the modes the game can use. */
static ULONG filter(register struct Hook *h __asm("a0"), register ULONG id __asm("a1"), register APTR req __asm("a2"))
{
    (void)h, (void)req;
    if (has_rtg && rtg_mode_ok(id, NULL, NULL))
        return TRUE;
    return has_aga && (id == AGA_PAL || (id == AGA_DBLPAL && !ModeNotAvailable(AGA_DBLPAL)));
}

static void mode_name(ULONG id, char *out, int n)
{
    struct NameInfo ni;
    if (GetDisplayInfoData(NULL, (UBYTE *)&ni, sizeof ni, DTAG_NAME, id)) {
        int i;
        for (i = 0; i < n - 1 && ni.Name[i]; i++)
            out[i] = (char)ni.Name[i];
        out[i] = 0;
    } else
        out[0] = 0;
}

int main(void)
{
    LONG args[2] = { 0, 0 };
    struct RDArgs *rda = NULL;
    struct ScreenModeRequester *sm;
    struct Hook hook;
    const char *file = SETTINGS_FILE;
    ULONG current;
    char name[64];
    BOOL from_cli = ((struct Process *)FindTask(NULL))->pr_CLI != 0;
    int rc = RETURN_OK;

    if (from_cli) {
        if (!(rda = ReadArgs((STRPTR) "AUTO/S,SETTINGS/K", args, NULL))) {
            PrintFault(IoErr(), (STRPTR) "HoMM2-Prefs");
            return RETURN_FAIL;
        }
        if (args[1])
            file = (const char *)args[1];
    }
    /* the versions in the drawer (an RTG-only install of before: data/RTG, its game as Heroes2.game) */
    has_rtg = (gf_exists("PROGDIR:Heroes2-RTG.game") && gf_exists("PROGDIR:data-rtg/pal.bin")) || gf_exists("PROGDIR:data/RTG");
    has_aga = gf_exists("PROGDIR:Heroes2.game") && gf_exists("PROGDIR:data/pal.bin") && !gf_exists("PROGDIR:data/RTG");
    settings_load(file);
    if (args[0]) {
        settings_set_rtg_mode(RTG_MODE_AUTO);
        settings_set(SET_DISPLAY, DISPLAY_AUTO);
        rc = settings_save() ? RETURN_OK : RETURN_ERROR;
        if (from_cli)
            PutStr(rc == RETURN_OK ? "HoMM2-Prefs: the version and the screen mode are chosen automatically again\n"
                                   : "HoMM2-Prefs: cannot write the settings\n");
        FreeArgs(rda);
        return rc;
    }
    if (!(AslBase = OpenLibrary((STRPTR) "asl.library", 38))) {
        if (from_cli)
            PutStr("HoMM2-Prefs: needs asl.library 38\n");
        FreeArgs(rda);
        return RETURN_FAIL;
    }
    current = settings_get(SET_SCREEN) == SCREEN_DBLPAL ? AGA_DBLPAL : AGA_PAL;
    if (has_rtg && (!has_aga || settings_get(SET_DISPLAY) != DISPLAY_AGA) && rtg_mode_pick(settings_rtg_mode()) != INVALID_ID)
        current = rtg_mode_pick(settings_rtg_mode());
    hook.h_Entry = (ULONG (*)())filter;
    hook.h_SubEntry = NULL;
    hook.h_Data = NULL;
    sm = (struct ScreenModeRequester *)AllocAslRequestTags(ASL_ScreenModeRequest,
        ASLSM_TitleText, (ULONG) "Heroes II screen mode",
        ASLSM_PositiveText, (ULONG) "Save", ASLSM_NegativeText, (ULONG) "Cancel",
        ASLSM_InitialDisplayID, current != INVALID_ID ? current : 0, ASLSM_FilterFunc, (ULONG)&hook,
        ASLSM_MinWidth, RTG_MIN_W, ASLSM_DoWidth, FALSE, ASLSM_DoHeight, FALSE,
        ASLSM_DoDepth, FALSE, ASLSM_DoOverscanType, FALSE, ASLSM_DoAutoScroll, FALSE, TAG_END);
    if (!sm)
        rc = RETURN_FAIL;
    else if (AslRequestTags(sm, TAG_END)) {
        ULONG id = sm->sm_DisplayID;
        mode_name(id, name, sizeof name);
        if (id == AGA_PAL || id == AGA_DBLPAL) { /* the AGA version */
            settings_set(SET_SCREEN, id == AGA_DBLPAL ? SCREEN_DBLPAL : SCREEN_AGA);
            settings_set(SET_DISPLAY, DISPLAY_AGA);
        } else {
            settings_set_rtg_mode(id);
            settings_set(SET_DISPLAY, DISPLAY_RTG);
        }
        if (!settings_save())
            rc = RETURN_ERROR;
        if (from_cli)
            Printf(rc == RETURN_OK ? "HoMM2-Prefs: screen mode $%08lx (%s) saved\n" : "HoMM2-Prefs: cannot write the settings\n",
                   id, (ULONG)name);
    }
    if (sm)
        FreeAslRequest(sm);
    CloseLibrary(AslBase);
    FreeArgs(rda);
    return rc;
}
