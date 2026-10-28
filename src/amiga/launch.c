/* Heroes2: the program the user starts. It is small, so it is on the screen at once: it shows
 * the game's loading picture (data/loading.bin, written at installation by the game itself
 * from the user's art: the message box "Loading... please wait." over black, in the game's
 * palette, data/pal.bin) on a 640x480x8 screen of the same mode as the game's display (PAL
 * interlaced, or DblPAL as settings.txt asks), then
 * loads the game (Heroes2.game, ~0.6 MB) and runs it in this process with its arguments and
 * a 64 KB stack (RunCommand; from Workbench in a CLI process of its own). The game signals the public port HoMM2.loading once its own
 * display shows the same picture; the launcher's screen closes then, so the hand-over shows
 * no change. The screen belongs to a little process of its own, since RunCommand does not
 * return before the game ends.
 *
 * Timings: the E-clock at the start goes to the global variable HOMM2T0 (the game prints its
 * startup relative to it); the launcher prints its own. HOMM2LAUNCHSHOT=<label> asks the test
 * rig (emu/run.sh) for a screenshot of the launcher's screen. settings.txt's "log = on" sends the
 * launcher's and the game's output to PROGDIR:log.txt. */
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/var.h>
#include <exec/memory.h>
#include <graphics/displayinfo.h>
#include <graphics/gfx.h>
#include <graphics/modeid.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/timer.h>
#include <string.h>
#include "../common/version.h"

H2_VERSTAG("Heroes2");

#define LAUNCH_PORT "HoMM2.loading"
#define GAME "PROGDIR:Heroes2.game"
#define GAME_STACK 65536

unsigned long __stack = 16384;
char *__stdiowin = "NIL:"; /* libnix's window for a Workbench start: none (the output goes to the log or nowhere) */

struct Device *TimerBase;
static struct MsgPort *timer_port;
static struct TimeRequest *timer_req;
static ULONG eclock_hz, t0;

static struct Task *main_task;
static BYTE game_sig = -1;
static volatile LONG game_rc;
static BYTE done_sig = -1;
static volatile BOOL up, closed, failed;
static volatile ULONG t_up, t_closed, t_proc, t_open, t_drawn, t_rgb, t_win;
static UBYTE pal[768];
static UBYTE *pic;
static ULONG pic_len;
static UWORD *blank_pointer;
static ULONG mode_id = PAL_MONITOR_ID | HIRESLACE_KEY;
static BOOL rtg; /* an RTG install (loading.bin is "H2LC", chunky): a graphics card's screen */

static ULONG now(void)
{
    struct EClockVal ev;
    if (!TimerBase)
        return 0;
    ReadEClock(&ev);
    return ev.ev_lo;
}

static ULONG ms_since(ULONG t) { return eclock_hz ? (ULONG)((unsigned long long)(now() - t) * 1000ULL / eclock_hz) : 0; }

static UBYTE *read_file(const char *path, ULONG *len, ULONG flags)
{
    BPTR fh = Open(path, MODE_OLDFILE);
    UBYTE *buf = NULL;
    LONG size;
    if (!fh)
        return NULL;
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    if (size > 0 && (buf = AllocVec(size, flags)) && Read(fh, buf, size) != size) {
        FreeVec(buf);
        buf = NULL;
    }
    Close(fh);
    *len = (ULONG)size;
    return buf;
}

/* loading.bin into the screen: "H2LD", u16 x, y, w, h, 8 planes of w / 8 x h bytes, straight
 * into the screen's planes (row y of plane p at Planes[p] + y * BytesPerRow, interleaved or
 * not). */
static void draw_picture(struct Screen *s)
{
    struct BitMap *bm = s->RastPort.BitMap;
    UWORD x, y, w, h, bpr, row;
    int p;
    if (rtg && pic && pic_len >= 12 && !memcmp(pic, "H2LC", 4)) { /* chunky, w bytes a row */
        x = (UWORD)(pic[4] << 8 | pic[5]), y = (UWORD)(pic[6] << 8 | pic[7]);
        w = (UWORD)(pic[8] << 8 | pic[9]), h = (UWORD)(pic[10] << 8 | pic[11]);
        if (pic_len >= 12 + (ULONG)w * h && x + w <= 640 && y + h <= 480 && w && h)
            WriteChunkyPixels(&s->RastPort, x, y, x + w - 1, y + h - 1, pic + 12, w);
        return;
    }
    if (!pic || pic_len < 12 || memcmp(pic, "H2LD", 4) || bm->Depth < 8)
        return;
    x = (UWORD)(pic[4] << 8 | pic[5]), y = (UWORD)(pic[6] << 8 | pic[7]);
    w = (UWORD)(pic[8] << 8 | pic[9]), h = (UWORD)(pic[10] << 8 | pic[11]);
    bpr = (UWORD)(w / 8);
    if (pic_len < 12 + 8UL * bpr * h || (x & 7) || x + w > 640 || y + h > 480)
        return;
    for (p = 0; p < 8; p++)
        for (row = 0; row < h; row++)
            CopyMem(pic + 12 + ((ULONG)p * h + row) * bpr, (UBYTE *)bm->Planes[p] + (ULONG)(y + row) * bm->BytesPerRow + x / 8, bpr);
}

/* A value of settings.txt's (the last "key = value" line of that key, any section), or NULL. */
static const UBYTE *setting(const UBYTE *f, ULONG len, const char *key)
{
    ULONG i, n = (ULONG)strlen(key);
    const UBYTE *v = NULL;
    for (i = 0; f && i + n < len; i++)
        if ((i == 0 || f[i - 1] == '\n') && !memcmp(f + i, key, n) && (f[i + n] == ' ' || f[i + n] == '\t' || f[i + n] == '=')) {
            ULONG k = i + n;
            while (k < len && (f[k] == ' ' || f[k] == '\t' || f[k] == '='))
                k++;
            if (k < len)
                v = f + k;
        }
    return v;
}

/* An RTG install: the graphics card's mode the game takes (rtgdisplay.c find_mode: HOMM2RTGMODE,
 * else the smallest RTG mode of at least 640 x 480 with 256 colours). */
static ULONG rtg_mode(void)
{
    ULONG id = INVALID_ID, best = INVALID_ID, best_area = 0xFFFFFFFFUL;
    char v[16];
    if (GetVar((STRPTR) "HOMM2RTGMODE", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0) {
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

/* The game's display mode: DblPAL when settings.txt's "screen = dblpal" (or HOMM2SCREEN=dblpal)
 * asks for it and the OS has the monitor, as the game decides (display.h display_select); an RTG
 * install's (loading.bin "H2LC") the card's. */
static void pick_mode(const UBYTE *set, ULONG set_len)
{
    char v[8];
    const UBYTE *s;
    BOOL dbl = FALSE;
    if (pic && pic_len >= 4 && !memcmp(pic, "H2LC", 4)) {
        ULONG m = rtg_mode();
        if (m != INVALID_ID) {
            mode_id = m;
            rtg = TRUE;
        }
        return;
    }
    if (GetVar((STRPTR) "HOMM2SCREEN", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) > 0)
        dbl = (v[0] | 0x20) == 'd';
    else if ((s = setting(set, set_len, "screen")))
        dbl = (*s | 0x20) == 'd';
    if (dbl && !ModeNotAvailable(DBLPALHIRESFF_KEY))
        mode_id = DBLPALHIRESFF_KEY;
}

/* settings.txt's "log = on": the launcher's and the game's output goes to PROGDIR:log.txt (the
 * one before is kept as log-old.txt), with the machine at the top, for reports from real
 * Amigas. Returns the file, or 0. */
static BPTR open_log(const UBYTE *set, ULONG set_len)
{
    const UBYTE *s = setting(set, set_len, "log");
    struct ExecBase *eb = SysBase;
    BPTR f;
    UWORD a = eb->AttnFlags;
    if (!s || (s[0] | 0x20) != 'o' || (s[1] | 0x20) != 'n')
        return 0;
    DeleteFile((STRPTR) "PROGDIR:log-old.txt");
    Rename((STRPTR) "PROGDIR:log.txt", (STRPTR) "PROGDIR:log-old.txt");
    if (!(f = Open((STRPTR) "PROGDIR:log.txt", MODE_NEWFILE)))
        return 0;
    ChangeMode(CHANGE_FH, f, SHARED_LOCK); /* readable while the game runs */
    FPrintf(f, "%s\nKickstart %ld.%ld, exec %ld.%ld; CPU 680%s0%s%s; chip %ld KB, fast %ld KB free; %s\n",
            (ULONG)(h2_verstag + 6), (ULONG)eb->LibNode.lib_Version, (ULONG)eb->SoftVer, (ULONG)eb->LibNode.lib_Version,
            (ULONG)eb->LibNode.lib_Revision,
            (ULONG)(a & 0x80 ? "6" : a & AFF_68040 ? "4" : a & AFF_68030 ? "3" : a & AFF_68020 ? "2" : a & AFF_68010 ? "1" : "0"),
            (ULONG)(a & (AFF_68881 | AFF_68882 | AFF_FPU40) ? " with FPU" : ""), (ULONG)(a & AFF_68040 && !(a & AFF_FPU40) ? " (no FPU)" : ""),
            AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_FAST) / 1024,
            (ULONG)(rtg ? "RTG" : mode_id == DBLPALHIRESFF_KEY ? "DblPAL" : "PAL interlaced"));
    Flush(f);
    return f;
}

/* The screen's process: open it, show the picture, wait for the game's signal (or Ctrl-C from
 * the launcher when the game ended without one), close it. */
static void screen_proc(void)
{
    struct MsgPort *port = CreateMsgPort();
    struct Screen *s = NULL;
    struct Window *w = NULL;
    static ULONG colours[1 + 256 * 3 + 1];
    int i;
    t_proc = now();
    if (port) {
        port->mp_Node.ln_Name = (char *)LAUNCH_PORT;
        port->mp_Node.ln_Pri = 0;
        AddPort(port);
    }
    /* The game's display mode: PAL hires interlaced (or DblPAL) 640 x 480, 8 planes (display.h;
     * DblPAL's window starts 24 pixels right of the OS's default). Opened behind, drawn, then
     * brought to the front: it appears complete. */
    s = OpenScreenTags(NULL, SA_DisplayID, mode_id, SA_Left, mode_id == DBLPALHIRESFF_KEY ? 24 : 0, SA_Width, 640, SA_Height, 480, SA_Depth, 8,
                       SA_Behind, TRUE, SA_Quiet, TRUE, SA_ShowTitle, FALSE, SA_Type, CUSTOMSCREEN, SA_Exclusive, TRUE,
                       SA_Draggable, FALSE, TAG_END);
    t_open = now();
    if (s) {
        colours[0] = 256UL << 16;
        for (i = 0; i < 768; i++)
            colours[1 + i] = (ULONG)pal[i] * 0x01010101UL;
        colours[1 + 768] = 0;
        LoadRGB32(&s->ViewPort, colours);
        t_rgb = now();
        /* a one-pixel window, active, with an empty pointer: the loading screen shows none (a
         * backdrop window over the whole 8-plane screen takes 0.4 s to open) */
        w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 0, WA_Top, 0, WA_Width, 1, WA_Height, 1,
                           WA_Borderless, TRUE, WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_NoCareRefresh, TRUE,
                           WA_SimpleRefresh, TRUE, TAG_END);
        if (w && blank_pointer)
            SetPointer(w, blank_pointer, 1, 16, 0, 0);
        t_win = now();
        draw_picture(s);
        t_drawn = now();
        ScreenToFront(s);
    }
    t_up = now();
    up = TRUE;
    failed = !s || !port;
    Signal(main_task, 1UL << done_sig);
    if (s && port)
        Wait((1UL << port->mp_SigBit) | SIGBREAKF_CTRL_C);
    t_closed = now();
    if (w)
        CloseWindow(w);
    if (s)
        CloseScreen(s);
    if (port) {
        RemPort(port);
        DeleteMsgPort(port);
    }
    Forbid(); /* the launcher may unload this code only once this process is gone */
    closed = TRUE;
    Signal(main_task, 1UL << done_sig);
}

/* The test rig's screenshot (emu/run.sh: HOMM2:out/shot.<label>, then taken.<label>). */
static void rig_shot(void)
{
    char label[32], path[64];
    BPTR fh;
    int t;
    if (GetVar((STRPTR) "HOMM2LAUNCHSHOT", (STRPTR)label, sizeof label, 0) <= 0)
        return;
    strcpy(path, "HOMM2:out/shot.");
    strcat(path, label);
    if (!(fh = Open(path, MODE_NEWFILE)))
        return;
    FPuts(fh, "0.5");
    Close(fh);
    strcpy(path, "HOMM2:out/taken.");
    strcat(path, label);
    for (t = 0; t < 400; t++) {
        BPTR l = Lock(path, ACCESS_READ);
        if (l) {
            UnLock(l);
            break;
        }
        Delay(5);
    }
}

/* The game's process when the launcher came from Workbench: its own, with a CLI (the game's
 * startup code would otherwise wait for a Workbench message that RunCommand never sends), the
 * launcher's output and no input. DOS calls this as it ends. */
static void game_ended(register LONG rc __asm("d0"))
{
    game_rc = rc;
    Signal(main_task, 1UL << game_sig);
}

static LONG run_game(BPTR seg, STRPTR args)
{
    BPTR in;
    if (((struct Process *)FindTask(NULL))->pr_CLI)
        return RunCommand(seg, GAME_STACK, args, (LONG)strlen((char *)args));
    if ((game_sig = AllocSignal(-1)) < 0 || !(in = Open((STRPTR) "NIL:", MODE_OLDFILE)))
        return RETURN_FAIL;
    if (!CreateNewProcTags(NP_Seglist, (ULONG)seg, NP_FreeSeglist, FALSE, NP_Cli, TRUE, NP_StackSize, GAME_STACK,
                           NP_Name, (ULONG) "Heroes2.game", NP_Arguments, (ULONG) "\n", NP_Input, (ULONG)in,
                           NP_CloseInput, TRUE, NP_Output, (ULONG)Output(), NP_CloseOutput, FALSE,
                           NP_HomeDir, (ULONG)DupLock(GetProgramDir()), NP_CurrentDir, (ULONG)DupLock(GetProgramDir()),
                           NP_ExitCode, (ULONG)game_ended, TAG_END)) {
        Close(in);
        return RETURN_FAIL;
    }
    Wait(1UL << game_sig);
    FreeSignal(game_sig);
    return game_rc;
}

int main(void)
{
    struct Process *proc = NULL;
    BPTR seg;
    LONG rc = RETURN_FAIL;
    ULONG len, t_seg, ms_seg;
    UBYTE *p;
    char v[16];
    STRPTR args = GetArgStr();
    UBYTE *set;
    ULONG set_len = 0;
    BPTR log, old_out = 0;

    timer_port = CreateMsgPort();
    if (timer_port && (timer_req = (struct TimeRequest *)CreateIORequest(timer_port, sizeof(struct TimeRequest))) &&
        !OpenDevice(TIMERNAME, UNIT_ECLOCK, (struct IORequest *)timer_req, 0)) {
        struct EClockVal ev;
        TimerBase = timer_req->tr_node.io_Device;
        eclock_hz = ReadEClock(&ev);
        t0 = ev.ev_lo;
    }
    {
        ULONG n = t0, k = 0;
        char t[12];
        do
            t[k++] = (char)('0' + n % 10);
        while ((n /= 10) && k < 11);
        for (len = 0; k; len++)
            v[len] = t[--k];
        v[len] = 0;
        SetVar((STRPTR) "HOMM2T0", (STRPTR)v, -1, GVF_GLOBAL_ONLY);
    }
    if ((p = read_file("PROGDIR:data/pal.bin", &len, MEMF_ANY))) {
        if (len == 768)
            CopyMem(p, pal, 768);
        FreeVec(p);
    }
    pic = read_file("PROGDIR:data/loading.bin", &pic_len, MEMF_ANY);
    set = read_file("PROGDIR:settings.txt", &set_len, MEMF_ANY);
    pick_mode(set, set_len);
    if ((log = open_log(set, set_len)))
        old_out = SelectOutput(log);
    FreeVec(set);
    blank_pointer = AllocVec(16, MEMF_CHIP | MEMF_CLEAR);
    Printf("launcher: files read %ld ms after the start\n", ms_since(t0));
    main_task = FindTask(NULL);
    if ((done_sig = AllocSignal(-1)) >= 0 &&
        (proc = CreateNewProcTags(NP_Entry, (ULONG)screen_proc, NP_Name, (ULONG) "HoMM2 loading screen", NP_StackSize, 8192,
                                  NP_Priority, 1, TAG_END))) {
        while (!up)
            Wait(1UL << done_sig);
        Printf("launcher: the loading screen up %ld ms after the start%s (its process started at %ld ms, screen open "
               "%ld ms, colours %ld ms, window %ld ms, drawn %ld ms)\n", ms_since(t0), (ULONG)(failed ? " (failed: the game's own comes later)" : ""),
               (ULONG)((unsigned long long)(t_proc - t0) * 1000ULL / eclock_hz), (ULONG)((unsigned long long)(t_open - t0) * 1000ULL / eclock_hz),
               (ULONG)((unsigned long long)(t_rgb - t0) * 1000ULL / eclock_hz), (ULONG)((unsigned long long)(t_win - t0) * 1000ULL / eclock_hz),
               (ULONG)((unsigned long long)(t_drawn - t0) * 1000ULL / eclock_hz));
        rig_shot();
    }
    t_seg = now();
    seg = LoadSeg(GAME);
    ms_seg = ms_since(t_seg);
    if (seg) {
        Printf("launcher: %s loaded in %ld ms, %ld ms after the start\n", (ULONG)GAME, ms_seg, ms_since(t0));
        Flush(Output());
        rc = run_game(seg, args);
        UnLoadSeg(seg);
    } else
        Printf("launcher: cannot load %s\n", (ULONG)GAME);
    if (proc) {
        Forbid();
        if (!closed)
            Signal(&proc->pr_Task, SIGBREAKF_CTRL_C); /* the game ended without its signal */
        Permit();
        while (!closed)
            Wait(1UL << done_sig);
        if (t_closed && eclock_hz)
            Printf("launcher: its screen was closed %ld ms after the start\n",
                   (ULONG)((unsigned long long)(t_closed - t0) * 1000ULL / eclock_hz));
    }
    if (done_sig >= 0)
        FreeSignal(done_sig);
    FreeVec(blank_pointer);
    FreeVec(pic);
    DeleteVar((STRPTR) "HOMM2T0", GVF_GLOBAL_ONLY);
    if (log) {
        Printf("launcher: the game ended (%ld)\n", rc);
        Flush(log);
        SelectOutput(old_out);
        Close(log);
    }
    if (TimerBase)
        CloseDevice((struct IORequest *)timer_req);
    if (timer_req)
        DeleteIORequest((struct IORequest *)timer_req);
    if (timer_port)
        DeleteMsgPort(timer_port);
    return (int)rc;
}
