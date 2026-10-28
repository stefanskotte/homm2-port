#include "assets.h"

#include <devices/timer.h>
#include <dos/dos.h>
#include <exec/interrupts.h>
#include <exec/execbase.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/timer.h>
#include <string.h>

#include "../conv/mp2.h"
#include "blit.h"

struct Device *TimerBase;

UBYTE pal[768];
UWORD nground;
static UBYTE *ground_file, *ground; /* nground x 1024 bytes; plane-major once loaded (ground_tile) */
static ULONG **ground_hflip;       /* per ground tile: its mirror image, made on first use */
UBYTE *ground_colour;
UWORD nsprites;
SpriteRec *sprites;
UWORD map_w, map_h;
SceneTile *scene;
UWORD *parts;
UWORD *anim_of;
AnimRec *anims;
Pool sprite_pool, tile_pool;

static UBYTE *bank[BANK_COUNT]; /* graphics banks (<ICN>.obj) by bank number, loaded on demand */
/* A bank that could not be loaded: the largest free block then (+ 1), so that it is tried again
 * only when more memory is free (not on every sprite asked for: a dialog asks for its pieces
 * many times a frame, and each failure was a read attempt and a log line written to disk). */
static ULONG bank_failed[BANK_COUNT];
/* bank_pack: a bank's sprites in use, copied out of it into a block of their own (the bank
 * freed). A sprite asked for later loads the bank again; both are freed with the scene. */
static UBYTE *packed[BANK_COUNT];
static UWORD *id_of;            /* [BANK_COUNT][256]: sprite id + 1 */
static UWORD *src_of;           /* per sprite id: bank << 8 | image index */
static char bank_dir[128];
ULONG bank_read_us, bank_reads, bank_read_bytes; /* (statistics: assets.h) */
BOOL load_log;                                     /* (assets.h) */
void (*load_wait_hook)(BOOL on);                   /* (assets.h) */
static UWORD *anim_ids;     /* frame ids of all animations */
static UWORD nanims, nanim_ids;
static UBYTE **tile_chip;   /* chip copy per ground variant (index | flips) */
static ULONG *tile_gen;

static struct MsgPort *timer_port;
static struct TimeRequest *timer_req;
static ULONG eclock_hz;
static BPTR trace_fh;

/* ---------------------------------------------------------------- loading */

static void fc_make_room(ULONG size);

/* What a load or a battle's spare copy never takes: the system's own needs (the filesystem's
 * buffers, Intuition, the libraries) run short below this, and a starved AmigaOS crashes. Chip
 * RAM is only used when there is no fast RAM, or above its own reserve. */
#define FAST_RESERVE (512UL * 1024)
#define CHIP_RESERVE (192UL * 1024)

APTR alloc_spare(ULONG size, ULONG flags)
{
    ULONG extra = flags & MEMF_CLEAR;
    if (flags & MEMF_CHIP)
        return AvailMem(MEMF_CHIP) >= size + CHIP_RESERVE ? AllocVec(size, flags) : NULL;
    if (AvailMem(MEMF_FAST | MEMF_TOTAL) == 0) /* no fast RAM in this Amiga */
        return AvailMem(MEMF_CHIP) >= size + CHIP_RESERVE ? AllocVec(size, MEMF_ANY | extra) : NULL;
    if (AvailMem(MEMF_FAST) >= size + FAST_RESERVE) {
        APTR p = AllocVec(size, MEMF_FAST | extra);
        if (p)
            return p;
    }
    return AvailMem(MEMF_CHIP) >= size + CHIP_RESERVE + 256UL * 1024 ? AllocVec(size, MEMF_CHIP | extra) : NULL;
}

UBYTE *load_data(const char *dir, const char *name, ULONG *len, ULONG memflags)
{
    char path[256];
    BPTR fh;
    LONG size;
    UBYTE *buf;
    ULONG t0 = 0, t_open = 0;

    strncpy(path, dir, sizeof path - 32);
    path[sizeof path - 32] = 0;
    AddPart(path, name, sizeof path);
    if (load_wait_hook)
        load_wait_hook(TRUE); /* the wait cursor: off at the next frame (display_wait_frame) */
    if (load_log && TimerBase)
        t0 = now();
    fh = Open(path, MODE_OLDFILE);
    if (load_log && TimerBase)
        t_open = us_since(t0);
    if (!fh) {
        Printf("cannot open %s\n", (ULONG)path);
        return NULL;
    }
    Seek(fh, 0, OFFSET_END);
    size = Seek(fh, 0, OFFSET_BEGINNING);
    if (size > 0)
        fc_make_room((ULONG)size + 4);
    buf = size < 0 ? NULL : memflags & MEMF_CHIP ? AllocVec(size + 4, memflags) : alloc_spare(size + 4, memflags);
    if (!buf)
        Printf("cannot load %s (%ld bytes): no memory (fast %ld KB free, largest %ld KB; chip %ld KB, largest %ld KB)\n",
               (ULONG)path, size, AvailMem(MEMF_FAST) / 1024, AvailMem(MEMF_FAST | MEMF_LARGEST) / 1024,
               AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024);
    else if (Read(fh, buf, size) != size) {
        Printf("cannot load %s (%ld bytes): read error %ld\n", (ULONG)path, size, IoErr());
        FreeVec(buf);
        buf = NULL;
    }
    Close(fh);
    if (!buf)
        log_sync();
    else if (load_log && TimerBase) {
        ULONG us = us_since(t0);
        Printf("load %s at %ld s: %ld KB in %ld ms (open %ld ms, %ld KB/s)\n", (ULONG)name,
               (LONG)((unsigned long long)t0 / eclock_hz), size / 1024, us / 1000, t_open / 1000,
               us > t_open ? (LONG)((unsigned long long)size * 1000000ULL / (us - t_open) / 1024) : 0);
        Flush(Output());
    }
    if (load_log)
        mem_check(name);
    *len = (ULONG)size;
    return buf;
}

/* ---------------------------------------------------------------- the file cache */

/* Files the screens load again and again (their banks: the hero screen's 1.8 MB, the menus',
 * the castle's, the battle's) stay in fast RAM after their screen closes, the least recently
 * used given up first: over FC_BUDGET, below FC_FLOOR of fast RAM free, or when an allocation
 * would fail (a low-memory handler). Changes to the table are made in Forbid: the handler runs
 * in whichever task allocates. */
#define FC_MAX 96
#define FC_BUDGET (3UL << 20)
#define FC_FLOOR (1536UL * 1024)
typedef struct {
    char key[40];
    UBYTE *buf;
    ULONG len, used;
    UWORD refs;
} FcEntry;
static FcEntry fc[FC_MAX];
static ULONG fc_bytes, fc_tick;
ULONG fc_hits, fc_misses; /* (statistics: assets.h) */
static struct Interrupt fc_handler;
static BOOL fc_handler_added;

/* The least recently used file no screen holds, freed (in Forbid). */
static BOOL fc_drop_one(void)
{
    int i, best = -1;
    for (i = 0; i < FC_MAX; i++)
        if (fc[i].buf && !fc[i].refs && (best < 0 || fc[i].used < fc[best].used))
            best = i;
    if (best < 0)
        return FALSE;
    FreeVec(fc[best].buf);
    fc_bytes -= fc[best].len;
    fc[best].buf = NULL;
    return TRUE;
}

static LONG fc_low_memory(register struct MemHandlerData *m __asm("a0"), register void *data __asm("a1"))
{
    (void)m, (void)data;
    return fc_drop_one() ? MEM_TRY_AGAIN : MEM_DID_NOTHING;
}

static void fc_trim(void)
{
    Forbid();
    while ((fc_bytes > FC_BUDGET || AvailMem(MEMF_FAST) < FC_FLOOR) && fc_drop_one())
        ;
    Permit();
}

/* Room for size bytes in one block of fast RAM: files no screen holds go (the least recently
 * used first) until it fits, rather than a file going to chip RAM or failing in a cut up
 * fast RAM. */
static void fc_make_room(ULONG size)
{
    Forbid();
    while (fc_bytes && AvailMem(MEMF_FAST | MEMF_LARGEST) < size + 64 * 1024 && fc_drop_one())
        ;
    Permit();
}

static void fc_key(char *k, const char *dir, const char *name)
{
    int n = 0;
    while (*dir && n < 30)
        k[n++] = *dir++;
    k[n++] = '/';
    while (*name && n < 39)
        k[n++] = *name++;
    k[n] = 0;
}

UBYTE *file_get(const char *dir, const char *name, ULONG *len)
{
    char key[40];
    UBYTE *buf;
    int i, slot = -1;
    fc_key(key, dir, name);
    Forbid();
    for (i = 0; i < FC_MAX; i++)
        if (fc[i].buf && !strcmp(fc[i].key, key)) {
            fc[i].refs++;
            fc[i].used = ++fc_tick;
            *len = fc[i].len;
            buf = fc[i].buf;
            Permit();
            fc_hits++;
            return buf;
        }
    Permit();
    if (!fc_handler_added) {
        fc_handler.is_Node.ln_Type = NT_INTERRUPT;
        fc_handler.is_Node.ln_Pri = 0;
        fc_handler.is_Node.ln_Name = "homm2 file cache";
        fc_handler.is_Code = (void (*)(void))fc_low_memory;
        AddMemHandler(&fc_handler);
        fc_handler_added = TRUE;
    }
    fc_misses++;
    if (!(buf = load_data(dir, name, len, MEMF_ANY)))
        return NULL;
    Forbid();
    for (i = 0; i < FC_MAX && slot < 0; i++)
        if (!fc[i].buf)
            slot = i;
    if (slot < 0 && fc_drop_one())
        for (i = 0; i < FC_MAX && slot < 0; i++)
            if (!fc[i].buf)
                slot = i;
    if (slot >= 0) { /* else not kept: file_put frees it */
        strcpy(fc[slot].key, key);
        fc[slot].buf = buf;
        fc[slot].len = *len;
        fc[slot].refs = 1;
        fc[slot].used = ++fc_tick;
        fc_bytes += *len;
    }
    Permit();
    fc_trim();
    return buf;
}

void file_put(UBYTE *buf)
{
    int i;
    if (!buf)
        return;
    Forbid();
    for (i = 0; i < FC_MAX; i++)
        if (fc[i].buf == buf) {
            if (fc[i].refs)
                fc[i].refs--;
            Permit();
            fc_trim();
            return;
        }
    Permit();
    FreeVec(buf);
}

void file_cache_free(void)
{
    int i;
    if (fc_handler_added)
        RemMemHandler(&fc_handler);
    fc_handler_added = FALSE;
    for (i = 0; i < FC_MAX; i++) {
        FreeVec(fc[i].buf);
        fc[i].buf = NULL;
    }
    fc_bytes = 0;
}

ULONG file_cache_bytes(void) { return fc_bytes; }

void file_cache_room(ULONG size) { fc_make_room(size); }

/* The file system writes a file's length only when it is closed (or, now and then, when it
 * grows by a block): a reset loses what was written since. Setting the length to where the log
 * is keeps it (the console and NIL: say no, harmlessly). */
void log_sync(void)
{
    BPTR o = Output();
    if (!o)
        return;
    Flush(o);
    if (!IsInteractive(o))
        SetFileSize(o, 0, OFFSET_CURRENT);
}

/* The chip RAM history (cpumerge.asm): exec's allocation functions patched while the game runs
 * with its log on. */
typedef struct {
    ULONG addr, size_kind, caller, task;
} MtEntry;
extern MtEntry mt_ring[1024];
extern UWORD mt_idx;
extern APTR mt_old_alloc, mt_old_free, mt_old_allocvec, mt_old_freevec;
extern void mt_patch_alloc(void), mt_patch_free(void), mt_patch_allocvec(void), mt_patch_freevec(void);
static BOOL mt_on;
#define LVO_ALLOCMEM (-198)
#define LVO_FREEMEM (-210)
#define LVO_ALLOCVEC (-684)
#define LVO_FREEVEC (-690)

void memtrace_start(void)
{
    struct Library *e = (struct Library *)SysBase;
    if (mt_on)
        return;
    Forbid();
    mt_old_alloc = SetFunction(e, LVO_ALLOCMEM, (APTR)mt_patch_alloc);
    mt_old_free = SetFunction(e, LVO_FREEMEM, (APTR)mt_patch_free);
    mt_old_allocvec = SetFunction(e, LVO_ALLOCVEC, (APTR)mt_patch_allocvec);
    mt_old_freevec = SetFunction(e, LVO_FREEVEC, (APTR)mt_patch_freevec);
    mt_on = TRUE;
    Permit();
    Printf("memtrace: chip RAM allocations recorded (the game's code at $%08lx)\n", (ULONG)memtrace_start);
}

void memtrace_stop(void)
{
    struct Library *e = (struct Library *)SysBase;
    APTR a, f, av, fv;
    if (!mt_on)
        return;
    Forbid();
    a = SetFunction(e, LVO_ALLOCMEM, mt_old_alloc);
    f = SetFunction(e, LVO_FREEMEM, mt_old_free);
    av = SetFunction(e, LVO_ALLOCVEC, mt_old_allocvec);
    fv = SetFunction(e, LVO_FREEVEC, mt_old_freevec);
    if (a != (APTR)mt_patch_alloc || f != (APTR)mt_patch_free || av != (APTR)mt_patch_allocvec || fv != (APTR)mt_patch_freevec) {
        /* someone patched over ours: theirs stays (calling ours would be calling freed code) */
        SetFunction(e, LVO_ALLOCMEM, a), SetFunction(e, LVO_FREEMEM, f);
        SetFunction(e, LVO_ALLOCVEC, av), SetFunction(e, LVO_FREEVEC, fv);
        Permit();
        Printf("memtrace: exec's functions were patched again by someone else; ours stay\n");
        Delay(1UL << 30); /* the game's code must not be unloaded under them */
        return;
    }
    mt_on = FALSE;
    Permit();
}

/* The history's entries for blocks around addr, the latest first. */
static void memtrace_show(ULONG addr)
{
    static const char *kind[5] = { "?", "AllocMem", "FreeMem", "AllocVec", "FreeVec" };
    int i, n = 0;
    UWORD at = mt_idx;
    if (!mt_on)
        return;
    Printf("  chip RAM history at $%08lx (latest first; the game's code at $%08lx):\n", addr, (ULONG)memtrace_start);
    for (i = 1; i <= 1024 && n < 16; i++) {
        const MtEntry *e = &mt_ring[(at - i) & 1023];
        ULONG size = e->size_kind & 0xFFFFFF, k = e->size_kind >> 24;
        if (!e->size_kind || k > 4)
            continue;
        if (addr + 64 >= e->addr && addr < e->addr + size + 64) {
            struct Task *t = (struct Task *)e->task;
            Printf("    %ld ago: %s $%08lx, %ld bytes, called from $%08lx by %s\n", (LONG)i, (ULONG)kind[k], e->addr, size,
                   e->caller, (ULONG)(t && t->tc_Node.ln_Name ? t->tc_Node.ln_Name : "?"));
            n++;
        }
    }
}

/* Chip RAM's address lines, by the CPU and by the blitter: in a block at the top of chip RAM,
 * every KB a 16-byte pattern is written (by the CPU, then by a one-line blit) and the
 * addresses that differ from it in one bit (2..20) are read: if one follows the pattern, the
 * two are the same memory for that path. A blit that does not land where it was sent counts
 * too. Interrupts are off and the blitter owned; the block is put back after each cell (on the
 * A4000D the battle's picture turned up where its buffers are not). */
static int cell_hits(ULONG a, const ULONG *pat, int *bit_hits)
{
    int b, n = 0;
    for (b = 2; b <= 20; b++) {
        const volatile ULONG *o = (const volatile ULONG *)(a ^ (1UL << b));
        if (o[0] == pat[0] && o[1] == pat[1] && o[2] == pat[2] && o[3] == pat[3])
            bit_hits[b]++, n++;
    }
    return n;
}

void chip_alias_test(void)
{
    struct Custom *cu = (struct Custom *)0xDFF000;
    ULONG size = 256UL * 1024, off, *src, save[4];
    UBYTE *blk;
    int round, i, cpu_bits[21], dma_bits[21], cells = 0, missed = 0, cpu_n = 0, dma_n = 0;
    char line[160];
    while (size >= 16384 && !(blk = AllocMem(size, MEMF_CHIP | MEMF_REVERSE)))
        size /= 2;
    if (size < 16384)
        return;
    if (!(src = AllocMem(16, MEMF_CHIP))) {
        FreeMem(blk, size);
        return;
    }
    memset(cpu_bits, 0, sizeof cpu_bits);
    memset(dma_bits, 0, sizeof dma_bits);
    OwnBlitter();
    WaitBlit();
    Disable();
    for (round = 0; round < 4; round++)
        for (off = 0; off < size; off += 1024) {
            volatile ULONG *a = (volatile ULONG *)(blk + off + round * 64);
            ULONG pat[4];
            for (i = 0; i < 4; i++)
                pat[i] = 0xC0DE0000UL ^ ((ULONG)a * (i + 3)) ^ ((ULONG)round << 8), save[i] = a[i];
            /* the CPU */
            for (i = 0; i < 4; i++)
                a[i] = pat[i];
            cpu_n += cell_hits((ULONG)a, pat, cpu_bits);
            for (i = 0; i < 4; i++)
                a[i] = save[i];
            /* the blitter: A to D, one line of 8 words */
            for (i = 0; i < 4; i++)
                src[i] = pat[i];
            cu->bltcon0 = 0x09F0;
            cu->bltcon1 = 0;
            cu->bltafwm = 0xFFFF;
            cu->bltalwm = 0xFFFF;
            cu->bltamod = 0;
            cu->bltdmod = 0;
            cu->bltapt = (APTR)src;
            cu->bltdpt = (APTR)a;
            cu->bltsize = (1 << 6) | 8;
            (void)cu->dmaconr;
            while (cu->dmaconr & DMAF_BLTDONE)
                ;
            if (a[0] != pat[0] || a[1] != pat[1] || a[2] != pat[2] || a[3] != pat[3])
                missed++;
            dma_n += cell_hits((ULONG)a, pat, dma_bits);
            for (i = 0; i < 4; i++)
                a[i] = save[i];
            cells++;
        }
    Enable();
    DisownBlitter();
    FreeMem(src, 16);
    FreeMem(blk, size);
    Printf("chip RAM test ($%08lx-$%08lx, %ld cells): the CPU's writes found elsewhere %ld times, the blitter's %ld times; "
           "blits that did not land: %ld%s\n", (ULONG)blk, (ULONG)blk + size, (LONG)cells, (LONG)cpu_n, (LONG)dma_n, (LONG)missed,
           (ULONG)(cpu_n || dma_n || missed ? " - CHIP RAM ADDRESSING IS FAULTY" : " (fine)"));
    if (cpu_n || dma_n) {
        int b, n = 0;
        for (b = 2; b <= 20; b++)
            if (cpu_bits[b] || dma_bits[b])
                n += snprintf(line + n, sizeof line - n, " bit %d: %d/%d", b, cpu_bits[b], dma_bits[b]);
        Printf("  the same memory across address bit (CPU/blitter):%s\n", (ULONG)line);
    }
}

/* exec's lists of free memory walked (in Forbid): every chunk inside its region, 8-byte
 * aligned, after the one before and not touching it, and the sizes adding up to the region's
 * free bytes. The first damage found is logged with where it was seen; after that it says
 * nothing (exec's own complaint, alert 8100 0005, comes when the damaged list is next used). */
static BOOL mc_bad_seen;
void (*mem_damage_hook)(ULONG at);
BOOL mem_check(const char *where)
{
    struct MemHeader *mh;
    struct MemChunk *mc, *prev;
    ULONG sum, n, bad = 0, lower = 0, upper = 0, at = 0, size = 0, free = 0, region_free = 0;
    if (mc_bad_seen)
        return FALSE;
    Forbid();
    for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ && !bad;
         mh = (struct MemHeader *)mh->mh_Node.ln_Succ) {
        sum = 0;
        prev = NULL;
        for (mc = mh->mh_First, n = 0; mc && n < 200000; mc = mc->mc_Next, n++) {
            if ((APTR)mc < mh->mh_Lower || (ULONG)mc + mc->mc_Bytes > (ULONG)mh->mh_Upper || ((ULONG)mc & 7) ||
                (mc->mc_Bytes & 7) || !mc->mc_Bytes || (prev && (ULONG)prev + prev->mc_Bytes >= (ULONG)mc)) {
                bad = 1, at = (ULONG)mc, size = (APTR)mc >= mh->mh_Lower && (APTR)mc < mh->mh_Upper ? mc->mc_Bytes : 0;
                break;
            }
            sum += mc->mc_Bytes;
            prev = mc;
        }
        if (!bad && sum != mh->mh_Free)
            bad = 2, free = sum;
        if (bad)
            lower = (ULONG)mh->mh_Lower, upper = (ULONG)mh->mh_Upper, region_free = mh->mh_Free,
            at = bad == 1 ? at : (ULONG)prev;
    }
    Permit();
    if (!bad)
        return TRUE;
    mc_bad_seen = TRUE;
    if (bad == 1) {
        Printf("MEMORY DAMAGED (seen at %s): the free list of $%08lx-$%08lx has a bad chunk at $%08lx (%ld bytes)\n",
               (ULONG)where, lower, upper, at, size);
        if (at >= lower + 32 && at + 64 <= upper) { /* what was written there */
            const ULONG *w = (const ULONG *)(at - 32);
            int k;
            for (k = 0; k < 24; k += 8)
                Printf("  $%08lx: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n", (ULONG)(w + k), w[k], w[k + 1], w[k + 2],
                       w[k + 3], w[k + 4], w[k + 5], w[k + 6], w[k + 7]);
        }
        Printf("  (the game's code at $%08lx)\n", (ULONG)mem_check);
        memtrace_show(at);
        if (mem_damage_hook)
            mem_damage_hook(at);
    }
    else
        Printf("MEMORY DAMAGED (seen at %s): the free list of $%08lx-$%08lx adds up to %ld bytes, not %ld\n",
               (ULONG)where, lower, upper, free, region_free);
    log_sync();
    return FALSE;
}

void file_cache_drop(void)
{
    Forbid();
    while (fc_drop_one())
        ;
    Permit();
}

/* Big-endian fields: the 68020+ reads them as they are, at any address (sprite_for reads a few
 * thousand records per map). */
typedef UWORD __attribute__((may_alias)) UWORD_A;
typedef ULONG __attribute__((may_alias)) ULONG_A;
static inline UWORD be16(const UBYTE *p) { return *(const UWORD_A *)p; }
static inline ULONG be32(const UBYTE *p) { return *(const ULONG_A *)p; }

static BOOL fail(const char *why)
{
    Printf("%s\n", (ULONG)why);
    return FALSE;
}

BOOL load_install_early(const char *dir)
{
    ULONG len;
    UBYTE *p;
    if (sprites)
        return TRUE;
    if (!(p = load_data(dir, "pal.bin", &len, MEMF_ANY)) || len != 768) {
        FreeVec(p);
        return fail("pal.bin missing or not 768 bytes");
    }
    CopyMem(p, pal, 768);
    FreeVec(p);
    sprites = AllocVec(MAX_SPRITES * sizeof(SpriteRec), MEMF_CLEAR);
    anim_of = AllocVec(MAX_SPRITES * sizeof(UWORD), MEMF_CLEAR);
    anims = AllocVec(1024 * sizeof(AnimRec), MEMF_CLEAR);
    anim_ids = AllocVec(MAX_SPRITES * sizeof(UWORD), MEMF_CLEAR);
    id_of = AllocVec(BANK_COUNT * 256 * sizeof(UWORD), MEMF_CLEAR);
    src_of = AllocVec(MAX_SPRITES * sizeof(UWORD), MEMF_CLEAR);
    strncpy(bank_dir, dir, sizeof bank_dir - 1);
    if (!sprites || !anim_of || !anims || !anim_ids || !id_of || !src_of)
        return fail("out of memory for the asset tables");
    return TRUE;
}

BOOL load_install(const char *dir)
{
    ULONG len;
    if (!load_install_early(dir))
        return FALSE;
    if (!(ground_file = load_data(dir, "ground.bin", &len, MEMF_ANY)) || memcmp(ground_file, "H2GR", 4))
        return fail("ground.bin missing or bad");
    nground = be16(ground_file + 4);
    ground = ground_file + 8;
    ground_colour = ground + nground * 1024UL;
    tile_chip = AllocVec(nground * 4UL * sizeof(UBYTE *), MEMF_CLEAR);
    tile_gen = AllocVec(nground * 4UL * sizeof(ULONG), MEMF_CLEAR);
    ground_hflip = AllocVec(nground * sizeof(ULONG *), MEMF_CLEAR);
    if (!tile_chip || !tile_gen || !ground_hflip)
        return fail("out of memory for the asset tables");
#ifndef H2_RTG /* (RTG: chunky, as the composites) */
    {
        /* The file's tiles are interleaved (row y plane p at y * 8 + p); the composites are
         * plane-major (plane p row y at p * 32 + y): turn them once, ground_tile copies. */
        ULONG t[256], k;
        int y, p;
        for (k = 0; k < nground; k++) {
            ULONG *g = (ULONG *)(ground + k * 1024UL);
            CopyMemQuick(g, t, sizeof t);
            for (y = 0; y < TILE; y++)
                for (p = 0; p < 8; p++)
                    g[p * TILE + y] = t[y * 8 + p];
        }
    }
#endif
    return TRUE;
}

void sprite_rec(SpriteRec *r, const UBYTE *rec, UBYTE *blob)
{
    r->ox = (WORD)be16(rec);
    r->oy = (WORD)be16(rec + 2);
    r->w = be16(rec + 4);
    r->h = be16(rec + 6);
    r->frames = rec[8] & 0x1F;
    r->srow = (UWORD)(((r->w + 15) >> 4) * 2);
    r->fast = blob;
    r->img = be32(rec + 12);
#ifdef H2_RTG
    r->len = r->img != NO_DATA ? be32(rec + 16) : 0;
    r->mask = r->shadow = NO_DATA;
#else
    r->mask = r->img != NO_DATA ? be32(rec + 16) : NO_DATA;
    r->shadow = be32(rec + 20);
#endif
}

/* The sprite id for ICN type t, image index i, loading its bank on first use; -1 if none. */
static LONG sprite_for(const char *dir, unsigned t, unsigned i)
{
    const UBYTE *b, *rec;
    SpriteRec *r;
    ULONG start = NO_DATA, end = 0, img, mask, shadow, h;
    UWORD srow;

    if (t >= BANK_COUNT || i >= 256)
        return -1;
    if (id_of[t * 256 + i])
        return id_of[t * 256 + i] - 1;
    if (!bank[t]) {
        char name[32];
        ULONG len;
        const char *base = bank_icn_name(t);
        if (!base)
            return -1;
        if (bank_failed[t] && AvailMem(MEMF_ANY | MEMF_LARGEST) < bank_failed[t])
            return -1;
        ULONG t0 = TimerBase ? now() : 0;
        strcpy(name, base);
        strcat(name, ".obj");
        bank[t] = load_data(dir, name, &len, MEMF_ANY);
        if (TimerBase)
            bank_read_us += us_since(t0);
        bank_reads++;
        bank_read_bytes += bank[t] ? len : 0;
        bank_failed[t] = bank[t] ? 0 : AvailMem(MEMF_ANY | MEMF_LARGEST) + 1;
        if (!bank[t] || memcmp(bank[t], "H2OB", 4))
            return -1;
    }
    b = bank[t];
    if (i >= be16(b + 4) || nsprites >= MAX_SPRITES)
        return -1;
    rec = b + 8 + i * 24;
    r = &sprites[nsprites];
    r->ox = (WORD)be16(rec);
    r->oy = (WORD)be16(rec + 2);
    r->w = be16(rec + 4);
    r->h = be16(rec + 6);
    r->frames = rec[8] & 0x1F;
    srow = r->srow = (UWORD)(((r->w + 15) >> 4) * 2);
    h = r->h;
    img = be32(rec + 12);
    mask = be32(rec + 16);
    shadow = be32(rec + 20);
#ifdef H2_RTG
    /* the RTG bank: one run stream (img), its length in the mask field */
    (void)srow, (void)h;
    if (img != NO_DATA)
        start = img, end = img + mask;
    shadow = NO_DATA;
#else
    /* Image, mask and shadow are stored back to back: find the span holding them. */
    if (img != NO_DATA) {
        start = img;
        end = mask + srow * h;
    }
    if (shadow != NO_DATA) {
        if (start == NO_DATA)
            start = shadow;
        end = shadow + srow * h;
    }
#endif
    if (start == NO_DATA)
        start = end = 0; /* fully transparent, or only lightening, which is dropped */
    r->fast = (UBYTE *)b + 8 + be16(b + 4) * 24UL + 4 + start;
    r->img = img != NO_DATA ? img - start : NO_DATA;
#ifdef H2_RTG
    r->mask = NO_DATA;
#else
    r->mask = img != NO_DATA ? mask - start : NO_DATA;
#endif
    r->shadow = shadow != NO_DATA ? shadow - start : NO_DATA;
    r->len = end - start;
    id_of[t * 256 + i] = (UWORD)(++nsprites);
    src_of[nsprites - 1] = (UWORD)(t << 8 | i);
    return nsprites - 1;
}

/* Bank t's sprites asked for so far into a block of their own, the bank freed, if that saves at
 * least 15% of it. Each sprite's data keeps its place within a longword and 4 bytes after it
 * (the drawing reads up to 4 bytes past a row's last column). */
static ULONG bank_pack(unsigned t)
{
    ULONG k, size = 4, len = ((ULONG *)bank[t])[-1] - 4, at;
    UBYTE *blk;
    for (k = 0; k < nsprites; k++)
        if (src_of[k] >> 8 == t && sprites[k].len)
            size += 3 + sprites[k].len + 4;
    if (size > len - len / 7 || !(blk = AllocVec(size, MEMF_ANY)))
        return 0;
    for (k = 0, at = 0; k < nsprites; k++)
        if (src_of[k] >> 8 == t) {
            SpriteRec *r = &sprites[k];
            if (!r->len) {
                r->fast = blk;
                continue;
            }
            at += ((ULONG)r->fast - (ULONG)(blk + at)) & 3;
            CopyMem(r->fast, blk + at, r->len);
            r->fast = blk + at;
            at += r->len + 4;
        }
    FreeVec(bank[t]);
    bank[t] = NULL;
    packed[t] = blk;
    sprite_pool.gen++; /* (the chip copies are of the same data, but by address) */
    return len - size;
}

/* All loaded banks packed (bank_pack) but the movers' (heroes, boats, flags, shadows: their
 * frames are asked for as they show). The bytes saved. */
ULONG banks_pack(void)
{
    ULONG saved = 0;
    unsigned t;
    for (t = 0; t < BANK_COUNT; t++)
        if (bank[t] && !packed[t] && bank_icn_name(t) && !strstr(bank_icn_name(t), "32") &&
            strcmp(bank_icn_name(t), "BOATSHAD"))
            saved += bank_pack(t);
    return saved;
}

/* The log: each loaded bank's size and how much of it the sprites asked for so far use. */
void bank_usage_log(void)
{
    static ULONG used[BANK_COUNT];
    ULONG k, all = 0, all_used = 0;
    unsigned t;
    memset(used, 0, sizeof used);
    for (k = 0; k < nsprites; k++)
        used[src_of[k] >> 8] += sprites[k].len + 24;
    for (t = 0; t < BANK_COUNT; t++)
        if (bank[t]) {
            ULONG len = ((ULONG *)bank[t])[-1] - 4; /* AllocVec's size */
            all += len, all_used += used[t];
            Printf("bank %s: %ld KB, %ld KB used (%ld%%)\n", (ULONG)bank_icn_name(t), len / 1024, used[t] / 1024,
                   len ? (LONG)(used[t] * 100 / len) : 0L);
        }
    Printf("banks: %ld KB loaded, %ld KB used\n", all / 1024, all_used / 1024);
}

UWORD sprite_source(UWORD id)
{
    return id < nsprites ? src_of[id] : 0;
}

LONG sprite_id(unsigned bank_no, unsigned index)
{
    return sprite_for(bank_dir, bank_no, index);
}

#define SPARE_PARTS 8192 /* room for tiles rebuilt during the game (scene_update_tile) */
#define OBJ_BOAT_TYPE 171 /* MP2::OBJ_BOAT */
static ULONG nparts_used, nparts_cap;

/* The scene parts of map tile i, appended at np. */
static ULONG scene_tile(const Map *m, ULONG i, ULONG np)
{
    const MapTile *t = &m->tiles[i];
    SceneTile *s = &scene[i];
    int k;
    s->variant = (UWORD)((t->terrain < nground ? t->terrain : t->terrain % nground) | ((t->terrain_flags & 1) ? TILE_VFLIP : 0) |
                         ((t->terrain_flags & 2) ? TILE_HFLIP : 0));
    s->first = np;
    s->nparts = 0;
    for (k = 0; k < t->num_parts && np < nparts_cap; k++) {
        const MapPart *p = &m->parts[t->first_part + k];
        LONG id;
        if (p->icn_type == ICN_MINIHERO || p->icn_type == ICN_MONS32)
            continue; /* hero markers and monster icons: drawn as movers (mapcomp.h) */
        if (p->icn_type == ICN_BOAT32 || (t->object_type == OBJ_BOAT_TYPE && p == mp2_main_part(m, t)))
            continue; /* boats too (the map file's own are another sprite: fheroes2 draws BOAT32) */
        id = id_of[p->icn_type * 256 + p->index]; /* known: no call (sprite_for's own first test) */
        id = id ? id - 1 : sprite_for(bank_dir, p->icn_type, p->index);
        if (id < 0)
            continue;
        parts[np++] = (UWORD)((p->layer << 13) | id);
        s->nparts++;
        /* An animated part: its frames follow it in the ICN. */
        if (p->animated && sprites[id].frames && !anim_of[id] && nanims < 1024) {
            AnimRec *a = &anims[nanims];
            UWORD f, n = sprites[id].frames;
            a->ids = anim_ids + nanim_ids;
            a->n = 0;
            for (f = 1; f <= n && nanim_ids < MAX_SPRITES; f++) {
                LONG fid = sprite_for(bank_dir, p->icn_type, p->index + f);
                if (fid >= 0)
                    anim_ids[nanim_ids++] = (UWORD)fid, a->n++;
            }
            if (a->n)
                anim_of[id] = ++nanims;
        }
    }
    return np;
}

BOOL load_scene(const Map *m)
{
    ULONG i, np = 0;

    map_w = (UWORD)m->w;
    map_h = (UWORD)m->h;
    nparts_cap = (ULONG)m->num_parts + SPARE_PARTS;
    scene = AllocVec((ULONG)m->w * m->h * sizeof(SceneTile), MEMF_ANY);
    parts = AllocVec((nparts_cap + 1) * sizeof(UWORD), MEMF_ANY);
    if (!scene || !parts)
        return fail("out of memory for the map");
    for (i = 0; i < (ULONG)m->w * m->h; i++)
        np = scene_tile(m, i, np);
    nparts_used = np;
    return TRUE;
}

void scene_update_tile(const Map *m, ULONG i)
{
    /* Its parts go to the end; the old ones stay unused. */
    nparts_used = scene_tile(m, i, nparts_used);
}

void scene_free(void)
{
    int t;
    FreeVec(scene);
    FreeVec(parts);
    scene = NULL;
    parts = NULL;
    nparts_used = nparts_cap = 0;
    map_w = map_h = 0;
    for (t = 0; t < BANK_COUNT; t++) {
        FreeVec(bank[t]);
        FreeVec(packed[t]);
        bank[t] = packed[t] = NULL;
        bank_failed[t] = 0;
    }
    if (sprites)
        memset(sprites, 0, MAX_SPRITES * sizeof(SpriteRec));
    if (anim_of)
        memset(anim_of, 0, MAX_SPRITES * sizeof(UWORD));
    if (id_of)
        memset(id_of, 0, BANK_COUNT * 256 * sizeof(UWORD));
    nsprites = 0;
    nanims = nanim_ids = 0;
    sprite_pool.gen++; /* the chip copies are stale */
}

void assets_free(void)
{
    int t;
    for (t = 0; t < BANK_COUNT; t++) {
        FreeVec(bank[t]);
        FreeVec(packed[t]);
        bank[t] = packed[t] = NULL;
        bank_failed[t] = 0;
    }
    if (ground_hflip) {
        ULONG k;
        for (k = 0; k < nground; k++)
            FreeVec(ground_hflip[k]);
        FreeVec(ground_hflip);
        ground_hflip = NULL;
    }
    FreeVec(ground_file);
    FreeVec(tile_chip);
    FreeVec(tile_gen);
    FreeVec(sprites);
    FreeVec(anim_of);
    FreeVec(anims);
    FreeVec(anim_ids);
    FreeVec(id_of);
    FreeVec(src_of);
    src_of = NULL;
    FreeVec(scene);
    FreeVec(parts);
    if (sprite_pool.mem)
        FreeVec(sprite_pool.mem);
    if (tile_pool.mem)
        FreeVec(tile_pool.mem);
    ground_file = NULL;
    tile_chip = NULL;
    tile_gen = NULL;
    sprites = NULL;
    anim_of = NULL;
    anims = NULL;
    anim_ids = NULL;
    id_of = NULL;
    scene = NULL;
    parts = NULL;
    sprite_pool.mem = tile_pool.mem = NULL;
}

/* ---------------------------------------------------------------- ground tiles */

static AGA_ONLY ULONG reverse32(ULONG v)
{
    v = ((v >> 1) & 0x55555555UL) | ((v & 0x55555555UL) << 1);
    v = ((v >> 2) & 0x33333333UL) | ((v & 0x33333333UL) << 2);
    v = ((v >> 4) & 0x0F0F0F0FUL) | ((v & 0x0F0F0F0FUL) << 4);
    v = ((v >> 8) & 0x00FF00FFUL) | ((v & 0x00FF00FFUL) << 8);
    return (v >> 16) | (v << 16);
}

#ifdef H2_RTG
void ground_tile(UWORD v, ULONG *out)
{
    UWORD k = (UWORD)(v & TILE_INDEX);
    const UBYTE *t = ground + k * 1024UL;
    UBYTE *o = (UBYTE *)out;
    int y, x;
    if (!(v & (TILE_HFLIP | TILE_VFLIP))) {
        copy_1k(out, (const ULONG *)t);
        return;
    }
    for (y = 0; y < TILE; y++, o += TILE) {
        const UBYTE *r = t + ((v & TILE_VFLIP) ? TILE - 1 - y : y) * TILE;
        if (v & TILE_HFLIP)
            for (x = 0; x < TILE; x++)
                o[x] = r[TILE - 1 - x];
        else
            CopyMem((APTR)r, o, TILE);
    }
}
#else
void ground_tile(UWORD v, ULONG *out)
{
    UWORD k = (UWORD)(v & TILE_INDEX);
    const ULONG *t = (const ULONG *)(ground + k * 1024UL);
    int y, p;
    if (v & TILE_HFLIP) {
        if (!ground_hflip[k] && (ground_hflip[k] = AllocVec(1024, MEMF_ANY)))
            for (y = 0; y < 256; y++)
                ground_hflip[k][y] = reverse32(t[y]);
        if (ground_hflip[k])
            t = ground_hflip[k];
        else { /* no memory: mirrored on the way */
            for (p = 0; p < 8; p++)
                for (y = 0; y < TILE; y++)
                    out[p * TILE + y] = reverse32(t[p * TILE + ((v & TILE_VFLIP) ? TILE - 1 - y : y)]);
            return;
        }
    }
    if (!(v & TILE_VFLIP)) {
        copy_1k(out, t);
        return;
    }
    for (p = 0; p < 8; p++, t += TILE, out += TILE)
        for (y = 0; y < TILE; y++)
            out[y] = t[TILE - 1 - y];
}
#endif

/* ---------------------------------------------------------------- chip caches */

static BOOL pool_init(Pool *pl, ULONG size)
{
    memset(pl, 0, sizeof(*pl));
    pl->mem = AllocVec(size, MEMF_CHIP);
    pl->size = size;
    pl->gen = 1;
    return pl->mem != NULL;
}

static UBYTE *pool_alloc(Pool *pl, ULONG len)
{
    UBYTE *m;
    len = (len + 4 + 7) & ~7UL; /* the blitter may read one word past the end */
    if (pl->used + len > pl->size) {
        blit_wait(); /* nothing may still be reading the old contents */
        pl->gen++;
        pl->used = 0;
        pl->flushes++;
    }
    m = pl->mem + pl->used;
    pl->used += len;
    return m;
}

BOOL pools_init(ULONG sprite_bytes, ULONG tile_bytes)
{
    return pool_init(&sprite_pool, sprite_bytes) && pool_init(&tile_pool, tile_bytes);
}

SpriteRec *sprite_chip(UWORD id)
{
    SpriteRec *r = &sprites[id];
    if (r->gen != sprite_pool.gen) {
        r->chip = pool_alloc(&sprite_pool, r->len);
        CopyMem(r->fast, r->chip, r->len);
        r->gen = sprite_pool.gen;
        sprite_pool.misses++;
        sprite_pool.bytes += r->len;
    }
    return r;
}

const UWORD *tile_in_chip(UWORD v)
{
    ULONG k = (v & TILE_INDEX) * 4UL + (v >> 14);
    if (tile_gen[k] != tile_pool.gen) {
        ULONG t[8 * TILE], *d;
        int y, p;
        ground_tile(v, t);
        d = (ULONG *)(tile_chip[k] = pool_alloc(&tile_pool, 1024));
        for (y = 0; y < TILE; y++)
            for (p = 0; p < 8; p++)
                d[y * 8 + p] = t[p * TILE + y];
        tile_gen[k] = tile_pool.gen;
        tile_pool.misses++;
        tile_pool.bytes += 1024;
    }
    return (const UWORD *)tile_chip[k];
}

/* ---------------------------------------------------------------- timing */

BOOL timer_open(void)
{
    struct EClockVal ev;
    timer_port = CreateMsgPort();
    timer_req = timer_port ? (struct TimeRequest *)CreateIORequest(timer_port, sizeof(struct TimeRequest)) : NULL;
    if (!timer_req || OpenDevice(TIMERNAME, UNIT_ECLOCK, (struct IORequest *)timer_req, 0))
        return FALSE;
    TimerBase = timer_req->tr_node.io_Device;
    eclock_hz = ReadEClock(&ev);
    return TRUE;
}

void timer_close(void)
{
    if (TimerBase)
        CloseDevice((struct IORequest *)timer_req);
    if (timer_req)
        DeleteIORequest((struct IORequest *)timer_req);
    if (timer_port)
        DeleteMsgPort(timer_port);
    TimerBase = NULL;
    timer_req = NULL;
    timer_port = NULL;
}

ULONG now(void)
{
    struct EClockVal ev;
    ReadEClock(&ev);
    return ev.ev_lo;
}

ULONG us_since(ULONG t0)
{
    return (ULONG)((unsigned long long)(now() - t0) * 1000000ULL / eclock_hz);
}

/* ---------------------------------------------------------------- trace */

void trace_open(const char *path)
{
    trace_fh = Open(path, MODE_NEWFILE);
}

void trace(const char *what)
{
    if (trace_fh) {
        FPuts(trace_fh, what);
        FPutC(trace_fh, '\n');
        Flush(trace_fh);
    }
}

void trace_close(void)
{
    if (trace_fh)
        Close(trace_fh);
    trace_fh = 0;
}

/* ---------------------------------------------------------------- the stack's high-water mark */

#define STACK_MARK 0x5AA5C33CUL

__attribute__((noinline)) void stack_paint(void)
{
    struct Task *t = FindTask(NULL);
    ULONG *p = (ULONG *)(((ULONG)t->tc_SPLower + 3) & ~3UL), *e = (ULONG *)(((ULONG)&t - 512) & ~3UL);
    while (p < e)
        *p++ = STACK_MARK;
}

ULONG stack_used(ULONG *size)
{
    struct Task *t = FindTask(NULL);
    ULONG *p = (ULONG *)(((ULONG)t->tc_SPLower + 3) & ~3UL);
    while ((APTR)p < t->tc_SPUpper && *p == STACK_MARK)
        p++;
    if (size)
        *size = (ULONG)t->tc_SPUpper - (ULONG)t->tc_SPLower;
    return (ULONG)t->tc_SPUpper - (ULONG)p;
}
