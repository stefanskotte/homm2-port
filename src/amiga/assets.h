/* The installed graphics banks (see src/conv/banks.h) and the map being played, read
 * straight from its .MP2 file. Banks live in fast RAM; whatever the blitter needs is
 * copied into bump-allocated chip pools that are flushed when full. */
#ifndef H2_ASSETS_H
#define H2_ASSETS_H

#include <exec/types.h>

#define TILE 32
#define NO_DATA 0xFFFFFFFFUL

/* Code and data only the AGA build uses (compiled in both; docs/rtg.md). */
#ifdef H2_RTG
#define AGA_ONLY __attribute__((unused))
#else
#define AGA_ONLY
#endif
#define MAX_SPRITES 8192 /* part ids are 13 bits */

#include "../conv/mp2.h" /* the layers L_*, and the map reader */

typedef struct {
    WORD ox, oy;
    UWORD w, h;
    UWORD srow;              /* bytes per plane row: ((w + 15) / 16) * 2 */
    UBYTE frames;            /* animation frames that follow it in its ICN */
    UBYTE flip;              /* RTG: drawn mirrored (fs_mirror's copies); the AGA build mirrors the data */
    UBYTE *fast;             /* its data in fast RAM: image, mask, shadow back to back */
    ULONG img, mask, shadow; /* offsets from fast (and from chip), NO_DATA if absent */
    ULONG len;
    UBYTE *chip; /* cached copy, valid while gen matches the pool's */
    ULONG gen;
} SpriteRec;

/* Ground tile variant: GROUND32.TIL index plus flips. */
#define TILE_VFLIP 0x4000
#define TILE_HFLIP 0x8000
#define TILE_INDEX 0x3FFF

typedef struct {
    UWORD variant, nparts;
    ULONG first;
} SceneTile;

typedef struct {
    UWORD n;          /* frames */
    const UWORD *ids; /* their sprite ids */
} AnimRec;

typedef struct {
    UBYTE *mem;
    ULONG size, used, gen;
    ULONG misses, bytes, flushes;
} Pool;

extern UBYTE pal[768];
extern UWORD nground;
extern UBYTE *ground_colour; /* per ground tile: its average colour, for the radar */
extern UWORD nsprites;
extern SpriteRec *sprites;
extern UWORD map_w, map_h;
extern SceneTile *scene;
extern UWORD *parts;   /* (layer << 13) | sprite id */
extern UWORD *anim_of; /* per sprite id: index + 1 into anims, 0 if not animated */
extern AnimRec *anims;
extern Pool sprite_pool, tile_pool;

/* A file from dir (dir may be "" for a full path); memflags as for AllocVec. */
/* AllocVec (FreeVec frees it) of fast RAM, leaving AmigaOS its reserve; chip RAM only above its
 * own (MEMF_CHIP: chip RAM with its reserve); NULL if it does not fit. For whatever the game can
 * do without or load again: files, spare copies. */
APTR alloc_spare(ULONG size, ULONG flags);
UBYTE *load_data(const char *dir, const char *name, ULONG *len, ULONG memflags);
/* A file the screens load each time they open (a bank): from the file cache, or loaded and
 * kept there. file_put gives it back (it stays cached until memory is needed); a buffer the cache
 * did not keep is freed. Never write into it: others get the same buffer. */
UBYTE *file_get(const char *dir, const char *name, ULONG *len);
void file_put(UBYTE *buf);
void file_cache_free(void); /* at the end: all of it (nothing may hold a file) */
ULONG file_cache_bytes(void);
/* Every file no screen holds freed (before a big allocation). */
void file_cache_drop(void);
/* Files no screen holds freed, the least recently used first, until fast RAM has a block of size
 * (and 64 KB more). */
void file_cache_room(ULONG size);
/* The log as far as it is written kept in the file even if the Amiga is reset (slow: a few
 * times a screen, not every line). */
void log_sync(void);
/* exec's free memory lists checked; the first damage found logged (with where). */
BOOL mem_check(const char *where);
/* The log: the loaded graphics banks' sizes and the parts of them in use. */
void bank_usage_log(void);
/* The map's graphics banks cut down to the sprites asked for so far (the rest loads the bank
 * again if it is asked for later); the movers' banks are left. The bytes saved. */
ULONG banks_pack(void);
/* Called by mem_check's report with the damaged chunk's address (the battle: where in its
 * buffers the bytes found there come from). */
extern void (*mem_damage_hook)(ULONG at);
/* Chip RAM allocations recorded (exec patched) for mem_check's report; stopped before the exit. */
void memtrace_start(void);
/* Chip RAM checked for mirrored halves (a faulty address line); the result logged. */
void chip_alias_test(void);
void memtrace_stop(void);
extern ULONG fc_hits, fc_misses;
BOOL load_install(const char *dir);                /* pal.bin, ground.bin */
/* Only pal.bin and the sprite tables (sprite_id works, for the dialog banks): what a loading
 * screen needs before load_install's big part. load_install then skips them. */
BOOL load_install_early(const char *dir);
BOOL load_scene(const Map *m); /* the static scene of the map, and the banks it needs */
/* The map's scene gone, and every sprite id with it (the banks are loaded again on demand):
 * call it when nothing holds sprite ids any more (movers, marks, composites freed). */
void scene_free(void);
/* Map tile i changed (an object went or got a flag): take its parts again. */
void scene_update_tile(const Map *m, ULONG i);
/* An H2OB bank record (24 bytes, src/conv/banks.h) into r, its data in blob (the bank's data
 * after the records); RTG banks (docs/rtg.md): img the run stream, len its length, no mask and
 * no shadow. The fields the caller keeps for itself (chip, gen) are left alone. */
void sprite_rec(SpriteRec *r, const UBYTE *rec, UBYTE *blob);
/* Sprite id of image index of a bank (BANK_* or a map ObjectIcnType), -1 if none. */
LONG sprite_id(unsigned bank, unsigned index);
/* Where sprite id came from: bank << 8 | image index. */
UWORD sprite_source(UWORD id);
BOOL pools_init(ULONG sprite_bytes, ULONG tile_bytes);
void assets_free(void);

/* Ground tile variant v as 8 planes x 32 rows, one longword per plane row (RTG: 32 rows of 32
 * bytes, chunky). */
void ground_tile(UWORD v, ULONG *out);
/* The sprite with its data in chip RAM. */
SpriteRec *sprite_chip(UWORD id);
/* Ground tile variant v in chip RAM, interleaved, for the blitter. */
const UWORD *tile_in_chip(UWORD v);

/* E-clock timing. */
BOOL timer_open(void);
void timer_close(void);
ULONG now(void);
ULONG us_since(ULONG t0);

/* Unbuffered progress log for the test rig: survives a hang or crash. */
void trace_open(const char *path);
void trace(const char *what);
void trace_close(void);

/* The graphics banks read from disk so far: time, count, bytes (statistics). */
extern ULONG bank_read_us, bank_reads, bank_read_bytes;
/* Every load_data to the output: its open and read times (the Amiga settings' log file). */
extern BOOL load_log;
/* Called with TRUE as load_data starts reading (the game shows the wait cursor). */
extern void (*load_wait_hook)(BOOL on);

/* Rows y0..y1 (excluded) of a composite (8 planes of TILE rows; RTG: TILE rows of TILE bytes,
 * chunky) copied. */
static inline void comp_copy_rows(ULONG *d, const ULONG *s, int y0, int y1)
{
#ifdef H2_RTG
    int k;
    for (k = y0 * (TILE / 4); k < y1 * (TILE / 4); k++)
        d[k] = s[k];
#else
    int p, y;
    for (p = 0; p < 8; p++, d += TILE, s += TILE)
        for (y = y0; y < y1; y++)
            d[y] = s[y];
#endif
}

/* A composite's 256 longwords (1 KB) copied: 8 per pass of a small loop (no CopyMemQuick call,
 * which was slower for this size). */
static inline void copy_1k(ULONG *d, const ULONG *s)
{
    int k;
    for (k = 0; k < 32; k++) {
        d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3], d[4] = s[4], d[5] = s[5], d[6] = s[6], d[7] = s[7];
        d += 8, s += 8;
    }
}

/* The stack's high-water mark: stack_paint() fills the unused part of this task's stack with
 * a pattern (call it early in main), stack_used() says how many bytes were ever used, of how
 * many (tc_SPLower..tc_SPUpper). */
void stack_paint(void);
ULONG stack_used(ULONG *size);

#endif
