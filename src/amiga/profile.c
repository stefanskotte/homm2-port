/* Sampling profiler (profile.h). HoMM2 for Amiga, GPL-2.0-or-later.
 *
 * The timer: a free CIA timer (CIA-A B, CIA-A A, CIA-B B, CIA-B A, in that order; the music
 * player takes both of CIA-B's if it gets them first) through cia.resource. Its interrupt level's
 * autovector is chained to prof_stub (profile_irq.asm), which notes the interrupted PC. */
#ifdef PROFILE

#include "profile.h"

#include <dos/dos.h>
#include <exec/execbase.h>
#include <exec/interrupts.h>
#include <exec/memory.h>
#include <hardware/cia.h>
#include <proto/cia.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <resources/cia.h>
#include <stdio.h>
#include <string.h>

extern char _stext[], _etext[]; /* the code hunk (the linker's __stext, __etext) */
extern void prof_stub(void);
extern ULONG prof_get_vbr(void);
extern volatile ULONG prof_pc;
extern volatile UWORD prof_sr;
extern APTR prof_oldvec;

#define HASH_N 16384 /* addresses outside the code hunk, per 16 bytes */
#define HASH_PROBES 16

static ULONG *hist;          /* per 4 bytes of the code hunk */
static ULONG text_base, text_size;
static ULONG *hkey, *hcount; /* (pc >> 4) + 1, its count */
static volatile UWORD active; /* sampling on while > 0 */
static ULONG samples, super_samples, other_samples, lost_samples, ticks;
static BOOL zone_mode, focus_mode, installed;
static ULONG hz = 1000;
static char out_path[128] = "HOMM2:prof/prof.txt";
static struct Library *cia_res;
static volatile struct CIA *cia;
static WORD cia_bit = -1;
static const char *cia_name;
static APTR *vec_addr;
static struct Interrupt tick_int;

static void tick(void)
{
    ULONG pc = prof_pc, off;
    ticks++;
    if (!active)
        return;
    samples++;
    if (prof_sr & 0x2000)
        super_samples++;
    off = pc - text_base;
    if (off < text_size) {
        hist[off >> 2]++;
        return;
    }
    other_samples++;
    {
        ULONG key = (pc >> 4) + 1, h = (key * 2654435761u) >> 18, k; /* 14 bits */
        for (k = 0; k < HASH_PROBES; k++, h = (h + 1) & (HASH_N - 1)) {
            if (hkey[h] == key) {
                hcount[h]++;
                return;
            }
            if (!hkey[h]) {
                hkey[h] = key;
                hcount[h] = 1;
                return;
            }
        }
        lost_samples++;
    }
}

static LONG env_get(const char *name, char *buf, LONG n)
{
    return GetVar((STRPTR)name, (STRPTR)buf, n, GVF_GLOBAL_ONLY);
}

static BOOL start_timer(void)
{
    static const struct { const char *res; WORD bit; volatile struct CIA *hw; UBYTE level; } cand[] = {
        { CIAANAME, CIAICRB_TB, (volatile struct CIA *)0xBFE001, 2 },
        { CIAANAME, CIAICRB_TA, (volatile struct CIA *)0xBFE001, 2 },
        { CIABNAME, CIAICRB_TB, (volatile struct CIA *)0xBFD000, 6 },
        { CIABNAME, CIAICRB_TA, (volatile struct CIA *)0xBFD000, 6 },
    };
    ULONG k, vbr, latch = 709379 / hz; /* PAL E clock */
    tick_int.is_Node.ln_Type = NT_INTERRUPT;
    tick_int.is_Node.ln_Name = (char *)"HoMM2 profiler";
    tick_int.is_Code = (void (*)(void))tick;
    for (k = 0; k < sizeof cand / sizeof cand[0]; k++) {
        struct Library *r = OpenResource((STRPTR)cand[k].res);
        if (r && !AddICRVector(r, cand[k].bit, &tick_int)) {
            cia_res = r;
            cia_bit = cand[k].bit;
            cia = cand[k].hw;
            cia_name = cand[k].res;
            vbr = (SysBase->AttnFlags & AFF_68010) ? Supervisor((ULONG(*)(void))prof_get_vbr) : 0;
            vec_addr = (APTR *)(vbr + 0x60 + 4 * cand[k].level);
            break;
        }
    }
    if (!cia_res)
        return FALSE;
    Disable();
    prof_oldvec = *vec_addr;
    *vec_addr = (APTR)prof_stub;
    CacheClearU();
    if (cia_bit == CIAICRB_TA) {
        cia->ciacra = (UBYTE)((cia->ciacra & 0xC0) | CIACRAF_LOAD);
        cia->ciatalo = (UBYTE)latch;
        cia->ciatahi = (UBYTE)(latch >> 8);
        cia->ciacra = (UBYTE)((cia->ciacra & 0xC0) | CIACRAF_LOAD | CIACRAF_START);
    } else {
        cia->ciacrb = (UBYTE)((cia->ciacrb & 0x80) | CIACRBF_LOAD);
        cia->ciatblo = (UBYTE)latch;
        cia->ciatbhi = (UBYTE)(latch >> 8);
        cia->ciacrb = (UBYTE)((cia->ciacrb & 0x80) | CIACRBF_LOAD | CIACRBF_START);
    }
    Enable();
    AbleICR(cia_res, (WORD)(CIAICRF_SETCLR | (1 << cia_bit)));
    installed = TRUE;
    return TRUE;
}

static void stop_timer(void)
{
    if (!installed)
        return;
    AbleICR(cia_res, (WORD)(1 << cia_bit));
    if (cia_bit == CIAICRB_TA)
        cia->ciacra &= (UBYTE)~CIACRAF_START;
    else
        cia->ciacrb &= (UBYTE)~CIACRBF_START;
    RemICRVector(cia_res, cia_bit, &tick_int);
    Disable();
    if (*vec_addr == (APTR)prof_stub)
        *vec_addr = prof_oldvec;
    CacheClearU();
    Enable();
    installed = FALSE;
}

void prof_init(void)
{
    char buf[16];
    if (env_get("HOMM2PROF", buf, sizeof buf) <= 0)
        return;
    zone_mode = strcmp(buf, "zone") == 0;
    focus_mode = strcmp(buf, "focus") == 0;
    if (env_get("HOMM2PROFHZ", buf, sizeof buf) > 0) {
        LONG v;
        if (StrToLong((STRPTR)buf, &v) > 0 && v >= 100 && v <= 5000)
            hz = (ULONG)v;
    }
    env_get("HOMM2PROFOUT", out_path, sizeof out_path);
    text_base = (ULONG)_stext;
    text_size = (ULONG)(_etext - _stext);
    hist = AllocVec((text_size / 4 + 1) * 4, MEMF_ANY | MEMF_CLEAR);
    hkey = AllocVec(HASH_N * 8, MEMF_ANY | MEMF_CLEAR);
    if (!hist || !hkey) {
        FreeVec(hist);
        FreeVec(hkey);
        hist = hkey = NULL;
        Printf("profiler: not enough memory\n");
        return;
    }
    hcount = hkey + HASH_N;
    if (!start_timer()) {
        Printf("profiler: no free CIA timer\n");
        return;
    }
    active = zone_mode || focus_mode ? 0 : 1;
    Printf("profiler: %s timer %s, %ld Hz, mode %s, code at $%lx (%ld bytes)\n", (ULONG)cia_name,
           (ULONG)(cia_bit == CIAICRB_TA ? "A" : "B"), hz, (ULONG)(zone_mode ? "zone" : focus_mode ? "focus" : "all"), text_base, text_size);
}

void prof_begin(void)
{
    if (zone_mode)
        active++;
}

void prof_end(void)
{
    if (zone_mode && active)
        active--;
}

void prof_focus_begin(void)
{
    if (focus_mode)
        active++;
}

void prof_focus_end(void)
{
    if (focus_mode && active)
        active--;
}

/* The entry points of a library's functions (its jump table: JMP abs.l per 6 bytes). */
static void dump_lib(BPTR fh, const char *name)
{
    struct Library *lib = OpenLibrary((STRPTR)name, 0);
    ULONG n, i;
    if (!lib)
        return;
    n = lib->lib_NegSize / 6;
    for (i = 1; i <= n; i++) {
        const UWORD *j = (const UWORD *)((UBYTE *)lib - 6 * i);
        if (j[0] == 0x4EF9)
            FPrintf(fh, "L %s %ld %lx\n", (ULONG)name, i * 6, *(const ULONG *)(j + 1));
    }
    CloseLibrary(lib);
}

void prof_exit(void)
{
    BPTR fh = 0;
    ULONG i;
    if (!hist)
        return;
    active = 0;
    stop_timer();
    /* Several runs in one script: prof.txt, prof.txt.2, ... (none without samples). */
    for (i = 1; samples && i < 100 && !fh; i++) {
        static char path[140];
        BPTR l;
        if (i == 1)
            strcpy(path, out_path);
        else
            sprintf(path, "%s.%lu", out_path, (unsigned long)i);
        if ((l = Lock((STRPTR)path, ACCESS_READ)) != 0) {
            UnLock(l);
            continue;
        }
        fh = Open((STRPTR)path, MODE_NEWFILE);
        strcpy(out_path, path);
    }
    if (fh) {
        static const char *const libs[] = { "exec.library", "graphics.library", "dos.library", "intuition.library",
                                            "layers.library", "utility.library" };
        FPrintf(fh, "PROF 1 hz %ld ticks %ld samples %ld super %ld other %ld lost %ld\n", hz, ticks, samples, super_samples,
                other_samples, lost_samples);
        FPrintf(fh, "TEXT %lx %lx 2\n", text_base, text_size);
        for (i = 0; i < text_size / 4 + 1; i++)
            if (hist[i])
                FPrintf(fh, "H %lx %ld\n", i * 4, hist[i]);
        for (i = 0; i < HASH_N; i++)
            if (hkey[i])
                FPrintf(fh, "X %lx %ld\n", (hkey[i] - 1) << 4, hcount[i]);
        for (i = 0; i < sizeof libs / sizeof libs[0]; i++)
            dump_lib(fh, libs[i]);
        Close(fh);
        Printf("profiler: %ld samples (%ld outside the code, %ld in supervisor mode) in %s\n", samples, other_samples,
               super_samples, (ULONG)out_path);
    }
    FreeVec(hist);
    FreeVec(hkey);
    hist = hkey = NULL;
}

#endif
