/* Battle screen renderer (see battlegfx.h). Ported from fheroes2 (GPL-2.0-or-later):
 * battle/battle_interface.cpp (drawing order, unit/hero/flag/obstacle placement, troop
 * counts, movement/flight/attack/missile animation timing), battle/battle_cell.cpp (cell
 * geometry and picking), battle/battle_animation.cpp (sequence playback, idle choice). */
#include "profile.h"
#include "battlegfx.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "blitq.h"
#include "chunky.h"
#include "cpumerge.h"
#include "display.h"
#include "fpsmeter.h"
#include "pointer.h"
#include "text.h"

BOOL bq_classic;      /* HOMM2BLIT=old: the jobs started through BLTSIZE */
static BOOL bq_off;   /* HOMM2BLIT=cpu: no blitter, the CPU copies everything */

/* Plane rows are 704 pixels (88 bytes): what the display fetches per line with FMODE 3
 * and the standard data fetch; 640 of them are shown. */
#ifdef H2_RTG
#define PROW 80               /* RTG: chunky, LINE = 640 bytes a row */
#else
#define PROW 88               /* bytes per plane row */
#endif
#define LINE (8 * PROW)       /* bytes per interleaved line */
#define PL (PROW / 4)         /* longwords per plane row */
#define BUF_BYTES ((ULONG)LINE * BGFX_H)
#define PAD 32 /* guard bytes around the fast buffers: edge words are read and written back */
#define COP_WORDS BGFX_COP_WORDS
#define MAX_RECTS 48
#define MAX_PEND 96
#define MAX_ITEMS 256
#define MAX_KEYS 2048
#define MAX_PATH 64
#define MAX_POINTS 96
#define MAX_TARGETS 8

/* fheroes2 delays at the default battle speed (game_delays.cpp), ms */
#define D_FRAME 120
#define D_MISSILE 40
#define D_IDLE 150
#define D_OPPONENTS 75
#define D_FLAGS 250
#define D_CONTOUR 160
#define D_CYCLE 220

typedef struct {
    WORD x0, y0, x1, y1; /* half open */
} BRect;

typedef struct {
    WORD ox, oy;
    UWORD w, h, srow;
    UBYTE *img, *mask, *shadow; /* in the native orientation; NULL if absent */
    UBYTE *alt;                 /* the mirrored copy (image, mask, shadow back to back), made on demand */
    ULONG len;                  /* bytes of image + mask + shadow */
    UBYTE native_flip;          /* the loaded data was mirrored at load time */
    const UBYTE *map;           /* RTG: its colours drawn through this table (stone), NULL none */
} Img;
/* RTG: img is the sprite's runs (docs/rtg.md), len their length; mask and shadow are NULL. */

typedef struct {
    UBYTE *file;
    ULONG len;
    UWORD n;
    Img *img;
} Bank;

typedef struct {
    UWORD id;
    BOOL loaded;
    Bank bank;
    WORD eye_x, eye_y;
    UWORD move_speed, shoot_speed, flight_speed, idle_delay;
    WORD tc_left, tc_right;
    WORD proj[3][2];
    UBYTE nangles, nidle;
    WORD angles[12];
    UWORD prio[5];
    UWORD first[BSEQ_COUNT], len[BSEQ_COUNT];
    const UBYTE *frames;
    const BYTE *xoff;
    const Bank *missile;
} Mon;

enum { A_NONE, A_SEQ, A_MOVE, A_FLY, A_ATTACK, A_DEAD, A_GONE, A_VANISH };
enum { END_STATIC, END_DEAD, END_STEP };
enum { P_FLY_UP, P_FLY, P_FLY_LAND, P_FLY_STAND, P_ATK1, P_SHOOT, P_MISSILE, P_ATK2 };

typedef struct {
    BYTE head;
    UBYTE wide, reflect, side;
    ULONG count;
    Mon *mon;
    /* animation */
    UBYTE act, phase, end;
    UBYTE seq, fi, idling;
    UWORD delay;
    ULONG t_next, idle_at;
    BOOL moving, flying;
    WORD mov_x, mov_y, fly_x, fly_y;
    /* movement */
    BYTE path[MAX_PATH];
    UBYTE npath, pi, next_seq;
    BYTE start_head;
    WORD pts[MAX_POINTS][2];
    UBYTE npts, pt;
    BYTE dest;
    /* attack */
    BYTE target;
    UBYTE shoot, dir, ntargets;
    BgfxHit targets[MAX_TARGETS];
    /* spell effects */
    UBYTE rev;          /* the sequence plays backwards */
    UBYTE bar;          /* TEXTBAR image of the count (GetIndexIndicator) */
    UBYTE nocount;      /* STAND_STILL: no troop count */
    UBYTE ufx, ufx_level, ufx_flip;
    WORD ufx_amp, ufx_phase, ufx_cut;
    Img *ufx_base;      /* the frame the effect works on */
    Img ufx_img;        /* the tinted / dithered copy */
    UBYTE *ufx_mem;
    ULONG ufx_len;
    UBYTE stone, stone_flip; /* petrified: drawn grey */
    UBYTE mirror;            /* a mirror image: drawn in its palette (stone_view), no corpse */
    UBYTE stone_tint;        /* the tint of stone_img */
    UBYTE vanish;            /* A_VANISH: fade frames left */
    WORD shift_x, shift_y;   /* bgfx_unit_shift */
    Img *stone_src, stone_img;
    UBYTE *stone_mem;
} BUnit;
enum { UFX_NONE, UFX_TINT, UFX_FADE, UFX_RIPPLE };
static Img *stone_view(BUnit *u, Img *im);
static void ufx_release(BUnit *u);

typedef struct {
    BOOL on;
    UBYTE type; /* fheroes2 heroType: 0..5 race, 6 captain */
    UBYTE captain;
    Bank *bank, *flag;
    const UBYTE *seq;
    UBYTE len, fi, anim;
    ULONG t_next, idle_at;
} Hero;

enum { K_DEAD, K_UNIT, K_CONTOUR, K_COUNT, K_HERO, K_FLAG, K_OBJ, K_MISSILE, K_SHADE, K_CURSOR, K_FX, K_BOLT, K_CASTLE, K_KINDS };

typedef struct {
    UBYTE kind, flip;
    WORD colour; /* -1: the image's own colours */
    UWORD key;
    const Img *im;
    WORD x, y;
    BRect r;
    ULONG sig;
    char text[8];
    WORD lx0, ly0, lx1, ly1; /* the mage's bolt */
    BYTE ui;                 /* K_UNIT, K_DEAD: the unit */
    UBYTE clip_on;           /* drawn only inside clip */
    BRect clip;
} Item;

typedef struct {
    BRect r;
    ULONG sig;
    UBYTE valid;
} Prev;

/* ---------------------------------------------------------------- state */

static char data_dir[128];
static UBYTE palette[768];
static UBYTE fx_pal[768];        /* bgfx_palette_fx: the palette shown meanwhile */
static const UBYTE *cur_pal = palette;
static int pal_frames;           /* frames the copper lists still load the whole palette */
static WORD shake_x, shake_y;
#ifdef H2_RTG
static BOOL was_shaken; /* the last frame showed the picture moved */
#endif
static UBYTE remap[256];
static BOOL use_pointer;
static UBYTE *chip_mem[2], *chip[2];
/* What each chip buffer holds, in fast RAM: the frames' copies compare with it and write only
 * the longwords that changed (a unit's next frame changes part of its rectangle; chip RAM
 * writes cost about 1 us each on the 68030). Valid after a whole-screen copy. */
static UBYTE *chip_mirror[2];
static BOOL mirror_ok[2];
static UBYTE *fast_mem[2], *bg, *comp;
static UWORD *lists[2][2];
static UBYTE *null_sprite_mem;
static UWORD *null_sprite;
static int back;
static ULONG shown_at;
static BOOL showing;
/* The copper list pair in use (lists[lp]: the other one is free from the next frame on) and
 * what each pair was built from (cop_sig): a frame with nothing new to draw shows the same
 * buffer and, if only the colours changed, new lists for it. */
static AGA_ONLY int lp;
static AGA_ONLY ULONG cop_sig[2];
static ULONG frame_at;
static ULONG copper_sig(void);

static BgfxScene bscene;
static BUnit units[BGFX_MAX_UNITS];
static int nunits;
static Mon mons[BATTLE_MONSTERS];
static Bank b_bg, b_frng, b_covr, b_cobj[32], b_misc, b_textbar, b_hero[2], b_flag[2], b_missile[8];
static const char *const missile_names[8] = { "ARCH_MSL", "ORC__MSL", "TROLLMSL", "ELF__MSL",
                                               "DRUIDMSL", "HALFLMSL", "TITANMSL", "LICH_MSL" };
static Hero heroes[2];
static Bank b_castle, b_castbg, b_moat, b_catapult;
static BgfxSiege siege_st;
static int cat_frame, bridge_frame = -1;
static UBYTE shade[BATTLE_CELLS];
static int cursor_cell = -1, current_unit = -1;
static UBYTE contour_idx, flag_frame, bright_land;
static ULONG t_idle, t_heroes, t_flags, t_contour, t_cycle, cycle_step;
static UBYTE detail; /* BGFX_DETAIL_* */
static UBYTE grid_colour, bolt_colour[3];
static char status_top[96], status_bottom[96];
static int pressed_button = -1;   /* BGFX_BUTTON_* drawn pressed */
static BRect hero_area[2];        /* where the heroes were drawn last (empty: none) */
static struct {                   /* bgfx_overlay: a picture over everything */
    BOOL on;
    UBYTE *plane[8];
    UWORD bpr;
    BRect r;
} overlay;

/* missile in flight */
static struct {
    BOOL on, bolt, flip;
    const Img *im;
    WORD x, y;
    WORD sx, sy, ex, ey;
} missile;

static Item items[MAX_ITEMS], under[MAX_ITEMS];
static int nitems, nunder;
static Prev prev[MAX_KEYS];
static BRect dirty[MAX_RECTS];
static int ndirty;
static BRect pend[2][MAX_PEND];
static int npend[2];
static int defer; /* frames in a row whose flip waited for the blitter (bgfx_frame) */
static ULONG defer_px; /* the pixels they changed (only small changes wait: they add up) */
#define DEFER_PX 40000UL
/* shade-only changes (shade_fast) and the shading as a bit plane (s_update) */
static BRect sdirty[MAX_RECTS];
static int nsdirty;
static BRect pend7[2][MAX_PEND];
static int npend7[2];
static UBYTE *bits_mem, *bit_c, *bit_h, *bit_s; /* covered, shadows, shading: PROW bytes a row */
#define BITS_PLANE ((ULONG)PROW * BGFX_H + 2 * PAD)
static BOOL s_all;          /* bit_s to be made afresh everywhere */
static BRect shade_box;     /* the K_SHADE items' bounding box (bit_s is 0 outside) */
static BRect s_used;        /* where bit_s may have bits (since it was last cleared whole) */
static UBYTE tb_opaque[16]; /* TEXTBAR images: 0 not known yet, 1 holes, 2 opaque */
static BgfxStats stats;

static UBYTE shade_mask[52 * 6], outline_mask[52 * 6]; /* 44 x 52, 6 bytes per row */
static Img shade_img, outline_img;
static UBYTE cursor_colour;

static UWORD cycle_hi[18], cycle_lo[18], color0_hi, color0_lo;

static ULONG rnd_state = 0x1234567u;
static UBYTE rev8[256];

/* ---------------------------------------------------------------- helpers */

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static ULONG rnd(ULONG n)
{
    rnd_state = rnd_state * 1103515245u + 12345u;
    return n ? (rnd_state >> 8) % n : 0;
}

static ULONG frozen_frames, freeze_start;
static BOOL frozen;

/* The battle clock: display frames (PAL, 20 ms), less the time spent frozen. */
/* The battle clock runs at the battle speed (fheroes2 Game::UpdateGameSpeed: the animation
 * delays times (10 - speed) / (10 - 4), a third of a step at 10): clk_num / clk_den times the
 * frames since the last change of speed, from clk_ms on. */
static ULONG clk_frames, clk_ms;
static UWORD clk_num = 6, clk_den = 6;

static ULONG now_ms(void)
{
    ULONG f = (frozen ? freeze_start : display_frames()) - frozen_frames;
    return clk_ms + (f - clk_frames) * 20 * clk_num / clk_den;
}

void bgfx_set_speed(int speed)
{
    ULONG t = now_ms();
    clk_frames = (frozen ? freeze_start : display_frames()) - frozen_frames;
    clk_ms = t;
    if (speed < 1)
        speed = 1;
    clk_num = (UWORD)(speed >= 10 ? 18 : 6);
    clk_den = (UWORD)(speed >= 10 ? 1 : 10 - speed);
}

void bgfx_set_detail(int d) { detail = (UBYTE)(d >= BGFX_DETAIL_FULL && d <= BGFX_DETAIL_LOW ? d : BGFX_DETAIL_FULL); }

void bgfx_freeze(BOOL on)
{
    if (on && !frozen)
        freeze_start = display_frames();
    else if (!on && frozen)
        frozen_frames += display_frames() - freeze_start;
    frozen = on;
}

static void rect_union(BRect *a, const BRect *b)
{
    if (b->x0 < a->x0) a->x0 = b->x0;
    if (b->y0 < a->y0) a->y0 = b->y0;
    if (b->x1 > a->x1) a->x1 = b->x1;
    if (b->y1 > a->y1) a->y1 = b->y1;
}

static BOOL rect_hit(const BRect *a, const BRect *b)
{
    return a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

/* Clamp to the screen and align horizontally to 32 pixels (longword copies). */
static BOOL rect_fix(BRect *r)
{
    if (r->x0 < 0) r->x0 = 0;
    if (r->y0 < 0) r->y0 = 0;
    if (r->x1 > BGFX_W) r->x1 = BGFX_W;
    if (r->y1 > BGFX_H) r->y1 = BGFX_H;
    r->x0 &= ~31;
    r->x1 = (WORD)((r->x1 + 31) & ~31);
    return r->x0 < r->x1 && r->y0 < r->y1;
}

static void add_rect(BRect *list, int *n, int max, BRect r)
{
    int i;
    if (!rect_fix(&r))
        return;
    for (;;) {
        BOOL merged = FALSE;
        for (i = 0; i < *n; i++)
            if (rect_hit(&list[i], &r) ||
                /* touching or nearly: one larger rectangle is cheaper than two */
                (list[i].x0 <= r.x1 && r.x0 <= list[i].x1 && list[i].y0 <= r.y1 + 8 && r.y0 <= list[i].y1 + 8)) {
                rect_union(&r, &list[i]);
                list[i] = list[--*n];
                merged = TRUE;
                break;
            }
        if (!merged)
            break;
    }
    if (*n == max) {
        /* Too many: fold them all into one. */
        for (i = 1; i < *n; i++)
            rect_union(&list[0], &list[i]);
        *n = 1;
        rect_union(&list[0], &r);
        return;
    }
    list[(*n)++] = r;
}

static void mark(const BRect *r) { add_rect(dirty, &ndirty, MAX_RECTS, *r); }

/* fheroes2 GetAngle in degrees * 100: 90 (up) .. -90 (down), mirrored for leftward shots. */
static LONG angle100(LONG sx, LONG sy, LONG tx, LONG ty)
{
    /* atan(i / 32) in degrees * 100, i = 0..32 */
    static const UWORD atab[33] = { 0, 179, 358, 536, 713, 889, 1063, 1236, 1406, 1574, 1740, 1903, 2063, 2220,
                                    2375, 2526, 2674, 2818, 2959, 3097, 3231, 3361, 3489, 3612, 3732, 3848, 3961,
                                    4070, 4176, 4278, 4376, 4471, 4500 };
    LONG dx = tx - sx, dy = ty - sy, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy, a, q, i, f;
    if (!ax && !ay)
        return 0;
    if (ay <= ax) {
        q = (ay << 10) / ax; /* tan * 1024 */
        i = q >> 5;
        f = q & 31;
        a = atab[i] + (i < 32 ? ((atab[i + 1] - atab[i]) * f >> 5) : 0);
    } else {
        q = (ax << 10) / ay;
        i = q >> 5;
        f = q & 31;
        a = 9000 - (atab[i] + (i < 32 ? ((atab[i + 1] - atab[i]) * f >> 5) : 0));
    }
    /* a = atan(|dy| / |dx|); fheroes2: atan2(-dy, dx), then dx < 0 is folded to -90..90 */
    return dy <= 0 ? a : -a;
}

/* fheroes2::getLinePoints */
static int line_points(WORD x0, WORD y0, WORD x1, WORD y1, UWORD step, WORD (*out)[2], int max)
{
    LONG dx = x1 - x0, dy = y1 - y0, dist, n, i;
    /* integer hypot */
    {
        ULONG v = (ULONG)(dx * dx + dy * dy), r = 0, b = 1UL << 30;
        while (b > v)
            b >>= 2;
        while (b) {
            if (v >= r + b) {
                v -= r + b;
                r = (r >> 1) + b;
            } else
                r >>= 1;
            b >>= 2;
        }
        dist = (LONG)r;
    }
    n = step ? (dist + step / 2) / step : 0;
    if (n < 2) {
        out[0][0] = x0, out[0][1] = y0;
        if (x0 == x1 && y0 == y1)
            return 1;
        out[1][0] = x1, out[1][1] = y1;
        return 2;
    }
    if (n + 1 > max)
        n = max - 1;
    for (i = 0; i < n; i++) {
        /* (int)(x0 + i * dx / n), as fheroes2's accumulated double truncated toward zero */
        LONG ox = x0 * 1024 + i * dx * 1024 / n, oy = y0 * 1024 + i * dy * 1024 / n;
        out[i][0] = (WORD)(ox >= 0 ? ox >> 10 : -((-ox) >> 10));
        out[i][1] = (WORD)(oy >= 0 ? oy >> 10 : -((-oy) >> 10));
    }
    out[n][0] = x1, out[n][1] = y1;
    return (int)n + 1;
}

/* ---------------------------------------------------------------- banks */

static void bank_free(Bank *b)
{
    UWORD i;
    if (b->img) {
        for (i = 0; i < b->n; i++)
            if (b->img[i].alt)
                FreeVec(b->img[i].alt);
        FreeVec(b->img);
    }
    if (b->file)
        file_put(b->file);
    memset(b, 0, sizeof *b);
}

/* Parse an H2OB bank at p (inside a file loaded at file). */
static BOOL bank_parse(Bank *b, UBYTE *p, ULONG avail)
{
    UWORD i;
    UBYTE *blob;
    if (avail < 12 || memcmp(p, "H2OB", 4))
        return FALSE;
    b->n = be16(p + 4);
    if (avail < 8 + b->n * 24UL + 4)
        return FALSE;
    blob = p + 8 + b->n * 24UL + 4;
    if (!(b->img = AllocVec(b->n * (ULONG)sizeof(Img) + 4, MEMF_CLEAR)))
        return FALSE;
    for (i = 0; i < b->n; i++) {
        const UBYTE *r = p + 8 + i * 24UL;
        Img *im = &b->img[i];
        ULONG img = be32(r + 12), mask = be32(r + 16), shadow = be32(r + 20);
        im->ox = (WORD)be16(r);
        im->oy = (WORD)be16(r + 2);
        im->w = be16(r + 4);
        im->h = be16(r + 6);
        im->srow = (UWORD)(((im->w + 15) >> 4) * 2);
#ifdef H2_RTG
        (void)shadow;
        im->img = img != NO_DATA ? blob + img : NULL;
        im->mask = im->shadow = NULL;
        im->len = img != NO_DATA ? mask : 0;
#else
        im->img = img != NO_DATA ? blob + img : NULL;
        im->mask = img != NO_DATA ? blob + mask : NULL;
        im->shadow = shadow != NO_DATA ? blob + shadow : NULL;
        im->len = (ULONG)im->srow * im->h * 10;
#endif
    }
    return TRUE;
}

static BOOL bank_load(Bank *b, const char *icn)
{
    char name[32];
    if (b->file)
        return TRUE;
    strcpy(name, icn);
    strcat(name, ".obj");
    if (!(b->file = file_get(data_dir, name, &b->len)))
        return FALSE;
    if (!bank_parse(b, b->file, b->len)) {
        Printf("%s: not an H2OB bank\n", (ULONG)name);
        bank_free(b);
        return FALSE;
    }
    return TRUE;
}

/* Each row's bits reversed and moved left by the row's padding (srow * 8 - w < 16 bits). */
__attribute__((optimize("no-tree-loop-distribute-patterns"))) /* no memset call a row */
static void mirror_rows(const UBYTE *s, UBYTE *d, UWORD srow, UWORD w, ULONG rows)
{
    /* each output byte from two reversed source bytes, the second one carried to the next
     * (one table look-up a byte, no copy of the row) */
    UWORD sh = (UWORD)(srow * 8 - w), by = sh >> 3, bi = sh & 7, nb = (UWORD)(8 - bi), i;
    if (srow <= MIRROR_MAX && !(srow & 1)) {
        mirror_lrows(s, d, srow, w, rows, rev8); /* cpumerge.asm: the same, 2-3 times as fast */
        return;
    }
    while (rows--) {
        const UBYTE *e = s + srow - by;
        UBYTE *o = d;
        if (!bi)
            for (i = (UWORD)(srow - by); i; i--)
                *o++ = rev8[*--e];
        else {
            UWORD c = rev8[*--e];
            for (i = (UWORD)(srow - by - 1); i; i--) {
                UWORD n = rev8[*--e];
                *o++ = (UBYTE)((c << bi) | (n >> nb));
                c = n;
            }
            *o++ = (UBYTE)(c << bi);
        }
        for (i = by; i; i--)
            *o++ = 0;
        s += srow;
        d += srow;
    }
}

/* Mirror an image's data from (img, mask, shadow) into dst (same layout, back to back). */

static void mirror_img(const Img *im, const UBYTE *img, const UBYTE *mask, const UBYTE *shadow, UBYTE *dimg,
                       UBYTE *dmask, UBYTE *dshadow)
{
    if (img) {
        mirror_rows(img, dimg, im->srow, im->w, (ULONG)im->h * 8);
        mirror_rows(mask, dmask, im->srow, im->w, im->h);
    }
    if (shadow)
        mirror_rows(shadow, dshadow, im->srow, im->w, im->h);
}

/* The image data for orientation flip. */
static void img_view(Img *im, BOOL flip, const UBYTE **img, const UBYTE **mask, const UBYTE **shadow)
{
    ULONG ps = (ULONG)im->srow * im->h;
    if ((flip ? 1 : 0) == im->native_flip || !im->w) {
        *img = im->img, *mask = im->mask, *shadow = im->shadow;
        return;
    }
    if (!im->alt) {
        if (!(im->alt = alloc_spare(ps * 10 + 4, MEMF_ANY))) {
            *img = im->img, *mask = im->mask, *shadow = im->shadow; /* out of memory: unmirrored */
            return;
        }
        mirror_img(im, im->img, im->mask, im->shadow, im->alt, im->alt + ps * 8, im->alt + ps * 9);
        stats.mirrored++;
    }
    *img = im->img ? im->alt : NULL;
    *mask = im->img ? im->alt + ps * 8 : NULL;
    *shadow = im->shadow ? im->alt + ps * 9 : NULL;
}

/* Mirror a whole bank in place (for monsters only defenders use). */
static void bank_mirror_native(Bank *b)
{
    UWORD i;
#ifdef H2_RTG
    (void)b, (void)i; /* RTG: drawn mirrored from the same runs */
    return;
#endif
    for (i = 0; i < b->n; i++) {
        Img *im = &b->img[i];
        ULONG ps = (ULONG)im->srow * im->h;
        UBYTE *t;
        if (!im->w || (!im->img && !im->shadow))
            continue;
        if (!(t = alloc_spare(ps * 10 + 4, MEMF_ANY)))
            return;
        mirror_img(im, im->img, im->mask, im->shadow, t, t + ps * 8, t + ps * 9);
        if (im->img) {
            CopyMem(t, im->img, ps * 8);
            CopyMem(t + ps * 8, im->mask, ps);
        }
        if (im->shadow)
            CopyMem(t + ps * 9, im->shadow, ps);
        FreeVec(t);
        im->native_flip = 1;
    }
}

static void mon_free(Mon *m)
{
    bank_free(&m->bank);
    memset(m, 0, sizeof *m);
}

static BOOL mon_load(UWORD id, BOOL mirrored)
{
    Mon *m = &mons[id];
    char name[32];
    const UBYTE *f, *p;
    ULONG ob;
    UWORD n, i, nseq;
    if (m->loaded)
        return TRUE;
    if (!battle_monster_icn(id))
        return FALSE;
    strcpy(name, battle_monster_icn(id));
    strcat(name, ".mon");
    /* mirrored: its own copy, not the file cache's (bank_mirror_native writes into it; file_put
     * frees a buffer the cache does not hold) */
#ifdef H2_RTG
    mirrored = FALSE; /* (nothing is mirrored in place: the file cache's buffer serves) */
#endif
    if (!(m->bank.file = mirrored ? load_data(data_dir, name, &m->bank.len, MEMF_ANY) : file_get(data_dir, name, &m->bank.len)))
        return FALSE;
    f = m->bank.file;
    ob = be32(f + 8);
    if (memcmp(f, "H2MN", 4) || be16(f + 4) != 1 || ob >= m->bank.len || !bank_parse(&m->bank, m->bank.file + ob, m->bank.len - ob)) {
        Printf("%s: not a version 1 monster bank\n", (ULONG)name);
        bank_free(&m->bank);
        return FALSE;
    }
    p = f + 12;
    m->id = id;
    m->eye_x = (WORD)be16(p);
    m->eye_y = (WORD)be16(p + 2);
    m->move_speed = be16(p + 4);
    m->shoot_speed = be16(p + 6);
    m->flight_speed = be16(p + 8);
    m->idle_delay = be16(p + 10);
    m->tc_left = (WORD)be16(p + 12);
    m->tc_right = (WORD)be16(p + 14);
    for (i = 0; i < 3; i++) {
        m->proj[i][0] = (WORD)be16(p + 16 + i * 4);
        m->proj[i][1] = (WORD)be16(p + 18 + i * 4);
    }
    m->nangles = p[28];
    m->nidle = p[29];
    for (i = 0; i < 12; i++)
        m->angles[i] = (WORD)be16(p + 30 + i * 2);
    for (i = 0; i < 5; i++)
        m->prio[i] = be16(p + 54 + i * 2);
    p += 64;
    nseq = be16(p);
    p += 2;
    for (i = 0; i < BSEQ_COUNT; i++) {
        m->first[i] = i < nseq ? be16(p + i * 4) : 0;
        m->len[i] = i < nseq ? be16(p + i * 4 + 2) : 0;
    }
    p += nseq * 4;
    n = be16(p);
    m->frames = p + 2;
    m->xoff = (const BYTE *)(p + 2 + ((n + 1) & ~1));
    if (battle_missile_icn(id)) {
        for (i = 0; i < 8; i++)
            if (!strcmp(missile_names[i], battle_missile_icn(id)) && bank_load(&b_missile[i], missile_names[i]))
                m->missile = &b_missile[i];
    }
    if (mirrored)
        bank_mirror_native(&m->bank);
    m->loaded = TRUE;
    return TRUE;
}

ULONG bgfx_bank_bytes(void)
{
    ULONG n = 0;
    int i;
    UWORD k;
    for (i = 0; i < BATTLE_MONSTERS; i++)
        if (mons[i].loaded) {
            n += mons[i].bank.len;
            for (k = 0; k < mons[i].bank.n; k++)
                if (mons[i].bank.img[k].alt)
                    n += mons[i].bank.img[k].len;
        }
    n += b_bg.len + b_frng.len + b_covr.len + b_misc.len + b_textbar.len + b_hero[0].len + b_hero[1].len;
    n += b_castle.len + b_castbg.len + b_moat.len + b_catapult.len;
    for (i = 0; i < 32; i++)
        n += b_cobj[i].len;
    for (i = 0; i < 8; i++)
        n += b_missile[i].len;
    return n;
}

/* ---------------------------------------------------------------- geometry (battle_cell.cpp) */

void bgfx_cell_pos(int cell, WORD *x, WORD *y)
{
    int row = cell / BATTLE_COLS, col = cell % BATTLE_COLS;
    *x = (WORD)(89 - ((row & 1) ? BATTLE_CELL_W / 2 : 0) + BATTLE_CELL_W * col);
    *y = (WORD)(62 + (BATTLE_CELL_H - (BATTLE_CELL_H - BATTLE_CELL_SIDE) / 2) * row);
}

static BOOL in_abc(LONG bx, LONG by, LONG x1, LONG y1, LONG x2, LONG y2, LONG x3, LONG y3)
{
    LONG a = (x1 - bx) * (y2 - y1) - (x2 - x1) * (y1 - by);
    LONG b = (x2 - bx) * (y3 - y2) - (x3 - x2) * (y2 - by);
    LONG c = (x3 - bx) * (y1 - y3) - (x1 - x3) * (y3 - by);
    return (a >= 0 && b >= 0 && c >= 0) || (a < 0 && b < 0 && c < 0);
}

/* Battle::Cell::GetTriangleDirection */
static UWORD cell_dir(int cell, WORD px, WORD py)
{
    const LONG infl = 12;
    WORD x, y;
    LONG ox, oy, ex, c[7][2], ptx = infl * px, pty = infl * py, h1x, h1y, h2x, h2y, h4x, h4y, h5x, h5y;
    bgfx_cell_pos(cell, &x, &y);
    ox = infl * x;
    oy = infl * y;
    ex = infl * (BATTLE_CELL_H - BATTLE_CELL_SIDE) / 2;
    c[0][0] = ox + infl * BATTLE_CELL_W / 2, c[0][1] = oy + infl * BATTLE_CELL_H / 2;
    c[1][0] = ox, c[1][1] = oy + ex;
    c[2][0] = c[0][0], c[2][1] = oy;
    c[3][0] = ox + infl * BATTLE_CELL_W, c[3][1] = c[1][1];
    c[5][0] = c[0][0], c[5][1] = oy + infl * BATTLE_CELL_H;
    c[4][0] = c[3][0], c[4][1] = c[5][1] - ex;
    c[6][0] = ox, c[6][1] = c[4][1];
    h1x = (c[1][0] + c[2][0]) / 2, h1y = (c[1][1] + c[2][1]) / 2;
    h2x = (c[2][0] + c[3][0]) / 2, h2y = (c[2][1] + c[3][1]) / 2;
    h4x = (c[4][0] + c[5][0]) / 2, h4y = (c[4][1] + c[5][1]) / 2;
    h5x = (c[5][0] + c[6][0]) / 2, h5y = (c[5][1] + c[6][1]) / 2;
    if (ptx == c[0][0] && pty == c[0][1])
        return BGFX_DIR_CENTER;
    if (in_abc(ptx, pty, c[0][0], c[0][1], c[1][0], c[1][1], h1x, h1y))
        return BGFX_DIR_TOP_LEFT;
    if (in_abc(ptx, pty, c[0][0], c[0][1], h1x, h1y, h2x, h2y))
        return BGFX_DIR_TOP;
    if (in_abc(ptx, pty, c[0][0], c[0][1], h2x, h2y, c[3][0], c[3][1]))
        return BGFX_DIR_TOP_RIGHT;
    if (in_abc(ptx, pty, c[0][0], c[0][1], c[3][0], c[3][1], c[4][0], c[4][1]))
        return BGFX_DIR_RIGHT;
    if (in_abc(ptx, pty, c[0][0], c[0][1], c[4][0], c[4][1], h4x, h4y))
        return BGFX_DIR_BOTTOM_RIGHT;
    if (in_abc(ptx, pty, c[0][0], c[0][1], h4x, h4y, h5x, h5y))
        return BGFX_DIR_BOTTOM;
    if (in_abc(ptx, pty, c[0][0], c[0][1], h5x, h5y, c[6][0], c[6][1]))
        return BGFX_DIR_BOTTOM_LEFT;
    if (in_abc(ptx, pty, c[0][0], c[0][1], c[1][0], c[1][1], c[6][0], c[6][1]))
        return BGFX_DIR_LEFT;
    return BGFX_DIR_NONE;
}

int bgfx_cell_at(WORD x, WORD y, UWORD *dir)
{
    int i;
    for (i = 0; i < BATTLE_CELLS; i++) {
        WORD cx, cy;
        UWORD d;
        bgfx_cell_pos(i, &cx, &cy);
        /* the triangles all lie inside the cell's rectangle: skip the far ones */
        if (x < cx - 1 || x > cx + BATTLE_CELL_W + 1 || y < cy - 1 || y > cy + BATTLE_CELL_H + 1)
            continue;
        if ((d = cell_dir(i, x, y)) != BGFX_DIR_NONE) {
            if (dir)
                *dir = d;
            return i;
        }
    }
    if (dir)
        *dir = BGFX_DIR_NONE;
    return -1;
}

static int tail_of(const BUnit *u)
{
    if (!u->wide || u->head < 0)
        return -1;
    return u->reflect ? u->head + 1 : u->head - 1;
}

/* Unit::GetRectPosition: the head cell's rectangle, joined with the tail's. */
static void unit_rect(const BUnit *u, WORD *x, WORD *y, WORD *w)
{
    WORD tx, ty;
    bgfx_cell_pos(u->head, x, y);
    *w = BATTLE_CELL_W;
    if (u->wide) {
        bgfx_cell_pos(tail_of(u), &tx, &ty);
        if (tx < *x)
            *x = tx;
        *w = 2 * BATTLE_CELL_W;
    }
}

static BOOL unit_contains(const BUnit *u, int cell) { return u->head == cell || (u->wide && tail_of(u) == cell); }

/* ---------------------------------------------------------------- drawing into a fast buffer */

/* Draw a w x h image at (x, y) into buf, clipped to c. img NULL with colour >= 0: fill the
 * mask with that colour; mask NULL: only the shadow. Each source word covers two
 * destination words, written as one longword at a word address. */
static void put_img_c(UBYTE *buf, const UBYTE *img, const UBYTE *mask, const UBYTE *shadow, UWORD w, UWORD h,
                      UWORD srow, WORD x, WORD y, WORD colour, const BRect *c)
{
    WORD r0 = 0, r1 = (WORD)h, ws = (WORD)(x >> 4), sh = (WORD)(16 - (x & 15)), nw = (WORD)(srow >> 1);
    WORD cw0 = (WORD)(c->x0 >> 4), cw1 = (WORD)(c->x1 >> 4), k0, k1, k, r, p;
    ULONG cm0, cm1;
    (void)w;
    if (y < c->y0)
        r0 = (WORD)(c->y0 - y);
    if (y + r1 > c->y1)
        r1 = (WORD)(c->y1 - y);
    k0 = (WORD)(cw0 - ws - 1);
    if (k0 < 0)
        k0 = 0;
    k1 = (WORD)(cw1 - ws);
    if (k1 > nw)
        k1 = nw;
    if (r0 >= r1 || k0 >= k1)
        return;
    /* The edge longwords may reach outside the clip: mask those words out. */
    cm0 = (ws + k0 >= cw0 ? 0xFFFF0000UL : 0) | (ws + k0 + 1 >= cw0 && ws + k0 + 1 < cw1 ? 0xFFFFUL : 0);
    cm1 = (ws + k1 - 1 >= cw0 ? 0xFFFF0000UL : 0) | (ws + k1 < cw1 ? 0xFFFFUL : 0);
    if (k1 - 1 == k0)
        cm0 &= cm1;
    for (r = r0; r < r1; r++) {
        UBYTE *dl = buf + (LONG)(y + r) * LINE + ws * 2;
        if (mask) {
            const UWORD *ms = (const UWORD *)(mask + (ULONG)r * srow);
            const UWORD *is = img ? (const UWORD *)(img + (ULONG)r * srow * 8) : NULL;
            for (k = k0; k < k1; k++) {
                ULONG m = (ULONG)ms[k] << sh, nm;
                ULONG *d = (ULONG *)(dl + k * 2);
                if (k == k0)
                    m &= cm0;
                else if (k == k1 - 1)
                    m &= cm1;
                if (!m)
                    continue;
                nm = ~m;
                if (is) {
                    const UWORD *ip = is + k;
                    d[0] = (d[0] & nm) | (((ULONG)ip[0] << sh) & m);
                    d[1 * PL] = (d[1 * PL] & nm) | (((ULONG)ip[nw] << sh) & m);
                    d[2 * PL] = (d[2 * PL] & nm) | (((ULONG)ip[2 * nw] << sh) & m);
                    d[3 * PL] = (d[3 * PL] & nm) | (((ULONG)ip[3 * nw] << sh) & m);
                    d[4 * PL] = (d[4 * PL] & nm) | (((ULONG)ip[4 * nw] << sh) & m);
                    d[5 * PL] = (d[5 * PL] & nm) | (((ULONG)ip[5 * nw] << sh) & m);
                    d[6 * PL] = (d[6 * PL] & nm) | (((ULONG)ip[6 * nw] << sh) & m);
                    d[7 * PL] = (d[7 * PL] & nm) | (((ULONG)ip[7 * nw] << sh) & m);
                } else {
                    for (p = 0; p < 8; p++) {
                        ULONG *dp = (ULONG *)((UBYTE *)d + p * PROW);
                        *dp = (colour >> p) & 1 ? *dp | m : *dp & nm;
                    }
                }
            }
        }
        if (shadow) {
            const UWORD *ss = (const UWORD *)(shadow + (ULONG)r * srow);
            for (k = k0; k < k1; k++) {
                ULONG m = (ULONG)ss[k] << sh;
                if (k == k0)
                    m &= cm0;
                else if (k == k1 - 1)
                    m &= cm1;
                if (m)
                    *(ULONG *)(dl + k * 2 + 7 * PROW) |= m;
            }
        }
    }
}

/* put_img by merge_run (cpumerge.asm), one destination longword at a time (each written once,
 * where put_img_c merges every source word into two): the left edge column, the middle, the
 * right edge column, each edge through its mask. merge_run reads up to 4 bytes before and after
 * a row: inside the image's block or its neighbours (load_data's 4 spare bytes at the end), the
 * bits from there masked off. Clipped as put_img_c (to c's 16-pixel words). Images with a
 * fill colour: put_img_c. */
static void put_img(UBYTE *buf, const UBYTE *img, const UBYTE *mask, const UBYTE *shadow, UWORD w, UWORD h,
                    UWORD srow, WORD x, WORD y, WORD colour, const BRect *c)
{
    WORD r0 = 0, r1 = (WORD)h, px0, px1, j0, j1;
    WORD cx0 = (WORD)(c->x0 & ~15), cx1 = (WORD)(c->x1 & ~15);
    ULONG em0, em1;
    LONG off0;
    if (img == NULL && colour >= 0) {
        put_img_c(buf, img, mask, shadow, w, h, srow, x, y, colour, c);
        return;
    }
    if (!mask)
        img = NULL;
    if (!mask && !shadow)
        return;
    if (y < c->y0)
        r0 = (WORD)(c->y0 - y);
    if (y + r1 > c->y1)
        r1 = (WORD)(c->y1 - y);
    px0 = x > cx0 ? x : cx0;
    px1 = x + (WORD)(srow * 8) < cx1 ? (WORD)(x + srow * 8) : cx1;
    if (r0 >= r1 || px0 >= px1)
        return;
    j0 = (WORD)(px0 >> 5), j1 = (WORD)((px1 - 1) >> 5);
    em0 = 0xFFFFFFFFUL >> (px0 & 31);
    em1 = 0xFFFFFFFFUL << (31 - ((px1 - 1) & 31));
    if (j0 == j1)
        em0 &= em1;
    off0 = (LONG)j0 * 32 - x;
    {
        LONG b = off0 >= 0 ? off0 >> 3 : -((7 - off0) >> 3);
        MergeRun3 m3;
        m3.r.dest = (ULONG *)(buf + (LONG)(y + r0) * LINE) + j0;
        m3.r.dstep = PROW;
        m3.r.mask = mask ? mask + (LONG)r0 * srow + b : NULL;
        m3.r.img = mask ? img + (LONG)r0 * srow * 8 + b : NULL;
        m3.r.shadow = shadow ? shadow + (LONG)r0 * srow + b : NULL;
        m3.r.sstep = srow;
        m3.r.n = (UWORD)(j1 - j0 + 1);
        m3.r.sh = (UWORD)(off0 - b * 8);
        m3.r.emask = em0;
        m3.elast = em1;
        m3.r.rows = (UWORD)(r1 - r0);
        m3.r.dnext = LINE;
        m3.r.mnext = srow;
        m3.r.inext = (LONG)srow * 8;
        merge_run3(&m3); /* the left edge, the middle, the right edge in one pass */
    }
}


#ifdef H2_RTG
/* An Img as chunky.c's sprite, and the chunky view of a full-screen buffer. */
static void img_sr(const Img *im, SpriteRec *sr)
{
    memset(sr, 0, sizeof *sr);
    sr->ox = im->ox, sr->oy = im->oy, sr->w = im->w, sr->h = im->h;
    sr->fast = (UBYTE *)im->img;
    sr->img = im->img ? 0 : NO_DATA;
    sr->len = im->len;
    sr->mask = sr->shadow = NO_DATA;
}

static Chunky buf_ck(UBYTE *buf)
{
    Chunky k;
    k.base = buf, k.pitch = LINE, k.w = BGFX_W, k.h = BGFX_H;
    return k;
}

static void draw_img(UBYTE *buf, Img *im, WORD x, WORD y, BOOL flip, WORD colour, const BRect *c)
{
    SpriteRec sr;
    Chunky k;
    if (!im || !im->w || !im->img)
        return;
    img_sr(im, &sr);
    k = buf_ck(buf);
    flip = (flip ? 1 : 0) ^ im->native_flip;
    if (colour >= 0)
        ck_sprite_colour(&k, (const CkClip *)c, &sr, x, y, flip, (UBYTE)colour);
    else if (im->map)
        ck_sprite_fx(&k, (const CkClip *)c, &sr, x, y, flip, im->map, 16, FALSE);
    else
        ck_sprite(&k, (const CkClip *)c, &sr, x, y, flip);
}
#else
static void draw_img(UBYTE *buf, Img *im, WORD x, WORD y, BOOL flip, WORD colour, const BRect *c)
{
    const UBYTE *img, *mask, *shadow;
    if (!im || !im->w)
        return;
    img_view(im, flip, &img, &mask, &shadow);
    if (colour >= 0) {
        if (mask)
            put_img(buf, NULL, mask, NULL, im->w, im->h, im->srow, x, y, colour, c);
    } else
        put_img(buf, img, mask, shadow, im->w, im->h, im->srow, x, y, -1, c);
}

#endif

/* Copy rectangle r (x 32-aligned) between two interleaved buffers (RTG: chunky). */
static void copy_rect(UBYTE *dst, const UBYTE *src, const BRect *r)
{
#ifdef H2_RTG
    WORD y;
    ULONG off = (ULONG)r->y0 * LINE + r->x0, n = (ULONG)(r->x1 - r->x0);
    for (y = r->y0; y < r->y1; y++, off += LINE)
        CopyMem((APTR)(src + off), dst + off, n);
    return;
#endif
{
    WORD n = (WORD)((r->x1 - r->x0) >> 5);
    ULONG off = (ULONG)r->y0 * LINE + (r->x0 >> 3);
    if (r->x0 == 0 && r->x1 == BGFX_W) {
        CopyMemQuick((APTR)(src + off), dst + off, (ULONG)(r->y1 - r->y0) * LINE - (PROW - BGFX_W / 8));
        return;
    }
    if (n > 0 && r->y1 > r->y0) /* the plane rows of all its lines: one run of rows PROW apart */
        copy_lrows(src + off, dst + off, (ULONG)n, (ULONG)(r->y1 - r->y0) * 8, PROW);
}
}

/* Rectangle r (x 32-aligned) of the composite into chip buffer b, through its mirror. */
static BOOL rect_ok(const BRect *r, const char *what);
static void to_chip(int b, const BRect *r)
{
    WORD y, p, n = (WORD)((r->x1 - r->x0) >> 5);
    ULONG off = (ULONG)r->y0 * LINE + (r->x0 >> 3);
    BOOL whole = r->x0 == 0 && r->x1 == BGFX_W && r->y0 == 0 && r->y1 == BGFX_H;
    if (!rect_ok(r, "copy"))
        return;
    if (!chip_mirror[b] || !mirror_ok[b] || whole) {
        copy_rect(chip[b], comp, r);
        if (chip_mirror[b])
            copy_rect(chip_mirror[b], comp, r);
        if (whole && chip_mirror[b])
            mirror_ok[b] = TRUE;
        return;
    }
    for (y = r->y0; y < r->y1; y++, off += LINE)
        for (p = 0; p < 8; p++) {
            const ULONG *s = (const ULONG *)(comp + off + p * PROW);
            ULONG *m = (ULONG *)(chip_mirror[b] + off + p * PROW), *d = (ULONG *)(chip[b] + off + p * PROW);
            WORD i;
            for (i = n; i > 0; i--, s++, m++, d++)
                if (*s != *m)
                    *m = *d = *s;
        }
}

static void plot(UBYTE *buf, WORD x, WORD y, UBYTE colour, const BRect *c)
{
    UBYTE *d, bit;
    int p;
    if (x < c->x0 || x >= c->x1 || y < c->y0 || y >= c->y1)
        return;
#ifdef H2_RTG
    (void)d, (void)bit, (void)p;
    buf[(LONG)y * LINE + x] = colour;
    return;
#endif
    d = buf + (LONG)y * LINE + (x >> 3);
    bit = (UBYTE)(0x80 >> (x & 7));
    for (p = 0; p < 8; p++, d += PROW)
        *d = (colour >> p) & 1 ? *d | bit : *d & ~bit;
}

/* fheroes2::DrawLine (Bresenham) */
static void draw_line(UBYTE *buf, WORD x0, WORD y0, WORD x1, WORD y1, UBYTE colour, const BRect *c)
{
    WORD dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    WORD sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        WORD e2;
        plot(buf, x0, y0, colour, c);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = (WORD)(2 * err);
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void planes_of(UBYTE *buf, UBYTE *pl[8])
{
    int p;
    for (p = 0; p < 8; p++)
#ifdef H2_RTG
        pl[p] = buf; /* chunky: text.c uses pl[0] */
#else
        pl[p] = buf + p * PROW;
#endif
}

/* ---------------------------------------------------------------- the background */

static const BRect screen_rect = { 0, 0, BGFX_W, BGFX_H };

static void draw_status(void)
{
    UBYTE *pl[8];
    BRect r = { 0, BGFX_FIELD_H, BGFX_W, BGFX_H };
    Img *up = b_textbar.n > 9 ? &b_textbar.img[8] : NULL, *lo = b_textbar.n > 9 ? &b_textbar.img[9] : NULL;
    WORD sx;
    if (!up)
        return;
    /* Interface constructor: auto and settings buttons on the left, skip on the right,
     * the two status lines between them. */
    sx = (WORD)b_textbar.img[6].w;
    draw_img(bg, &b_textbar.img[4 + (pressed_button == BGFX_BUTTON_AUTO)], 0,
             (WORD)(BGFX_H - b_textbar.img[6].h - b_textbar.img[4].h), FALSE, -1, &r);
    draw_img(bg, &b_textbar.img[6 + (pressed_button == BGFX_BUTTON_SETTINGS)], 0, (WORD)(BGFX_H - b_textbar.img[6].h),
             FALSE, -1, &r);
    draw_img(bg, up, sx, BGFX_FIELD_H, FALSE, -1, &r);
    draw_img(bg, lo, sx, (WORD)(BGFX_FIELD_H + up->h), FALSE, -1, &r);
    draw_img(bg, &b_textbar.img[pressed_button == BGFX_BUTTON_SKIP], (WORD)(BGFX_W - b_textbar.img[0].w),
             (WORD)(BGFX_H - b_textbar.img[0].h), FALSE, -1, &r);
    planes_of(bg, pl);
    {
        TextClip tc;
        tc.x0 = sx, tc.x1 = (WORD)(sx + up->w), tc.y0 = BGFX_FIELD_H, tc.y1 = BGFX_H;
        if (status_top[0])
            text_draw_clip(pl, LINE, &tc, (WORD)(sx + (up->w - (WORD)text_width(status_top, UI_FONT_NORMAL)) / 2),
                           BGFX_FIELD_H + 4, status_top, UI_FONT_NORMAL, UI_TEXT_WHITE);
        if (status_bottom[0])
            text_draw_clip(pl, LINE, &tc, (WORD)(sx + (up->w - (WORD)text_width(status_bottom, UI_FONT_NORMAL)) / 2),
                           (WORD)(BGFX_FIELD_H + up->h), status_bottom, UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
    mark(&r);
}

/* Interface::_redrawBattleGround */
static void build_background(void)
{
    BRect field = { 0, 0, BGFX_W, BGFX_FIELD_H };
    int i;
    memset(bg, 0, BUF_BYTES);
    if (b_bg.n)
        draw_img(bg, &b_bg.img[0], b_bg.img[0].ox, b_bg.img[0].oy, FALSE, -1, &field);
    if (b_frng.n)
        draw_img(bg, &b_frng.img[0], b_frng.img[0].ox, b_frng.img[0].oy, FALSE, -1, &field);
    if (b_covr.n)
        draw_img(bg, &b_covr.img[0], b_covr.img[0].ox, b_covr.img[0].oy, FALSE, -1, &field);
    if (bscene.siege && b_castbg.n > 1) {
        /* the castle's ground, the moat */
        draw_img(bg, &b_castbg.img[1], b_castbg.img[1].ox, b_castbg.img[1].oy, FALSE, -1, &field);
        if (bscene.moat && b_moat.n)
            draw_img(bg, &b_moat.img[0], b_moat.img[0].ox, b_moat.img[0].oy, FALSE, -1, &field);
    }
    if (bscene.grid && b_misc.n)
        for (i = 0; i < BATTLE_CELLS; i++) {
            WORD x, y;
            bgfx_cell_pos(i, &x, &y);
            /* DrawHexagon: CMBTMISC 0 one line lower, its colour 0 replaced by the grid green */
            draw_img(bg, &b_misc.img[0], x, (WORD)(y + 1), FALSE, grid_colour, &field);
        }
    for (i = 0; i < BATTLE_CELLS; i++) {
        int o = battle_cobj_of(bscene.cell_obj[i]);
        WORD x, y;
        if (o < 0 || !battle_cobj_is_ground(bscene.cell_obj[i]) || !b_cobj[o].n)
            continue;
        bgfx_cell_pos(i, &x, &y);
        draw_img(bg, &b_cobj[o].img[0], (WORD)(x + BATTLE_CELL_W / 2 + b_cobj[o].img[0].ox),
                 (WORD)(y + BATTLE_CELL_H + b_cobj[o].img[0].oy + BATTLE_CELL_Y_OFFSET), FALSE, -1, &field);
    }
    if (bscene.siege && b_castbg.n > 4) { /* the castle's top wall */
        Img *tw = &b_castbg.img[bscene.fortified ? 4 : 3];
        draw_img(bg, tw, tw->ox, tw->oy, FALSE, -1, &field);
    }
    draw_status();
}

/* DrawHexagonShadow(alpha, horizSpace): only its shape matters here (one shadow level). */
static void make_hex_shadow(UBYTE *m, int hs)
{
    int i, x, y;
    WORD rx = (WORD)hs, ry = 12, rw = (WORD)(BATTLE_CELL_W + 1 - hs * 2), rh = 30;
    memset(m, 0, 52 * 6);
    for (i = 0; i < BATTLE_CELL_W / 2; i += 2) {
        for (y = ry; y < ry + rh; y++)
            for (x = rx; x < rx + rw; x++)
                if (x >= 0 && x < BATTLE_CELL_W && y >= 0 && y < BATTLE_CELL_H)
                    m[y * 6 + (x >> 3)] |= (UBYTE)(0x80 >> (x & 7));
        ry--;
        rh += 2;
        rx += i == 0 ? 1 : 2;
        rw -= i == 0 ? 2 : 4;
    }
}

#ifdef H2_RTG
/* RTG: a hexagon mask (44 x 52, 6 bytes a row) as runs of transform t, into im (data in *mem). */
static UBYTE *hex_mem[2];
static void hex_runs(Img *im, const UBYTE *m, UBYTE **mem, UBYTE t)
{
    static UBYTE kind[44 * 52], pix[44 * 52];
    int x, y;
    ULONG n;
    for (y = 0; y < 52; y++)
        for (x = 0; x < 44; x++)
            kind[y * 44 + x] = (UBYTE)(m[y * 6 + (x >> 3)] & (0x80 >> (x & 7)) ? t : 0);
    memset(pix, 0, sizeof pix);
    n = ck_encode(pix, kind, 44, 52, NULL);
    FreeVec(*mem);
    if (!(*mem = AllocVec(n + 4, MEMF_ANY)))
        return;
    ck_encode(pix, kind, 44, 52, *mem);
    im->img = *mem;
    im->len = n;
    im->mask = im->shadow = NULL;
}
#endif

/* The shading's hexagon (shade_mask) at each of the 32 bit offsets in a longword: 3 longwords a
 * row. hex_or puts one into a bit plane with a few ORs a row, as or_bits (put_img) would. */
static ULONG hexpre[32][52][3];

static void hex_prepare(void)
{
    int sh, r;
    for (r = 0; r < 52; r++) {
        const UBYTE *m = shade_mask + r * 6;
        ULONG hi = ((ULONG)m[0] << 24) | ((ULONG)m[1] << 16) | ((ULONG)m[2] << 8) | m[3];
        ULONG lo = ((ULONG)m[4] << 24) | ((ULONG)m[5] << 16);
        for (sh = 0; sh < 32; sh++) {
            hexpre[sh][r][0] = hi >> sh;
            hexpre[sh][r][1] = sh ? (hi << (32 - sh)) | (lo >> sh) : lo;
            hexpre[sh][r][2] = sh ? lo << (32 - sh) : 0;
        }
    }
}

/* The hexagon at (x, y) ORed into bit plane pl (PROW bytes a row), clipped to c (x 32-aligned). */
static void hex_or(UBYTE *pl, WORD x, WORD y, const BRect *c)
{
    WORD r0 = 0, r1 = 52, r, col0 = (WORD)(x >> 5), k0 = 0, k1 = 3;
    const ULONG (*pre)[3] = hexpre[x & 31];
    if (y < c->y0)
        r0 = (WORD)(c->y0 - y);
    if (y + r1 > c->y1)
        r1 = (WORD)(c->y1 - y);
    if (col0 < (c->x0 >> 5))
        k0 = (WORD)((c->x0 >> 5) - col0);
    if (col0 + 3 > (c->x1 >> 5))
        k1 = (WORD)((c->x1 >> 5) - col0);
    if (r0 >= r1 || k0 >= k1)
        return;
    for (r = r0; r < r1; r++) {
        ULONG *d = (ULONG *)(pl + (LONG)(y + r) * PROW) + col0;
        WORD k;
        for (k = k0; k < k1; k++)
            d[k] |= pre[r][k];
    }
}

/* ---------------------------------------------------------------- animation */

static UWORD seq_len(const BUnit *u, int s) { return u->mon ? u->mon->len[s] : 0; }

static Img *unit_img(const BUnit *u)
{
    const Mon *m = u->mon;
    UWORD idx;
    if (!m || !m->len[u->seq])
        return NULL;
    idx = (UWORD)(u->fi < m->len[u->seq] ? u->fi : m->len[u->seq] - 1);
    if (u->rev)
        idx = (UWORD)(m->len[u->seq] - 1 - idx);
    idx = m->frames[m->first[u->seq] + idx];
    return idx < m->bank.n ? &m->bank.img[idx] : NULL;
}

static LONG frame_xoff(const BUnit *u)
{
    const Mon *m = u->mon;
    if (!m || u->fi >= m->len[u->seq])
        return 0;
    return m->xoff[m->first[u->seq] + u->fi];
}

static ULONG idle_wait(const BUnit *u)
{
    /* RandomizedDelay: 0.75 .. 1.25 of the BIN file's idle delay */
    UWORD d = u->mon ? u->mon->idle_delay : 0, half = (UWORD)(d / 2);
    return d ? (rnd(half + 1) + half * 3UL / 2) << (detail == BGFX_DETAIL_REDUCED) : 0; /* reduced: twice as long */
}

static void stand(BUnit *u, ULONG t)
{
    u->act = u->head >= 0 ? A_NONE : A_GONE;
    u->seq = BSEQ_STATIC;
    u->fi = 0;
    u->rev = 0;
    u->idling = FALSE;
    u->moving = u->flying = FALSE;
    u->idle_at = t + idle_wait(u);
}

/* Start sequence s at time t; FALSE if the monster has no such animation. */
static BOOL play(BUnit *u, int s, UWORD delay, ULONG t, UBYTE end)
{
    if (!seq_len(u, s))
        return FALSE;
    u->seq = (UBYTE)s;
    u->fi = 0;
    u->rev = 0;
    u->idling = FALSE;
    u->delay = delay ? delay : 1;
    u->t_next = t + u->delay;
    u->end = end;
    return TRUE;
}

static void set_position(BUnit *u, int head) { u->head = (BYTE)head; }

static void swap_reflection(BUnit *u, BOOL reflect)
{
    /* Unit::SetReflection: a wide unit's head and tail change places */
    if ((u->reflect != 0) != (reflect != 0)) {
        if (u->wide)
            u->head = (BYTE)tail_of(u);
        u->reflect = (UBYTE)(reflect ? 1 : 0);
    }
}

static void hero_react(int victim_side)
{
    /* SetHeroAnimationReactionToTroopDeath */
    Hero *winner = &heroes[victim_side ^ 1], *loser = &heroes[victim_side];
    if (winner->on && rnd(5) < 3)
        bgfx_hero_anim(victim_side ^ 1, BGFX_HERO_JOY);
    else if (loser->on && rnd(5) < 4)
        bgfx_hero_anim(victim_side, BGFX_HERO_SORROW);
}

static void move_step_done(BUnit *u, ULONG t);
static void fly_next(BUnit *u, ULONG t);
static void attack_next(BUnit *u, ULONG t);

#define VANISH_FRAMES 10 /* RedrawActionRemoveMirrorImage: 10 frames, alpha 250 down by 25 */

static void vanish_start(BUnit *u, ULONG t)
{
    u->act = A_VANISH;
    u->nocount = 1;
    u->vanish = VANISH_FRAMES;
    u->t_next = t + D_FRAME;
    bgfx_unit_fade((int)(u - units), 16);
}

/* The current sequence has shown its last frame for its delay. */
static void seq_done(BUnit *u, ULONG t)
{
    switch (u->act) {
    case A_MOVE: move_step_done(u, t); break;
    case A_FLY: fly_next(u, t); break;
    case A_ATTACK: attack_next(u, t); break;
    default:
        if (u->end == END_DEAD && u->mirror) { /* the image's death ends in the fade-out */
            u->moving = FALSE;
            vanish_start(u, t);
        } else if (u->end == END_DEAD) {
            u->act = A_DEAD;
            u->moving = FALSE;
        } else
            stand(u, t);
        break;
    }
}

static void unit_tick(BUnit *u, ULONG t)
{
    while (u->act == A_VANISH && t >= u->t_next) {
        u->t_next += D_FRAME;
        if (--u->vanish == 0) {
            ufx_release(u);
            u->act = A_GONE;
            u->head = -1;
        } else
            bgfx_unit_fade((int)(u - units), u->vanish * 16 / VANISH_FRAMES);
    }
    while (u->act != A_NONE && u->act != A_DEAD && u->act != A_GONE && t >= u->t_next) {
        ULONG due = u->t_next;
        UWORD n = seq_len(u, u->seq);
        if (u->act == A_ATTACK && u->phase == P_MISSILE) {
            attack_next(u, due);
            continue;
        }
        if (u->fi + 1 < n) {
            u->fi++;
            u->t_next = due + u->delay;
            /* Ranged attacks: the last frame is not shown before the missile flies
             * (AnimateUnitWithDelay with skipLastFrameRender). */
            if (u->act == A_ATTACK && u->phase == P_SHOOT && u->fi + 1 == n)
                attack_next(u, due);
        } else
            seq_done(u, due);
    }
}

/* ---- walking: Interface::RedrawActionMove ---- */

/* Start the animation toward the next cell of the path, or finish. */
static void move_next(BUnit *u, ULONG t)
{
    for (;;) {
        BYTE dst;
        WORD x, y, w, cx, cy;
        if (u->pi >= u->npath) {
            /* Arena::MoveUnit: the final position, then the side's own facing */
            BYTE dh = u->path[u->npath - 1];
            BYTE dt = u->npath > 1 ? u->path[u->npath - 2] : u->start_head;
            BOOL def = u->side != 0;
            u->head = dh;
            if (u->wide) {
                WORD hx, hy, tx, ty;
                bgfx_cell_pos(dh, &hx, &hy);
                bgfx_cell_pos(dt, &tx, &ty);
                u->reflect = (UBYTE)(tx > hx);
                swap_reflection(u, def);
            } else
                u->reflect = (UBYTE)def;
            stand(u, t);
            return;
        }
        dst = u->path[u->pi];
        if (u->wide && tail_of(u) == dst) {
            /* a wide unit turns round: its tail becomes its head */
            swap_reflection(u, !u->reflect);
            u->pi++;
            continue;
        }
        bgfx_cell_pos(dst, &cx, &cy);
        u->mov_x = cx;
        u->mov_y = cy;
        if (!u->wide) {
            /* Unit::UpdateDirection(cell) */
            unit_rect(u, &x, &y, &w);
            if (x != cx)
                u->reflect = (UBYTE)(x > cx);
        }
        if (play(u, u->next_seq, u->delay, t, END_STEP))
            return;
        set_position(u, dst); /* no animation: just step */
        u->pi++;
    }
}

/* A cell's animation has ended: Unit::SetPosition, then the next cell. */
static void move_step_done(BUnit *u, ULONG t)
{
    set_position(u, u->path[u->pi]);
    u->pi++;
    u->next_seq = (UBYTE)(u->pi + 1 == u->npath ? BSEQ_MOVE_END : BSEQ_MOVING);
    move_next(u, t);
}

void bgfx_unit_move(int ui, const BYTE *path, int n)
{
    BUnit *u;
    int i;
    if (ui < 0 || ui >= nunits || n <= 0 || !units[ui].mon || units[ui].head < 0)
        return;
    u = &units[ui];
    if (n > MAX_PATH)
        n = MAX_PATH;
    for (i = 0; i < n; i++)
        u->path[i] = path[i];
    u->npath = (UBYTE)n;
    u->pi = 0;
    u->start_head = u->head;
    u->act = A_MOVE;
    u->moving = TRUE;
    u->flying = FALSE;
    /* the time for one cell, split over the frames of the MOVING animation */
    u->delay = (UWORD)(u->mon->move_speed / (seq_len(u, BSEQ_MOVING) ? seq_len(u, BSEQ_MOVING) : 1));
    u->next_seq = (UBYTE)((n == 1 || (u->wide && n == 3 && path[0] == tail_of(u))) ? BSEQ_MOVE_QUICK : BSEQ_MOVE_START);
    move_next(u, now_ms());
}

/* ---- flying: Interface::RedrawActionFly ---- */

static void fly_point(BUnit *u, ULONG t)
{
    while (u->pt < u->npts) {
        u->mov_x = u->pts[u->pt][0];
        u->mov_y = u->pts[u->pt][1];
        u->phase = P_FLY;
        if (play(u, BSEQ_MOVING, u->delay, t, END_STEP))
            return;
        u->fly_x = u->mov_x, u->fly_y = u->mov_y;
        u->pt++;
    }
    /* landing: Unit::SetPosition(dest), then FLY_LAND and one standing frame */
    set_position(u, u->dest);
    u->flying = FALSE;
    u->moving = TRUE;
    {
        WORD w;
        unit_rect(u, &u->mov_x, &u->mov_y, &w);
    }
    u->phase = P_FLY_LAND;
    if (!play(u, BSEQ_FLY_LAND, u->delay, t, END_STEP))
        fly_next(u, t);
}

static void fly_next(BUnit *u, ULONG t)
{
    switch (u->phase) {
    case P_FLY_UP:
        u->moving = FALSE;
        u->flying = TRUE;
        u->fly_x = u->mov_x, u->fly_y = u->mov_y;
        u->pt = 1;
        fly_point(u, t);
        return;
    case P_FLY:
        u->fly_x = u->mov_x, u->fly_y = u->mov_y;
        u->pt++;
        fly_point(u, t);
        return;
    case P_FLY_LAND:
        u->phase = P_FLY_STAND;
        if (play(u, BSEQ_STATIC, u->delay, t, END_STEP))
            return;
        /* fall through */
    default:
        /* Arena::MoveUnit: the side's own facing */
        swap_reflection(u, u->side != 0);
        stand(u, t);
        return;
    }
}

void bgfx_unit_fly(int ui, int dest)
{
    BUnit *u;
    WORD x, y, w, tx, ty;
    ULONG t = now_ms();
    if (ui < 0 || ui >= nunits || !units[ui].mon || units[ui].head < 0 || unit_contains(&units[ui], dest))
        return;
    u = &units[ui];
    /* Arena::MoveUnit: face the destination */
    unit_rect(u, &x, &y, &w);
    bgfx_cell_pos(dest, &tx, &ty);
    if (x != tx)
        swap_reflection(u, x > tx);
    unit_rect(u, &x, &y, &w);
    if (u->wide && tx > x)
        tx -= BATTLE_CELL_W; /* no extra cell shift on landing to the right */
    u->dest = (BYTE)dest;
    u->delay = (UWORD)(u->mon->move_speed / (seq_len(u, BSEQ_MOVING) ? seq_len(u, BSEQ_MOVING) : 1));
    u->npts = (UBYTE)line_points(x, y, tx, ty, u->mon->flight_speed, u->pts, MAX_POINTS);
    u->act = A_FLY;
    u->moving = TRUE;
    u->flying = FALSE;
    u->mov_x = u->pts[0][0];
    u->mov_y = u->pts[0][1];
    u->phase = P_FLY_UP;
    if (!play(u, BSEQ_FLY_UP, u->delay, t, END_STEP))
        fly_next(u, t);
}

/* ---- attacks: RedrawActionAttackPart1 / Part2, RedrawMissileAnimation ---- */

static ULONG blows; /* hit_targets calls: bgfx_blows */

static void hit_targets(BUnit *a, ULONG t)
{
    int i;
    blows++;
    for (i = 0; i < a->ntargets; i++) {
        BUnit *d;
        if (a->targets[i].unit < 0 || a->targets[i].unit >= nunits)
            continue;
        d = &units[a->targets[i].unit];
        if (a->targets[i].result == BGFX_HIT_KILL) {
            d->act = A_SEQ;
            if (!play(d, BSEQ_DEATH, D_FRAME, t, END_DEAD))
                d->act = A_DEAD;
            hero_react(d->side);
        } else if (a->targets[i].result == BGFX_HIT_WINCE) {
            d->act = A_SEQ;
            if (!play(d, BSEQ_WINCE, D_FRAME, t, END_STATIC))
                stand(d, t);
        }
    }
}

static void attack_next(BUnit *u, ULONG t)
{
    switch (u->phase) {
    case P_ATK1:
        /* Part2: the attack's end animation, the targets wince or die meanwhile */
        u->phase = P_ATK2;
        hit_targets(u, t);
        if (play(u, u->seq + 1, D_FRAME, t, END_STEP))
            return;
        break;
    case P_SHOOT:
        /* the shooting animation stands on its last frame: launch the missile */
        u->phase = P_MISSILE;
        u->pt = 0;
        /* fall through */
    case P_MISSILE:
        if (u->pt < u->npts) {
            missile.on = TRUE;
            missile.x = u->pts[u->pt][0];
            missile.y = u->pts[u->pt][1];
            u->pt++;
            u->t_next = t + D_MISSILE;
            return;
        }
        missile.on = FALSE;
        u->phase = P_ATK2;
        hit_targets(u, t);
        if (play(u, u->seq + 1, D_FRAME, t, END_STEP))
            return;
        break;
    default:
        break;
    }
    stand(u, t);
}

static void unit_center(const BUnit *u, WORD *x, WORD *y)
{
    /* Unit::GetCenterPoint */
    WORD rx, ry, rw;
    Img *im = unit_img(u);
    unit_rect(u, &rx, &ry, &rw);
    *x = (WORD)(rx + rw / 2);
    *y = (WORD)(ry + BATTLE_CELL_H + (im ? im->oy : 0) / 2 - 10);
}

void bgfx_attack(int ai, int di, BOOL shoot, BOOL breath, const BgfxHit *hits, int nhits)
{
    BUnit *a = &units[ai], *d = &units[di];
    ULONG t = now_ms();
    WORD ax, ay, aw, dx, dy, dw;
    int i;
    if (ai < 0 || ai >= nunits || di < 0 || di >= nunits || !a->mon || a->head < 0 || d->head < 0)
        return;
    a->ntargets = (UBYTE)(nhits > MAX_TARGETS ? MAX_TARGETS : nhits);
    for (i = 0; i < a->ntargets; i++)
        a->targets[i] = hits[i];
    unit_rect(a, &ax, &ay, &aw);
    unit_rect(d, &dx, &dy, &dw);
    /* Unit::UpdateDirection toward the defender */
    if (ax != dx)
        swap_reflection(a, ax > dx);
    unit_rect(a, &ax, &ay, &aw);
    a->act = A_ATTACK;
    a->moving = TRUE;
    a->mov_x = ax;
    a->mov_y = ay;
    a->target = (BYTE)di;
    if (shoot && a->mon->len[BSEQ_RANGED_FRONT]) {
        const Mon *m = a->mon;
        Img *im = unit_img(a);
        WORD sy = (WORD)(ay + BATTLE_CELL_H + BATTLE_CELL_Y_OFFSET); /* attackerPos.y - sprite.y */
        WORD sx = (WORD)(ax + ((a->wide && a->reflect) ? aw * 3 / 4 : BATTLE_CELL_W / 2));
        WORD tx, ty, msx, msy;
        LONG ang;
        int dir;
        const Img *mis = NULL;
        (void)im;
        unit_center(d, &tx, &ty);
        ang = angle100(sx + m->proj[1][0], sy + m->proj[1][1], tx, ty);
        if (a->head / BATTLE_COLS == d->head / BATTLE_COLS)
            ang = 0;
        dir = ang >= 2500 ? 0 : ang <= -2500 ? 2 : 1;
        msx = (WORD)(sx + (a->reflect ? -m->proj[dir][0] : m->proj[dir][0]));
        msy = (WORD)(sy + m->proj[dir][1]);
        a->shoot = TRUE;
        a->dir = (UBYTE)dir;
        a->phase = P_SHOOT;
        /* the missile: Bin_Info::getProjectileID */
        missile.on = FALSE;
        missile.bolt = m->id == 44 || m->id == 45; /* magi channel a bolt */
        missile.flip = msx > tx;
        if (!missile.bolt && m->missile && m->missile->n) {
            UWORD id = 0;
            if (m->nangles) {
                for (id = 0; id + 1 < m->nangles; id++)
                    if (ang >= (m->angles[id] + m->angles[id + 1]) / 2)
                        break;
            }
            if (id >= m->missile->n)
                id = (UWORD)(m->missile->n - 1);
            mis = &m->missile->img[id];
        }
        missile.im = mis;
        missile.sx = msx, missile.sy = msy, missile.ex = tx, missile.ey = ty;
        if (missile.bolt)
            a->npts = (UBYTE)line_points(msx, msy, tx, ty, 50, a->pts, MAX_POINTS);
        else if (mis) {
            WORD ex = (WORD)(tx + (missile.flip ? mis->w / 2 : -(mis->w / 2)));
            WORD ey = (WORD)(ty + (msy > ty ? mis->h / 2 : -(mis->h / 2)));
            WORD ox = (WORD)(missile.flip ? -(WORD)mis->w - mis->ox : mis->ox);
            WORD oy = (WORD)(ang > 0 ? -(WORD)mis->h - mis->oy : mis->oy);
            int k, skip = (m->id == 18 || m->id == 19) ? 0 : 1; /* trolls show the first position */
            a->npts = (UBYTE)line_points(msx, msy, ex, ey, mis->w > 25 ? mis->w : 25, a->pts, MAX_POINTS);
            for (k = 0; k + skip < a->npts; k++) {
                a->pts[k][0] = (WORD)(a->pts[k + skip][0] + ox);
                a->pts[k][1] = (WORD)(a->pts[k + skip][1] + oy);
            }
            a->npts = (UBYTE)(a->npts - skip);
        } else
            a->npts = 0;
        {
            int s = BSEQ_RANGED_TOP + dir * 2;
            UWORD n = seq_len(a, s);
            if (!play(a, s, (UWORD)(m->shoot_speed / (n ? n : 1)), t, END_STEP))
                attack_next(a, t);
            else if (n == 1)
                attack_next(a, t);
        }
    } else {
        int s = breath ? BSEQ_RANGED_FRONT : BSEQ_MELEE_FRONT;
        if (dy < ay)
            s -= 2;
        else if (dy > ay)
            s += 2;
        a->shoot = FALSE;
        a->phase = P_ATK1;
        if (!play(a, s, D_FRAME, t, END_STEP))
            attack_next(a, t);
    }
}

void bgfx_unit_wince(int ui)
{
    if (ui < 0 || ui >= nunits || units[ui].head < 0)
        return;
    units[ui].act = A_SEQ;
    if (!play(&units[ui], BSEQ_WINCE, D_FRAME, now_ms(), END_STATIC))
        stand(&units[ui], now_ms());
}

void bgfx_unit_kill(int ui)
{
    if (ui < 0 || ui >= nunits || units[ui].head < 0)
        return;
    units[ui].act = A_SEQ;
    if (!play(&units[ui], BSEQ_DEATH, D_FRAME, now_ms(), END_DEAD))
        units[ui].act = A_DEAD;
}

void bgfx_unit_anim(int ui, int s)
{
    if (ui < 0 || ui >= nunits || units[ui].head < 0 || s < 0 || s >= BSEQ_COUNT)
        return;
    units[ui].act = A_SEQ;
    if (!play(&units[ui], s, D_FRAME, now_ms(), END_STATIC))
        stand(&units[ui], now_ms());
}

void bgfx_unit_place(int ui, int head, BOOL reflect)
{
    if (ui < 0 || ui >= nunits)
        return;
    units[ui].head = (BYTE)head;
    units[ui].reflect = (UBYTE)(reflect ? 1 : 0);
    stand(&units[ui], now_ms());
}

void bgfx_unit_count(int ui, ULONG count)
{
    if (ui >= 0 && ui < nunits)
        units[ui].count = count;
}

void bgfx_unit_remove(int ui)
{
    if (ui >= 0 && ui < nunits) {
        units[ui].act = A_GONE;
        units[ui].head = -1;
    }
}

BOOL bgfx_unit_add(int ui, const BgfxUnitDesc *d)
{
    BUnit *u;
    if (ui < 0 || ui >= BGFX_MAX_UNITS || ui > nunits || d->monster >= BATTLE_MONSTERS)
        return FALSE;
    if (!mons[d->monster].loaded && !mon_load(d->monster, FALSE))
        return FALSE;
    u = &units[ui];
    memset(u, 0, sizeof *u);
    u->head = d->head;
    u->wide = d->wide;
    u->reflect = d->reflect;
    u->side = d->side;
    u->count = d->count;
    u->mon = &mons[d->monster];
    u->mirror = d->mirror;
    stand(u, now_ms());
    if (ui == nunits)
        nunits++;
    return TRUE;
}

BOOL bgfx_missile_flying(void) { return missile.on; }
ULONG bgfx_blows(void) { return blows; }

BOOL bgfx_busy(void)
{
    int i;
    for (i = 0; i < nunits; i++)
        if (units[i].act == A_SEQ || units[i].act == A_MOVE || units[i].act == A_FLY || units[i].act == A_ATTACK ||
            units[i].act == A_VANISH)
            return TRUE;
    return FALSE;
}

/* Force::animateIdleUnits, every BATTLE_IDLE_DELAY */
static void idle_tick(ULONG t)
{
    int i;
    for (i = 0; i < nunits; i++) {
        BUnit *u = &units[i];
        const Mon *m = u->mon;
        if (u->act != A_NONE || !m)
            continue;
        if (u->idling) {
            if (u->fi + 1 >= m->len[u->seq])
                stand(u, t);
            else
                u->fi++;
        } else if (m->nidle && t >= u->idle_at && detail != BGFX_DETAIL_LOW) {
            /* Rand::Queue: by the BIN file's priorities */
            ULONG sum = 0, r;
            int k;
            for (k = 0; k < m->nidle; k++)
                sum += m->prio[k];
            r = rnd(sum ? sum : 1);
            for (k = 0; k < m->nidle - 1 && r >= m->prio[k]; k++)
                r -= m->prio[k];
            if (m->len[BSEQ_IDLE1 + k]) {
                u->seq = (UBYTE)(BSEQ_IDLE1 + k);
                u->fi = 0;
                u->idling = TRUE;
            }
        }
    }
}

/* ---- heroes: OpponentSprite ---- */

static const UBYTE hero_static[] = { 1, 0 };
static const UBYTE hero_sorrow[] = { 2, 3, 4, 5, 4, 5, 4, 3, 2, 0 };
static const UBYTE hero_anims[7][9][10] = {
    { { 6, 7, 8, 9, 8, 9, 8, 7, 6 }, { 10, 11 }, { 10 }, { 6, 12, 13 }, { 12, 6 }, { 2, 14 }, { 2 }, { 15, 16, 17 }, { 18, 19 } },
    { { 6, 7, 8, 9, 9, 8, 7, 6 }, { 6, 10, 11 }, { 10, 6 }, { 6, 12, 13 }, { 12, 6 }, { 6, 14 }, { 6 }, { 15, 16, 17 }, { 18 } },
    { { 6, 7, 8, 7, 6 }, { 6, 7, 9 }, { 7, 6 }, { 6, 10, 11 }, { 10, 6 }, { 6, 12 }, { 6 }, { 13, 14, 15 }, { 16 } },
    { { 6, 7, 8, 9, 10, 9, 8, 7, 6 }, { 6, 7, 11, 12 }, { 11, 6 }, { 6, 7, 13 }, { 6 }, { 6, 14 }, { 6 }, { 15, 16 }, { 6 } },
    { { 6, 7, 8, 9, 8, 7, 6 }, { 6, 10, 11, 12, 13 }, { 12, 11, 10, 6 }, { 6, 14 }, { 6 }, { 6, 15 }, { 6 }, { 16, 17 }, { 18 } },
    { { 6, 7, 6, 7, 6, 7 }, { 7, 8, 9, 10, 11 }, { 10, 9, 7 }, { 7, 12, 13, 14, 15 }, { 7 }, { 7, 12, 13, 14, 16 }, { 7 }, { 17 }, { 18, 19 } },
    { { 1 }, { 2, 3, 4 }, { 3, 2 }, { 5, 6 }, { 5 }, { 5, 7 }, { 5 }, { 8, 9 }, { 10 } },
};

static ULONG hero_idle_wait(void) { return (rnd(4001) + 6000) << (detail == BGFX_DETAIL_REDUCED); } /* RandomizedDelay(8000) */

void bgfx_hero_anim(int side, int anim)
{
    Hero *h;
    const UBYTE *s;
    if (side < 0 || side > 1 || !heroes[side].on)
        return;
    h = &heroes[side];
    if (anim == BGFX_HERO_STATIC)
        s = hero_static;
    else if (anim == BGFX_HERO_SORROW)
        s = h->type == 6 ? hero_static : hero_sorrow;
    else if (anim >= 0 && anim <= BGFX_HERO_IDLE2)
        s = hero_anims[h->type][anim];
    else
        return;
    h->anim = (UBYTE)anim;
    h->seq = s;
    for (h->len = 0; h->len < 10 && s[h->len]; h->len++)
        ;
    h->fi = 0;
}

/* OpponentSprite::updateAnimationState, every BATTLE_OPPONENTS_DELAY */
static void hero_tick(Hero *h, int side, ULONG t)
{
    if (!h->on)
        return;
    if (h->fi + 1 >= h->len) {
        if (h->anim != BGFX_HERO_STATIC) {
            if (h->anim != BGFX_HERO_CAST_MASS && h->anim != BGFX_HERO_CAST_UP && h->anim != BGFX_HERO_CAST_DOWN) {
                bgfx_hero_anim(side, BGFX_HERO_STATIC);
                h->idle_at = t + hero_idle_wait();
            }
        } else if (t >= h->idle_at && detail != BGFX_DETAIL_LOW) {
            bgfx_hero_anim(side, rnd(3) == 0 ? BGFX_HERO_IDLE2 : BGFX_HERO_IDLE);
            h->idle_at = t + hero_idle_wait();
        }
        return;
    }
    h->fi++;
}

/* ---------------------------------------------------------------- the draw list */

static Item *add_item(Item *list, int *n, int kind, int index)
{
    Item *it;
    if (*n >= MAX_ITEMS)
        return NULL;
    it = &list[(*n)++];
    memset(it, 0, sizeof *it);
    it->kind = (UBYTE)kind;
    it->key = (UWORD)((kind << 7) | (index & 127));
    it->colour = -1;
    return it;
}

static void item_img(Item *it, Img *im, WORD x, WORD y, BOOL flip, WORD colour)
{
    it->im = im;
    it->x = x;
    it->y = y;
    it->flip = (UBYTE)(flip ? 1 : 0);
    it->colour = colour;
    it->r.x0 = x, it->r.y0 = y;
    it->r.x1 = (WORD)(x + (im ? im->w : 0));
    it->r.y1 = (WORD)(y + (im ? im->h : 0));
    it->sig = (ULONG)im ^ ((ULONG)x << 20) ^ ((ULONG)y << 8) ^ (flip ? 0x5A5A5A5Au : 0) ^ ((ULONG)(colour + 1) << 2);
}

/* Interface::_drawTroopSprite: where the unit's current frame goes. */
static BOOL unit_draw_pos(const BUnit *u, Img *im, WORD *ox, WORD *oy)
{
    WORD rx, ry, rw;
    LONG x, y;
    unit_rect(u, &rx, &ry, &rw);
    /* GetTroopPosition */
    if (u->reflect)
        x = rx + (u->wide ? rw / 2 + rw / 4 : rw / 2) - (LONG)im->w - im->ox + 1;
    else
        x = rx + (u->wide ? rw / 4 : rw / 2) + im->ox;
    y = ry + BATTLE_CELL_H + im->oy + BATTLE_CELL_Y_OFFSET;
    if (u->flying) {
        LONG mx = u->fly_x - rx, my = u->fly_y - ry, len = seq_len(u, u->seq);
        LONG num = 2 * u->fi + 1, den = 2 * (len ? len : 1);
        x += mx + (u->mov_x - u->fly_x) * num / den;
        y += my + (u->mov_y - u->fly_y) * num / den;
    } else if (u->moving && seq_len(u, u->seq)) {
        LONG mx = u->mov_x - rx, my = u->mov_y - ry, len = seq_len(u, u->seq);
        if (my != 0) {
            /* diagonal: half the BIN offset back, and the vertical part by progress */
            LONG xo = frame_xoff(u);
            x -= (mx > 0 ? 1 : mx < 0 ? -1 : 0) * xo / 2;
            y += my * (2 * u->fi + 1) / (2 * len);
        }
    }
    *ox = (WORD)(x + u->shift_x);
    *oy = (WORD)(y + u->shift_y);
    return TRUE;
}

static void abbreviate(ULONG n, char *s)
{
    char t[12];
    int i = 0, k = 0;
    char suffix = 0;
    if (n >= 1000000)
        n /= 1000000, suffix = 'M';
    else if (n >= 1000)
        n /= 1000, suffix = 'K';
    do
        t[i++] = (char)('0' + n % 10);
    while ((n /= 10) && i < 10);
    while (i)
        s[k++] = t[--i];
    if (suffix)
        s[k++] = suffix;
    s[k] = 0;
}

static void add_unit(int i)
{
    BUnit *u = &units[i];
    Img *im = unit_img(u);
    WORD x, y;
    Item *it;
    if (u->ufx != UFX_NONE && u->ufx_base)
        im = u->ufx_base;
    if (u->mirror && u->act == A_DEAD) /* (an image leaves no corpse) */
        return;
    if (!im || !im->w || !unit_draw_pos(u, im, &x, &y))
        return;
    if ((it = add_item(items, &nitems, u->act == A_DEAD ? K_DEAD : K_UNIT, i))) {
        if ((u->stone || u->mirror) && u->ufx == UFX_NONE && u->act != A_DEAD)
            item_img(it, stone_view(u, im), x, y, u->reflect, -1);
        else
            item_img(it, im, x, y, u->ufx != UFX_NONE ? u->ufx_flip : u->reflect, -1);
        it->ui = (BYTE)i;
        if (u->ufx == UFX_RIPPLE) {
            it->r.x0 = (WORD)(it->r.x0 - u->ufx_amp);
            it->r.x1 = (WORD)(it->r.x1 + u->ufx_amp);
        }
        if (u->ufx != UFX_NONE)
            it->sig ^= ((ULONG)u->ufx << 28) ^ ((ULONG)u->ufx_level << 20) ^ ((ULONG)(u->ufx_phase & 255) << 12) ^
                       ((ULONG)u->ufx_amp << 9) ^ (ULONG)u->ufx_cut;
    }
    if (u->ufx != UFX_NONE)
        return;
    if (i == current_unit && u->act == A_NONE && (it = add_item(items, &nitems, K_CONTOUR, i))) {
        /* the current unit's contour (CreateContour), in the cycling colour */
        static const UBYTE bright[6] = { 108, 115, 122, 129, 122, 115 }, dark[8] = { 110, 114, 118, 122, 126, 122, 118, 114 };
        UBYTE c = bright_land ? bright[contour_idx % 6] : dark[contour_idx % 8];
        item_img(it, im, x, y, u->reflect, remap[c]);
        it->sig ^= 0xC0C0C0u;
    }
}

/* Interface::RedrawTroopCount */
static void add_count(int i)
{
    BUnit *u = &units[i];
    Img *bar = b_textbar.n > 14 ? &b_textbar.img[u->bar ? u->bar : 10] : b_textbar.n > 10 ? &b_textbar.img[10] : NULL;
    WORD rx, ry, rw, sx, sy;
    LONG xo;
    int front;
    Item *it;
    if (!bar)
        return;
    unit_rect(u, &rx, &ry, &rw);
    sx = (WORD)(rx + (u->reflect ? -7 : rw - 13));
    sy = (WORD)(ry + BATTLE_CELL_H - bar->h - (u->reflect ? 21 : 9));
    xo = u->reflect ? u->mon->tc_right : u->mon->tc_left;
    front = u->reflect ? u->head - 1 : u->head + 1;
    /* fheroes2's check, verbatim: (row) == (front == 11) */
    if (xo > 0 && (u->head / BATTLE_COLS) == (front == BATTLE_COLS ? 1 : 0) && front >= 0 && front < BATTLE_CELLS) {
        int k;
        for (k = 0; k < nunits; k++)
            if (units[k].act != A_DEAD && units[k].act != A_GONE && unit_contains(&units[k], front))
                xo = 0;
    }
    sx = (WORD)(sx + (u->reflect ? -xo : xo));
    if (!(it = add_item(items, &nitems, K_COUNT, i)))
        return;
    item_img(it, bar, sx, sy, FALSE, -1);
    abbreviate(u->count, it->text);
    it->sig ^= u->count * 2654435761u;
}

static void add_hero(int side)
{
    Hero *h = &heroes[side];
    Img *im, *fl;
    Item *it;
    WORD x, y;
    if (!h->on || !h->bank || !h->len)
        return;
    if (h->seq[h->fi] < h->bank->n && (im = &h->bank->img[h->seq[h->fi]])->w) {
        /* OpponentSprite::Redraw */
        WORD cx = h->captain ? (side ? 6 : -6) : 0, cy = h->captain ? -13 : 0;
        if (side) {
            x = (WORD)(cx + BGFX_W - 29 - (im->ox + im->w));
            y = (WORD)(cy + 148 + im->oy);
        } else {
            x = (WORD)(cx + 30 + im->ox);
            y = (WORD)(cy + 183 + im->oy);
        }
        if ((it = add_item(items, &nitems, K_HERO, side))) {
            item_img(it, im, x, y, side, -1);
            hero_area[side] = it->r;
        }
    }
    if (h->flag && h->flag->n) {
        /* RedrawOpponentsFlags */
        fl = &h->flag->img[flag_frame % (h->flag->n < 5 ? h->flag->n : 5)];
        if (side) {
            x = (WORD)(BGFX_W - 29 - (fl->ox + fl->w));
            y = (WORD)(148 + fl->oy);
        } else {
            x = (WORD)(30 + fl->ox);
            y = (WORD)(183 + fl->oy);
        }
        if ((it = add_item(items, &nitems, K_FLAG, side)))
            item_img(it, fl, x, y, side, -1);
    }
}

static void add_effects(void);
static void add_castle(int index);
static BOOL before_wall(int row, int cell);
static void units_release(void);
static void draw_effect(const Item *it, const BRect *c);
static void draw_unit_fx(const Item *it, const BRect *c);
static void apply_wave(const BRect *r);
static BOOL rect_and(BRect *a, const BRect *b);
static WORD wave_strength;

/* the castle piece of each row (RedrawArmies' wallCellIds) */
static const UBYTE wall_cell[BATTLE_ROWS] = { 8, 19, 29, 40, 50, 62, 73, 85, 96 };

static BOOL before_wall(int row, int cell)
{
    int w = wall_cell[row];
    if (row < 5)
        return cell < w;
    if ((w == 73 && !siege_st.cond[3]) || (w == 96 && !siege_st.cond[4])) /* WALL3, WALL4 destroyed */
        return FALSE;
    return cell > w;
}

static void castle_item(int index, int k, WORD x, WORD y)
{
    Item *it;
    Img *im;
    if (k < 0 || k >= b_castle.n || !(im = &b_castle.img[k])->w || !(it = add_item(items, &nitems, K_CASTLE, index)))
        return;
    item_img(it, im, (WORD)(x + im->ox), (WORD)(y + im->oy), FALSE, -1);
}

/* RedrawCastle(cell of row), RedrawCastleMainTower (9), the catapult (10) */
static void add_castle(int index)
{
    int cell, k;
    if (index == 9) {
        castle_item(9, siege_st.tower[1] == 2 ? 26 : 20, 0, 0); /* BTS_DESTROYED */
        return;
    }
    if (index == 10) {
        Item *it;
        if (b_catapult.n && (it = add_item(items, &nitems, K_CASTLE, 10))) {
            Img *im = &b_catapult.img[cat_frame < b_catapult.n ? cat_frame : 0];
            item_img(it, im, (WORD)(22 + im->ox), (WORD)(390 + im->oy), FALSE, -1);
        }
        return;
    }
    cell = wall_cell[index];
    switch (cell) {
    case 50: /* the gate */
        if (siege_st.bridge != 2)
            castle_item(index, 4, 0, 0);
        break;
    case 8: case 29: case 73: case 96: {
        int w = cell == 8 ? 1 : cell == 29 ? 2 : cell == 73 ? 3 : 4, c = siege_st.cond[w];
        k = 4 + w;
        if (bscene.fortified)
            k += c == 0 ? 31 : c == 1 ? 35 : c == 2 ? 27 : 23;
        else
            k += c == 0 ? 8 : c == 1 ? 4 : 0;
        castle_item(index, k, 0, 0);
        break;
    }
    case 19: case 85: { /* the archer towers, the turrets on them */
        int t = cell == 19 ? 0 : 2, part = cell == 19 ? 5 : 6;
        k = 17;
        if (siege_st.tower[t])
            k = siege_st.tower[t] == 1 ? 18 : 19;
        else if (siege_st.cond[part] == 1)
            k = 19;
        castle_item(index, k, 443, (WORD)(cell == 19 ? 153 : 405));
        break;
    }
    case 40: case 62:
        castle_item(index, siege_st.cond[cell == 40 ? 9 : 10] == 1 ? 19 : 17, 399, (WORD)(cell == 40 ? 237 : 321));
        break;
    default:
        break;
    }
}

void bgfx_siege(const BgfxSiege *st) { siege_st = *st; }
void bgfx_catapult_frame(int f) { cat_frame = f < 0 ? 0 : f; }
void bgfx_bridge_frame(int f) { bridge_frame = f; }

/* The high obstacle on each cell (COBJ bank index, -1 none), from the scene. */
static BYTE cell_hobj[BATTLE_CELLS];

/* Interface::RedrawArmies */
static void build_items(void)
{
    int row, col, i;
    BYTE first[BATTLE_CELLS], next[BGFX_MAX_UNITS]; /* the units on each cell, in index order */
    nitems = nunder = 0;
    memset(first, -1, sizeof first);
    for (i = nunits - 1; i >= 0; i--) {
        int h = units[i].head;
        if (h >= 0 && h < BATTLE_CELLS) {
            next[i] = first[h];
            first[h] = (BYTE)i;
        }
    }
    /* RedrawCover: reachable cells, the bridge, the cursor */
    shade_box.x0 = shade_box.x1 = 0;
    for (i = 0; i < BATTLE_CELLS; i++)
        if (shade[i] && i != cursor_cell) {
            Item *it = add_item(under, &nunder, K_SHADE, i);
            WORD x, y;
            if (!it)
                break;
            bgfx_cell_pos(i, &x, &y);
            item_img(it, &shade_img, x, y, FALSE, -1);
            if (shade_box.x0 >= shade_box.x1)
                shade_box = it->r;
            else
                rect_union(&shade_box, &it->r);
        }
    if (bscene.siege && b_castle.n > 24 && (bridge_frame >= 0 || siege_st.bridge != 0)) {
        int k = bridge_frame >= 0 ? bridge_frame : siege_st.bridge == 2 ? 24 : 21;
        Item *it = add_item(under, &nunder, K_CASTLE, 11);
        if (it)
            item_img(it, &b_castle.img[k], b_castle.img[k].ox, b_castle.img[k].oy, FALSE, -1);
    }
    if (cursor_cell >= 0) {
        Item *it = add_item(under, &nunder, K_CURSOR, cursor_cell);
        WORD x, y;
        bgfx_cell_pos(cursor_cell, &x, &y);
        if (it) {
            item_img(it, &outline_img, x, y, FALSE, -1);
            /* the hexagon's outline (CMBTMISC 0, a row lower) is in the rectangle too, or its
             * bottom row stays behind when the cursor moves on */
            if (b_misc.n && b_misc.img[0].w) {
                BRect o;
                o.x0 = x, o.y0 = (WORD)(y + 1);
                o.x1 = (WORD)(x + b_misc.img[0].w), o.y1 = (WORD)(y + 1 + b_misc.img[0].h);
                rect_union(&it->r, &o);
            }
        }
    }
    /* RedrawKilled */
    for (i = 0; i < nunits; i++)
        if (units[i].act == A_DEAD && units[i].head >= 0)
            add_unit(i);
    for (row = 0; row < BATTLE_ROWS; row++) {
        UBYTE troop[BGFX_MAX_UNITS], down[BGFX_MAX_UNITS], up[BGFX_MAX_UNITS];
        int nt = 0, nd = 0, nu = 0;
        for (col = 0; col < BATTLE_COLS; col++) {
            int cell = row * BATTLE_COLS + col, o = cell_hobj[cell];
            /* _redrawHighObjects */
            if (o >= 0) {
                Item *it = add_item(items, &nitems, K_OBJ, cell);
                WORD x, y;
                Img *im = &b_cobj[o].img[0];
                bgfx_cell_pos(cell, &x, &y);
                if (it)
                    item_img(it, im, (WORD)(x + BATTLE_CELL_W / 2 + im->ox),
                             (WORD)(y + BATTLE_CELL_H + im->oy + BATTLE_CELL_Y_OFFSET), FALSE, -1);
            }
        }
        for (col = 0; col < BATTLE_COLS; col++) {
            int cell = row * BATTLE_COLS + col;
            for (i = first[cell]; i >= 0; i = next[i]) {
                BUnit *u = &units[i];
                WORD cx, cy;
                if (u->act == A_DEAD || u->act == A_GONE || u->flying)
                    continue;
                if (!u->moving) {
                    troop[nt++] = (UBYTE)i;
                    continue;
                }
                bgfx_cell_pos(cell, &cx, &cy);
                if (u->mov_y <= cy)
                    up[nu++] = (UBYTE)i; /* moving sideways or up: before the row's units */
                else
                    down[nd++] = (UBYTE)i;
            }
        }
        if (bscene.siege) {
            /* RedrawArmies with a castle: the units before the row's wall piece, the piece,
             * the units after it */
            int pass;
            if (row == 5)
                add_castle(9);
            else if (row == 7)
                add_castle(10);
            for (pass = 0; pass < 2; pass++) {
                for (i = 0; i < nu; i++)
                    if (before_wall(row, units[up[i]].head) == !pass)
                        add_unit(up[i]);
                for (i = 0; i < nt; i++)
                    if (before_wall(row, units[troop[i]].head) == !pass)
                        add_unit(troop[i]);
                for (i = 0; i < nt; i++)
                    if (before_wall(row, units[troop[i]].head) == !pass && units[troop[i]].act == A_NONE &&
                        !units[troop[i]].nocount && units[troop[i]].ufx == UFX_NONE)
                        add_count(troop[i]);
                for (i = 0; i < nd; i++)
                    if (before_wall(row, units[down[i]].head) == !pass)
                        add_unit(down[i]);
                if (!pass)
                    add_castle(row);
            }
        } else {
            for (i = 0; i < nu; i++)
                add_unit(up[i]);
            for (i = 0; i < nt; i++)
                add_unit(troop[i]);
            for (i = 0; i < nt; i++)
                if (units[troop[i]].act == A_NONE && !units[troop[i]].nocount && units[troop[i]].ufx == UFX_NONE)
                    add_count(troop[i]);
            for (i = 0; i < nd; i++)
                add_unit(down[i]);
        }
        if (row == 2) {
            add_hero(0);
            add_hero(1);
        }
    }
    for (i = 0; i < nunits; i++)
        if (units[i].flying)
            add_unit(i);
    if (missile.on) {
        Item *it = add_item(items, &nitems, K_MISSILE, 0);
        if (it && missile.bolt) {
            it->lx0 = missile.sx, it->ly0 = missile.sy, it->lx1 = missile.x, it->ly1 = missile.y;
            it->r.x0 = (WORD)((missile.sx < missile.x ? missile.sx : missile.x) - 1);
            it->r.x1 = (WORD)((missile.sx > missile.x ? missile.sx : missile.x) + 2);
            it->r.y0 = (WORD)((missile.sy < missile.y ? missile.sy : missile.y) - 3);
            it->r.y1 = (WORD)((missile.sy > missile.y ? missile.sy : missile.y) + 4);
            it->sig = ((ULONG)missile.x << 16) ^ (ULONG)missile.y ^ 0xB0B0u;
        } else if (it && missile.im)
            item_img(it, (Img *)missile.im, missile.x, missile.y, missile.flip, -1);
        else if (it)
            nitems--;
    }
    add_effects();
}

/* K_CONTOUR's outline: the transparent pixels next to opaque ones, computed per row from the
 * mask (the image's mask size), NULL if none. The last one is kept (the current unit's contour
 * is drawn again and again in the cycling colours): not to be freed. */
static struct {
    const UBYTE *mask; /* what it was made from */
    UBYTE *tmp;
} ccont;

#ifdef H2_RTG
static void rcont_free(void);
#endif
static void contour_free(void)
{
    FreeVec(ccont.tmp);
    ccont.tmp = NULL;
    ccont.mask = NULL;
#ifdef H2_RTG
    rcont_free();
#endif
}

#ifdef H2_RTG
/* RTG: the contour as runs of the item's colour (pixels next to the sprite, not on it), made from
 * its silhouette once per image and orientation. */
static struct {
    const Img *im;
    UBYTE flip;
    WORD colour;
    UBYTE *mem;
    Img out;
} rcont;

static void rcont_free(void)
{
    FreeVec(rcont.mem);
    memset(&rcont, 0, sizeof rcont);
}

static const Img *contour_img(const Item *it)
{
    const Img *im = it->im;
    UBYTE *sil, *kind, *pix;
    SpriteRec sr;
    Chunky k;
    ULONG n, ps;
    UWORD w, h, x, y;
    if (!im || !im->img)
        return NULL;
    if (rcont.im == im && rcont.flip == it->flip && rcont.colour == it->colour && rcont.mem)
        return &rcont.out;
    rcont_free();
    w = im->w, h = im->h, ps = (ULONG)w * h;
    if (!(sil = alloc_spare(ps * 3 + 8, MEMF_ANY | MEMF_CLEAR)))
        return NULL;
    kind = sil + ps, pix = kind + ps;
    img_sr(im, &sr);
    k.base = sil, k.pitch = w, k.w = (WORD)w, k.h = (WORD)h;
    ck_sprite_colour(&k, NULL, &sr, 0, 0, (it->flip ? 1 : 0) ^ im->native_flip, 1);
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            const UBYTE *q = sil + (ULONG)y * w + x;
            if (*q)
                continue;
            if ((x && q[-1]) || (x + 1 < w && q[1]) || (y && q[-(LONG)w]) || (y + 1 < h && q[w]))
                kind[(ULONG)y * w + x] = 1, pix[(ULONG)y * w + x] = (UBYTE)it->colour;
        }
    n = ck_encode(pix, kind, w, h, NULL);
    if ((rcont.mem = alloc_spare(n + 4, MEMF_ANY)))
        ck_encode(pix, kind, w, h, rcont.mem);
    FreeVec(sil);
    if (!rcont.mem)
        return NULL;
    rcont.out = *im;
    rcont.out.img = rcont.mem, rcont.out.len = n, rcont.out.native_flip = 0, rcont.out.map = NULL;
    rcont.im = im, rcont.flip = it->flip, rcont.colour = it->colour;
    return &rcont.out;
}
#endif

static const UBYTE *contour_mask(const Item *it)
{
    const UBYTE *img, *mask, *shadow;
    Img *im = (Img *)it->im;
    UBYTE *tmp;
    ULONG ps;
    UWORD r, k, nw;
    img_view(im, it->flip, &img, &mask, &shadow);
    if (!mask)
        return NULL;
    if (ccont.tmp && ccont.mask == mask)
        return ccont.tmp;
    contour_free();
    nw = (UWORD)(im->srow >> 1);
    ps = (ULONG)im->srow * im->h;
    if (!(tmp = alloc_spare(ps + 4, MEMF_ANY)))
        return NULL;
    ccont.tmp = tmp, ccont.mask = mask;
    for (r = 0; r < im->h; r++) {
        const UWORD *m = (const UWORD *)(mask + (ULONG)r * im->srow);
        const UWORD *up = r ? (const UWORD *)(mask + (ULONG)(r - 1) * im->srow) : NULL;
        const UWORD *dn = r + 1 < im->h ? (const UWORD *)(mask + (ULONG)(r + 1) * im->srow) : NULL;
        UWORD *o = (UWORD *)(tmp + (ULONG)r * im->srow);
        for (k = 0; k < nw; k++) {
            UWORD v = m[k], n = (UWORD)((v << 1) | (v >> 1));
            if (k)
                n |= (UWORD)(m[k - 1] << 15);
            if (k + 1 < nw)
                n |= (UWORD)(m[k + 1] >> 15);
            if (up)
                n |= up[k];
            if (dn)
                n |= dn[k];
            o[k] = (UWORD)(n & ~v);
        }
        /* only inside the sprite's box */
        if (im->w & 15)
            o[nw - 1] &= (UWORD)(0xFFFF << (16 - (im->w & 15)));
    }
    return tmp;
}

/* The troop counts: the bar with its number on it, kept per unit as a picture (text_draw_clip
 * converts its rows to chunky pixels and back, every time). Only on a bar without holes: the
 * number's pixels (its shadow takes the colour under it) are then all on the bar's. */
#define COUNT_BYTES 512
static BOOL tb_is_opaque(const Img *im);
static struct {
    const Img *bar;
    char text[8];
    UBYTE pix[COUNT_BYTES];
} ccache[BGFX_MAX_UNITS];

static BOOL count_cached(const Item *it, const BRect *c)
{
#ifdef H2_RTG
    (void)it, (void)c; /* RTG: the bar, then its number (no cache) */
    return FALSE;
#endif
    const Img *bar = it->im;
    int u = it->key & 127;
    ULONG n = (ULONG)bar->srow * 8 * bar->h;
    if (u >= BGFX_MAX_UNITS || n > COUNT_BYTES || !bar->img || bar->native_flip || !tb_is_opaque(bar))
        return FALSE;
    if (ccache[u].bar != bar || strcmp(ccache[u].text, it->text)) {
        UBYTE *pl[8];
        TextClip tc;
        int p;
        CopyMem(bar->img, ccache[u].pix, n);
        for (p = 0; p < 8; p++)
            pl[p] = ccache[u].pix + p * bar->srow;
        tc.x0 = 0, tc.y0 = 0, tc.x1 = (WORD)bar->w, tc.y1 = (WORD)bar->h;
        text_draw_clip(pl, (UWORD)(bar->srow * 8), &tc, (WORD)((bar->w - (WORD)text_width(it->text, UI_FONT_SMALL)) / 2), 2,
                       it->text, UI_FONT_SMALL, UI_TEXT_WHITE);
        ccache[u].bar = bar;
        strcpy(ccache[u].text, it->text);
    }
    put_img(comp, ccache[u].pix, bar->mask, NULL, bar->w, bar->h, bar->srow, it->x, it->y, -1, c);
    return TRUE;
}

static void draw_item(const Item *it, const BRect *c)
{
    if (it->kind == K_FX || it->kind == K_BOLT) {
        draw_effect(it, c);
        return;
    }
    if ((it->kind == K_UNIT || it->kind == K_DEAD) && units[it->ui].ufx != UFX_NONE) {
        draw_unit_fx(it, c);
        return;
    }
    if (it->kind == K_MISSILE && missile.bolt) {
        /* Mage: five lines in the bolt's colours (RedrawMissileAnimation) */
        static const BYTE dy[5] = { -2, -1, 0, 1, 2 };
        static const UBYTE ci[5] = { 0, 1, 2, 1, 0 };
        int k;
        for (k = 0; k < 5; k++)
            draw_line(comp, it->lx0, (WORD)(it->ly0 + dy[k]), it->lx1, (WORD)(it->ly1 + dy[k]), bolt_colour[ci[k]], c);
        return;
    }
    if (it->kind == K_CONTOUR) {
#ifdef H2_RTG
        const Img *ci = contour_img(it);
        if (ci)
            draw_img(comp, (Img *)ci, it->x, it->y, FALSE, -1, c);
#else
        const Img *im = it->im;
        const UBYTE *tmp = contour_mask(it);
        if (!tmp)
            return;
        put_img(comp, NULL, tmp, NULL, im->w, im->h, im->srow, it->x, it->y, it->colour, c);
#endif
        return;
    }
    if (it->kind == K_SHADE || it->kind == K_CURSOR) {
#ifdef H2_RTG
        draw_img(comp, (Img *)it->im, it->x, it->y, FALSE, -1, c); /* (its runs: the shading) */
#else
        put_img(comp, NULL, NULL, it->im->shadow, 44, 52, 6, it->x, it->y, -1, c);
#endif
        if (it->kind == K_CURSOR && b_misc.n)
            draw_img(comp, &b_misc.img[0], it->x, (WORD)(it->y + 1), FALSE, cursor_colour, c);
        return;
    }
    if (it->kind == K_COUNT && it->text[0] && count_cached(it, c))
        return;
    draw_img(comp, (Img *)it->im, it->x, it->y, it->flip, it->colour, c);
    if (it->kind == K_COUNT && it->text[0]) {
        UBYTE *pl[8];
        TextClip tc;
        WORD tw = (WORD)text_width(it->text, UI_FONT_SMALL);
        planes_of(comp, pl);
        tc.x0 = c->x0 > it->r.x0 ? c->x0 : it->r.x0;
        tc.y0 = c->y0 > it->r.y0 ? c->y0 : it->r.y0;
        tc.x1 = c->x1 < it->r.x1 ? c->x1 : it->r.x1;
        tc.y1 = c->y1 < it->r.y1 ? c->y1 : it->r.y1;
        if (tc.x0 < tc.x1 && tc.y0 < tc.y1)
            text_draw_clip(pl, LINE, &tc, (WORD)(it->x + (it->im->w - tw) / 2), (WORD)(it->y + 2), it->text,
                           UI_FONT_SMALL, UI_TEXT_WHITE);
    }
}

/* The background and the items in r (x 32-aligned). */
/* The shading: bit_s (all the K_SHADE hexagons) ORed into plane 7, instead of the hexagons
 * one by one (the reference composition of the verification build draws them). */
static BOOL use_s(void)
{
    return bits_mem != NULL;
}

static void or_s(const BRect *rr)
{
    BRect t = *rr, *r = &t;
    WORD y, j, n;
    if (!use_s() || !rect_and(&t, &shade_box))
        return;
    t.x0 = (WORD)(t.x0 & ~31); /* rr is 32-aligned: so is t */
    t.x1 = (WORD)((t.x1 + 31) & ~31);
    n = (WORD)((r->x1 - r->x0) >> 5);
    for (y = r->y0; y < r->y1; y++) {
        const ULONG *sp = (const ULONG *)(bit_s + (ULONG)y * PROW + (r->x0 >> 3));
        ULONG *d = (ULONG *)(comp + (ULONG)y * LINE + 7 * PROW + (r->x0 >> 3));
        for (j = n; j > 0; j--)
            *d++ |= *sp++;
    }
}

/* bit_s in r (x 32-aligned) made afresh from the K_SHADE items */
/* no memset calls for the short rows (gcc turns the loop into one per row) */
__attribute__((optimize("no-tree-loop-distribute-patterns")))
static AGA_ONLY void s_update(const BRect *r)
{
    WORD y, j, n = (WORD)((r->x1 - r->x0) >> 5);
    int i;
    if (!bits_mem)
        return;
    for (y = r->y0; y < r->y1; y++) {
        ULONG *sp = (ULONG *)(bit_s + (ULONG)y * PROW + (r->x0 >> 3));
        for (j = n; j > 0; j--)
            *sp++ = 0;
    }
    for (i = 0; i < nunder; i++)
        if (under[i].kind == K_SHADE && rect_hit(&under[i].r, r)) {
            hex_or(bit_s, under[i].x, under[i].y, r);
            if (s_used.x0 >= s_used.x1)
                s_used = under[i].r;
            else
                rect_union(&s_used, &under[i].r);
        }
}

static void compose_part(const BRect *r)
{
    int i;
    copy_rect(comp, bg, r);
    or_s(r);
    for (i = 0; i < nunder; i++)
        if (rect_hit(&under[i].r, r) && !(under[i].kind == K_SHADE && use_s()))
            draw_item(&under[i], r);
    for (i = 0; i < nitems; i++)
        if (rect_hit(&items[i].r, r))
            draw_item(&items[i], r);
}


/* ---------------------------------------------------------------- shade-only changes
 *
 * The reachable cells' shading (K_SHADE) only sets plane 7 (a shadow), under everything but the
 * background. Every later drawing either replaces a pixel (an image through its mask, a fill
 * through a mask) or sets plane 7 (a shadow), so in a composed rectangle
 *   plane 7 = covered ? (as now) : background | shade | shadows,
 * covered being any mask after the shading, shadows all their shadows; planes 0..6 do not
 * depend on the shading. When only shading changed in a rectangle (sdirty), plane 7 is
 * recomputed from these three bit planes instead of composing it again, and only plane 7 goes
 * to the chip buffers (pend7). Rectangles with drawing that is not of that kind (a unit effect,
 * the bolts, a troop count on a bar with holes, the overlay, the death wave) are composed. */

static void smark(const BRect *r) { add_rect(sdirty, &nsdirty, MAX_RECTS, *r); }

/* OR a bit image (srow bytes a row, h rows) at (x, y) into a bit plane (PROW bytes a row),
 * clipped as put_img: put_img's merge_run3 call with the bits as a "shadow" and no plane step
 * (the shadow goes to plane 7 of the destination: 7 plane steps of 0 on). */
static void or_bits(UBYTE *pl, const UBYTE *src, UWORD h, UWORD srow, WORD x, WORD y, const BRect *c)
{
    WORD r0 = 0, r1 = (WORD)h, px0, px1, j0, j1;
    WORD cx0 = (WORD)(c->x0 & ~15), cx1 = (WORD)(c->x1 & ~15);
    ULONG em0, em1;
    LONG off0;
    if (y < c->y0)
        r0 = (WORD)(c->y0 - y);
    if (y + r1 > c->y1)
        r1 = (WORD)(c->y1 - y);
    px0 = x > cx0 ? x : cx0;
    px1 = x + (WORD)(srow * 8) < cx1 ? (WORD)(x + srow * 8) : cx1;
    if (r0 >= r1 || px0 >= px1)
        return;
    j0 = (WORD)(px0 >> 5), j1 = (WORD)((px1 - 1) >> 5);
    em0 = 0xFFFFFFFFUL >> (px0 & 31);
    em1 = 0xFFFFFFFFUL << (31 - ((px1 - 1) & 31));
    if (j0 == j1)
        em0 &= em1;
    off0 = (LONG)j0 * 32 - x;
    {
        LONG b = off0 >= 0 ? off0 >> 3 : -((7 - off0) >> 3);
        MergeRun3 m3;
        m3.r.dest = (ULONG *)(pl + (LONG)(y + r0) * PROW) + j0;
        m3.r.dstep = 0;
        m3.r.mask = NULL;
        m3.r.img = NULL;
        m3.r.shadow = src + (LONG)r0 * srow + b;
        m3.r.sstep = srow;
        m3.r.n = (UWORD)(j1 - j0 + 1);
        m3.r.sh = (UWORD)(off0 - b * 8);
        m3.r.emask = em0;
        m3.elast = em1;
        m3.r.rows = (UWORD)(r1 - r0);
        m3.r.dnext = PROW;
        m3.r.mnext = srow;
        m3.r.inext = 0;
        merge_run3(&m3);
    }
}

/* An image's mask into covered, its shadow into shadows (draw_img's drawing). */
static void img_bits(const Img *im, WORD x, WORD y, BOOL flip, WORD colour, const BRect *c)
{
    const UBYTE *img, *mask, *shadow;
    if (!im || !im->w)
        return;
    img_view((Img *)im, flip, &img, &mask, &shadow);
    if (mask)
        or_bits(bit_c, mask, im->h, im->srow, x, y, c);
    if (colour < 0 && shadow)
        or_bits(bit_h, shadow, im->h, im->srow, x, y, c);
}

static BOOL tb_is_opaque(const Img *im)
{
    int i = (int)(im - b_textbar.img), r, k;
    if (i < 0 || i >= b_textbar.n || i >= 16 || !im->mask)
        return FALSE;
    if (!tb_opaque[i]) {
        tb_opaque[i] = 2;
        for (r = 0; r < im->h && tb_opaque[i] == 2; r++)
            for (k = 0; k < im->w; k++)
                if (!(im->mask[(ULONG)r * im->srow + (k >> 3)] & (0x80 >> (k & 7)))) {
                    tb_opaque[i] = 1;
                    break;
                }
    }
    return tb_opaque[i] == 2;
}

/* Can the items in r be put into the bit planes? */
static BOOL shade_simple(const Item *it, const BRect *r)
{
    if (!rect_hit(&it->r, r))
        return TRUE;
    switch (it->kind) {
    case K_UNIT:
    case K_DEAD:
        return units[it->ui].ufx == UFX_NONE;
    case K_MISSILE:
        return !missile.bolt;
    case K_BOLT:
        return FALSE;
    case K_COUNT:
        return !it->text[0] || tb_is_opaque(it->im);
    default:
        return TRUE;
    }
}

static void item_bits(const Item *it, const BRect *r)
{
    BRect cc = *r;
    if (!rect_hit(&it->r, r))
        return;
    switch (it->kind) {
    case K_SHADE: /* in bit_s already */
        return;
    case K_CURSOR:
        or_bits(bit_h, it->im->shadow, 52, 6, it->x, it->y, r);
        if (b_misc.n)
            img_bits(&b_misc.img[0], it->x, (WORD)(it->y + 1), FALSE, cursor_colour, r);
        return;
    case K_CONTOUR: {
        const UBYTE *tmp = contour_mask(it);
        if (tmp)
            or_bits(bit_c, tmp, it->im->h, it->im->srow, it->x, it->y, r);
        return;
    }
    case K_FX:
        if (it->clip_on && !rect_and(&cc, &it->clip))
            return;
        /* fall through */
    default:
        img_bits(it->im, it->x, it->y, it->flip, it->colour, &cc);
        return;
    }
}

/* Can a change of the shading only in r be done by shade_fast? */
static AGA_ONLY BOOL shade_ok(const BRect *r)
{
    int i;
    if (!bits_mem || wave_strength || (overlay.on && rect_hit(&overlay.r, r)))
        return FALSE;
    for (i = 0; i < nunder; i++)
        if (!shade_simple(&under[i], r))
            return FALSE;
    for (i = 0; i < nitems; i++)
        if (!shade_simple(&items[i], r))
            return FALSE;
    return TRUE;
}

/* Plane 7 of the composite in r (x 32-aligned) afresh for a change of the shading only. */
static AGA_ONLY void shade_fast(const BRect *r)
{
    WORD y, j, n = (WORD)((r->x1 - r->x0) >> 5);
    int i;
    for (y = r->y0; y < r->y1; y++) {
        ULONG o = (ULONG)y * PROW + (r->x0 >> 3);
        ULONG *c = (ULONG *)(bit_c + o), *h = (ULONG *)(bit_h + o);
        for (j = n; j > 0; j--)
            *c++ = 0, *h++ = 0;
    }
    for (i = 0; i < nunder; i++)
        item_bits(&under[i], r);
    for (i = 0; i < nitems; i++)
        item_bits(&items[i], r);
    for (y = r->y0; y < r->y1; y++) {
        ULONG o = (ULONG)y * PROW + (r->x0 >> 3), q = (ULONG)y * LINE + 7 * PROW + (r->x0 >> 3);
        const ULONG *c = (const ULONG *)(bit_c + o), *h = (const ULONG *)(bit_h + o), *sp = (const ULONG *)(bit_s + o);
        const ULONG *b = (const ULONG *)(bg + q);
        ULONG *d = (ULONG *)(comp + q);
        for (j = n; j > 0; j--) {
            ULONG cv = *c++;
            *d = (*d & cv) | (~cv & (*b++ | *sp++ | *h++));
            d++;
        }
    }
    stats.rects++;
    stats.pixels += (ULONG)(r->x1 - r->x0) * (r->y1 - r->y0);
}

/* Plane 7 of rectangle r (x 32-aligned) of the composite into chip buffer b. */
static void to_chip7(int b, const BRect *r)
{
    WORD y, i, n = (WORD)((r->x1 - r->x0) >> 5);
    ULONG off = (ULONG)r->y0 * LINE + 7 * PROW + (r->x0 >> 3);
    if (!rect_ok(r, "shading copy"))
        return;
    for (y = r->y0; y < r->y1; y++, off += LINE) {
        const ULONG *s = (const ULONG *)(comp + off);
        ULONG *d = (ULONG *)(chip[b] + off);
        for (i = n; i >= 4; i -= 4) {
            d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3];
            d += 4, s += 4;
        }
        while (i-- > 0)
            *d++ = *s++;
    }
}

static void compose(const BRect *r)
{
    BRect in;
    /* What the overlay covers (it is opaque) needs no drawing under it: only the parts of r
     * around its 32-aligned inside are composed (not while the death wave moves columns). */
    in.x0 = (WORD)((overlay.r.x0 + 31) & ~31), in.x1 = (WORD)(overlay.r.x1 & ~31);
    in.y0 = overlay.r.y0, in.y1 = overlay.r.y1;
    if (overlay.on && !wave_strength && rect_and(&in, r)) {
        BRect p;
        if (r->y0 < in.y0)
            p = *r, p.y1 = in.y0, compose_part(&p);
        if (in.y1 < r->y1)
            p = *r, p.y0 = in.y1, compose_part(&p);
        p.y0 = in.y0, p.y1 = in.y1;
        if (r->x0 < in.x0)
            p.x0 = r->x0, p.x1 = in.x0, compose_part(&p);
        if (in.x1 < r->x1)
            p.x0 = in.x1, p.x1 = r->x1, compose_part(&p);
    } else {
        compose_part(r);
        apply_wave(r);
    }
    if (overlay.on && rect_hit(&overlay.r, r)) {
        WORD x0 = r->x0 > overlay.r.x0 ? r->x0 : overlay.r.x0, x1 = r->x1 < overlay.r.x1 ? r->x1 : overlay.r.x1;
        WORD y0 = r->y0 > overlay.r.y0 ? r->y0 : overlay.r.y0, y1 = r->y1 < overlay.r.y1 ? r->y1 : overlay.r.y1, y;
        int p;
#ifdef H2_RTG
        for (y = y0, p = 0; y < y1; y++)
            CopyMem(overlay.plane[0] + (ULONG)(y - overlay.r.y0) * overlay.bpr + (x0 - overlay.r.x0), comp + (ULONG)y * LINE + x0,
                    (ULONG)(x1 - x0));
        (void)p;
        if (0)
#endif
        for (y = y0; y < y1; y++)
            for (p = 0; p < 8; p++)
            {
                /* a short row: longwords (misaligned is fine on a 68020+), then bytes */
                const UBYTE *s = overlay.plane[p] + (ULONG)(y - overlay.r.y0) * overlay.bpr + ((x0 - overlay.r.x0) >> 3);
                UBYTE *d = comp + (ULONG)y * LINE + p * PROW + (x0 >> 3);
                ULONG n = (ULONG)((x1 - x0) >> 3);
                for (; n >= 4; n -= 4, d += 4, s += 4)
                    *(ULONG *)d = *(const ULONG *)s;
                while (n--)
                    *d++ = *s++;
            }
    }
    stats.rects++;
    stats.pixels += (ULONG)(r->x1 - r->x0) * (r->y1 - r->y0);
}

/* Compare the new lists with the last frame's and mark what changed. The keys valid in prev
 * are kept in vkeys (no scan of all MAX_KEYS entries); the ones gone are marked in ascending
 * key order, as a scan would. */
static UWORD vkeys[4 * MAX_ITEMS];
static int nvkeys;
static void diff_items(void)
{
    static UBYTE seen[MAX_KEYS];
    static UWORD gone[2 * MAX_ITEMS];
    int i, k, ngone = 0, n0 = nvkeys;
    for (k = 0; k < 2; k++) {
        Item *list = k ? items : under;
        int n = k ? nitems : nunder;
        for (i = 0; i < n; i++) {
            Item *it = &list[i];
            Prev *p = &prev[it->key];
            if (!seen[it->key]) {
                seen[it->key] = 1;
                if (!p->valid) /* a new key: kept after the old ones */
                    vkeys[nvkeys++] = it->key;
            }
            if (!p->valid || p->sig != it->sig || p->r.x0 != it->r.x0 || p->r.y0 != it->r.y0 || p->r.x1 != it->r.x1 ||
                p->r.y1 != it->r.y1) {
                void (*mk)(const BRect *) = it->kind == K_SHADE ? smark : mark;
                if (p->valid)
                    mk(&p->r);
                mk(&it->r);
                p->valid = 1;
                p->sig = it->sig;
                p->r = it->r;
            }
        }
    }
    /* the old keys not seen this time go, in ascending order */
    for (i = 0; i < n0; i++)
        if (!seen[vkeys[i]]) {
            UWORD key = vkeys[i];
            int j = ngone;
            while (j > 0 && gone[j - 1] > key) {
                gone[j] = gone[j - 1];
                j--;
            }
            gone[j] = key;
            ngone++;
        }
    for (i = 0; i < ngone; i++) {
        if (gone[i] >> 7 == K_SHADE)
            smark(&prev[gone[i]].r);
        else
            mark(&prev[gone[i]].r);
        prev[gone[i]].valid = 0;
    }
    /* the valid keys are the ones seen; seen is cleared for the next frame */
    for (i = k = 0; i < nvkeys; i++)
        if (seen[vkeys[i]]) {
            seen[vkeys[i]] = 0;
            vkeys[k++] = vkeys[i];
        }
    nvkeys = k;
}

/* ---------------------------------------------------------------- display */

static LONG floor_div(LONG a, LONG b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

/* The copper list for buf's field, written straight (no cop_move calls: two lists a frame).
 * It always fits: about 620 moves with the whole palette, COP_WORDS 1300. */
/* bgfx_show's lists, while both buffers are still all colour 0: no bitplanes (the same
 * picture, COLOR00), so that the first frame's copy into chip RAM is not slowed by the display's
 * fetch. */
static BOOL planes_off;
#define CM(reg, val) (c[0] = (UWORD)(reg), c[1] = (UWORD)(val), c += 2)
#define CP(reg, ptr) (c[0] = (UWORD)(reg), c[1] = (UWORD)((ULONG)(ptr) >> 16), c[2] = (UWORD)((reg) + 2), c[3] = (UWORD)(ULONG)(ptr), c += 4)
static AGA_ONLY void build_list(UWORD *list, UBYTE *buf, int field)
{
    UWORD *c = list;
    int p, n;
    /* Shaking: the picture moves right by shake_x with the early fetch and a delay (as
     * scroll.c scrolls), down or up by shake_y lines with the display window and the
     * pointers (even line counts keep the fields apart). */
    UWORD rows = DISP_ROWS, b3 = DISP_BPLCON3, diw[3];
    LONG vx = -shake_x, q = 0, up = 0, down = 0;
    UWORD d = 0;
    if (shake_x || DISP_FETCH_OFF) { /* DblPAL: every picture from one block early (display.h) */
        q = floor_div(vx - 1, 64) * 64;
        d = (UWORD)(q + 64 - vx);
    }
    if (shake_y > 0)
        down = shake_y & -(LONG)rows;
    else if (shake_y < 0)
        up = (-shake_y) & -(LONG)rows;
    display_diw((UWORD)(DISP_FIRST_LINE + down / rows), (UWORD)(DISP_FIRST_LINE + DISP_FIELD_LINES - up / rows), &diw[0], &diw[1], &diw[2]);
    CM(R_FMODE, 0x000F);
    CM(R_BPLCON0, planes_off ? DISP_BPLCON0_OFF : DISP_BPLCON0);
    CM(R_BPLCON1, display_bplcon1(d));
    CM(R_BPLCON2, 0x0224);
    CM(R_BPLCON3, b3);
    CM(R_COLOR, color0_hi);
    for (p = 1; p <= 17; p++)
        CM(R_COLOR + 2 * p, cycle_hi[p]);
    CM(R_BPLCON3, b3 | 0x0200);
    CM(R_COLOR, color0_lo);
    for (p = 1; p <= 17; p++)
        CM(R_COLOR + 2 * p, cycle_lo[p]);
    if (pal_frames) {
        /* a palette effect: every colour register (but the reserved pointer colours) from
         * the vertical blank on */
        int bank;
        for (bank = 0; bank < 8; bank++) {
            const UBYTE *pc = cur_pal + bank * 32 * 3;
            int i0 = bank ? 0 : 18, i1 = (bank == 3 || bank == 7) ? 24 : 32;
            CM(R_BPLCON3, b3 | (bank << 13));
            for (p = i0; p < i1; p++)
                CM(R_COLOR + 2 * p, ((pc[p * 3] & 0xF0) << 4) | (pc[p * 3 + 1] & 0xF0) | (pc[p * 3 + 2] >> 4));
            CM(R_BPLCON3, b3 | 0x0200 | (bank << 13));
            for (p = i0; p < i1; p++)
                CM(R_COLOR + 2 * p, ((pc[p * 3] & 0x0F) << 8) | ((pc[p * 3 + 1] & 0x0F) << 4) | (pc[p * 3 + 2] & 0x0F));
        }
    }
    CM(R_BPLCON3, b3);
    CM(R_BPLCON4, fps_bplcon4()); /* the pointer's bank, the FPS counter's */
    CM(R_DIWSTRT, diw[0]);
    CM(R_DIWSTOP, diw[1]);
    CM(R_DIWHIGH, diw[2]);
    CM(R_DDFSTRT, shake_x ? disp.early_ddfstrt : DISP_DDFSTRT);
    CM(R_DDFSTOP, shake_x ? disp.early_ddfstop : DISP_DDFSTOP);
    /* The fetch is 704 pixels (88 bytes) per line; interlace skips the other field's line. */
    CM(R_BPL1MOD, DISP_MOD(LINE, PROW));
    CM(R_BPL2MOD, DISP_MOD(LINE, PROW));
    for (p = 0; p < 8; p++)
        CP(R_BPLPT + 4 * p, buf + (DISP_ROW0(field) + up) * LINE + p * PROW + q / 8);
    for (n = 0; n < 8; n++)
        CP(R_SPRPT + 4 * n, use_pointer && pointer_sprite(n, field) ? pointer_sprite(n, field)
                            : n == FPS_SPRITE && fps_sprite(field) ? fps_sprite(field) : null_sprite);
    c[0] = 0xFFFF, c[1] = 0xFFFE; /* cop_end */
}
#undef CM
#undef CP

#ifdef H2_RTG
/* RTG: the original palette's cycling ranges rotated, and the palette effect's palette, in the
 * card's palette (only what changed since the last call). */
static void cycle_colours(ULONG step)
{
    static const UBYTE sets[4][3] = { { 214, 4, 0 }, { 218, 4, 0 }, { 231, 5, 1 }, { 238, 4, 0 } };
    static UBYTE cp[768];
    static ULONG done_step = 0xFFFFFFFFUL;
    static const UBYTE *done_pal;
    int s;
    if (cur_pal != done_pal || pal_frames) { /* a palette effect came or went: all 256 */
        display_palette(cur_pal);
        done_pal = cur_pal;
        pal_frames = 0;
        done_step = 0xFFFFFFFFUL;
    }
    if (step == done_step)
        return;
    done_step = step;
    CopyMem((APTR)(cur_pal + 214 * 3), cp + 214 * 3, (241 - 214 + 1) * 3); /* (the entries between the ranges as they are) */
    for (s = 0; s < 4; s++) {
        UWORD start = sets[s][0], len = sets[s][1], last = (UWORD)(len - 1), id;
        for (id = 0; id < len; id++) {
            UWORD src = sets[s][2] ? (UWORD)((id + step) % len) : (UWORD)(last - ((step + last - id) % len));
            CopyMem((APTR)(cur_pal + (start + src) * 3), cp + (start + id) * 3, 3);
        }
    }
    (void)cycle_hi, (void)cycle_lo;
    display_palette_range(cp, 214, 241 - 214 + 1);
}
#else
/* The colour cycling of palette entries 1..17 (as on the adventure map). */
static void cycle_colours(ULONG step)
{
    static const UBYTE sets[4][3] = { { 1, 4, 0 }, { 5, 4, 0 }, { 9, 5, 1 }, { 14, 4, 0 } };
    int s;
    for (s = 0; s < 4; s++) {
        UWORD start = sets[s][0], len = sets[s][1], last = (UWORD)(len - 1), id;
        for (id = 0; id < len; id++) {
            UWORD src = sets[s][2] ? (UWORD)((id + step) % len) : (UWORD)(last - ((step + last - id) % len));
            const UBYTE *c = cur_pal + (start + src) * 3;
            cycle_hi[start + id] = (UWORD)(((c[0] & 0xF0) << 4) | (c[1] & 0xF0) | (c[2] >> 4));
            cycle_lo[start + id] = (UWORD)(((c[0] & 0x0F) << 8) | ((c[1] & 0x0F) << 4) | (c[2] & 0x0F));
        }
    }
}

#endif

static UBYTE nearest(UBYTE r, UBYTE g, UBYTE b)
{
    LONG best = 0x7FFFFFFF;
    int i, bi = 0;
#ifdef H2_RTG
    for (i = 0; i < 256; i++) {
#else
    for (i = 18; i < 120; i++) {
#endif
        LONG dr = palette[i * 3] - r, dg = palette[i * 3 + 1] - g, db = palette[i * 3 + 2] - b;
        LONG d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
#ifdef H2_RTG
        if ((i >= 214 && i < 222) || (i >= 231 && i < 236) || (i >= 238 && i < 242))
            continue;
#endif
        if (d < best)
            best = d, bi = i;
    }
    return (UBYTE)bi;
}


static void find_damage(ULONG at);
static void bq_report(void);
BOOL bgfx_open(const char *dir, const UBYTE *pal_rgb, BOOL pointer)
{
    ULONG len;
    UBYTE *f;
    int i, b, k;
    strncpy(data_dir, dir, sizeof data_dir - 1);
    use_pointer = pointer;
    for (i = 0; i < 256; i++) {
        UBYTE v = 0;
        for (k = 0; k < 8; k++)
            if (i & (1 << k))
                v |= (UBYTE)(0x80 >> k);
        rev8[i] = v;
    }
    if (pal_rgb)
        CopyMem((APTR)pal_rgb, palette, 768);
    else {
        if (!(f = load_data(dir, "pal.bin", &len, MEMF_ANY)) || len != 768) {
            PutStr("battle: pal.bin missing\n");
            return FALSE;
        }
        CopyMem(f, palette, 768);
        FreeVec(f);
    }
    if (!(f = load_data(dir, "remap.bin", &len, MEMF_ANY)) || len != 256) {
        PutStr("battle: remap.bin missing\n");
        return FALSE;
    }
    CopyMem(f, remap, 256);
    FreeVec(f);
    if (!text_load(dir))
        return FALSE;
#ifdef H2_RTG /* the screen is on the card: the background and the composite only, in fast RAM */
    for (b = 0; b < 2; b++)
        if (!(fast_mem[b] = AllocVec(BUF_BYTES + 2 * PAD, MEMF_ANY | MEMF_CLEAR)))
            return FALSE;
    bg = fast_mem[0] + PAD;
    comp = fast_mem[1] + PAD;
    bits_mem = NULL; /* (no plane 7 shortcut: the shading is composed) */
    memset(tb_opaque, 0, sizeof tb_opaque);
    memset(ccache, 0, sizeof ccache);
    (void)k, (void)find_damage;
    display_claim();
    Printf("battle: RTG, fast free %ld KB (largest %ld KB), file cache %ld KB\n", AvailMem(MEMF_FAST) / 1024,
           AvailMem(MEMF_FAST | MEMF_LARGEST) / 1024, file_cache_bytes() / 1024);
    if (0)
#endif
    for (b = 0; b < 2; b++) {
        /* AllocMem: the 64-bit fetch needs 8-byte aligned bitplanes. Cleared, though the first
         * frame fills both buffers whole before either is shown: on the A4000D some areas
         * showed what the memory held before (the map's panel), black now if any is missed. */
        if (!(chip_mem[b] = AllocMem(BUF_BYTES + 16, MEMF_CHIP | MEMF_CLEAR)))
            return FALSE;
        chip[b] = chip_mem[b];
        memset(chip[b] + BUF_BYTES, 0xA5, 16); /* a guard: checked every frame */
        if (!(fast_mem[b] = AllocVec(BUF_BYTES + 2 * PAD, MEMF_ANY | MEMF_CLEAR)))
            return FALSE;
        /* No mirror (chip_mirror NULL: plain copies): in the battle's rectangles most longwords
         * change from frame to frame, so comparing first costs more than it saves. */
        mirror_ok[b] = FALSE;
        for (k = 0; k < 2; k++)
            if (!(lists[b][k] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                return FALSE;
    }
#ifndef H2_RTG
    bg = fast_mem[0] + PAD;
    comp = fast_mem[1] + PAD;
    /* shade_fast's bit planes (without them every change is composed) */
    s_used.x0 = s_used.x1 = 0;
    if ((bits_mem = AllocVec(3 * BITS_PLANE, MEMF_ANY | MEMF_CLEAR))) {
        bit_c = bits_mem + PAD;
        bit_h = bit_c + BITS_PLANE;
        bit_s = bit_h + BITS_PLANE;
    }
    memset(tb_opaque, 0, sizeof tb_opaque);
    memset(ccache, 0, sizeof ccache);
    if (!(null_sprite_mem = AllocMem(64, MEMF_CHIP | MEMF_CLEAR)))
        return FALSE;
    null_sprite = (UWORD *)null_sprite_mem;
    Printf("battle: screen buffers at $%08lx and $%08lx, chip free %ld KB (largest %ld KB), fast free %ld KB (largest %ld KB), "
           "file cache %ld KB\n", (ULONG)chip[0], (ULONG)chip[1], AvailMem(MEMF_CHIP) / 1024, AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024,
           AvailMem(MEMF_FAST) / 1024, AvailMem(MEMF_FAST | MEMF_LARGEST) / 1024, file_cache_bytes() / 1024);
    {
        char v[8];
        bq_classic = bq_off = FALSE;
        if (GetVar((STRPTR) "HOMM2BLIT", (STRPTR)v, sizeof v, 0) > 0) {
            bq_off = (v[0] | 0x20) == 'c';
            bq_classic = (v[0] | 0x20) == 'o';
        }
        Printf("battle: the catch-up copies %s\n", (ULONG)(bq_off ? "by the CPU only (HOMM2BLIT=cpu)" : bq_classic ? "by the blitter, started through BLTSIZE (HOMM2BLIT=old)" : "by the blitter (BLTSIZV/BLTSIZH)"));
        mem_damage_hook = find_damage;
    }
    Printf("battle: copper lists at $%08lx $%08lx $%08lx $%08lx (%ld bytes each), null sprite at $%08lx\n", (ULONG)lists[0][0],
           (ULONG)lists[0][1], (ULONG)lists[1][0], (ULONG)lists[1][1], (LONG)(COP_WORDS * 2), (ULONG)null_sprite_mem);
#endif
    log_sync();
    mem_check("the battle screen opened");
    if (!bank_load(&b_misc, "CMBTMISC") || !bank_load(&b_textbar, "TEXTBAR"))
        return FALSE;
    grid_colour = nearest(0x68, 0x8C, 0x04);
    cursor_colour = nearest(0xF0, 0xF0, 0xB0);
    bolt_colour[0] = remap[0x77];
    bolt_colour[1] = remap[0xB5];
    bolt_colour[2] = remap[0xBC];
    color0_hi = (UWORD)(((palette[0] & 0xF0) << 4) | (palette[1] & 0xF0) | (palette[2] >> 4));
    color0_lo = (UWORD)(((palette[0] & 0x0F) << 8) | ((palette[1] & 0x0F) << 4) | (palette[2] & 0x0F));
    cycle_colours(0);
    {
        char v[4]; /* the test rig: HOMM2FIXEDSEED set, the same idle animations every run */
        if (GetVar((STRPTR)"HOMM2FIXEDSEED", (STRPTR)v, sizeof v, GVF_GLOBAL_ONLY) <= 0)
            rnd_state ^= now();
    }
    return TRUE;
}

static void free_scene(void)
{
    int i;
    contour_free(); /* made from the banks' masks */
    for (i = 0; i < BATTLE_MONSTERS; i++)
        if (mons[i].loaded)
            mon_free(&mons[i]);
    bank_free(&b_bg);
    bank_free(&b_frng);
    bank_free(&b_covr);
    bank_free(&b_castle);
    bank_free(&b_castbg);
    bank_free(&b_moat);
    bank_free(&b_catapult);
    for (i = 0; i < 32; i++)
        bank_free(&b_cobj[i]);
    for (i = 0; i < 2; i++) {
        bank_free(&b_hero[i]);
        bank_free(&b_flag[i]);
    }
    for (i = 0; i < 8; i++)
        bank_free(&b_missile[i]);
    units_release();
    bgfx_fx_free(-1);
    nunits = 0;
}

void bgfx_close(void)
{
    int b, k;
    bq_wait(); /* nothing blits into the buffers any more */
    bq_report();
    mem_damage_hook = NULL;
    showing = FALSE;
    free_scene();
    bank_free(&b_misc);
    bank_free(&b_textbar);
    for (b = 0; b < 2; b++) {
        if (chip_mem[b])
            FreeMem(chip_mem[b], BUF_BYTES + 16);
        FreeVec(fast_mem[b]);
        FreeVec(chip_mirror[b]);
        chip_mirror[b] = NULL;
        mirror_ok[b] = FALSE;
        for (k = 0; k < 2; k++)
            FreeVec(lists[b][k]);
        chip_mem[b] = fast_mem[b] = NULL;
    }
    if (null_sprite_mem)
        FreeMem(null_sprite_mem, 64);
    null_sprite_mem = NULL;
    FreeVec(bits_mem);
    bits_mem = NULL;
#ifdef H2_RTG
    FreeVec(hex_mem[0]), FreeVec(hex_mem[1]);
    hex_mem[0] = hex_mem[1] = NULL;
#endif
}

BOOL bgfx_set_scene(const BgfxScene *s, const BgfxUnitDesc *ud, int n)
{
    char name[16];
    int i, side;
    BOOL ok = TRUE;
    ULONG t;
    UBYTE need[BATTLE_MONSTERS];
    free_scene();
    bscene = *s;
    if (n > BGFX_MAX_UNITS)
        n = BGFX_MAX_UNITS;
    if (!bank_load(&b_bg, battle_bg_icn(s->terrain)) || !bank_load(&b_frng, battle_frng_icn(s->terrain)))
        ok = FALSE;
    memset(&siege_st, 0, sizeof siege_st);
    cat_frame = 0;
    bridge_frame = -1;
    if (s->siege && s->castle_race < 6) {
        if (!bank_load(&b_castle, battle_castle_icn(s->castle_race)) || !bank_load(&b_castbg, battle_castle_bg_icn(s->castle_race)))
            ok = FALSE;
        if (s->moat)
            bank_load(&b_moat, "MOATWHOL");
        bank_load(&b_catapult, "CATAPULT");
    }
    if (s->covr >= 1 && s->covr <= BATTLE_COVRS) {
        strcpy(name, "COVR00");
        name[6] = (char)('0' + s->covr / 10);
        name[7] = (char)('0' + s->covr % 10);
        name[8] = 0;
        bank_load(&b_covr, name);
    }
    for (i = 0; i < BATTLE_CELLS; i++) {
        int o = battle_cobj_of(s->cell_obj[i]);
        if (o >= 0 && !b_cobj[o].file) {
            strcpy(name, "COBJ00");
            name[6] = (char)('0' + o / 10);
            name[7] = (char)('0' + o % 10);
            name[8] = 0;
            bank_load(&b_cobj[o], name);
        }
    }
    for (i = 0; i < BATTLE_CELLS; i++) {
        int o = battle_cobj_of(s->cell_obj[i]);
        cell_hobj[i] = (BYTE)(o >= 0 && !battle_cobj_is_ground(s->cell_obj[i]) && b_cobj[o].n ? o : -1);
    }
    /* Monsters: mirrored at load if no unit of theirs faces right. */
    memset(need, 0, sizeof need);
    for (i = 0; i < n; i++)
        if (ud[i].monster < BATTLE_MONSTERS)
            need[ud[i].monster] |= (UBYTE)(ud[i].reflect ? 2 : 1);
    for (i = 1; i < BATTLE_MONSTERS; i++)
        if (need[i] && !mon_load((UWORD)i, need[i] == 2))
            ok = FALSE;
    t = now_ms();
    memset(units, 0, sizeof units);
    nunits = n;
    for (i = 0; i < n; i++) {
        BUnit *u = &units[i];
        u->head = ud[i].head;
        u->wide = ud[i].wide;
        u->reflect = ud[i].reflect;
        u->side = ud[i].side;
        u->count = ud[i].count;
        u->mirror = ud[i].mirror;
        u->mon = ud[i].monster < BATTLE_MONSTERS && mons[ud[i].monster].loaded ? &mons[ud[i].monster] : NULL;
        stand(u, t);
        if (ud[i].dead && u->mon) {
            u->seq = BSEQ_DEATH;
            u->fi = (UBYTE)(u->mon->len[BSEQ_DEATH] ? u->mon->len[BSEQ_DEATH] - 1 : 0);
            u->act = A_DEAD;
        }
    }
    for (side = 0; side < 2; side++) {
        Hero *h = &heroes[side];
        memset(h, 0, sizeof *h);
        if (s->hero[side].race < 0 || s->hero[side].race >= BATTLE_HERO_RACES)
            continue;
        if (!bank_load(&b_hero[side], battle_hero_icn((unsigned)s->hero[side].race, s->hero[side].captain)))
            continue;
        bank_load(&b_flag[side], battle_flag_icn(s->hero[side].colour));
        h->on = TRUE;
        h->captain = s->hero[side].captain;
        h->type = (UBYTE)(h->captain ? 6 : s->hero[side].race);
        h->bank = &b_hero[side];
        h->flag = b_flag[side].n ? &b_flag[side] : NULL;
        bgfx_hero_anim(side, BGFX_HERO_STATIC);
        h->idle_at = t + hero_idle_wait();
    }
    bright_land = (UBYTE)(s->terrain == BTERRAIN_SNOW || s->terrain == BTERRAIN_SNOW_TREES ||
                          s->terrain == BTERRAIN_DESERT || s->terrain == BTERRAIN_WASTELAND ||
                          s->terrain == BTERRAIN_BEACH);
    memset(shade, 0, sizeof shade);
    memset(hero_area, 0, sizeof hero_area);
    overlay.on = FALSE;
    pressed_button = -1;
    cursor_cell = current_unit = -1;
    missile.on = FALSE;
    make_hex_shadow(shade_mask, bscene.grid ? 1 : 2); /* DrawHexagonShadow(4, grid ? 1 : 2) */
    hex_prepare();
    s_all = TRUE;
    memset(&shade_img, 0, sizeof shade_img);
    shade_img.w = 44, shade_img.h = 52, shade_img.srow = 6, shade_img.shadow = shade_mask;
    /* the cursor: shaded like fheroes2's DrawHexagonShadow(2, 1), and outlined so it shows on shaded cells */
    make_hex_shadow(outline_mask, 1);
    memset(&outline_img, 0, sizeof outline_img);
    outline_img.w = 44, outline_img.h = 52, outline_img.srow = 6, outline_img.shadow = outline_mask;
#ifdef H2_RTG /* (the original's shadow strength 3 for the shading; the AGA build has one level) */
    hex_runs(&shade_img, shade_mask, &hex_mem[0], 3);
    hex_runs(&outline_img, outline_mask, &hex_mem[1], 3);
#endif
    t_idle = t_heroes = t_flags = t_contour = t_cycle = t;
    status_top[0] = status_bottom[0] = 0;
    build_background();
    memset(prev, 0, sizeof prev);
    nvkeys = 0;
    ndirty = npend[0] = npend[1] = 0;
    nsdirty = npend7[0] = npend7[1] = 0;
    defer = 0, defer_px = 0;
    mark(&screen_rect);
    return ok;
}

void bgfx_set_grid(BOOL on)
{
    if (bscene.grid == (on != 0))
        return;
    bscene.grid = (UBYTE)(on != 0);
    make_hex_shadow(shade_mask, bscene.grid ? 1 : 2);
    hex_prepare();
#ifdef H2_RTG
    hex_runs(&shade_img, shade_mask, &hex_mem[0], 3);
#endif
    s_all = TRUE;
    build_background();
    mark(&screen_rect);
}

#ifdef H2_RTG
/* RTG: the first frame (bgfx_frame composes the whole screen: set_scene marked it) writes it all. */
void bgfx_show(void)
{
    display_claim();
    display_palette(cur_pal);
    frame_at = shown_at = display_frames();
    showing = FALSE; /* (no frame to wait for yet) */
}
#else
void bgfx_show(void)
{
    display_palette(palette);
    lp = back ^ 1;
    planes_off = TRUE;
    build_list(lists[lp][0], chip[back ^ 1], 0);
    if (DISP_ROWS > 1)
        build_list(lists[lp][1], chip[back ^ 1], 1);
    planes_off = FALSE;
    cop_sig[lp] = copper_sig();
    display_show(lists[lp][0], lists[lp][1]);
    frame_at = shown_at = display_frames();
    showing = TRUE;
}
#endif

void bgfx_current(int u)
{
    current_unit = u;
}

void bgfx_shade(const UBYTE *cells)
{
    if (cells)
        CopyMem((APTR)cells, shade, BATTLE_CELLS);
    else
        memset(shade, 0, sizeof shade);
}

void bgfx_cursor(int cell) { cursor_cell = cell >= 0 && cell < BATTLE_CELLS ? cell : -1; }

void bgfx_status(const char *top, const char *bottom)
{
    if (top) {
        strncpy(status_top, top, sizeof status_top - 1);
        status_top[sizeof status_top - 1] = 0;
    }
    if (bottom) {
        strncpy(status_bottom, bottom, sizeof status_bottom - 1);
        status_bottom[sizeof status_bottom - 1] = 0;
    }
    /* redraw the status bar into the background */
    memset(bg + (LONG)BGFX_FIELD_H * LINE, 0, (ULONG)(BGFX_H - BGFX_FIELD_H) * LINE);
    draw_status();
}

const BgfxStats *bgfx_stats(void) { return &stats; }
void bgfx_stats_reset(void) { memset(&stats, 0, sizeof stats); }

static void update(ULONG t)
{
    int i;
    for (i = 0; i < nunits; i++)
        unit_tick(&units[i], t);
    while (t >= t_idle + D_IDLE) {
        t_idle += D_IDLE;
        idle_tick(t_idle);
    }
    while (t >= t_heroes + D_OPPONENTS) {
        t_heroes += D_OPPONENTS;
        hero_tick(&heroes[0], 0, t_heroes);
        hero_tick(&heroes[1], 1, t_heroes);
    }
    while (t >= t_flags + (D_FLAGS << (detail == BGFX_DETAIL_REDUCED))) { /* reduced: half speed; low: still */
        t_flags += D_FLAGS << (detail == BGFX_DETAIL_REDUCED);
        flag_frame += detail != BGFX_DETAIL_LOW;
    }
    while (t >= t_contour + D_CONTOUR) {
        t_contour += D_CONTOUR;
        contour_idx++;
    }
    while (t >= t_cycle + D_CYCLE) {
        t_cycle += D_CYCLE;
        cycle_step++;
    }
}


/* The hidden buffer's pending rectangles copied from the one on screen (front) by the
 * blitter, in bands of BQ_BAND lines, so that the CPU can take over the ones not started yet
 * (steal_catch_up). What does not fit the list stays pending. */
#define BQ_BAND 32
static BRect bq_rect[BQ_MAX];

/* A copy's rectangle inside the screen (16-pixel columns); a bad one is logged once and not
 * copied (the blitter would write past the buffer: on the A4000D chip RAM was overwritten with
 * the battle's picture). */
static ULONG bad_rects;
static BOOL rect_ok(const BRect *r, const char *what)
{
    if (r->x0 >= 0 && r->x0 < r->x1 && r->x1 <= BGFX_W && !(r->x0 & 15) && !(r->x1 & 15) && r->y0 >= 0 && r->y0 < r->y1 &&
        r->y1 <= BGFX_H)
        return TRUE;
    if (!bad_rects++)
        Printf("battle: a bad %s rectangle (%ld,%ld)-(%ld,%ld), not copied\n", (ULONG)what, (LONG)r->x0, (LONG)r->y0,
               (LONG)r->x1, (LONG)r->y1), log_sync();
    return FALSE;
}

/* Every job of the list inside the hidden buffer (the blitter's sizes: a 0 is 32768 rows or 2048
 * words). */
static BOOL bq_jobs_ok(void)
{
    int i;
    for (i = 0; i < bq.n; i++) {
        const BqJob *j = &bq.job[i];
        ULONG d = (ULONG)j->dst, end = d + (j->rows ? j->rows - 1UL : 0) * (j->words * 2UL + j->mod) + j->words * 2UL;
        if (!j->rows || !j->words || j->words > PROW / 2 || d < (ULONG)chip[back] || end > (ULONG)chip[back] + BUF_BYTES ||
            (ULONG)j->src < (ULONG)chip[back ^ 1] || (ULONG)j->src + (end - d) > (ULONG)chip[back ^ 1] + BUF_BYTES) {
            if (!bad_rects++)
                Printf("battle: a bad blitter job %ld of %ld: $%08lx to $%08lx, %ld rows of %ld words, modulo %ld (buffers $%08lx "
                       "$%08lx); none run\n", (LONG)i, (LONG)bq.n, (ULONG)j->src, d, (LONG)j->rows, (LONG)j->words, (LONG)j->mod,
                       (ULONG)chip[0], (ULONG)chip[1]), log_sync();
            return FALSE;
        }
    }
    return TRUE;
}
static UBYTE bq_p7[BQ_MAX]; /* the job copies plane 7 only (pend7) */
/* The blitter's copies checked when each is done (cpumerge.asm's bq_check): those that did not
 * land are logged. */
static UWORD bq_missed_seen, bq_early_seen;
static void bq_report(void)
{
    const BqJob *j;
    if (bq.early != bq_early_seen) {
        Printf("battle: the blitter routine called %ld times with the blitter still busy (by frame %ld; waited for it)\n",
               (LONG)(UWORD)(bq.early - bq_early_seen), stats.frames);
        bq_early_seen = bq.early;
        log_sync();
    }
    if (bq.missed == bq_missed_seen)
        return;
    j = &bq.job[bq.missjob];
    Printf("battle: %ld blitter copies did not land (by frame %ld); the last: job %ld, $%08lx -> $%08lx, %ld rows of %ld words, "
           "modulo %ld\n",
           (LONG)(UWORD)(bq.missed - bq_missed_seen), stats.frames, (LONG)bq.missjob, (ULONG)j->src, (ULONG)j->dst, (LONG)j->rows,
           (LONG)j->words, (LONG)j->mod);
    bq_missed_seen = bq.missed;
    log_sync();
}

/* mem_check's report: where the bytes found in the damaged chunk are in the battle's buffers, so
 * the copy that put them there can be told (its intended place against where they landed). */
static void find_damage(ULONG at)
{
    static const char *const what[6] = { "screen buffer 0", "screen buffer 1", "the mirror of 0", "the mirror of 1",
                                         "the background", "the composite" };
    const UBYTE *buf[6];
    LONG keys[3] = { -24, 8, 40 };
    int b, k, hits = 0;
    buf[0] = chip[0], buf[1] = chip[1], buf[2] = chip_mirror[0], buf[3] = chip_mirror[1], buf[4] = bg, buf[5] = comp;
    for (k = 0; k < 3; k++) {
        const UBYTE *key = (const UBYTE *)(at + keys[k]);
        ULONG o, k0 = *(const ULONG *)key;
        int i;
        for (i = 1; i < 16 && key[i] == key[0]; i++)
            ;
        if (i == 16) {
            Printf("  the 16 bytes at $%08lx are all $%02lx\n", (ULONG)key, (ULONG)key[0]);
            continue;
        }
        for (b = 0; b < 6; b++)
            if (buf[b])
                for (o = 0; o + 16 <= BUF_BYTES; o += 2)
                    if (*(const ULONG *)(buf[b] + o) == k0 && !memcmp(buf[b] + o, key, 16)) {
                        Printf("  the bytes at $%08lx are %s's at $%08lx (+%ld: line %ld, plane %ld, byte %ld); the addresses differ "
                               "in bits $%08lx\n",
                               (ULONG)key, (ULONG)what[b], (ULONG)(buf[b] + o), (LONG)o, (LONG)(o / LINE), (LONG)(o % LINE / PROW),
                               (LONG)(o % PROW), (ULONG)key ^ (ULONG)(buf[b] + o));
                        if (++hits >= 12)
                            return;
                    }
    }
    if (!hits)
        Printf("  the bytes there are in none of the battle's buffers\n");
    bq_report();
}

static AGA_ONLY void catch_up(int front)
{
    int i, k, l;
    if (bq_off)
        return; /* the pending rectangles are the CPU's at the flip */
    bq_reset();
    bq_report();
    for (l = 0; l < 2; l++) {
        BRect *pl = l ? pend7[back] : pend[back];
        int *np = l ? &npend7[back] : &npend[back];
        WORD band = l ? 8 * BQ_BAND : BQ_BAND; /* about as many bytes a job */
        for (i = k = 0; i < *np; i++) {
            BRect r = pl[i];
            WORD y;
            for (y = r.y0; y < r.y1; y += band) {
                BRect b = r;
                b.y0 = y;
                if (b.y1 > y + band)
                    b.y1 = (WORD)(y + band);
                if (bq.n >= BQ_MAX || !rect_ok(&b, "catch-up"))
                    break;
                bq_rect[bq.n] = b;
                bq_p7[bq.n] = (UBYTE)l;
                if (l)
                    bq_add_plane(chip[front], chip[back], PROW, 7, b.x0, b.y0, b.x1, b.y1);
                else
                    bq_add(chip[front], chip[back], PROW, b.x0, b.y0, b.x1, b.y1);
                r.y0 = b.y1;
            }
            if (r.y0 < r.y1) /* the rest stays the CPU's */
                pl[k++] = r;
        }
        *np = k;
    }
    if (!bq_jobs_ok()) {
        for (i = 0; i < bq.n; i++) /* the CPU's, where good */
            if (rect_ok(&bq_rect[i], "blitter job's"))
                (bq_p7[i] ? to_chip7 : to_chip)(back, &bq_rect[i]);
        bq.n = 0;
    }
    bq_start();
    stats.catch_ups++;
}

/* Before the CPU writes the hidden buffer: the copies the blitter has not started yet it does
 * itself, from the composite (what the buffer is to show in the end). They do not overlap the
 * one running (the pending rectangles never overlap). */
static AGA_ONLY void steal_catch_up(void)
{
    int i, n;
    if (!bq_busy())
        return;
    for (i = bq_steal(&n); i < n; i++) {
        stats.stolen++;
        if (bq_p7[i])
            to_chip7(back, &bq_rect[i]);
        else
            to_chip(back, &bq_rect[i]);
        stats.chip_bytes += (ULONG)((bq_rect[i].x1 - bq_rect[i].x0) >> 3) * (bq_p7[i] ? 1 : 8) * (bq_rect[i].y1 - bq_rect[i].y0);
    }
}

/* What the copper lists depend on besides the buffer. */
static AGA_ONLY ULONG copper_sig(void)
{
    return cycle_step * 2654435761u ^ ((ULONG)(UWORD)shake_x << 16) ^ (UWORD)shake_y ^ ((ULONG)fps_bplcon4() << 8) ^
           (ULONG)fps_sprite(0) ^ (pal_frames ? 0x80000000UL : 0);
}

#ifdef H2_RTG
/* RTG: what changed is composed in the composite and written to the card. */
void bgfx_frame(UWORD budget_ms)
{
    ULONG t0, us, f0, frame_px = 0;
    int i;
    while (showing && display_frames() == frame_at)
        display_wait_frame();
    f0 = display_frames();
    t0 = now();
    prof_begin();
    update(now_ms());
    build_items();
    diff_items();
    for (i = 0; i < nsdirty; i++) /* (the shading is composed with the rest) */
        mark(&sdirty[i]);
    nsdirty = 0;
    s_all = FALSE;
    for (i = 0; i < ndirty; i++) {
        BRect r = dirty[i];
        compose(&r);
        frame_px += (ULONG)(r.x1 - r.x0) * (r.y1 - r.y0);
        if (shake_x || shake_y) /* Armageddon: the picture moved (what it leaves is black) */
            continue;
        display_write(comp + (ULONG)r.y0 * LINE + r.x0, LINE, r.x0, r.y0, (WORD)(r.x1 - r.x0), (WORD)(r.y1 - r.y0));
        stats.chip_bytes += (ULONG)(r.x1 - r.x0) * (r.y1 - r.y0);
    }
    if (shake_x || shake_y || (ndirty && was_shaken)) { /* the whole screen moved by the shake */
        static UBYTE black[BGFX_W];
        WORD sx = shake_x, sy = shake_y, y;
        display_write(comp + (ULONG)(sy < 0 ? -sy : 0) * LINE + (sx < 0 ? -sx : 0), LINE, (WORD)(sx > 0 ? sx : 0),
                      (WORD)(sy > 0 ? sy : 0), (WORD)(BGFX_W - (sx < 0 ? -sx : sx)), (WORD)(BGFX_H - (sy < 0 ? -sy : sy)));
        for (y = 0; y < (sy < 0 ? -sy : sy); y++)
            display_write(black, 0, 0, sy > 0 ? y : (WORD)(BGFX_H - 1 - y), BGFX_W, 1);
        was_shaken = shake_x || shake_y;
    }
    ndirty = 0;
    cycle_colours(cycle_step);
    display_pointer_show(use_pointer);
    display_pointer_update();
    shown_at = display_frames();
    showing = TRUE;
    frame_at = display_frames();
    us = us_since(t0);
    prof_end();
    stats.frames++;
    if (load_log && us > 40000)
        Printf("battle: frame %ld took %ld ms (%ld K pixels)\n", stats.frames, us / 1000, frame_px / 1000);
    stats.us += us;
    if (us > stats.worst_us)
        stats.worst_us = us;
    if (us > budget_ms * 1000UL || display_frames() - f0 > (ULONG)(budget_ms / 20)) {
        stats.late++;
        fps_tick(TRUE);
    } else
        fps_tick(FALSE);
}
#else
void bgfx_frame(UWORD budget_ms)
{
    ULONG t0, us, f0, sig, frame_px, t_items, t_comp, t_copy = 0, t_list = 0, mir0 = stats.mirrored;
    int i, front = back ^ 1;
    BOOL flip;
    /* one frame on from the last (the buffer drawn last time is on screen, so the other one
     * and the other list pair are free) */
    while (showing && display_frames() == frame_at)
        display_wait_frame();
    f0 = display_frames();
    t0 = now();
    prof_begin();
    /* The hidden buffer catches up with the one on screen by the blitter, while this frame
     * is composed: the one on screen is the composite then (nothing pending for it). */
    if (showing && (npend[back] || npend7[back]) && !npend[front] && !npend7[front] && !bq_busy())
        catch_up(front);
    update(now_ms());
    build_items();
    diff_items();
    t_items = us_since(t0);
    flip = ndirty > 0 || nsdirty > 0 || !showing || defer > 0; /* defer: an earlier frame's change waits */
    for (i = 0, frame_px = 0; i < ndirty; i++)
        frame_px += (ULONG)(dirty[i].x1 - dirty[i].x0) * (dirty[i].y1 - dirty[i].y0);
    for (i = 0; i < nsdirty; i++)
        frame_px += (ULONG)(sdirty[i].x1 - sdirty[i].x0) * (sdirty[i].y1 - sdirty[i].y0) / 8; /* plane 7 only */
    /* the shading's bit plane where it changed (compose and shade_fast use it) */
    if (s_all) { /* where it had bits and where the shading is now */
        BRect u = s_used, b = shade_box;
        s_used.x0 = s_used.x1 = 0;
        if (rect_fix(&u))
            s_update(&u);
        if (rect_fix(&b))
            s_update(&b);
        s_all = FALSE;
    }
    for (i = 0; i < nsdirty; i++)
        s_update(&sdirty[i]);
    /* the shading changes shade_fast cannot do are composed with the rest */
    for (i = 0; i < nsdirty;)
        if (!shade_ok(&sdirty[i])) {
            mark(&sdirty[i]);
            sdirty[i] = sdirty[--nsdirty];
        } else
            i++;
    for (i = 0; i < ndirty; i++) {
        compose(&dirty[i]);
        add_rect(pend[0], &npend[0], MAX_PEND, dirty[i]);
        add_rect(pend[1], &npend[1], MAX_PEND, dirty[i]);
    }
    ndirty = 0;
    /* after the whole ones: shade_fast takes what they composed as it is */
    for (i = 0; i < nsdirty; i++) {
        shade_fast(&sdirty[i]);
        add_rect(pend7[0], &npend7[0], MAX_PEND, sdirty[i]);
        add_rect(pend7[1], &npend7[1], MAX_PEND, sdirty[i]);
    }
    nsdirty = 0;
    t_comp = us_since(t0);
    cycle_colours(cycle_step);
    sig = copper_sig();
    if (pal_frames)
        flip = TRUE; /* the palette goes into both buffers' lists */
    else if (flip && showing && bq_busy() && bq.n - bq.next > 2 && defer < 3 && defer_px + frame_px < DEFER_PX) {
        /* The blitter is still well into making the hidden buffer (after a big change): rather
         * than copying the rest by the CPU now, this frame's small change is shown with the
         * next one (at most 3 frames later); the composite and both buffers' lists have it. */
        flip = FALSE;
        defer++;
        stats.deferred++;
        defer_px += frame_px;
    }
    if (flip)
        defer = 0, defer_px = 0;
    if (flip) {
        steal_catch_up(); /* the copies the blitter has not started: the CPU's */
        bq_wait();        /* the blitter is done with this buffer */
        for (i = 0; i < npend[back]; i++) {
            const BRect *r = &pend[back][i];
            to_chip(back, r);
            stats.chip_bytes += (ULONG)((r->x1 - r->x0) >> 3) * 8 * (r->y1 - r->y0);
        }
        npend[back] = 0;
        for (i = 0; i < npend7[back]; i++) {
            to_chip7(back, &pend7[back][i]);
            stats.chip_bytes += (ULONG)((pend7[back][i].x1 - pend7[back][i].x0) >> 3) * (pend7[back][i].y1 - pend7[back][i].y0);
        }
        npend7[back] = 0;
        t_copy = us_since(t0);
    }
    if (flip || sig != cop_sig[lp]) {
        int b = flip ? back : front;
        lp ^= 1;
        build_list(lists[lp][0], chip[b], 0);
        if (DISP_ROWS > 1)
            build_list(lists[lp][1], chip[b], 1);
        cop_sig[lp] = sig;
        t_list = us_since(t0);
        if (pal_frames && cur_pal == palette)
            pal_frames--; /* the normal palette is back in the registers after two frames */
        display_show(lists[lp][0], lists[lp][1]);
        shown_at = display_frames();
        showing = TRUE;
        if (flip)
            back ^= 1;
    }
    frame_at = display_frames();
    us = us_since(t0);
    prof_end();
    stats.frames++;
    for (i = 0; i < 2; i++)
        if (chip[i] && (((ULONG *)(chip[i] + BUF_BYTES))[0] != 0xA5A5A5A5 || ((ULONG *)(chip[i] + BUF_BYTES))[3] != 0xA5A5A5A5)) {
            Printf("battle: something wrote past screen buffer %ld (frame %ld)\n", (LONG)i, stats.frames), log_sync();
            memset(chip[i] + BUF_BYTES, 0xA5, 16);
        }
    if (load_log && us > 40000) /* what a slow frame spent its time on (times from its start) */
        Printf("battle: frame %ld took %ld ms: items %ld, composed %ld (%ld K pixels, %ld mirrored), chip copies %ld, lists %ld\n",
               stats.frames, us / 1000, t_items / 1000, t_comp / 1000, frame_px / 1000, stats.mirrored - mir0, t_copy / 1000,
               t_list / 1000);
    stats.us += us;
    if (us > stats.worst_us)
        stats.worst_us = us;
    if (us > budget_ms * 1000UL || display_frames() - f0 > (ULONG)(budget_ms / 20)) {
        stats.late++;
        fps_tick(TRUE);
    } else
        fps_tick(FALSE);
}

#endif

/* ---------------------------------------------------------------- controls, overlay */

/* The status bar buttons, where Interface::Interface puts them. */
static BOOL button_rect(int which, BRect *r)
{
    const Img *im;
    if (b_textbar.n < 8)
        return FALSE;
    switch (which) {
    case BGFX_BUTTON_AUTO:
        im = &b_textbar.img[4];
        r->x0 = 0, r->y0 = (WORD)(BGFX_H - b_textbar.img[6].h - im->h);
        break;
    case BGFX_BUTTON_SETTINGS:
        im = &b_textbar.img[6];
        r->x0 = 0, r->y0 = (WORD)(BGFX_H - im->h);
        break;
    case BGFX_BUTTON_SKIP:
        im = &b_textbar.img[0];
        r->x0 = (WORD)(BGFX_W - im->w), r->y0 = (WORD)(BGFX_H - im->h);
        break;
    default:
        return FALSE;
    }
    r->x1 = (WORD)(r->x0 + im->w);
    r->y1 = (WORD)(r->y0 + im->h);
    return TRUE;
}

int bgfx_button_at(WORD x, WORD y)
{
    int b;
    BRect r;
    for (b = 0; b < BGFX_BUTTONS; b++)
        if (button_rect(b, &r) && x >= r.x0 && x < r.x1 && y >= r.y0 && y < r.y1)
            return b;
    return -1;
}

void bgfx_button_press(int which)
{
    if (which == pressed_button)
        return;
    pressed_button = which;
    bgfx_status(NULL, NULL); /* redraws the bar with the buttons */
}

int bgfx_hero_at(WORD x, WORD y)
{
    int side;
    for (side = 0; side < 2; side++)
        if (heroes[side].on && x >= hero_area[side].x0 && x < hero_area[side].x1 && y >= hero_area[side].y0 &&
            y < hero_area[side].y1)
            return side;
    return -1;
}

void bgfx_grab(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h)
{
    UWORD row;
    int p;
    for (row = 0; row < h; row++) {
        WORD sy = (WORD)(y + row);
        if (sy < 0 || sy >= BGFX_H)
            continue;
#ifdef H2_RTG
        for (p = 0; p < 1; p++)
            CopyMem(comp + (ULONG)sy * LINE + x, plane[0] + (ULONG)row * bpr, (ULONG)w);
#else
        for (p = 0; p < 8; p++)
            CopyMem(comp + (ULONG)sy * LINE + p * PROW + (x >> 3), plane[p] + (ULONG)row * bpr, (ULONG)(w >> 3));
#endif
    }
}

void bgfx_overlay(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h)
{
    if (overlay.on)
        mark(&overlay.r);
    overlay.on = plane != NULL;
    if (!plane)
        return;
    CopyMem((APTR)plane, overlay.plane, sizeof overlay.plane);
    overlay.bpr = bpr;
    overlay.r.x0 = (WORD)(x & ~7);
    overlay.r.y0 = y;
    overlay.r.x1 = (WORD)(overlay.r.x0 + w);
    overlay.r.y1 = (WORD)(y + h);
    if (overlay.r.x1 > BGFX_W)
        overlay.r.x1 = BGFX_W;
    if (overlay.r.y1 > BGFX_H)
        overlay.r.y1 = BGFX_H;
    if (overlay.r.y0 < 0)
        overlay.r.y0 = 0;
    mark(&overlay.r);
}

/* Debugging: compose the whole frame afresh and compare it with the incremental
 * composite and with the chip buffer on screen. Prints the bounding box of differences. */
void bgfx_verify(const char *label)
{
    UBYTE *mem = AllocVec(BUF_BYTES + 2 * PAD, MEMF_ANY), *save = comp, *full;
    int pass;
    if (!mem)
        return;
    full = mem + PAD;
    comp = full;
    {
        BgfxStats keep = stats;
        compose(&screen_rect);
        stats = keep;
    }
    comp = save;
    for (pass = 0; pass < 2; pass++) {
        const UBYTE *b = pass ? chip[back ^ 1] : comp;
        LONG y, x, x0 = 9999, x1 = -1, y0 = 9999, y1 = -1, n = 0;
        for (y = 0; y < BGFX_H; y++)
            for (x = 0; x < LINE; x++)
                if (x % PROW < BGFX_W / 8 && b[y * LINE + x] != full[y * LINE + x]) {
                    LONG px = (x % PROW) * 8;
                    n++;
                    if (px < x0) x0 = px;
                    if (px > x1) x1 = px;
                    if (y < y0) y0 = y;
                    if (y > y1) y1 = y;
                }
        if (n)
            Printf("verify %s: %s differs in %ld bytes, x %ld..%ld y %ld..%ld\n", (ULONG)label,
                   (ULONG)(pass ? "screen" : "composite"), n, x0, x1 + 8, y0, y1 + 1);
        else
            Printf("verify %s: %s ok\n", (ULONG)label, (ULONG)(pass ? "screen" : "composite"));
    }
    FreeVec(mem);
}

/* Debugging: the chip buffer on screen (8 x 88 bytes per line). */
const UBYTE *bgfx_screen(void) { return chip[back ^ 1]; }

/* ---------------------------------------------------------------- spell effects */

static Bank b_fx[BGFX_FX_SLOTS];
static char fx_name[BGFX_FX_SLOTS][12];
static struct {
    BYTE slot;
    WORD frame, x, y;
    UBYTE flip, clip_on;
    BRect clip;
} fxs[BGFX_FX_SPRITES];

/* the rainbow (DrawRainbow) */
static Img rain_img;
static UBYTE *rain_mem;
static ULONG rain_len;
static BOOL rain_vertical, rain_right;
static WORD rain_x, rain_y, rain_length;

/* lightning */
#define MAX_BOLT 256
typedef struct {
    WORD x0, y0, x1, y1;
    UBYTE t0, t1; /* thickness at either end */
} BoltLine;
static BoltLine bolt[MAX_BOLT];
static int nbolt;
static BRect bolt_box, bolt_clip;
static UBYTE bolt_on, light_colour, bolt_gen;

/* the death wave */
#define WAVE_LEN 38
static BYTE wave_curve[WAVE_LEN];
static WORD wave_x, wave_strength;

static BYTE sin_q[256]; /* sin * 127, by 1/256 turns */
static UBYTE tint_map[3][256]; /* (AGA: the first 128 entries) */
static UBYTE tint_ready[3];

static const UBYTE bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };

static void sin_init(void)
{
    int t;
    if (sin_q[64])
        return;
    /* Bhaskara's approximation, half turn by half turn */
    for (t = 0; t < 128; t++) {
        LONG a = (LONG)t * (128 - t);
        sin_q[t] = (BYTE)(127L * 16 * a / (5L * 16384 - 4 * a));
        sin_q[t + 128] = (BYTE)-sin_q[t];
    }
}

static Img *fx_img_of(int slot, int frame)
{
    if (slot == BGFX_FX_RAINBOW)
        return rain_mem && frame == 0 ? &rain_img : NULL;
    if (slot < 0 || slot >= BGFX_FX_SLOTS || frame < 0 || frame >= b_fx[slot].n || !b_fx[slot].img[frame].w)
        return NULL;
    return &b_fx[slot].img[frame];
}

BOOL bgfx_fx_load(int slot, const char *icn)
{
    if (slot < 0 || slot >= BGFX_FX_SLOTS)
        return FALSE;
    if (b_fx[slot].file && !strcmp(fx_name[slot], icn))
        return TRUE;
    bank_free(&b_fx[slot]);
    fx_name[slot][0] = 0;
    if (!bank_load(&b_fx[slot], icn))
        return FALSE;
    strncpy(fx_name[slot], icn, sizeof fx_name[slot] - 1);
    return TRUE;
}

void bgfx_fx_free(int slot)
{
    int i;
    for (i = 0; i < BGFX_FX_SLOTS; i++)
        if (slot < 0 || slot == i) {
            bank_free(&b_fx[i]);
            fx_name[i][0] = 0;
        }
    if (slot < 0 && rain_mem) {
        FreeVec(rain_mem);
        rain_mem = NULL;
    }
}

int bgfx_fx_count(int slot) { return slot >= 0 && slot < BGFX_FX_SLOTS ? b_fx[slot].n : 0; }

BOOL bgfx_fx_info(int slot, int frame, WORD *ox, WORD *oy, UWORD *w, UWORD *h)
{
    Img *im = fx_img_of(slot, frame);
    if (!im)
        return FALSE;
    if (ox) *ox = im->ox;
    if (oy) *oy = im->oy;
    if (w) *w = im->w;
    if (h) *h = im->h;
    return TRUE;
}

void bgfx_fx_sprite(int k, int slot, int frame, WORD x, WORD y, BOOL flip)
{
    if (k < 0 || k >= BGFX_FX_SPRITES)
        return;
    fxs[k].slot = (BYTE)slot;
    fxs[k].frame = (WORD)(fx_img_of(slot, frame) ? frame : -1);
    fxs[k].x = x;
    fxs[k].y = y;
    fxs[k].flip = (UBYTE)(flip ? 1 : 0);
    fxs[k].clip_on = 0;
}

void bgfx_fx_clip(int k, WORD x0, WORD y0, WORD x1, WORD y1)
{
    if (k < 0 || k >= BGFX_FX_SPRITES)
        return;
    fxs[k].clip_on = 1;
    fxs[k].clip.x0 = x0, fxs[k].clip.y0 = y0, fxs[k].clip.x1 = x1, fxs[k].clip.y1 = y1;
}

static void ufx_release(BUnit *u)
{
    if (u->ufx_mem)
        FreeVec(u->ufx_mem);
    u->ufx_mem = NULL;
    u->ufx = UFX_NONE;
    u->ufx_base = NULL;
}

void bgfx_fx_clear(void)
{
    int i;
    for (i = 0; i < BGFX_FX_SPRITES; i++)
        fxs[i].frame = -1;
    for (i = 0; i < BGFX_MAX_UNITS; i++) {
        ufx_release(&units[i]);
        units[i].nocount = 0;
    }
    bolt_on = 0;
    wave_strength = 0;
    if (cur_pal != palette) {
        cur_pal = palette;
        pal_frames = 2;
    }
    shake_x = shake_y = 0;
}

static void units_release(void)
{
    int i;
    bgfx_fx_clear();
    for (i = 0; i < BGFX_MAX_UNITS; i++)
        bgfx_unit_stone(i, FALSE);
}

/* ---- geometry ---- */

void bgfx_unit_rect(int ui, WORD *x, WORD *y, WORD *w, WORD *h)
{
    WORD rx = 0, ry = 0, rw = 0;
    if (ui >= 0 && ui < nunits && units[ui].head >= 0)
        unit_rect(&units[ui], &rx, &ry, &rw);
    if (x) *x = rx;
    if (y) *y = ry;
    if (w) *w = rw;
    if (h) *h = BATTLE_CELL_H;
}

void bgfx_unit_centre(int ui, WORD *x, WORD *y)
{
    *x = *y = 0;
    if (ui >= 0 && ui < nunits && units[ui].head >= 0)
        unit_center(&units[ui], x, y);
}

BOOL bgfx_unit_reflected(int ui) { return ui >= 0 && ui < nunits && units[ui].reflect; }
BOOL bgfx_unit_wide(int ui) { return ui >= 0 && ui < nunits && units[ui].wide; }

/* GetAbsoluteICNHeight */
static WORD abs_icn_height(int slot)
{
    WORD h = 0;
    int i;
    for (i = 0; slot >= 0 && slot < BGFX_FX_SLOTS && i < b_fx[slot].n; i++)
        if (-b_fx[slot].img[i].oy > h)
            h = (WORD)-b_fx[slot].img[i].oy;
    return h;
}

void bgfx_spell_pos(int ui, int kind, int slot, int frame, WORD *ox, WORD *oy)
{
    BUnit *u;
    Img *im = fx_img_of(slot, frame), *first;
    WORD px, py, pw, ph = BATTLE_CELL_H, sx, sy, sw, fy = 0;
    LONG x, y;
    *ox = *oy = 0;
    if (ui < 0 || ui >= nunits || !im || units[ui].head < 0)
        return;
    u = &units[ui];
    unit_rect(u, &px, &py, &pw);
    sx = im->ox, sy = im->oy, sw = (WORD)im->w;
    /* the first frame of the unit's animation, so the centre does not move with it */
    if (u->mon && u->mon->len[u->seq]) {
        UWORD idx = u->mon->frames[u->mon->first[u->seq]];
        first = idx < u->mon->bank.n ? &u->mon->bank.img[idx] : NULL;
        if (first)
            fy = first->oy;
    }
    x = px + sx;
    y = py + ph + BATTLE_CELL_Y_OFFSET + sy;
    switch (kind) {
    case BGFX_SPOS_SHIELD:
        x += u->reflect ? -pw / (u->wide ? 2 : 1) : pw;
        y += fy / 2;
        break;
    case BGFX_SPOS_BLIND: {
        LONG rear = (u->wide && u->reflect) ? pw * 3 / 4 : BATTLE_CELL_W / 2;
        WORD ex = u->mon ? u->mon->eye_x : 0, ey = u->mon ? u->mon->eye_y : 0;
        x += rear + (u->reflect ? -ex : ex);
        y += ey;
        break;
    }
    case BGFX_SPOS_SKIN:
        x += pw / 2;
        break;
    case BGFX_SPOS_REDDEATH:
        x += pw / 2 + (u->reflect ? (1 - sw - 2 * sx - pw / 8) : pw / 8);
        y -= ph - 4;
        break;
    case BGFX_SPOS_MAGIC08:
        x += pw / 2 + (u->reflect ? 12 : 0);
        y += fy / 2 - 1;
        break;
    default:
        x += pw / 2;
        y += fy / 2;
        break;
    }
    if (y < 0)
        y = abs_icn_height(slot) + sy;
    *ox = (WORD)x;
    *oy = (WORD)y;
}

BOOL bgfx_cast_pos(int side, WORD *x, WORD *y)
{
    /* OpponentSprite::GetCastPosition, from the area of the standing picture */
    static const BYTE off[6][2][2] = { { { 13, -7 }, { 0, 3 } }, { { 16, -15 }, { 0, 3 } }, { { 11, -8 }, { 0, 3 } },
                                       { { 9, -11 }, { 2, 5 } }, { { 1, -9 }, { 5, 8 } },  { { 13, -7 }, { 5, 6 } } };
    Hero *h;
    Img *im;
    WORD ax, ay, cx, cy;
    int race;
    if (side < 0 || side > 1 || !(h = &heroes[side])->on || !h->bank || h->bank->n < 2)
        return FALSE;
    im = &h->bank->img[1];
    cx = h->captain ? (side ? 6 : -6) : 0;
    cy = h->captain ? -13 : 0;
    if (side) {
        ax = (WORD)(cx + BGFX_W - 29 - (im->ox + im->w));
        ay = (WORD)(cy + 148 + im->oy);
    } else {
        ax = (WORD)(cx + 30 + im->ox);
        ay = (WORD)(cy + 183 + im->oy);
    }
    race = bscene.hero[side].race >= 0 && bscene.hero[side].race < 6 ? bscene.hero[side].race : 0;
    *x = (WORD)(ax + (side ? off[race][h->captain ? 1 : 0][0] : im->w - off[race][h->captain ? 1 : 0][0]));
    *y = (WORD)(ay + im->h / 2 + off[race][h->captain ? 1 : 0][1]);
    return TRUE;
}

BOOL bgfx_hero_busy(int side)
{
    return side >= 0 && side < 2 && heroes[side].on && heroes[side].fi + 1 < heroes[side].len;
}

ULONG bgfx_time(void) { return now_ms(); }

int bgfx_random(int lo, int hi) { return hi > lo ? lo + (int)rnd((ULONG)(hi - lo + 1)) : lo; }

/* ---- the draw list ---- */

static BOOL rect_and(BRect *a, const BRect *b)
{
    if (b->x0 > a->x0) a->x0 = b->x0;
    if (b->y0 > a->y0) a->y0 = b->y0;
    if (b->x1 < a->x1) a->x1 = b->x1;
    if (b->y1 < a->y1) a->y1 = b->y1;
    return a->x0 < a->x1 && a->y0 < a->y1;
}

static void add_effects(void)
{
    int k;
    for (k = 0; k < BGFX_FX_SPRITES; k++) {
        Img *im;
        Item *it;
        if (fxs[k].frame < 0 || !(im = fx_img_of(fxs[k].slot, fxs[k].frame)) || !(it = add_item(items, &nitems, K_FX, k)))
            continue;
        item_img(it, im, fxs[k].x, fxs[k].y, fxs[k].flip, -1);
        if (fxs[k].clip_on) {
            it->clip_on = 1;
            it->clip = fxs[k].clip;
            if (!rect_and(&it->r, &it->clip)) {
                nitems--;
                continue;
            }
            it->sig ^= ((ULONG)it->clip.x0 << 21) ^ ((ULONG)it->clip.x1 << 11) ^ ((ULONG)it->clip.y0 << 5) ^ (ULONG)it->clip.y1;
        }
        it->sig ^= (ULONG)fxs[k].slot << 26;
    }
    if (bolt_on && nbolt) {
        Item *it = add_item(items, &nitems, K_BOLT, 0);
        if (it) {
            it->r = bolt_box;
            it->clip_on = 1;
            it->clip = bolt_clip;
            if (!rect_and(&it->r, &bolt_clip))
                nitems--;
            else
                it->sig = ((ULONG)bolt_gen << 24) ^ ((ULONG)bolt_clip.x0 << 14) ^ ((ULONG)bolt_clip.x1 << 4) ^
                          ((ULONG)bolt_clip.y0 << 9) ^ (ULONG)bolt_clip.y1 ^ 0xB017u;
        }
    }
}

static void draw_bolt(const BRect *c)
{
    int i, t;
    for (i = 0; i < nbolt; i++) {
        const BoltLine *l = &bolt[i];
        BOOL horiz = (l->x0 > l->x1 ? l->x0 - l->x1 : l->x1 - l->x0) >= (l->y0 > l->y1 ? l->y0 - l->y1 : l->y1 - l->y0);
        draw_line(comp, l->x0, l->y0, l->x1, l->y1, light_colour, c);
        for (t = 1; t < l->t1; t++) {
            WORD o = (WORD)((t & 1) ? (t + 1) / 2 : -(t + 1) / 2);
            if (horiz)
                draw_line(comp, l->x0, (WORD)(l->y0 + o), l->x1, (WORD)(l->y1 + o), light_colour, c);
            else
                draw_line(comp, (WORD)(l->x0 + o), l->y0, (WORD)(l->x1 + o), l->y1, light_colour, c);
        }
        for (t = l->t1; t < l->t0; t++) {
            WORD o = (WORD)((t & 1) ? (t + 1) / 2 : -(t + 1) / 2);
            if (horiz)
                draw_line(comp, l->x0, (WORD)(l->y0 + o), l->x1, l->y1, light_colour, c);
            else
                draw_line(comp, (WORD)(l->x0 + o), l->y0, l->x1, l->y1, light_colour, c);
        }
    }
}

static void draw_effect(const Item *it, const BRect *c)
{
    BRect cc = *c;
    if (it->clip_on && !rect_and(&cc, &it->clip))
        return;
    if (it->kind == K_BOLT)
        draw_bolt(&cc);
    else
        draw_img(comp, (Img *)it->im, it->x, it->y, it->flip, -1, &cc);
}

/* ---- unit effects ---- */

/* The unit's current frame becomes the effect's picture; extra bytes for the copies. */
static BOOL ufx_start(int ui, int kind, ULONG extra)
{
    BUnit *u;
    Img *im;
    if (ui < 0 || ui >= nunits)
        return FALSE;
    u = &units[ui];
    if (u->ufx == kind && u->ufx_base)
        return TRUE;
    ufx_release(u);
    if (u->head < 0 || !(im = unit_img(u)) || !im->w || !im->img)
        return FALSE;
    if (extra && !(u->ufx_mem = alloc_spare(extra + 8, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    u->ufx = (UBYTE)kind;
    u->ufx_base = im;
    u->ufx_flip = u->reflect;
    u->ufx_level = 0xFF;
    u->ufx_amp = u->ufx_phase = u->ufx_cut = 0;
    return TRUE;
}

/* mask & the 4 x 4 ordered dither of level 0..16 */
static void dither_mask(const UBYTE *mask, UBYTE *out, UWORD srow, UWORD h, int level)
{
    UWORD r, b;
    for (r = 0; r < h; r++) {
        UBYTE pat = 0;
        int x;
        for (x = 0; x < 8; x++)
            if (bayer[r & 3][x & 3] < level)
                pat |= (UBYTE)(0x80 >> x);
        for (b = 0; b < srow; b++)
            out[(ULONG)r * srow + b] = (UBYTE)(mask[(ULONG)r * srow + b] & pat);
    }
}

static void make_tint_map(int tint)
{
    int i;
    if (tint_ready[tint])
        return;
#ifdef H2_RTG
    if (tint == BGFX_TINT_MIRROR) { /* PAL::MIRROR_IMAGE (fheroes2 engine/pal.cpp), on the original palette */
        static const UBYTE mirror_image[256] = {
            0,   1,   2,   3,   4,   5,   6,   7,   8,   9,   10,  10,  10,  10,  10,  11,  12,  13,  14,  15,  16,  17,  18,  19,  20,  21,  22,  23,  24,
            25,  26,  27,  28,  29,  30,  31,  32,  37,  37,  37,  37,  37,  38,  39,  40,  41,  42,  43,  44,  45,  46,  47,  48,  49,  50,  51,  52,  53,
            54,  55,  56,  57,  58,  63,  63,  63,  63,  63,  64,  65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  85,  85,
            85,  85,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,  96,  97,  98,  99,  100, 101, 102, 103, 108, 108, 108, 108, 108, 109, 110, 111,
            112, 113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 131, 131, 131, 131, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140,
            141, 142, 143, 144, 145, 146, 147, 152, 152, 152, 152, 152, 153, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 164, 165, 166, 167, 168, 169,
            170, 175, 175, 175, 175, 175, 176, 177, 178, 179, 180, 181, 182, 183, 184, 185, 186, 187, 188, 189, 190, 191, 192, 193, 198, 198, 198, 198, 198,
            199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209, 214, 215, 216, 217, 218, 219, 220, 221, 222, 222, 223, 224, 225, 226, 227, 228, 229, 231,
            232, 233, 234, 235, 236, 237, 238, 239, 240, 241, 242, 242, 243, 244, 246, 247, 248, 249, 250, 251, 252, 253, 254, 255 };
        CopyMem((APTR)mirror_image, tint_map[tint], 256);
        tint_ready[tint] = 1;
        return;
    }
    for (i = 128; i < 256; i++) /* (the original palette: all 256 tinted, below) */
        tint_map[tint][i] = (UBYTE)i;
    for (i = 0; i < 256; i++) {
#else
    for (i = 0; i < 128; i++) {
#endif
        const UBYTE *c = palette + i * 3;
        LONG l = (c[0] * 77L + c[1] * 151L + c[2] * 28L) >> 8, r, g, b;
        if (tint == BGFX_TINT_RED) {
            /* PAL::RED: by brightness, onto the reds */
            r = 72 + l * 3 / 4;
            g = l > 100 ? (l - 100) * 4 / 5 : 0;
            b = g * 4 / 5;
        } else if (tint == BGFX_TINT_MIRROR) {
            /* PAL::MIRROR_IMAGE moves each colour about 5 steps up its ramp (about a fifth of
             * the way to its lightest shade); on the reduced palette: a quarter towards white */
            r = c[0] + (255 - c[0]) / 4;
            g = c[1] + (255 - c[1]) / 4;
            b = c[2] + (255 - c[2]) / 4;
        } else
            r = g = b = l * 9 / 8; /* PAL::GRAY */
        if (r > 255) r = 255;
        if (g > 255) g = 255;
        if (b > 255) b = 255;
        tint_map[tint][i] = (i == 0) ? 0 : nearest((UBYTE)r, (UBYTE)g, (UBYTE)b);
    }
    tint_ready[tint] = 1;
}

/* A copy of im (orientation flip) with every colour through map, into out (data at *mem:
 * image and mask; no shadow). */
static BOOL recolour(Img *im, BOOL flip, const UBYTE *map, UBYTE **mem, Img *out)
{
    const UBYTE *img, *mask, *shadow;
    ULONG ps = (ULONG)im->srow * im->h;
    UWORD r, bx, p;
    if (!im->img || !(*mem = alloc_spare(ps * 9 + 8, MEMF_ANY)))
        return FALSE;
    img_view(im, flip, &img, &mask, &shadow);
    for (r = 0; r < im->h; r++)
        for (bx = 0; bx < im->srow; bx++) {
            const UBYTE *sp = img + ((ULONG)r * 8) * im->srow + bx;
            UBYTE *d = *mem + ((ULONG)r * 8) * im->srow + bx, out8[8], bit;
            for (p = 0; p < 8; p++)
                out8[p] = 0;
            for (bit = 0; bit < 8; bit++) {
                UBYTE m = (UBYTE)(0x80 >> bit), c = 0, t;
                for (p = 0; p < 8; p++)
                    if (sp[p * im->srow] & m)
                        c |= (UBYTE)(1 << p);
                t = c < 128 ? map[c] : c;
                for (p = 0; p < 8; p++)
                    if (t & (1 << p))
                        out8[p] |= m;
            }
            for (p = 0; p < 8; p++)
                d[p * im->srow] = out8[p];
        }
    CopyMem((APTR)mask, *mem + ps * 8, ps);
    *out = *im;
    out->img = *mem;
    out->mask = *mem + ps * 8;
    out->shadow = NULL;
    out->alt = NULL;
    out->native_flip = (UBYTE)(flip ? 1 : 0);
    return TRUE;
}

void bgfx_unit_tint(int ui, int tint, int level)
{
    BUnit *u;
    const UBYTE *img, *mask, *shadow;
    if (ui < 0 || ui >= nunits || tint < 0 || tint > BGFX_TINT_MIRROR)
        return;
    u = &units[ui];
#ifdef H2_RTG /* drawn through the map where the dither lets the level through (draw_unit_fx) */
    if (u->ufx != UFX_TINT) {
        if (!ufx_start(ui, UFX_TINT, 0))
            return;
        make_tint_map(tint);
        u->ufx_img = *u->ufx_base;
        u->ufx_img.map = tint_map[tint];
    }
    if (level < 0) level = 0;
    if (level > 16) level = 16;
    u->ufx_level = (UBYTE)level;
    (void)img, (void)mask, (void)shadow;
    return;
#endif
    if (u->ufx != UFX_TINT) {
        if (!ufx_start(ui, UFX_TINT, 0))
            return;
        make_tint_map(tint);
        if (!recolour(u->ufx_base, u->ufx_flip, tint_map[tint], &u->ufx_mem, &u->ufx_img)) {
            ufx_release(u);
            return;
        }
    }
    if (level < 0) level = 0;
    if (level > 16) level = 16;
    if (level != u->ufx_level) {
        img_view(u->ufx_base, u->ufx_flip, &img, &mask, &shadow);
        dither_mask(mask, u->ufx_img.mask, u->ufx_base->srow, u->ufx_base->h, level);
        u->ufx_level = (UBYTE)level;
    }
}

/* Petrified units are drawn grey (RedrawTroopSprite: SP_STONE): a grey copy of the frame
 * shown, made again when the frame changes. */
static Img *stone_view(BUnit *u, Img *im)
{
    int tint = u->stone ? BGFX_TINT_GRAY : BGFX_TINT_MIRROR; /* (a mirror image may be petrified) */
#ifdef H2_RTG /* the same runs through the map */
    make_tint_map(tint);
    u->stone_img = *im;
    u->stone_img.map = tint_map[tint];
    return &u->stone_img;
#endif
    if (u->stone_src != im || u->stone_flip != u->reflect || u->stone_tint != tint) {
        if (u->stone_mem)
            FreeVec(u->stone_mem);
        u->stone_mem = NULL;
        u->stone_src = NULL;
        make_tint_map(tint);
        if (!recolour(im, u->reflect, tint_map[tint], &u->stone_mem, &u->stone_img))
            return im;
        u->stone_src = im;
        u->stone_flip = u->reflect;
        u->stone_tint = (UBYTE)tint;
        u->stone_img.shadow = NULL;
    }
    return &u->stone_img;
}

void bgfx_unit_stone(int ui, BOOL on)
{
    BUnit *u;
    if (ui < 0 || ui >= BGFX_MAX_UNITS)
        return;
    u = &units[ui];
    u->stone = (UBYTE)(on ? 1 : 0);
    if (!on && u->stone_mem) {
        FreeVec(u->stone_mem);
        u->stone_mem = NULL;
        u->stone_src = NULL;
    }
}

void bgfx_unit_mirror(int ui, BOOL on)
{
    if (ui >= 0 && ui < BGFX_MAX_UNITS)
        units[ui].mirror = (UBYTE)(on ? 1 : 0);
}

void bgfx_unit_vanish(int ui)
{
    if (ui >= 0 && ui < nunits && units[ui].head >= 0 && units[ui].act != A_GONE && units[ui].act != A_VANISH)
        vanish_start(&units[ui], now_ms());
}

void bgfx_unit_shift(int ui, int dx, int dy)
{
    if (ui >= 0 && ui < BGFX_MAX_UNITS) {
        units[ui].shift_x = (WORD)dx;
        units[ui].shift_y = (WORD)dy;
    }
}

void bgfx_unit_fade(int ui, int level)
{
    BUnit *u;
    const UBYTE *img, *mask, *shadow;
    if (ui < 0 || ui >= nunits)
        return;
    u = &units[ui];
#ifdef H2_RTG /* drawn where the dither lets the level through (draw_unit_fx) */
    if (u->ufx != UFX_FADE) {
        Img *im = unit_img(u);
        if (!im || !im->img || !ufx_start(ui, UFX_FADE, 0))
            return;
        if (u->stone || u->mirror) /* faded in its colours */
            u->ufx_base = stone_view(u, u->ufx_base);
    }
    if (level < 0) level = 0;
    if (level > 16) level = 16;
    u->ufx_level = (UBYTE)level;
    (void)img, (void)mask, (void)shadow;
    return;
#endif
    if (u->ufx != UFX_FADE) {
        Img *im = unit_img(u);
        if (!im || !im->img || !ufx_start(ui, UFX_FADE, (ULONG)im->srow * im->h))
            return;
        if (u->stone || u->mirror) /* faded in its colours */
            u->ufx_base = stone_view(u, u->ufx_base);
        img_view(u->ufx_base, u->ufx_flip, &img, &mask, &shadow);
        u->ufx_img = *u->ufx_base;
        u->ufx_img.img = (UBYTE *)img;
        u->ufx_img.mask = u->ufx_mem;
        u->ufx_img.shadow = NULL;
        u->ufx_img.alt = NULL;
        u->ufx_img.native_flip = u->ufx_flip;
    }
    if (level < 0) level = 0;
    if (level > 16) level = 16;
    if (level != u->ufx_level) {
        img_view(u->ufx_base, u->ufx_flip, &img, &mask, &shadow);
        dither_mask(mask, u->ufx_mem, u->ufx_base->srow, u->ufx_base->h, level);
        u->ufx_img.shadow = level >= 16 ? (UBYTE *)shadow : NULL;
        u->ufx_level = (UBYTE)level;
    }
}

void bgfx_unit_ripple(int ui, int amp, int phase, int cut)
{
    BUnit *u;
    if (ui < 0 || ui >= nunits)
        return;
    sin_init();
    u = &units[ui];
    if (u->ufx != UFX_RIPPLE && !ufx_start(ui, UFX_RIPPLE, 0))
        return;
    u->ufx_amp = (WORD)(amp < 0 ? 0 : amp);
    u->ufx_phase = (WORD)(phase & 255);
    u->ufx_cut = (WORD)cut;
    u->ufx_level = 0;
}

void bgfx_unit_fx_off(int ui)
{
    if (ui >= 0 && ui < BGFX_MAX_UNITS)
        ufx_release(&units[ui]);
}

void bgfx_unit_hide_count(int ui, BOOL hide)
{
    if (ui >= 0 && ui < BGFX_MAX_UNITS)
        units[ui].nocount = (UBYTE)(hide ? 1 : 0);
}

void bgfx_unit_magic(int ui, int kind)
{
    static const UBYTE bar[4] = { 0, 12, 14, 13 };
    if (ui >= 0 && ui < BGFX_MAX_UNITS && kind >= 0 && kind < 4)
        units[ui].bar = bar[kind];
}

void bgfx_unit_anim_back(int ui, int s)
{
    BUnit *u;
    if (ui < 0 || ui >= nunits || units[ui].head < 0 || s < 0 || s >= BSEQ_COUNT)
        return;
    u = &units[ui];
    u->act = A_SEQ;
    if (!play(u, s, D_FRAME, now_ms(), END_STATIC))
        stand(u, now_ms());
    else
        u->rev = 1;
}

static void draw_unit_fx(const Item *it, const BRect *c)
{
    BUnit *u = &units[it->ui];
    Img *im = u->ufx_base;
    const UBYTE *img, *mask, *shadow;
    if (!im)
        return;
#ifdef H2_RTG
    {
        SpriteRec sr;
        Chunky k = buf_ck(comp);
        BOOL flip = (u->ufx_flip ? 1 : 0) ^ im->native_flip;
        img_sr(im, &sr);
        (void)img, (void)mask, (void)shadow;
        switch (u->ufx) {
        case UFX_TINT:
            ck_sprite(&k, (const CkClip *)c, &sr, it->x, it->y, flip);
            ck_sprite_fx(&k, (const CkClip *)c, &sr, it->x, it->y, flip, u->ufx_img.map, u->ufx_level, FALSE);
            break;
        case UFX_FADE:
            ck_sprite_fx(&k, (const CkClip *)c, &sr, it->x, it->y, flip, NULL, u->ufx_level, u->ufx_level >= 16);
            break;
        case UFX_RIPPLE: {
            WORD r;
            for (r = (WORD)(u->ufx_cut > 0 ? (LONG)im->h * u->ufx_cut / 256 : 0); r < (WORD)im->h; r++) {
                BRect rc = *c;
                WORD yy = (WORD)(it->y + r), off;
                int a = (int)((((LONG)r * 256 / 60) + u->ufx_phase) & 255);
                if (yy < rc.y0 || yy >= rc.y1)
                    continue;
                rc.y0 = yy;
                rc.y1 = (WORD)(yy + 1);
                off = (WORD)((u->ufx_amp * (sin_q[a] + 127) + 63) / 127 - u->ufx_amp);
                ck_sprite(&k, (const CkClip *)&rc, &sr, (WORD)(it->x + off), it->y, flip);
            }
            break;
        }
        default:
            break;
        }
        return;
    }
#endif
    img_view(im, u->ufx_flip, &img, &mask, &shadow);
    switch (u->ufx) {
    case UFX_TINT:
        put_img(comp, img, mask, shadow, im->w, im->h, im->srow, it->x, it->y, -1, c);
        if (u->ufx_level)
            put_img(comp, u->ufx_img.img, u->ufx_img.mask, NULL, im->w, im->h, im->srow, it->x, it->y, -1, c);
        break;
    case UFX_FADE:
        if (u->ufx_level)
            put_img(comp, u->ufx_img.img, u->ufx_img.mask, u->ufx_img.shadow, im->w, im->h, im->srow, it->x, it->y, -1, c);
        break;
    case UFX_RIPPLE: {
        WORD r;
        for (r = (WORD)(u->ufx_cut > 0 ? (LONG)im->h * u->ufx_cut / 256 : 0); r < (WORD)im->h; r++) {
            BRect rc = *c;
            WORD yy = (WORD)(it->y + r), off;
            int a = (int)((((LONG)r * 256 / 60) + u->ufx_phase) & 255);
            if (yy < rc.y0 || yy >= rc.y1)
                continue;
            rc.y0 = yy;
            rc.y1 = (WORD)(yy + 1);
            off = (WORD)((u->ufx_amp * (sin_q[a] + 127) + 63) / 127 - u->ufx_amp);
            put_img(comp, img, mask, shadow, im->w, im->h, im->srow, (WORD)(it->x + off), it->y, -1, &rc);
        }
        break;
    }
    default:
        break;
    }
}

/* ---- lightning (GenerateLightning) ---- */

static LONG isqrt(ULONG v)
{
    ULONG r = 0, b = 1UL << 30;
    while (b > v)
        b >>= 2;
    while (b) {
        if (v >= r + b) {
            v -= r + b;
            r = (r >> 1) + b;
        } else
            r >>= 1;
        b >>= 2;
    }
    return (LONG)r;
}

static LONG div_round(LONG a, LONG b) { return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b); }

void bgfx_bolt(WORD sx, WORD sy, WORD ex, WORD ey)
{
    static BoltLine tmp[MAX_BOLT];
    LONG dx = ex - sx, dy = ey - sy, dist = isqrt((ULONG)(dx * dx + dy * dy)), d = dist;
    int iter, step, i, n;
    nbolt = 0;
    bolt_on = 0;
    if (!dist)
        return;
    iter = (int)((dist + 50) / 100);
    if (iter < 3) iter = 3;
    if (iter > 5) iter = 5;
    /* along the x axis first, rotated into place at the end */
    bolt[0].x0 = 0, bolt[0].y0 = 0, bolt[0].t0 = 5;
    bolt[0].x1 = (WORD)dist, bolt[0].y1 = 0, bolt[0].t1 = 3;
    nbolt = 1;
    for (step = 0; step < iter; step++) {
        n = 0;
        for (i = 0; i < nbolt && n + 3 <= MAX_BOLT; i++) {
            const BoltLine *l = &bolt[i];
            WORD mx = (WORD)((l->x0 + l->x1) / 2), my = (WORD)((l->y0 + l->y1) / 2);
            BOOL pos = rnd(2) == 0;
            LONG oy = (LONG)(rnd(10) + 1) * d / 100;
            UBYTE mt = (UBYTE)((l->t0 + l->t1) / 2);
            if (oy < 1)
                oy = 1;
            my = (WORD)(my + (pos ? oy : -oy));
            tmp[n].x0 = l->x0, tmp[n].y0 = l->y0, tmp[n].t0 = l->t0, tmp[n].x1 = mx, tmp[n].y1 = my, tmp[n].t1 = mt;
            n++;
            tmp[n].x0 = mx, tmp[n].y0 = my, tmp[n].t0 = mt, tmp[n].x1 = l->x1, tmp[n].y1 = l->y1, tmp[n].t1 = l->t1;
            n++;
            if (rnd(4) == 0) { /* a branch, 25 % */
                LONG bo = (LONG)(rnd(10) + 1) * d / 100;
                tmp[n].x0 = mx, tmp[n].y0 = my, tmp[n].t0 = mt;
                tmp[n].x1 = (WORD)((mx - l->x0) * 7 / 10 + mx);
                tmp[n].y1 = (WORD)((my - l->y0) * 7 / 10 + my + (pos ? bo : -bo));
                tmp[n].t1 = 1;
                n++;
            }
        }
        CopyMem(tmp, bolt, (ULONG)n * sizeof *bolt);
        nbolt = n;
        d /= 2;
    }
    bolt_box.x0 = bolt_box.y0 = 32767;
    bolt_box.x1 = bolt_box.y1 = -32767;
    for (i = 0; i < nbolt; i++) {
        BoltLine *l = &bolt[i];
        LONG x0 = l->x0, y0 = l->y0, x1 = l->x1, y1 = l->y1;
        l->x0 = (WORD)(sx + div_round(x0 * dx - y0 * dy, dist));
        l->y0 = (WORD)(sy + div_round(x0 * dy + y0 * dx, dist));
        l->x1 = (WORD)(sx + div_round(x1 * dx - y1 * dy, dist));
        l->y1 = (WORD)(sy + div_round(x1 * dy + y1 * dx, dist));
        if (l->x0 - 4 < bolt_box.x0) bolt_box.x0 = (WORD)(l->x0 - 4);
        if (l->x1 - 4 < bolt_box.x0) bolt_box.x0 = (WORD)(l->x1 - 4);
        if (l->y0 - 4 < bolt_box.y0) bolt_box.y0 = (WORD)(l->y0 - 4);
        if (l->y1 - 4 < bolt_box.y0) bolt_box.y0 = (WORD)(l->y1 - 4);
        if (l->x0 + 5 > bolt_box.x1) bolt_box.x1 = (WORD)(l->x0 + 5);
        if (l->x1 + 5 > bolt_box.x1) bolt_box.x1 = (WORD)(l->x1 + 5);
        if (l->y0 + 5 > bolt_box.y1) bolt_box.y1 = (WORD)(l->y0 + 5);
        if (l->y1 + 5 > bolt_box.y1) bolt_box.y1 = (WORD)(l->y1 + 5);
    }
    if (bolt_box.y1 > BGFX_FIELD_H)
        bolt_box.y1 = BGFX_FIELD_H;
    light_colour = nearest(0xFF, 0xFF, 0x00);
    bolt_gen++;
    bolt_clip.x0 = bolt_clip.y0 = 0;
    bolt_clip.x1 = bolt_clip.y1 = 0;
    bolt_on = 1;
}

void bgfx_bolt_roi(WORD x0, WORD y0, WORD x1, WORD y1)
{
    bolt_clip.x0 = x0, bolt_clip.y0 = y0, bolt_clip.x1 = x1, bolt_clip.y1 = y1;
}

void bgfx_bolt_off(void) { bolt_on = 0; }

/* ---- the rainbow (RedrawActionLuck, GetHalfArc, DrawRainbow) ---- */

static ULONG pow_q15(ULONG q, int n)
{
    ULONG r = 32768;
    while (n-- > 0)
        r = (r * q) >> 15;
    return r;
}

/* y = height * ((1 - ratio) * (t / w)^p1 + ratio * (t / w)^p2), as GetHalfArc's k1, k2 */
static int half_arc(UWORD *arc, int n, int max, LONG width, LONG height, int p1, int p2, ULONG ratio)
{
    LONG x0 = width < 0 ? width : 0, aw = width < 0 ? -width : width, x;
    for (x = 0; x < aw && n < max; x++) {
        LONG t = x + x0;
        ULONG q = (ULONG)((t < 0 ? -t : t) * 32768L / aw);
        ULONG a = ((32768 - ratio) * pow_q15(q, p1)) >> 15, b = p2 ? (ratio * pow_q15(q, p2)) >> 15 : 0;
        arc[n++] = (UWORD)((height * (LONG)(a + b)) >> 15);
    }
    return n;
}

#ifdef H2_RTG
static UBYTE *rain_pix, *rain_kind; /* RTG: the rainbow drawn chunky, then made runs */
#endif
static void rain_plot(Img *im, WORD x, WORD y, UBYTE colour)
{
    UBYTE *row, bit;
    int p;
    if (x < 0 || y < 0 || x >= (WORD)im->w || y >= (WORD)im->h)
        return;
#ifdef H2_RTG
    (void)row, (void)bit, (void)p;
    rain_pix[(ULONG)y * im->w + x] = colour;
    rain_kind[(ULONG)y * im->w + x] = 1;
    return;
#endif
    row = im->img + (ULONG)y * im->srow * 8;
    bit = (UBYTE)(0x80 >> (x & 7));
    for (p = 0; p < 8; p++)
        if (colour & (1 << p))
            row[p * im->srow + (x >> 3)] |= bit;
        else
            row[p * im->srow + (x >> 3)] &= (UBYTE)~bit;
    im->mask[(ULONG)y * im->srow + (x >> 3)] |= bit;
}

int bgfx_rainbow(int ui, BOOL from_right)
{
    static UWORD arc[BGFX_W + 64];
    Bank src;
    Img *ex;
    WORD px, py, pw, dpx, dpy, top, desc, asc, len, draw_off, w, h;
    LONG border;
    UBYTE col[15], opq[15];
    int n = 0, i, j, p2 = 10, p4 = 2;
    ULONG r2 = 5243, r4 = 25231; /* 0.16, 0.77 */
    BOOL vert;
    if (ui < 0 || ui >= nunits || units[ui].head < 0)
        return 0;
    memset(&src, 0, sizeof src);
    if (!bank_load(&src, "EXPMRL") || !src.n || !(ex = &src.img[0])->img) {
        bank_free(&src);
        return 0;
    }
    /* the rainbow's colours: a column from the middle of the good luck picture */
#ifdef H2_RTG
    {
        ULONG ps = (ULONG)ex->w * ex->h;
        UBYTE *t = AllocVec(ps * 2 + 4, MEMF_ANY | MEMF_CLEAR);
        SpriteRec sr;
        Chunky k;
        WORD cx = (WORD)(ex->w / 2);
        if (!t) {
            bank_free(&src);
            return 0;
        }
        img_sr(ex, &sr);
        k.pitch = ex->w, k.w = (WORD)ex->w, k.h = (WORD)ex->h;
        k.base = t;
        ck_sprite(&k, NULL, &sr, 0, 0, FALSE);
        k.base = t + ps;
        ck_sprite_colour(&k, NULL, &sr, 0, 0, FALSE, 1);
        for (j = 0; j < 15; j++) {
            opq[j] = (UBYTE)(j < (int)ex->h && t[ps + (ULONG)j * ex->w + cx]);
            col[j] = j < (int)ex->h ? t[(ULONG)j * ex->w + cx] : 0;
        }
        FreeVec(t);
    }
    if (0)
#endif
    for (j = 0; j < 15; j++) {
        WORD cx = (WORD)(ex->w / 2);
        UBYTE c = 0;
        int p;
        opq[j] = (UBYTE)(j < (int)ex->h && (ex->mask[(ULONG)j * ex->srow + (cx >> 3)] & (0x80 >> (cx & 7))));
        for (p = 0; p < 8 && j < (int)ex->h; p++)
            if (ex->img[((ULONG)j * 8 + p) * ex->srow + (cx >> 3)] & (0x80 >> (cx & 7)))
                c |= (UBYTE)(1 << p);
        col[j] = c;
    }
    bank_free(&src);
    unit_rect(&units[ui], &px, &py, &pw);
    dpx = (WORD)(px + pw / 2);
    dpy = (WORD)(py - BATTLE_CELL_H / 2);
    vert = dpy > 140;
    border = from_right ? BGFX_W - dpx : dpx;
    len = dpy, asc = 75, desc = 10, top = 50, draw_off = 10;
    if (vert) {
        asc = (WORD)((len * 4845L + 1562000L) / 10000);
        if (border + 7 < asc)
            from_right = !from_right;
        desc = (WORD)((len * 342L - 48680L) / 10000);
        if (desc < 1)
            desc = 1;
        top = (WORD)((len * 8524L + 177000L) / 10000);
        draw_off = (WORD)(from_right ? dpx - desc - 7 : dpx - desc - asc);
    } else {
        p2 = 0, p4 = 5, r2 = 0, r4 = 16384;
        len = (WORD)border;
        desc = (WORD)((len * 1233L + 7555L) / 10000);
        if (desc < 1)
            desc = 1;
        top = (WORD)((len * 6498L + 111670L) / 10000);
        draw_off = (WORD)(dpy - desc > 10 ? dpy - desc : 10);
    }
    if (len < 2)
        return 0;
    n = half_arc(arc, n, BGFX_W + 64, -top, desc + asc, 2, p2, r2);
    n = half_arc(arc, n, BGFX_W + 64, len - top, desc, 2, p4, r4);
    {
        UWORD mx = 0;
        for (i = 0; i < n; i++)
            if (arc[i] > mx)
                mx = arc[i];
        w = (WORD)(vert ? mx + 15 : n);
        h = (WORD)(vert ? n : mx + 15);
    }
    if (rain_mem)
        FreeVec(rain_mem);
    memset(&rain_img, 0, sizeof rain_img);
    rain_img.w = (UWORD)w;
    rain_img.h = (UWORD)h;
    rain_img.srow = (UWORD)(((w + 15) >> 4) * 2);
#ifdef H2_RTG /* chunky first (rain_plot), the runs after */
    rain_len = (ULONG)w * h * 2;
    if (!(rain_mem = alloc_spare(rain_len + 8, MEMF_ANY | MEMF_CLEAR)))
        return 0;
    rain_pix = rain_mem, rain_kind = rain_mem + (ULONG)w * h;
#else
    rain_len = (ULONG)rain_img.srow * h * 9;
    if (!(rain_mem = alloc_spare(rain_len + 8, MEMF_ANY | MEMF_CLEAR)))
        return 0;
    rain_img.img = rain_mem;
    rain_img.mask = rain_mem + (ULONG)rain_img.srow * h * 8;
    rain_img.len = rain_len;
#endif
    for (i = 0; i < n; i++)
        for (j = 0; j < 15; j++) {
            if (vert) {
                int k = from_right ? j : 14 - j;
                if (opq[k])
                    rain_plot(&rain_img, (WORD)((from_right ? arc[i] : w - arc[i] - 15) + j), (WORD)i, col[k]);
            } else if (opq[j])
                rain_plot(&rain_img, (WORD)(from_right ? w - i : i), (WORD)(arc[i] + j), col[j]);
        }
#ifdef H2_RTG
    {
        ULONG len = ck_encode(rain_pix, rain_kind, (UWORD)w, (UWORD)h, NULL);
        UBYTE *runs = alloc_spare(len + 8, MEMF_ANY);
        if (!runs) {
            FreeVec(rain_mem);
            rain_mem = NULL;
            return 0;
        }
        ck_encode(rain_pix, rain_kind, (UWORD)w, (UWORD)h, runs);
        FreeVec(rain_mem); /* (the chunky picture goes: the runs are the image) */
        rain_mem = runs;
        rain_img.img = runs;
        rain_img.len = rain_len = len;
        rain_pix = rain_kind = NULL;
    }
#endif
    rain_vertical = vert;
    rain_right = from_right;
    rain_length = (WORD)n;
    if (vert)
        rain_x = draw_off, rain_y = 0;
    else
        rain_x = (WORD)(from_right ? BGFX_W - n : 0), rain_y = draw_off;
    return n;
}

void bgfx_rainbow_show(int k, int width)
{
    if (!rain_mem || width <= 0) {
        bgfx_fx_sprite(k, -1, -1, 0, 0, FALSE);
        return;
    }
    if (width > rain_length)
        width = rain_length;
    bgfx_fx_sprite(k, BGFX_FX_RAINBOW, 0, rain_x, rain_y, FALSE);
    if (rain_vertical)
        bgfx_fx_clip(k, rain_x, 0, (WORD)(rain_x + rain_img.w), (WORD)width);
    else if (rain_right)
        bgfx_fx_clip(k, (WORD)(BGFX_W - width), rain_y, BGFX_W, (WORD)(rain_y + rain_img.h));
    else
        bgfx_fx_clip(k, 0, rain_y, (WORD)width, (WORD)(rain_y + rain_img.h));
}

/* ---- the death wave (CreateDeathWaveEffect) ---- */

static BRect wave_rect(void)
{
    BRect r;
    r.x0 = (WORD)(wave_x - WAVE_LEN);
    r.x1 = wave_x;
    r.y0 = 0;
    r.y1 = BGFX_FIELD_H;
    if (r.x0 < 0)
        r.x0 = 0;
    if (r.x1 > BGFX_W)
        r.x1 = BGFX_W;
    return r;
}

void bgfx_wave(int x, int strength)
{
    int i;
    BRect r;
    sin_init();
    if (wave_strength) {
        r = wave_rect();
        if (r.x0 < r.x1)
            mark(&r);
    }
    if (strength != wave_strength)
        for (i = 0; i < WAVE_LEN; i++) {
            /* round(strength * (cos(2 pi x / 38) / 2 - 0.5)) - 1 */
            LONG cq = sin_q[(i * 256 / WAVE_LEN + 64) & 255], v = (LONG)strength * (127 - cq);
            wave_curve[i] = (BYTE)(-((v + 127) / 254) - 1);
        }
    wave_strength = (WORD)strength;
    wave_x = (WORD)x;
    if (strength) {
        r = wave_rect();
        if (r.x0 < r.x1)
            mark(&r);
    }
}

/* Columns x0..x1 of the composite moved up by s rows, the bottom s rows mirrored. */
#ifdef H2_RTG
static void wave_run(WORD x0, WORD x1, int s)
{
    static UBYTE t[BGFX_W];
    const WORD H = BGFX_FIELD_H;
    WORD y, i;
    ULONG n = (ULONG)(x1 - x0);
    for (y = 0; y < H - s; y++)
        CopyMem(comp + (ULONG)(y + s) * LINE + x0, comp + (ULONG)y * LINE + x0, n);
    for (i = 0; i < s / 2; i++) {
        UBYTE *u = comp + (ULONG)(H - s + i) * LINE + x0, *v = comp + (ULONG)(H - 1 - i) * LINE + x0;
        CopyMem(u, t, n);
        CopyMem(v, u, n);
        CopyMem(t, v, n);
    }
}
#else
static void wave_run(WORD x0, WORD x1, int s)
{
    WORD l0 = (WORD)(x0 >> 5), l1 = (WORD)((x1 - 1) >> 5), li;
    const WORD H = BGFX_FIELD_H;
    for (li = l0; li <= l1; li++) {
        WORD a = (WORD)(li * 32 > x0 ? li * 32 : x0), b = (WORD)(li * 32 + 32 < x1 ? li * 32 + 32 : x1), y, i;
        ULONG m = (0xFFFFFFFFUL >> (a - li * 32)) & ~(b - li * 32 >= 32 ? 0 : 0xFFFFFFFFUL >> (b - li * 32)), nm = ~m;
        int p;
        for (p = 0; p < 8; p++) {
            ULONG *col = (ULONG *)(comp + p * PROW) + li, *d = col;
            const ULONG *sp = col + (LONG)s * PL * 8;
            for (y = (WORD)(H - s); y > 0; y--, d += PL * 8, sp += PL * 8) /* pointers on, no index arithmetic */
                *d = (*d & nm) | (*sp & m);
            for (i = 0; i < s / 2; i++) {
                ULONG *u = col + (LONG)(H - s + i) * PL * 8, *v = col + (LONG)(H - 1 - i) * PL * 8, t = *u;
                *u = (*u & nm) | (*v & m);
                *v = (*v & nm) | (t & m);
            }
        }
    }
}

#endif

static void apply_wave(const BRect *r)
{
    BRect w;
    WORD x, start;
    if (!wave_strength)
        return;
    w = wave_rect();
    if (!rect_and(&w, r))
        return;
    /* runs of columns with the same shift */
    start = w.x0;
    for (x = (WORD)(w.x0 + 1); x <= w.x1; x++) {
        int s0 = -wave_curve[start - (wave_x - WAVE_LEN)];
        if (x == w.x1 || -wave_curve[x - (wave_x - WAVE_LEN)] != s0) {
            wave_run(start, x, s0);
            start = x;
        }
    }
}

/* ---- palette effects and shaking ---- */

void bgfx_palette_fx(int kind, int level)
{
    int i, k;
    if (kind == BGFX_PAL_NONE) {
        if (cur_pal != palette) {
            cur_pal = palette;
            pal_frames = 2;
        }
        return;
    }
    for (i = 0; i < 256; i++) {
        const UBYTE *c = palette + i * 3;
        UBYTE *o = fx_pal + i * 3;
        LONG r = c[0], g = c[1], b = c[2], l = (r * 77 + g * 151 + b * 28) >> 8;
        switch (kind) {
        case BGFX_PAL_FLASH: /* table 7: brighter and greyer */
            r = 255 - (255 - (r + l) / 2) * 3 / 5;
            g = 255 - (255 - (g + l) / 2) * 3 / 5;
            b = 255 - (255 - (b + l) / 2) * 3 / 5;
            break;
        case BGFX_PAL_WHITEN: /* table 9, level times */
            for (k = 0; k < level; k++) {
                r += (255 - r) / 6;
                g += (255 - g) / 6;
                b += (255 - b) / 6;
            }
            break;
        case BGFX_PAL_RED:
            r = 72 + l * 3 / 4;
            g = l > 100 ? (l - 100) * 4 / 5 : 0;
            b = g * 4 / 5;
            break;
        case BGFX_PAL_DARKRED: { /* CreateHolyShoutEffect's colours, without the blur */
            LONG dr = r * (1120 - 16) / 1120, dg = g * (320 - 24 * 4) / 320, db = b * (320 - 24 * 4) / 320;
            r = r + (dr - r) * level / 255;
            g = g + (dg - g) * level / 255;
            b = b + (db - b) * level / 255;
            break;
        }
        default:
            break;
        }
        o[0] = (UBYTE)(r > 255 ? 255 : r < 0 ? 0 : r);
        o[1] = (UBYTE)(g > 255 ? 255 : g < 0 ? 0 : g);
        o[2] = (UBYTE)(b > 255 ? 255 : b < 0 ? 0 : b);
    }
    cur_pal = fx_pal;
    pal_frames = 2;
}

void bgfx_shake(WORD dx, WORD dy)
{
#ifdef H2_RTG
    if (dx != shake_x || dy != shake_y)
        mark(&screen_rect); /* (the whole screen is written moved, or back in place) */
#endif
    shake_x = dx;
    shake_y = dy;
}

int bgfx_line_points(WORD x0, WORD y0, WORD x1, WORD y1, UWORD step, WORD (*out)[2], int max)
{
    return line_points(x0, y0, x1, y1, step, out, max);
}

LONG bgfx_angle(WORD x0, WORD y0, WORD x1, WORD y1) { return angle100(x0, y0, x1, y1); }
