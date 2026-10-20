/* Battle screen renderer (see battlegfx.h). Ported from fheroes2 (GPL-2.0-or-later):
 * battle/battle_interface.cpp (drawing order, unit/hero/flag/obstacle placement, troop
 * counts, movement/flight/attack/missile animation timing), battle/battle_cell.cpp (cell
 * geometry and picking), battle/battle_animation.cpp (sequence playback, idle choice). */
#include "battlegfx.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "display.h"
#include "pointer.h"
#include "text.h"

/* Plane rows are 704 pixels (88 bytes): what the display fetches per line with FMODE 3
 * and the standard data fetch; 640 of them are shown. */
#define PROW 88               /* bytes per plane row */
#define LINE (8 * PROW)       /* bytes per interleaved line */
#define PL (PROW / 4)         /* longwords per plane row */
#define BUF_BYTES ((ULONG)LINE * BGFX_H)
#define PAD 32 /* guard bytes around the fast buffers: edge words are read and written back */
#define COP_WORDS 160
#define MAX_RECTS 48
#define MAX_PEND 96
#define MAX_ITEMS 160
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
} Img;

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

enum { A_NONE, A_SEQ, A_MOVE, A_FLY, A_ATTACK, A_DEAD, A_GONE };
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
} BUnit;

typedef struct {
    BOOL on;
    UBYTE type; /* fheroes2 heroType: 0..5 race, 6 captain */
    UBYTE captain;
    Bank *bank, *flag;
    const UBYTE *seq;
    UBYTE len, fi, anim;
    ULONG t_next, idle_at;
} Hero;

enum { K_DEAD, K_UNIT, K_CONTOUR, K_COUNT, K_HERO, K_FLAG, K_OBJ, K_MISSILE, K_SHADE, K_CURSOR, K_KINDS };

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
} Item;

typedef struct {
    BRect r;
    ULONG sig;
    UBYTE valid;
} Prev;

/* ---------------------------------------------------------------- state */

static char data_dir[128];
static UBYTE palette[768];
static UBYTE remap[256];
static BOOL use_pointer;
static UBYTE *chip_mem[2], *chip[2];
static UBYTE *fast_mem[2], *bg, *comp;
static UWORD *lists[2][2];
static UBYTE *null_sprite_mem;
static UWORD *null_sprite;
static int back;
static ULONG shown_at;
static BOOL showing;

static BgfxScene bscene;
static BUnit units[BGFX_MAX_UNITS];
static int nunits;
static Mon mons[BATTLE_MONSTERS];
static Bank b_bg, b_frng, b_covr, b_cobj[32], b_misc, b_textbar, b_hero[2], b_flag[2], b_missile[8];
static const char *const missile_names[8] = { "ARCH_MSL", "ORC__MSL", "TROLLMSL", "ELF__MSL",
                                               "DRUIDMSL", "HALFLMSL", "TITANMSL", "LICH_MSL" };
static Hero heroes[2];
static UBYTE shade[BATTLE_CELLS];
static int cursor_cell = -1, current_unit = -1;
static UBYTE contour_idx, flag_frame, bright_land;
static ULONG t_idle, t_heroes, t_flags, t_contour, t_cycle, cycle_step;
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
static ULONG now_ms(void) { return ((frozen ? freeze_start : display_frames()) - frozen_frames) * 20; }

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
        FreeVec(b->file);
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
        im->img = img != NO_DATA ? blob + img : NULL;
        im->mask = img != NO_DATA ? blob + mask : NULL;
        im->shadow = shadow != NO_DATA ? blob + shadow : NULL;
        im->len = (ULONG)im->srow * im->h * 10;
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
    if (!(b->file = load_data(data_dir, name, &b->len, MEMF_ANY)))
        return FALSE;
    if (!bank_parse(b, b->file, b->len)) {
        Printf("%s: not an H2OB bank\n", (ULONG)name);
        bank_free(b);
        return FALSE;
    }
    return TRUE;
}

static void mirror_rows(const UBYTE *s, UBYTE *d, UWORD srow, UWORD w, ULONG rows)
{
    UBYTE tmp[256];
    UWORD sh = (UWORD)(srow * 8 - w), by = sh >> 3, bi = sh & 7, i;
    while (rows--) {
        for (i = 0; i < srow; i++)
            tmp[i] = rev8[s[srow - 1 - i]];
        for (i = 0; i < srow; i++) {
            UWORD a = (UWORD)(i + by) < srow ? tmp[i + by] : 0, c = (UWORD)(i + by + 1) < srow ? tmp[i + by + 1] : 0;
            d[i] = (UBYTE)(bi ? (a << bi) | (c >> (8 - bi)) : a);
        }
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
        if (!(im->alt = AllocVec(ps * 10 + 4, MEMF_ANY))) {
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
    for (i = 0; i < b->n; i++) {
        Img *im = &b->img[i];
        ULONG ps = (ULONG)im->srow * im->h;
        UBYTE *t;
        if (!im->w || (!im->img && !im->shadow))
            continue;
        if (!(t = AllocVec(ps * 10 + 4, MEMF_ANY)))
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
    if (!(m->bank.file = load_data(data_dir, name, &m->bank.len, MEMF_ANY)))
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
static void put_img(UBYTE *buf, const UBYTE *img, const UBYTE *mask, const UBYTE *shadow, UWORD w, UWORD h,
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

/* Copy rectangle r (x 32-aligned) between two interleaved buffers. */
static void copy_rect(UBYTE *dst, const UBYTE *src, const BRect *r)
{
    WORD y, p, n = (WORD)((r->x1 - r->x0) >> 5);
    ULONG off = (ULONG)r->y0 * LINE + (r->x0 >> 3);
    if (r->x0 == 0 && r->x1 == BGFX_W) {
        CopyMemQuick((APTR)(src + off), dst + off, (ULONG)(r->y1 - r->y0) * LINE - (PROW - BGFX_W / 8));
        return;
    }
    for (y = r->y0; y < r->y1; y++, off += LINE)
        for (p = 0; p < 8; p++) {
            const ULONG *s = (const ULONG *)(src + off + p * PROW);
            ULONG *d = (ULONG *)(dst + off + p * PROW);
            WORD i = n;
            while (i >= 4) {
                d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3];
                d += 4, s += 4, i -= 4;
            }
            while (i--)
                *d++ = *s++;
        }
}

static void plot(UBYTE *buf, WORD x, WORD y, UBYTE colour, const BRect *c)
{
    UBYTE *d, bit;
    int p;
    if (x < c->x0 || x >= c->x1 || y < c->y0 || y >= c->y1)
        return;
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
        pl[p] = buf + p * PROW;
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

/* ---------------------------------------------------------------- animation */

static UWORD seq_len(const BUnit *u, int s) { return u->mon ? u->mon->len[s] : 0; }

static Img *unit_img(const BUnit *u)
{
    const Mon *m = u->mon;
    UWORD idx;
    if (!m || !m->len[u->seq])
        return NULL;
    idx = m->frames[m->first[u->seq] + (u->fi < m->len[u->seq] ? u->fi : m->len[u->seq] - 1)];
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
    return d ? rnd(half + 1) + half * 3UL / 2 : 0;
}

static void stand(BUnit *u, ULONG t)
{
    u->act = u->head >= 0 ? A_NONE : A_GONE;
    u->seq = BSEQ_STATIC;
    u->fi = 0;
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

/* The current sequence has shown its last frame for its delay. */
static void seq_done(BUnit *u, ULONG t)
{
    switch (u->act) {
    case A_MOVE: move_step_done(u, t); break;
    case A_FLY: fly_next(u, t); break;
    case A_ATTACK: attack_next(u, t); break;
    default:
        if (u->end == END_DEAD) {
            u->act = A_DEAD;
            u->moving = FALSE;
        } else
            stand(u, t);
        break;
    }
}

static void unit_tick(BUnit *u, ULONG t)
{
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
        if (units[i].act == A_SEQ || units[i].act == A_MOVE || units[i].act == A_FLY || units[i].act == A_ATTACK)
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
        } else if (m->nidle && t >= u->idle_at) {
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

static ULONG hero_idle_wait(void) { return rnd(4001) + 6000; } /* RandomizedDelay(8000) */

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
        } else if (t >= h->idle_at) {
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
    *ox = (WORD)x;
    *oy = (WORD)y;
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
    if (!im || !im->w || !unit_draw_pos(u, im, &x, &y))
        return;
    if ((it = add_item(items, &nitems, u->act == A_DEAD ? K_DEAD : K_UNIT, i)))
        item_img(it, im, x, y, u->reflect, -1);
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
    Img *bar = b_textbar.n > 10 ? &b_textbar.img[10] : NULL;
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

/* Interface::RedrawArmies (no castle) */
static void build_items(void)
{
    int row, col, i;
    nitems = nunder = 0;
    /* RedrawCover: reachable cells, the cursor */
    for (i = 0; i < BATTLE_CELLS; i++)
        if (shade[i] || i == cursor_cell) {
            Item *it = add_item(under, &nunder, i == cursor_cell ? K_CURSOR : K_SHADE, i);
            WORD x, y;
            if (!it)
                break;
            bgfx_cell_pos(i, &x, &y);
            item_img(it, i == cursor_cell ? &outline_img : &shade_img, x, y, FALSE, -1);
        }
    /* RedrawKilled */
    for (i = 0; i < nunits; i++)
        if (units[i].act == A_DEAD && units[i].head >= 0)
            add_unit(i);
    for (row = 0; row < BATTLE_ROWS; row++) {
        UBYTE troop[BGFX_MAX_UNITS], down[BGFX_MAX_UNITS];
        int nt = 0, nd = 0;
        for (col = 0; col < BATTLE_COLS; col++) {
            int cell = row * BATTLE_COLS + col, o = battle_cobj_of(bscene.cell_obj[cell]);
            /* _redrawHighObjects */
            if (o >= 0 && !battle_cobj_is_ground(bscene.cell_obj[cell]) && b_cobj[o].n) {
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
            for (i = 0; i < nunits; i++) {
                BUnit *u = &units[i];
                WORD cx, cy;
                if (u->head != cell || u->act == A_DEAD || u->act == A_GONE || u->flying)
                    continue;
                if (!u->moving) {
                    troop[nt++] = (UBYTE)i;
                    continue;
                }
                bgfx_cell_pos(cell, &cx, &cy);
                if (u->mov_y <= cy)
                    add_unit(i); /* moving sideways or up: before the row's units */
                else
                    down[nd++] = (UBYTE)i;
            }
        }
        for (i = 0; i < nt; i++)
            add_unit(troop[i]);
        for (i = 0; i < nt; i++)
            if (units[troop[i]].act == A_NONE)
                add_count(troop[i]);
        for (i = 0; i < nd; i++)
            add_unit(down[i]);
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
}

static void draw_item(const Item *it, const BRect *c)
{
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
        /* outline: transparent pixels next to opaque ones, computed per row from the mask */
        const UBYTE *img, *mask, *shadow;
        Img *im = (Img *)it->im;
        UBYTE *tmp;
        ULONG ps;
        UWORD r, k, nw;
        img_view(im, it->flip, &img, &mask, &shadow);
        if (!mask)
            return;
        nw = (UWORD)(im->srow >> 1);
        ps = (ULONG)im->srow * im->h;
        if (!(tmp = AllocVec(ps + 4, MEMF_ANY)))
            return;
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
        put_img(comp, NULL, tmp, NULL, im->w, im->h, im->srow, it->x, it->y, it->colour, c);
        FreeVec(tmp);
        return;
    }
    if (it->kind == K_SHADE || it->kind == K_CURSOR) {
        put_img(comp, NULL, NULL, it->im->shadow, 44, 52, 6, it->x, it->y, -1, c);
        if (it->kind == K_CURSOR && b_misc.n)
            draw_img(comp, &b_misc.img[0], it->x, (WORD)(it->y + 1), FALSE, cursor_colour, c);
        return;
    }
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

static void compose(const BRect *r)
{
    int i;
    copy_rect(comp, bg, r);
    for (i = 0; i < nunder; i++)
        if (rect_hit(&under[i].r, r))
            draw_item(&under[i], r);
    for (i = 0; i < nitems; i++)
        if (rect_hit(&items[i].r, r))
            draw_item(&items[i], r);
    if (overlay.on && rect_hit(&overlay.r, r)) {
        WORD x0 = r->x0 > overlay.r.x0 ? r->x0 : overlay.r.x0, x1 = r->x1 < overlay.r.x1 ? r->x1 : overlay.r.x1;
        WORD y0 = r->y0 > overlay.r.y0 ? r->y0 : overlay.r.y0, y1 = r->y1 < overlay.r.y1 ? r->y1 : overlay.r.y1, y;
        int p;
        for (y = y0; y < y1; y++)
            for (p = 0; p < 8; p++)
                CopyMem(overlay.plane[p] + (ULONG)(y - overlay.r.y0) * overlay.bpr + ((x0 - overlay.r.x0) >> 3),
                        comp + (ULONG)y * LINE + p * PROW + (x0 >> 3), (ULONG)((x1 - x0) >> 3));
    }
    stats.rects++;
    stats.pixels += (ULONG)(r->x1 - r->x0) * (r->y1 - r->y0);
}

/* Compare the new lists with the last frame's and mark what changed. */
static void diff_items(void)
{
    static UBYTE seen[MAX_KEYS];
    int i, k;
    memset(seen, 0, sizeof seen);
    for (k = 0; k < 2; k++) {
        Item *list = k ? items : under;
        int n = k ? nitems : nunder;
        for (i = 0; i < n; i++) {
            Item *it = &list[i];
            Prev *p = &prev[it->key];
            seen[it->key] = 1;
            if (!p->valid || p->sig != it->sig || p->r.x0 != it->r.x0 || p->r.y0 != it->r.y0 || p->r.x1 != it->r.x1 ||
                p->r.y1 != it->r.y1) {
                if (p->valid)
                    mark(&p->r);
                mark(&it->r);
                p->valid = 1;
                p->sig = it->sig;
                p->r = it->r;
            }
        }
    }
    for (i = 0; i < MAX_KEYS; i++)
        if (prev[i].valid && !seen[i]) {
            mark(&prev[i].r);
            prev[i].valid = 0;
        }
}

/* ---------------------------------------------------------------- display */

static void build_list(UWORD *list, UBYTE *buf, int field)
{
    Cop c;
    int p, n;
    cop_init(&c, list, COP_WORDS);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    cop_move(&c, R_BPLCON1, 0);
    cop_move(&c, R_BPLCON2, 0x0224);
    cop_move(&c, R_BPLCON3, 0x0C80);
    cop_move(&c, R_COLOR, color0_hi);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_hi[p]);
    cop_move(&c, R_BPLCON3, 0x0E80);
    cop_move(&c, R_COLOR, color0_lo);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_lo[p]);
    cop_move(&c, R_BPLCON3, 0x0C80);
    cop_move(&c, R_BPLCON4, 0x00FF);
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, DISP_DDFSTRT);
    cop_move(&c, R_DDFSTOP, DISP_DDFSTOP);
    /* The fetch is 704 pixels (88 bytes) per line; interlace skips the other field's line. */
    cop_move(&c, R_BPL1MOD, (UWORD)(2 * LINE - PROW));
    cop_move(&c, R_BPL2MOD, (UWORD)(2 * LINE - PROW));
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, buf + field * LINE + p * PROW);
    for (n = 0; n < 8; n++)
        cop_ptr(&c, R_SPRPT + 4 * n, n == UI_POINTER_SPRITE && use_pointer ? pointer_sprite(field) : null_sprite);
    cop_end(&c);
}

/* The colour cycling of palette entries 1..17 (as on the adventure map). */
static void cycle_colours(ULONG step)
{
    static const UBYTE sets[4][3] = { { 1, 4, 0 }, { 5, 4, 0 }, { 9, 5, 1 }, { 14, 4, 0 } };
    int s;
    for (s = 0; s < 4; s++) {
        UWORD start = sets[s][0], len = sets[s][1], last = (UWORD)(len - 1), id;
        for (id = 0; id < len; id++) {
            UWORD src = sets[s][2] ? (UWORD)((id + step) % len) : (UWORD)(last - ((step + last - id) % len));
            const UBYTE *c = palette + (start + src) * 3;
            cycle_hi[start + id] = (UWORD)(((c[0] & 0xF0) << 4) | (c[1] & 0xF0) | (c[2] >> 4));
            cycle_lo[start + id] = (UWORD)(((c[0] & 0x0F) << 8) | ((c[1] & 0x0F) << 4) | (c[2] & 0x0F));
        }
    }
}

static UBYTE nearest(UBYTE r, UBYTE g, UBYTE b)
{
    LONG best = 0x7FFFFFFF;
    int i, bi = 0;
    for (i = 18; i < 120; i++) {
        LONG dr = palette[i * 3] - r, dg = palette[i * 3 + 1] - g, db = palette[i * 3 + 2] - b;
        LONG d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
        if (d < best)
            best = d, bi = i;
    }
    return (UBYTE)bi;
}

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
    for (b = 0; b < 2; b++) {
        /* AllocMem: the 64-bit fetch needs 8-byte aligned bitplanes */
        if (!(chip_mem[b] = AllocMem(BUF_BYTES + 16, MEMF_CHIP | MEMF_CLEAR)))
            return FALSE;
        chip[b] = chip_mem[b];
        if (!(fast_mem[b] = AllocVec(BUF_BYTES + 2 * PAD, MEMF_ANY | MEMF_CLEAR)))
            return FALSE;
        for (k = 0; k < 2; k++)
            if (!(lists[b][k] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                return FALSE;
    }
    bg = fast_mem[0] + PAD;
    comp = fast_mem[1] + PAD;
    if (!(null_sprite_mem = AllocMem(64, MEMF_CHIP | MEMF_CLEAR)))
        return FALSE;
    null_sprite = (UWORD *)null_sprite_mem;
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
    rnd_state ^= now();
    return TRUE;
}

static void free_scene(void)
{
    int i;
    for (i = 0; i < BATTLE_MONSTERS; i++)
        if (mons[i].loaded)
            mon_free(&mons[i]);
    bank_free(&b_bg);
    bank_free(&b_frng);
    bank_free(&b_covr);
    for (i = 0; i < 32; i++)
        bank_free(&b_cobj[i]);
    for (i = 0; i < 2; i++) {
        bank_free(&b_hero[i]);
        bank_free(&b_flag[i]);
    }
    for (i = 0; i < 8; i++)
        bank_free(&b_missile[i]);
    nunits = 0;
}

void bgfx_close(void)
{
    int b, k;
    free_scene();
    bank_free(&b_misc);
    bank_free(&b_textbar);
    for (b = 0; b < 2; b++) {
        if (chip_mem[b])
            FreeMem(chip_mem[b], BUF_BYTES + 16);
        FreeVec(fast_mem[b]);
        for (k = 0; k < 2; k++)
            FreeVec(lists[b][k]);
        chip_mem[b] = fast_mem[b] = NULL;
    }
    if (null_sprite_mem)
        FreeMem(null_sprite_mem, 64);
    null_sprite_mem = NULL;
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
    memset(&shade_img, 0, sizeof shade_img);
    shade_img.w = 44, shade_img.h = 52, shade_img.srow = 6, shade_img.shadow = shade_mask;
    /* the cursor: shaded like fheroes2's DrawHexagonShadow(2, 1), and outlined so it shows on shaded cells */
    make_hex_shadow(outline_mask, 1);
    memset(&outline_img, 0, sizeof outline_img);
    outline_img.w = 44, outline_img.h = 52, outline_img.srow = 6, outline_img.shadow = outline_mask;
    t_idle = t_heroes = t_flags = t_contour = t_cycle = t;
    status_top[0] = status_bottom[0] = 0;
    build_background();
    memset(prev, 0, sizeof prev);
    ndirty = npend[0] = npend[1] = 0;
    mark(&screen_rect);
    return ok;
}

void bgfx_show(void)
{
    display_palette(palette);
    build_list(lists[back ^ 1][0], chip[back ^ 1], 0);
    build_list(lists[back ^ 1][1], chip[back ^ 1], 1);
    display_show(lists[back ^ 1][0], lists[back ^ 1][1]);
    shown_at = display_frames();
    showing = TRUE;
}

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
    while (t >= t_flags + D_FLAGS) {
        t_flags += D_FLAGS;
        flag_frame++;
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

void bgfx_frame(UWORD budget_ms)
{
    ULONG t0, us, f0;
    int i;
    /* the buffer drawn last time must be on screen, so the other one is free */
    while (showing && display_frames() == shown_at)
        display_wait_frame();
    f0 = display_frames();
    t0 = now();
    update(now_ms());
    build_items();
    diff_items();
    for (i = 0; i < ndirty; i++) {
        compose(&dirty[i]);
        add_rect(pend[0], &npend[0], MAX_PEND, dirty[i]);
        add_rect(pend[1], &npend[1], MAX_PEND, dirty[i]);
    }
    ndirty = 0;
    for (i = 0; i < npend[back]; i++) {
        copy_rect(chip[back], comp, &pend[back][i]);
        stats.chip_bytes += (ULONG)((pend[back][i].x1 - pend[back][i].x0) >> 3) * 8 * (pend[back][i].y1 - pend[back][i].y0);
    }
    npend[back] = 0;
    cycle_colours(cycle_step);
    build_list(lists[back][0], chip[back], 0);
    build_list(lists[back][1], chip[back], 1);
    display_show(lists[back][0], lists[back][1]);
    shown_at = display_frames();
    showing = TRUE;
    back ^= 1;
    us = us_since(t0);
    stats.frames++;
    stats.us += us;
    if (us > stats.worst_us)
        stats.worst_us = us;
    if (us > budget_ms * 1000UL || display_frames() - f0 > (ULONG)(budget_ms / 20))
        stats.late++;
}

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
        for (p = 0; p < 8; p++)
            CopyMem(comp + (ULONG)sy * LINE + p * PROW + (x >> 3), plane[p] + (ULONG)row * bpr, (ULONG)(w >> 3));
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
