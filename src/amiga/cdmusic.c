/* The game CD's music: copied to the hard disk and streamed to Paula, or played by the drive
 * (see cdmusic.h). */
#include "cdmusic.h"

#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <hardware/custom.h>
#include <hardware/intbits.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include <string.h>

#include "../common/h2ca.h"
#include "../conv/cdscsi.h"
#include "assets.h"

#define __OSCOMPAT
#include "../../third_party/ptplayer/ptplayer.h"

#define CUSTOM_BASE ((struct Custom *)0xDFF000)
#define RING 8192UL /* frames (bytes) per channel ring: 0.37 s */
#define GUARD 1024UL /* the ring is filled to this short of a full turn ahead of the estimate:
                      * ptplayer starts the loop at its next tick (up to 20 ms = 441 frames late) */
#define NSLOT 24    /* FIFO blocks: 24 x 2048 frames = 2.2 s */
#define PREFILL 4   /* blocks read before a track starts */
#define MAX_READ 8  /* blocks per Read() */

extern struct ExecBase *SysBase;
extern struct Device *TimerBase;

static CdmStats st;
static char cda_dir[256];
static ULONG have[2]; /* tracks 0..63 with a file */

/* ---------------------------------------------------------------- the reader process */

enum { RQ_NONE, RQ_OPEN, RQ_STOP, RQ_QUIT };

static struct Task *main_task;
static struct Process *proc;
static BYTE ack_sig = -1;
static volatile BYTE cmd_sig = -1, fill_sig = -1;
static volatile struct {
    int cmd, result;
    char path[300];
    ULONG start; /* first block */
    BOOL loop;
} req;

/* The stream (written by the reader while a track opens, then read only). */
static int s_codec, s_ch;
static ULONG s_frames, s_block_bytes, s_blocks, s_slot_bytes;

/* The FIFO: blocks of 8-bit samples (the channels one after the other, H2CA_BLOCK each). */
static UBYTE *fifo;
static UBYTE *adpcm_buf;
static volatile ULONG f_w, f_r; /* blocks written (reader), taken (interrupt) */
static UWORD slot_frames[NSLOT];
static UBYTE slot_last[NSLOT];

/* ADPCM: per step index and code, the difference and the next index. */
static WORD *ima_d;
static UBYTE *ima_n;

static BPTR r_fh;
static ULONG r_blk; /* the next block to read */
static BOOL r_done; /* the last block is in (a track played once) */

static void adpcm_tables(void)
{
    int i, c;
    for (i = 0; i < 89; i++)
        for (c = 0; c < 16; c++) {
            int n = i + h2ca_ima_index[c];
            ima_d[i * 16 + c] = (WORD)h2ca_ima_diff(h2ca_ima_step[i], c);
            ima_n[i * 16 + c] = (UBYTE)(n < 0 ? 0 : n > 88 ? 88 : n);
        }
}

static void adpcm_decode(const UBYTE *src, BYTE *dst)
{
    LONG pred = (WORD)(src[0] << 8 | src[1]);
    ULONG idx = src[2] <= 88 ? src[2] : 88;
    const WORD *d = ima_d;
    const UBYTE *nx = ima_n;
    int i;
    src += 4;
    for (i = 0; i < H2CA_BLOCK / 2; i++) {
        ULONG b = *src++, c = b >> 4, k = idx << 4;
        pred += d[k + c];
        if (pred > 32767)
            pred = 32767;
        else if (pred < -32768)
            pred = -32768;
        idx = nx[k + c];
        *dst++ = (BYTE)(pred >> 8);
        c = b & 15, k = idx << 4;
        pred += d[k + c];
        if (pred > 32767)
            pred = 32767;
        else if (pred < -32768)
            pred = -32768;
        idx = nx[k + c];
        *dst++ = (BYTE)(pred >> 8);
    }
}

/* Read blocks into the free FIFO slots. */
static void produce(void)
{
    while (r_fh && !r_done && f_w - f_r < NSLOT && req.cmd == RQ_NONE) {
        ULONG at = f_w % NSLOT, n = NSLOT - (f_w - f_r), k, t0;
        LONG want, got;
        UBYTE *dst;
        if (n > NSLOT - at)
            n = NSLOT - at; /* up to the FIFO's end */
        if (n > s_blocks - r_blk)
            n = s_blocks - r_blk;
        if (s_codec == H2CA_ADPCM)
            n = 1;
        else if (n > MAX_READ)
            n = MAX_READ;
        dst = s_codec == H2CA_ADPCM ? adpcm_buf : fifo + at * s_slot_bytes;
        want = (LONG)(n * s_block_bytes);
        t0 = now();
        got = Read(r_fh, dst, want);
        t0 = us_since(t0);
        st.reads++;
        st.read_us += t0;
        if (t0 > st.worst_read_us)
            st.worst_read_us = t0;
        if (got != want) { /* a read error: the track ends here */
            r_done = TRUE;
            if (f_w > f_r)
                slot_last[(f_w - 1) % NSLOT] = 1;
            break;
        }
        st.read_bytes += (ULONG)got;
        if (s_codec == H2CA_ADPCM) {
            int c;
            t0 = now();
            for (c = 0; c < s_ch; c++)
                adpcm_decode(adpcm_buf + c * H2CA_ADPCM_CH_BYTES, (BYTE *)fifo + at * s_slot_bytes + c * H2CA_BLOCK);
            st.decode_us += us_since(t0);
        }
        for (k = 0; k < n; k++, r_blk++) {
            ULONG s = (at + k) % NSLOT, left = s_frames - r_blk * H2CA_BLOCK;
            slot_frames[s] = (UWORD)(left < H2CA_BLOCK ? left : H2CA_BLOCK);
            slot_last[s] = 0;
            if (r_blk + 1 == s_blocks) {
                if (req.loop) { /* the start again: the track goes on without a gap */
                    Seek(r_fh, H2CA_HEADER, OFFSET_BEGINNING);
                    r_blk = (ULONG)-1;
                } else {
                    slot_last[s] = 1;
                    r_done = TRUE;
                }
            }
        }
        f_w += n; /* after the data: the interrupt may take them now */
    }
}

static ULONG be32(const UBYTE *p) { return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | p[3]; }

static int r_open(void)
{
    UBYTE h[H2CA_HEADER];
    if (!(r_fh = Open((STRPTR)req.path, MODE_OLDFILE)))
        return -1;
    if (Read(r_fh, h, H2CA_HEADER) != H2CA_HEADER || memcmp(h, "H2CA", 4) || h[5] != 1 || h[6] > H2CA_ADPCM || h[7] < 1 ||
        h[7] > 2 || be32(h + 16) != H2CA_BLOCK || !be32(h + 12))
        return -1;
    s_codec = h[6];
    s_ch = h[7];
    s_frames = be32(h + 12);
    s_block_bytes = be32(h + 20);
    s_blocks = (s_frames + H2CA_BLOCK - 1) / H2CA_BLOCK;
    s_slot_bytes = (ULONG)s_ch * H2CA_BLOCK;
    if (s_block_bytes != (ULONG)s_ch * (s_codec == H2CA_ADPCM ? H2CA_ADPCM_CH_BYTES : H2CA_BLOCK))
        return -1;
    if (req.start >= s_blocks)
        req.start = 0;
    if (req.start && Seek(r_fh, (LONG)(H2CA_HEADER + req.start * s_block_bytes), OFFSET_BEGINNING) < 0)
        return -1;
    r_blk = req.start;
    r_done = FALSE;
    return 0;
}

static void r_close(void)
{
    if (r_fh)
        Close(r_fh);
    r_fh = 0;
}

static void reader(void)
{
    BOOL quit = FALSE;
    cmd_sig = AllocSignal(-1);
    fill_sig = AllocSignal(-1);
    Signal(main_task, 1UL << ack_sig); /* up */
    if (cmd_sig < 0 || fill_sig < 0)
        quit = TRUE;
    while (!quit) {
        Wait((1UL << cmd_sig) | (1UL << fill_sig));
        switch (req.cmd) {
        case RQ_OPEN:
            r_close();
            req.result = r_open();
            if (req.result)
                r_close();
            req.cmd = RQ_NONE;
            /* the first blocks before the main task goes on */
            while (r_fh && !r_done && f_w - f_r < PREFILL) {
                ULONG w0 = f_w;
                produce();
                if (f_w == w0)
                    break;
            }
            Signal(main_task, 1UL << ack_sig);
            break;
        case RQ_STOP:
            r_close();
            req.cmd = RQ_NONE;
            Signal(main_task, 1UL << ack_sig);
            break;
        case RQ_QUIT:
            r_close();
            quit = TRUE;
            break;
        }
        produce();
    }
    if (fill_sig >= 0)
        FreeSignal(fill_sig);
    if (cmd_sig >= 0)
        FreeSignal(cmd_sig);
    cmd_sig = fill_sig = -1;
    Forbid(); /* the process ends before the main task runs again */
    proc = NULL;
    Signal(main_task, 1UL << ack_sig);
}

static BOOL command(int cmd)
{
    if (!proc)
        return FALSE;
    SetSignal(0, 1UL << ack_sig);
    req.cmd = cmd;
    Signal((struct Task *)proc, 1UL << cmd_sig);
    Wait(1UL << ack_sig);
    return TRUE;
}

static BOOL reader_start(void)
{
    if (proc)
        return TRUE;
    main_task = FindTask(NULL);
    if (ack_sig < 0 && (ack_sig = AllocSignal(-1)) < 0)
        return FALSE;
    SetSignal(0, 1UL << ack_sig);
    /* CreateNewProc gives it copies of this process's current and home drawers */
    proc = CreateNewProcTags(NP_Entry, (ULONG)reader, NP_Name, (ULONG) "HoMM2 CD music", NP_Priority, 1, NP_StackSize, 4096,
                             TAG_END);
    if (!proc)
        return FALSE;
    Wait(1UL << ack_sig);
    if (cmd_sig < 0) { /* it could not start: it has ended */
        Wait(1UL << ack_sig);
        return FALSE;
    }
    return TRUE;
}

/* ---------------------------------------------------------------- the interrupt */

static UBYTE *ring_mem; /* chip: per channel a zero word (ptplayer's idle) and the ring */
static ULONG ring_len;
static struct Interrupt vbl_int;
static BOOL vbl_added;
static UWORD period;

static volatile struct {
    BOOL active, ended;
    ULONG last_lo, rem, played; /* the E-clock read last, the remainder, frames played */
    ULONG wpos;                 /* frames written into the rings */
    ULONG roff;                 /* frames taken from the FIFO's oldest block */
    ULONG end;                  /* wpos where the track ends (a track played once), ~0 */
} vs;

static void fill(ULONG target)
{
    UBYTE *r0 = ring_mem + 2, *r1 = s_ch == 2 ? ring_mem + 2 + RING + 2 : NULL;
    while (vs.wpos < target) {
        ULONG at = vs.wpos & (RING - 1), n = target - vs.wpos;
        if (n > RING - at)
            n = RING - at;
        if (f_r != f_w) {
            ULONG s = f_r % NSLOT, left = slot_frames[s] - vs.roff;
            const UBYTE *src = fifo + s * s_slot_bytes + vs.roff;
            if (n > left)
                n = left;
            CopyMem((APTR)src, r0 + at, n);
            if (r1)
                CopyMem((APTR)(src + H2CA_BLOCK), r1 + at, n);
            vs.roff += n;
            if (vs.roff >= slot_frames[s]) {
                if (slot_last[s])
                    vs.end = vs.wpos + n;
                vs.roff = 0;
                f_r++;
                if (fill_sig >= 0 && proc)
                    Signal((struct Task *)proc, 1UL << fill_sig);
            }
        } else {
            memset(r0 + at, 0, n);
            if (r1)
                memset(r1 + at, 0, n);
            if (vs.end == (ULONG)~0UL)
                st.underruns += n;
        }
        vs.wpos += n;
    }
}

static ULONG vbl_code(register void *data __asm("a1"))
{
    struct EClockVal ev;
    ULONG d, fill_level;
    (void)data;
    if (!vs.active)
        return 0;
    ReadEClock(&ev);
    d = ev.ev_lo - vs.last_lo;
    vs.last_lo = ev.ev_lo;
    /* ReadEClock called in an interrupt can come out a little behind the last value (the
     * CIA's count wrapped, its overflow not counted yet): no time then, not 2^32 ticks. */
    if (d > 709379UL)
        d = (LONG)d < 0 ? 0 : 709379UL;
    vs.rem += d * 5; /* Paula's clock: 5 E-clock ticks */
    vs.played += vs.rem / period;
    vs.rem %= period;
    fill_level = f_w - f_r;
    if (fill_level < st.fifo_min && vs.end == (ULONG)~0UL && !r_done)
        st.fifo_min = fill_level;
    fill(vs.played + RING - GUARD);
    if (vs.played >= vs.end)
        vs.ended = TRUE;
    st.vbl_calls++;
    ReadEClock(&ev);
    st.vbl_us += (ev.ev_lo - vs.last_lo) * 1000000UL / 709379UL;
    return 0;
}

/* ---------------------------------------------------------------- copied to the hard disk */

static int cur_track;
static ULONG cur_start; /* the frame the track started from */
static BOOL loop_mode;
static int disk_vol = 64;
static CdmStats st0;   /* at the track's start: the log's per-track figures */
static ULONG play_t0; /* E-clock */

BOOL cdm_disk_open(const char *dir)
{
    char path[300];
    BPTR l;
    int t;
    have[0] = have[1] = 0;
    /* as given (relative, PROGDIR:...): the reader has this process's current and home drawers
     * (NameFromLock would cost DOS 48 bytes that stay until the process ends) */
    strncpy(cda_dir, dir, sizeof cda_dir - 1);
    cda_dir[sizeof cda_dir - 1] = 0;
    AddPart((STRPTR)cda_dir, (STRPTR) "cdaudio", sizeof cda_dir);
    for (t = 2; t < 64; t++) {
        char name[8] = { (char)('0' + t / 10), (char)('0' + t % 10), '.', 'h', '2', 'a', 0 };
        strcpy(path, cda_dir);
        AddPart((STRPTR)path, (STRPTR)name, sizeof path);
        if ((l = Lock((STRPTR)path, ACCESS_READ))) {
            UnLock(l);
            have[t >> 5] |= 1UL << (t & 31);
        }
    }
    period = (UWORD)((SysBase->ex_EClockFrequency * 5 + 11025) / 22050);
    return have[0] || have[1];
}

BOOL cdm_disk_has(int t) { return t > 0 && t < 64 && (have[t >> 5] >> (t & 31) & 1); }

BOOL cdm_disk_playing(void) { return vs.active; }
BOOL cdm_disk_ended(void) { return vs.active && vs.ended; }

ULONG cdm_disk_pos(void)
{
    ULONG p;
    if (!vs.active || !s_frames)
        return 0;
    p = cur_start + vs.played;
    return loop_mode ? p % s_frames : p;
}

void cdm_disk_volume(int vol)
{
    disk_vol = vol < 0 ? 0 : vol > 64 ? 64 : vol;
    if (vs.active) {
        CUSTOM_BASE->aud[0].ac_vol = (UWORD)disk_vol;
        CUSTOM_BASE->aud[1].ac_vol = (UWORD)disk_vol;
    }
}

void cdm_disk_stop(void)
{
    if (vs.active && load_log) {
        ULONG ms = us_since(play_t0) / 1000;
        Printf("cd music: track %ld played %ld s: %ld reads, %ld KB (%ld KB/s), %ld ms reading (worst %ld ms), "
               "%ld frames of gaps, fifo low %ld\n",
               (LONG)cur_track, ms / 1000, st.reads - st0.reads, (st.read_bytes - st0.read_bytes) / 1024,
               ms ? (LONG)((st.read_bytes - st0.read_bytes) / ms) : 0, (st.read_us - st0.read_us) / 1000,
               st.worst_read_us / 1000, st.underruns - st0.underruns, st.fifo_min);
        Flush(Output());
    }
    if (vs.active) {
        Disable();
        vs.active = FALSE;
        Enable();
        mt_stopfx(CUSTOM_BASE, 0);
        mt_stopfx(CUSTOM_BASE, 1);
        mt_musicmask(CUSTOM_BASE, 0);
    }
    if (proc && r_fh)
        command(RQ_STOP);
    if (vbl_added) {
        RemIntServer(INTB_VERTB, &vbl_int);
        vbl_added = FALSE;
    }
    if (ring_mem)
        FreeMem(ring_mem, ring_len);
    ring_mem = NULL;
    FreeVec(fifo);
    FreeVec(adpcm_buf);
    FreeVec(ima_d);
    FreeVec(ima_n);
    fifo = adpcm_buf = NULL;
    ima_d = NULL;
    ima_n = NULL;
    st.chip = st.fast = 0;
    cur_track = 0;
}

BOOL cdm_disk_play(int track, ULONG start, BOOL loop, int vol)
{
    static SfxStructure fx;
    struct EClockVal ev;
    char name[8] = { (char)('0' + track / 10), (char)('0' + track % 10), '.', 'h', '2', 'a', 0 };
    ULONG fifo_len;
    int c;
    cdm_disk_stop();
    if (!cdm_disk_has(track) || !period || !TimerBase || !reader_start())
        return FALSE;
    strcpy((char *)req.path, cda_dir);
    AddPart((STRPTR)req.path, (STRPTR)name, sizeof req.path);
    /* the FIFO for the most it may need (stereo), the ADPCM buffers: before the reader fills it */
    fifo_len = NSLOT * 2UL * H2CA_BLOCK;
    fifo = AllocVec(fifo_len, MEMF_ANY);
    adpcm_buf = AllocVec(2 * H2CA_ADPCM_CH_BYTES, MEMF_ANY);
    ima_d = AllocVec(89 * 16 * sizeof(WORD), MEMF_ANY);
    ima_n = AllocVec(89 * 16, MEMF_ANY);
    ring_len = 2 * (RING + 2);
    ring_mem = AllocMem(ring_len, MEMF_CHIP | MEMF_CLEAR);
    if (!fifo || !adpcm_buf || !ima_d || !ima_n || !ring_mem) {
        cdm_disk_stop();
        return FALSE;
    }
    adpcm_tables();
    f_w = f_r = 0;
    req.start = start / H2CA_BLOCK;
    req.loop = loop;
    command(RQ_OPEN);
    if (req.result) {
        cdm_disk_stop();
        return FALSE;
    }
    st.chip = ring_len;
    st.fast = fifo_len + 2 * H2CA_ADPCM_CH_BYTES + 89 * 16 * 3;
    st.codec = s_codec;
    st.channels = s_ch;
    st.fifo_min = NSLOT;
    st.worst_read_us = 0;
    st.plays++;
    st0 = st;
    play_t0 = now();
    cur_track = track;
    loop_mode = loop;
    disk_vol = vol < 0 ? 0 : vol > 64 ? 64 : vol;
    /* the rings full before Paula starts; the interrupt keeps them so */
    vs.active = FALSE;
    vs.ended = FALSE;
    vs.played = vs.rem = vs.wpos = 0;
    vs.roff = start % H2CA_BLOCK;
    if (req.start * H2CA_BLOCK + vs.roff >= s_frames)
        vs.roff = 0;
    cur_start = req.start * H2CA_BLOCK + vs.roff;
    vs.end = (ULONG)~0UL;
    fill(RING - GUARD);
    vbl_int.is_Node.ln_Type = NT_INTERRUPT;
    vbl_int.is_Node.ln_Pri = 0;
    vbl_int.is_Node.ln_Name = "homm2 CD music";
    vbl_int.is_Code = (void (*)(void))vbl_code;
    AddIntServer(INTB_VERTB, &vbl_int);
    vbl_added = TRUE;
    mt_musicmask(CUSTOM_BASE, 3); /* effects keep off channels 0 and 1 */
    fx.sfx_len = (UWORD)((RING + 2) >> 1);
    fx.sfx_per = period;
    fx.sfx_vol = (UWORD)disk_vol;
    fx.sfx_pri = 127;
    Disable();
    ReadEClock(&ev);
    vs.last_lo = ev.ev_lo;
    for (c = 0; c < 2; c++) {
        fx.sfx_ptr = ring_mem + (s_ch == 2 ? c * (RING + 2) : 0);
        fx.sfx_cha = (BYTE)c;
        mt_loopfx(CUSTOM_BASE, &fx);
    }
    vs.active = TRUE;
    Enable();
    return TRUE;
}

void cdm_disk_close(void)
{
    cdm_disk_stop();
    if (proc) {
        SetSignal(0, 1UL << ack_sig);
        req.cmd = RQ_QUIT;
        Signal((struct Task *)proc, 1UL << cmd_sig);
        Wait(1UL << ack_sig); /* proc is NULL now: it ended */
    }
    if (ack_sig >= 0)
        FreeSignal(ack_sig);
    ack_sig = -1;
    have[0] = have[1] = 0;
}

/* ---------------------------------------------------------------- played by the drive */

static CdDrive *drv;
static CdToc toc;
static BOOL drv_looked;
static char drv_name[48];
static struct {
    BOOL playing, loop, ended;
    int track;
    ULONG from;   /* sectors into the track where this play started */
    ULONG t0;     /* E-clock of the start */
    ULONG t_ask;  /* E-clock of the last status query */
} dp;

BOOL cdm_drive_open(void)
{
    char dev[40];
    unsigned long unit;
    struct Process *me = (struct Process *)FindTask(NULL);
    APTR win = me->pr_WindowPtr;
    int t, n = 0;
    if (drv || drv_looked)
        return drv != NULL;
    drv_looked = TRUE;
    me->pr_WindowPtr = (APTR)-1;
    if (cd_find(CDM_VOLUME ":", dev, sizeof dev, &unit) && (drv = cd_open(dev, unit))) {
        st.drive_cmds++;
        if (cd_read_toc(drv, &toc))
            memset(&toc, 0, sizeof toc);
        for (t = 2; t <= 43 && t <= toc.last; t++)
            n += toc.audio[t];
        if (!n) {
            cd_close(drv);
            drv = NULL;
        } else {
            char u[12];
            int k = 0;
            ULONG v = unit;
            do
                u[k++] = (char)('0' + v % 10);
            while ((v /= 10) && k < 10);
            strncpy(drv_name, dev, 30);
            drv_name[30] = 0;
            strcat(drv_name, " unit ");
            n = (int)strlen(drv_name);
            while (k)
                drv_name[n++] = u[--k];
            drv_name[n] = 0;
        }
    }
    me->pr_WindowPtr = win;
    return drv != NULL;
}

const char *cdm_drive_name(void) { return drv ? drv_name : "none"; }

BOOL cdm_drive_has(int t) { return drv && t >= toc.first && t <= toc.last && t < CD_MAX_TRACKS && toc.audio[t]; }

static ULONG sectors_since(ULONG t0) { return (ULONG)((unsigned long long)us_since(t0) * 75 / 1000000ULL); }

BOOL cdm_drive_play(int track, ULONG start, BOOL loop, int vol)
{
    ULONG len;
    cdm_drive_stop();
    if (!cdm_drive_has(track) || !TimerBase)
        return FALSE;
    len = toc.end[track] - toc.start[track];
    if (start >= len)
        start = 0;
    st.drive_cmds++;
    if (cd_play(drv, toc.start[track] + start, toc.end[track]))
        return FALSE;
    dp.playing = TRUE;
    dp.loop = loop;
    dp.ended = FALSE;
    dp.track = track;
    dp.from = start;
    dp.t0 = dp.t_ask = now();
    st.plays++;
    cdm_drive_volume(vol);
    return TRUE;
}

void cdm_drive_stop(void)
{
    if (dp.playing && drv) {
        st.drive_cmds++;
        cd_stop(drv);
    }
    dp.playing = FALSE;
    dp.ended = FALSE;
}

BOOL cdm_drive_playing(void) { return dp.playing; }

ULONG cdm_drive_pos(void)
{
    ULONG len;
    if (!dp.playing)
        return 0;
    len = toc.end[dp.track] - toc.start[dp.track];
    return len ? (dp.from + sectors_since(dp.t0)) % len : 0;
}

/* The end by the clock, then asked: the drive keeps its own time. */
BOOL cdm_drive_ended(void)
{
    ULONG left;
    int s = 0;
    if (!dp.playing || dp.ended)
        return dp.playing && dp.ended;
    left = toc.end[dp.track] - toc.start[dp.track] - dp.from;
    if (sectors_since(dp.t0) + 8 < left || us_since(dp.t_ask) < 100000)
        return FALSE;
    dp.t_ask = now();
    st.drive_cmds++;
    if (cd_status(drv, &s, NULL))
        s = 0x14;
    st.drive_status = s;
    if (s == 0x11 && sectors_since(dp.t0) < left + 10 * 75)
        return FALSE; /* still playing (a slow start): asked again in a moment */
    if (dp.loop) {
        st.drive_cmds++;
        if (!cd_play(drv, toc.start[dp.track], toc.end[dp.track])) {
            dp.from = 0;
            dp.t0 = dp.t_ask = now();
            return FALSE;
        }
    }
    dp.ended = TRUE;
    return TRUE;
}

void cdm_drive_volume(int vol)
{
    if (drv) {
        st.drive_cmds++;
        cd_set_volume(drv, (vol < 0 ? 0 : vol > 64 ? 64 : vol) * 255 / 64);
    }
}

void cdm_drive_close(void)
{
    cdm_drive_stop();
    if (drv)
        cd_close(drv);
    drv = NULL;
    drv_looked = FALSE;
}

const CdmStats *cdm_stats(void) { return &st; }
