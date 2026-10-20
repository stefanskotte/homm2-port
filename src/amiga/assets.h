/* The converted map data (from h2conv) and its chip RAM caches, shared by the test programs.
 * Banks live in fast RAM; whatever the blitter needs is copied into bump-allocated chip
 * pools that are flushed when full. */
#ifndef H2_ASSETS_H
#define H2_ASSETS_H

#include <exec/types.h>

#define TILE 32
#define NO_DATA 0xFFFFFFFFUL

enum { L_OBJECT = 0, L_BACKGROUND = 1, L_SHADOW = 2, L_TERRAIN = 3, L_TOP = 4 };

typedef struct {
    WORD ox, oy;
    UWORD w, h;
    ULONG img, mask, shadow; /* offsets into the fast blob, NO_DATA if absent */
    ULONG start, len;        /* contiguous span holding all three */
    UBYTE *chip;             /* cached copy, valid while gen matches the pool's */
    ULONG gen;
} SpriteRec;

typedef struct {
    UWORD variant, nparts;
    ULONG first;
} SceneTile;

typedef struct {
    UBYTE *mem;
    ULONG size, used, gen;
    ULONG misses, bytes, flushes;
} Pool;

extern UBYTE pal[768];
extern UWORD ntiles;
extern UBYTE *tiles_fast; /* ntiles * 1024, interleaved */
extern UWORD nsprites;
extern SpriteRec *sprites;
typedef struct {
    UWORD n;          /* frames */
    const UWORD *ids; /* their sprite ids */
} AnimRec;

extern UWORD map_w, map_h;
extern UWORD *anim_of; /* per sprite id: index + 1 into anims, 0 if not animated */
extern AnimRec *anims;
extern SceneTile *scene;
extern UWORD *parts; /* (layer << 13) | sprite id */
extern Pool sprite_pool, tile_pool;

/* name is used in messages. memflags as for AllocVec. */
UBYTE *load_file(const char *dir, const char *name, ULONG *len, ULONG memflags);
BOOL load_assets(const char *dir);
BOOL pools_init(ULONG sprite_bytes, ULONG tile_bytes);
void assets_free(void);

/* The sprite blob in fast RAM: a SpriteRec's img/mask/shadow are offsets into it. */
UBYTE *sprite_fast_data(void);
/* The sprite with its data in chip RAM (base of the span: chip - start). */
SpriteRec *sprite_chip(UWORD id);
const UWORD *tile_in_chip(UWORD id);

/* E-clock timing. */
BOOL timer_open(void);
void timer_close(void);
ULONG now(void);
ULONG us_since(ULONG t0);

/* Unbuffered progress log for the test rig: survives a hang or crash. */
void trace_open(const char *path);
void trace(const char *what);
void trace_close(void);

#endif
