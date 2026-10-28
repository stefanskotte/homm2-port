/* A CPU-composed full screen (see fscreen.h). The drawing, the double buffering and the input
 * are castlescreen.c's (a port of fheroes2's display handling for the castle screen), taken
 * apart from the town so the front end can use them. */
#include "fscreen.h"

#include <devices/inputevent.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/keymap.h>
#include <string.h>

#include "../common/layout.h"
#include "chunky.h"
#include "display.h"
#include "pointer.h"
#include "text.h"

#define BUF_BYTES ((ULONG)FS_LINE * FS_H)
#define PAD 32 /* guard bytes: edge longwords are read and written back */
#define COP_WORDS 160
#define NEED_CHIP (2 * (BUF_BYTES + 16) + 4 * COP_WORDS * 2 + 64)
#define MAX_RECTS 48
#define MAX_BANKS 48
#define QUEUE 32

struct Library *KeymapBase;

typedef struct {
    char name[10];
    UBYTE *file;
    ULONG len;
    UWORD n;
    SpriteRec *img;
    ULONG failed; /* could not be loaded: the largest free block then + 1 (tried again with more) */
} Bank;

static const char *data_dir;
static UBYTE palette[768];
static BOOL use_pointer, opened;
static UBYTE *chip_mem[2];
static UWORD *lists[2][2];
static UBYTE *null_sprite;
static UWORD *blank_mem;
static FsSurf comp, back_surf;
static int back;
#ifndef H2_RTG
static UWORD cycle_hi[18], cycle_lo[18], color0_hi, color0_lo;
#endif
static int fade_level = 256; /* fs_fade */
static ULONG frame0;

static Bank banks[MAX_BANKS];
static int nbanks;

static FsRect pend[2][MAX_RECTS];
static UBYTE *strip;        /* fs_present_rows: the rows shown before the first frame */
static ULONG strip_size;
static UWORD *strip_list[2];
static int strip_frames;
static int npend[2];

static FsInput queue[QUEUE];
static int q_head, q_tail;
static WORD mx = 320, my = 240;
static BOOL lmb, rmb;
static int phase;
static FsHookFn hook;
static void *hook_user;

static Dialog dlg; /* 1.7 KB: not on the stack */
static BOOL dlg_open;

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

/* ---------------------------------------------------------------- rectangles */

static void rect_union(FsRect *a, const FsRect *b)
{
    if (b->x0 < a->x0) a->x0 = b->x0;
    if (b->y0 < a->y0) a->y0 = b->y0;
    if (b->x1 > a->x1) a->x1 = b->x1;
    if (b->y1 > a->y1) a->y1 = b->y1;
}

static BOOL rect_near(const FsRect *a, const FsRect *b)
{
    return a->x0 <= b->x1 && b->x0 <= a->x1 && a->y0 <= b->y1 + 8 && b->y0 <= a->y1 + 8;
}

/* Clamp to the screen and align horizontally to 32 pixels (longword copies). */
static BOOL rect_fix(FsRect *r)
{
    if (r->x0 < 0) r->x0 = 0;
    if (r->y0 < 0) r->y0 = 0;
    if (r->x1 > FS_W) r->x1 = FS_W;
    if (r->y1 > FS_H) r->y1 = FS_H;
    r->x0 &= ~31;
    r->x1 = (WORD)((r->x1 + 31) & ~31);
    return r->x0 < r->x1 && r->y0 < r->y1;
}

static void add_rect(FsRect *list, int *n, FsRect r)
{
    int i;
    if (!rect_fix(&r))
        return;
    for (;;) {
        BOOL merged = FALSE;
        for (i = 0; i < *n; i++)
            if (rect_near(&list[i], &r)) {
                rect_union(&r, &list[i]);
                list[i] = list[--*n];
                merged = TRUE;
                break;
            }
        if (!merged)
            break;
    }
    if (*n == MAX_RECTS) {
        for (i = 1; i < *n; i++)
            rect_union(&list[0], &list[i]);
        *n = 1;
        rect_union(&list[0], &r);
        return;
    }
    list[(*n)++] = r;
}

void fs_mark(WORD x, WORD y, WORD w, WORD h)
{
    FsRect r;
    r.x0 = x, r.y0 = y, r.x1 = (WORD)(x + w), r.y1 = (WORD)(y + h);
    add_rect(pend[0], &npend[0], r);
    add_rect(pend[1], &npend[1], r);
}

void fs_mark_all(void) { fs_mark(0, 0, FS_W, FS_H); }

/* ---------------------------------------------------------------- surfaces */

static BOOL surf_alloc(FsSurf *s)
{
    s->prow = FS_PROW;
    s->w = FS_W;
    s->h = FS_H;
    s->mem = AllocVec(BUF_BYTES + 2 * PAD, MEMF_ANY | MEMF_CLEAR);
    s->base = s->mem ? s->mem + PAD : NULL;
    return s->mem != NULL;
}

static void surf_free(FsSurf *s)
{
    FreeVec(s->mem);
    s->mem = s->base = NULL;
}

static void surf_planes(const FsSurf *s, UBYTE *pl[8])
{
    int p;
    for (p = 0; p < 8; p++)
#ifdef H2_RTG
        pl[p] = s->base; /* chunky: text.c and its rectangles use pl[0] */
#else
        pl[p] = s->base + p * s->prow;
#endif
}

#ifdef H2_RTG
static Chunky surf_chunky(const FsSurf *s)
{
    Chunky c;
    c.base = s->base, c.pitch = (ULONG)s->prow * 8, c.w = (WORD)s->w, c.h = (WORD)s->h;
    return c;
}
#endif

FsSurf *fs_comp(void) { return &comp; }
FsSurf *fs_back(void) { return &back_surf; }

/* ---------------------------------------------------------------- banks */

static void bank_free(Bank *b)
{
    FreeVec(b->img);
    file_put(b->file);
    memset(b, 0, sizeof *b);
}

/* The H2OB bank <name>.obj (castlescreen.c bk), loaded on first use; NULL if it is missing. */
static Bank *bk(const char *name)
{
    int i;
    Bank *b;
    char fn[20];
    UBYTE *blob;
    for (i = 0; i < nbanks && strcmp(banks[i].name, name); i++)
        ;
    if (i < nbanks) {
        b = &banks[i];
        if (b->file)
            return b;
        if (AvailMem(MEMF_ANY | MEMF_LARGEST) < b->failed)
            return NULL; /* (not every time it is asked for: a read attempt and a log line each) */
    } else {
        if (nbanks == MAX_BANKS) /* full: the oldest goes */
            bank_free(&banks[0]), banks[0] = banks[--nbanks];
        b = &banks[nbanks++];
        memset(b, 0, sizeof *b);
        strncpy(b->name, name, sizeof b->name - 1);
    }
    strcpy(fn, name);
    strcat(fn, ".obj");
    if (!(b->file = file_get(data_dir, fn, &b->len))) {
        b->failed = AvailMem(MEMF_ANY | MEMF_LARGEST) + 1;
        return NULL;
    }
    if (b->len < 12 || memcmp(b->file, "H2OB", 4))
        goto bad;
    b->n = be16(b->file + 4);
    if (b->len < 8 + b->n * 24UL + 4)
        goto bad;
    blob = b->file + 8 + b->n * 24UL + 4;
    if (!(b->img = AllocVec(b->n * (ULONG)sizeof(SpriteRec) + 4, MEMF_ANY | MEMF_CLEAR)))
        goto bad;
    for (i = 0; i < b->n; i++)
        sprite_rec(&b->img[i], b->file + 8 + i * 24UL, blob);
    return b;
bad:
    Printf("menu: %s is not an H2OB bank\n", (ULONG)fn);
    file_put(b->file);
    b->file = NULL;
    b->failed = AvailMem(MEMF_ANY | MEMF_LARGEST) + 1;
    return NULL;
}

const SpriteRec *fs_sprite(const char *bank, unsigned index)
{
    Bank *b = bk(bank);
    if (!b || index >= b->n || !b->img[index].w)
        return NULL;
    return &b->img[index];
}

void fs_bank_drop(const char *name)
{
    int i;
    for (i = 0; i < nbanks; i++)
        if (!strcmp(banks[i].name, name)) {
            bank_free(&banks[i]);
            banks[i] = banks[--nbanks];
            return;
        }
}

static void banks_free(void)
{
    int i;
    for (i = 0; i < nbanks; i++)
        bank_free(&banks[i]);
    nbanks = 0;
}

/* ---------------------------------------------------------------- drawing */

/* Sprite r with its top left at (x, y) of s, clipped to the surface (castlescreen.c put_img).
 * Image through its mask, shadow pixels darkened (plane 7 set). Each source word covers two
 * destination words, written as one longword at a word address. */
#ifdef H2_RTG
static void put_img(const FsSurf *s, const SpriteRec *sr, WORD x, WORD y)
{
    Chunky c = surf_chunky(s);
    ck_sprite(&c, NULL, sr, x, y, sr && sr->flip);
}
#else
static void put_img(const FsSurf *s, const SpriteRec *sr, WORD x, WORD y)
{
    const UBYTE *img, *mask, *shadow;
    UWORD prow = s->prow, srow;
    ULONG line = (ULONG)prow * 8;
    WORD r0 = 0, r1, ws = (WORD)(x >> 4), sh = (WORD)(16 - (x & 15)), nw;
    WORD cw0 = 0, cw1 = (WORD)(s->w >> 4), k0, k1, k, r;
    ULONG cm0, cm1, o1 = prow, o2 = 2UL * prow, o3 = 3UL * prow, o4 = 4UL * prow, o5 = 5UL * prow, o6 = 6UL * prow,
                    o7 = 7UL * prow;
    if (!sr || !sr->w)
        return;
    img = sr->img != NO_DATA ? sr->fast + sr->img : NULL;
    mask = sr->img != NO_DATA ? sr->fast + sr->mask : NULL;
    shadow = sr->shadow != NO_DATA ? sr->fast + sr->shadow : NULL;
    srow = sr->srow;
    nw = (WORD)(srow >> 1);
    r1 = (WORD)sr->h;
    if (y < 0)
        r0 = (WORD)-y;
    if (y + r1 > (WORD)s->h)
        r1 = (WORD)(s->h - y);
    k0 = (WORD)(cw0 - ws - 1);
    if (k0 < 0)
        k0 = 0;
    k1 = (WORD)(cw1 - ws);
    if (k1 > nw)
        k1 = nw;
    if (r0 >= r1 || k0 >= k1)
        return;
    cm0 = (ws + k0 >= cw0 ? 0xFFFF0000UL : 0) | (ws + k0 + 1 >= cw0 && ws + k0 + 1 < cw1 ? 0xFFFFUL : 0);
    cm1 = (ws + k1 - 1 >= cw0 ? 0xFFFF0000UL : 0) | (ws + k1 < cw1 ? 0xFFFFUL : 0);
    if (k1 - 1 == k0)
        cm0 &= cm1;
    for (r = r0; r < r1; r++) {
        UBYTE *dl = s->base + (LONG)(y + r) * (LONG)line + ws * 2;
        if (mask) {
            const UWORD *ms = (const UWORD *)(mask + (ULONG)r * srow);
            const UWORD *is = (const UWORD *)(img + (ULONG)r * srow * 8);
            for (k = k0; k < k1; k++) {
                ULONG m = (ULONG)ms[k] << sh, nm;
                UBYTE *d = dl + k * 2;
                const UWORD *ip = is + k;
                if (k == k0)
                    m &= cm0;
                else if (k == k1 - 1)
                    m &= cm1;
                if (!m)
                    continue;
                nm = ~m;
                *(ULONG *)d = (*(ULONG *)d & nm) | (((ULONG)ip[0] << sh) & m);
                *(ULONG *)(d + o1) = (*(ULONG *)(d + o1) & nm) | (((ULONG)ip[nw] << sh) & m);
                *(ULONG *)(d + o2) = (*(ULONG *)(d + o2) & nm) | (((ULONG)ip[2 * nw] << sh) & m);
                *(ULONG *)(d + o3) = (*(ULONG *)(d + o3) & nm) | (((ULONG)ip[3 * nw] << sh) & m);
                *(ULONG *)(d + o4) = (*(ULONG *)(d + o4) & nm) | (((ULONG)ip[4 * nw] << sh) & m);
                *(ULONG *)(d + o5) = (*(ULONG *)(d + o5) & nm) | (((ULONG)ip[5 * nw] << sh) & m);
                *(ULONG *)(d + o6) = (*(ULONG *)(d + o6) & nm) | (((ULONG)ip[6 * nw] << sh) & m);
                *(ULONG *)(d + o7) = (*(ULONG *)(d + o7) & nm) | (((ULONG)ip[7 * nw] << sh) & m);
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
                    *(ULONG *)(dl + k * 2 + o7) |= m;
            }
        }
    }
}

#endif

void fs_put(const FsSurf *s, const SpriteRec *r, WORD x, WORD y, BOOL offsets)
{
    if (r)
        put_img(s, r, (WORD)(x + (offsets ? r->ox : 0)), (WORD)(y + (offsets ? r->oy : 0)));
}

void fs_draw(const FsSurf *s, const char *bank, unsigned index, WORD x, WORD y, BOOL offsets)
{
    fs_put(s, fs_sprite(bank, index), x, y, offsets);
}

void fs_blit_opaque(const FsSurf *s, const SpriteRec *r, WORD x, WORD y)
{
#ifdef H2_RTG
    put_img(s, r, x, y);
}
#else
    UWORD row, n;
    int p;
    if (!r || r->img == NO_DATA || (x & 7))
        return;
    n = (UWORD)(r->w >> 3);
    if (x + n * 8 > (WORD)s->w)
        n = (UWORD)((s->w - x) >> 3);
    for (row = 0; row < r->h; row++) {
        WORD dy = (WORD)(y + row);
        const UBYTE *src = r->fast + r->img + (ULONG)row * r->srow * 8;
        if (dy < 0 || dy >= (WORD)s->h)
            continue;
        for (p = 0; p < 8; p++)
            CopyMem((APTR)(src + p * r->srow), s->base + (ULONG)dy * s->prow * 8 + p * s->prow + (x >> 3), n);
    }
}

#endif

#ifndef H2_RTG
/* a row of srow bytes holding w pixels, mirrored (battlebook.c's) */
static void mirror_row(const UBYTE *s, UBYTE *d, UWORD srow, UWORD w)
{
    static const UBYTE rev4[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    UBYTE tmp[96];
    UWORD sh = (UWORD)(srow * 8 - w), by = sh >> 3, bi = sh & 7, i;
    for (i = 0; i < srow && i < sizeof tmp; i++) {
        UBYTE v = s[srow - 1 - i];
        tmp[i] = (UBYTE)(rev4[v >> 4] | (rev4[v & 15] << 4));
    }
    for (i = 0; i < srow; i++) {
        UWORD a = (UWORD)(i + by) < srow ? tmp[i + by] : 0, c = (UWORD)(i + by + 1) < srow ? tmp[i + by + 1] : 0;
        d[i] = (UBYTE)(bi ? (a << bi) | (c >> (8 - bi)) : a);
    }
}

#endif

BOOL fs_mirror(const SpriteRec *s, SpriteRec *out, UBYTE **mem)
{
#ifdef H2_RTG
    (void)mem; /* RTG: drawn mirrored from the same runs */
    if (!s || s->img == NO_DATA)
        return FALSE;
    *out = *s;
    out->flip = (UBYTE)!s->flip;
    out->ox = (WORD)-s->ox;
    return TRUE;
#else
    ULONG ps, r;
    if (!s || s->img == NO_DATA || s->srow > 96)
        return FALSE;
    if (*mem)
        return TRUE;
    ps = (ULONG)s->srow * s->h;
    if (!(*mem = AllocVec(ps * 10 + 8, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (r = 0; r < (ULONG)s->h * 8; r++)
        mirror_row(s->fast + s->img + r * s->srow, *mem + r * s->srow, s->srow, s->w);
    for (r = 0; r < s->h; r++)
        mirror_row(s->fast + s->mask + r * s->srow, *mem + ps * 8 + r * s->srow, s->srow, s->w);
    if (s->shadow != NO_DATA)
        for (r = 0; r < s->h; r++)
            mirror_row(s->fast + s->shadow + r * s->srow, *mem + ps * 9 + r * s->srow, s->srow, s->w);
    *out = *s;
    out->fast = *mem;
    out->img = 0;
    out->mask = ps * 8;
    out->shadow = s->shadow != NO_DATA ? ps * 9 : NO_DATA;
    out->ox = (WORD)-s->ox;
    return TRUE;
#endif
}

/* Always clipped to the surface's width: text.c converts whole clip rows, and in an
 * interleaved surface the bytes past a plane row are the next plane's. */
void fs_text_clip(const FsSurf *s, const FsRect *c, WORD x, WORD y, const char *t, int font, int colour)
{
    UBYTE *pl[8];
    TextClip tc;
    surf_planes(s, pl);
    tc.x0 = c ? c->x0 : 0, tc.y0 = c ? c->y0 : 0, tc.x1 = c ? c->x1 : (WORD)s->w, tc.y1 = c ? c->y1 : (WORD)s->h;
    if (tc.x0 < 0) tc.x0 = 0;
    if (tc.x1 > (WORD)s->w) tc.x1 = (WORD)s->w;
    text_draw_clip(pl, (UWORD)(s->prow * 8), &tc, x, y, t, font, colour);
}

void fs_text(const FsSurf *s, WORD x, WORD y, const char *t, int font, int colour)
{
    fs_text_clip(s, NULL, x, y, t, font, colour);
}

void fs_text_centre(const FsSurf *s, WORD x, WORD w, WORD y, const char *t, int font, int colour)
{
    WORD tw = (WORD)text_width(t, font);
    fs_text(s, (WORD)(x + (w > tw ? (w - tw) / 2 : 0)), y, t, font, colour);
}

/* (x, y, w, h) clipped to the surface: text.c's rectangles know only the row length. */
static BOOL clip(const FsSurf *s, WORD *x, WORD *y, WORD *w, WORD *h)
{
    if (*x < 0)
        *w = (WORD)(*w + *x), *x = 0;
    if (*y < 0)
        *h = (WORD)(*h + *y), *y = 0;
    if (*x + *w > (WORD)s->w)
        *w = (WORD)(s->w - *x);
    if (*y + *h > (WORD)s->h)
        *h = (WORD)(s->h - *y);
    return *w > 0 && *h > 0;
}

UBYTE fs_nearest(UBYTE r, UBYTE g, UBYTE b)
{
    ULONG best = 0xFFFFFFFFUL;
    int i, k = 18;
#ifdef H2_RTG
    for (i = 0; i < 256; i++) {
        LONG dr = palette[i * 3] - r, dg = palette[i * 3 + 1] - g, db = palette[i * 3 + 2] - b;
        ULONG d = (ULONG)(dr * dr * 3 + dg * dg * 6 + db * db);
        if ((i >= 214 && i < 222) || (i >= 231 && i < 236) || (i >= 238 && i < 242))
            continue; /* the original palette's cycling entries */
        if (d < best)
            best = d, k = i;
    }
    return (UBYTE)k;
#endif
    for (i = 18; i < 128; i++) {
        LONG dr = palette[i * 3] - r, dg = palette[i * 3 + 1] - g, db = palette[i * 3 + 2] - b;
        ULONG d = (ULONG)(dr * dr * 3 + dg * dg * 6 + db * db);
        if (d < best)
            best = d, k = i;
    }
    return (UBYTE)k;
}

void fs_fill(const FsSurf *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    UBYTE *pl[8];
    if (!clip(s, &x, &y, &w, &h))
        return;
    surf_planes(s, pl);
    rect_fill(pl, (UWORD)(s->prow * 8), x, y, w, h, colour);
}

void fs_darken(const FsSurf *s, WORD x, WORD y, WORD w, WORD h)
{
#ifdef H2_RTG
    Chunky c = surf_chunky(s);
    ck_transform(&c, x, y, w, h, 2); /* the original's strong darkening, as the AGA shadow half */
}
#else
    WORD row, b;
    if (!clip(s, &x, &y, &w, &h))
        return;
    for (row = y; row < y + h; row++) {
        UBYTE *p7 = s->base + (ULONG)row * s->prow * 8 + 7 * s->prow;
        for (b = x; b < x + w; b++)
            p7[b >> 3] |= (UBYTE)(0x80 >> (b & 7));
    }
}

#endif

void fs_copy(const FsSurf *dst, const FsSurf *src, WORD x, WORD y, WORD w, WORD h)
{
    UBYTE *d[8], *s[8];
    if (!clip(dst, &x, &y, &w, &h))
        return;
    surf_planes(dst, d);
    surf_planes(src, s);
    rect_copy(d, (UWORD)(dst->prow * 8), x, y, s, (UWORD)(src->prow * 8), x, y, w, h);
}

/* ---------------------------------------------------------------- display */

#ifdef H2_RTG
/* The composite's rectangle r to the card's screen. */
static void write_rect(const FsRect *r)
{
    display_write(comp.base + (ULONG)r->y0 * FS_LINE + r->x0, FS_LINE, r->x0, r->y0, (WORD)(r->x1 - r->x0),
                  (WORD)(r->y1 - r->y0));
}

void fs_fade(int level)
{
    static UBYTE p[768];
    int i;
    if (level < 0)
        level = 0;
    if (level > 256)
        level = 256;
    fade_level = level;
    for (i = 0; i < 768; i++)
        p[i] = (UBYTE)((palette[i] * (UWORD)level) >> 8);
    display_palette(p);
}
#else
/* Copy rectangle r (x 32-aligned) between two interleaved full-screen buffers. */
static void copy_rect(UBYTE *dst, const UBYTE *src, const FsRect *r)
{
    WORD y, p, n = (WORD)((r->x1 - r->x0) >> 5);
    ULONG off = (ULONG)r->y0 * FS_LINE + (r->x0 >> 3);
    if (r->x0 == 0 && r->x1 == FS_W) {
        CopyMemQuick((APTR)(src + off), dst + off, (ULONG)(r->y1 - r->y0) * FS_LINE - (FS_PROW - FS_W / 8));
        return;
    }
    for (y = r->y0; y < r->y1; y++, off += FS_LINE)
        for (p = 0; p < 8; p++) {
            const ULONG *s = (const ULONG *)(src + off + p * FS_PROW);
            ULONG *d = (ULONG *)(dst + off + p * FS_PROW);
            WORD i = n;
            while (i >= 4) {
                d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3];
                d += 4, s += 4, i -= 4;
            }
            while (i--)
                *d++ = *s++;
        }
}

static void build_list(UWORD *list, UBYTE *buf, int field)
{
    Cop c;
    int p, n;
    cop_init(&c, list, COP_WORDS);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    cop_move(&c, R_BPLCON1, DISP_BPLCON1);
    cop_move(&c, R_BPLCON2, 0x0224);
    /* Colour 0 and the cycling entries are reloaded every frame, as on the map. */
    cop_move(&c, R_BPLCON3, DISP_BPLCON3);
    cop_move(&c, R_COLOR, color0_hi);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_hi[p]);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3 | 0x0200);
    cop_move(&c, R_COLOR, color0_lo);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_lo[p]);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3);
    cop_move(&c, R_BPLCON4, 0x00FF);
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, DISP_DDFSTRT);
    cop_move(&c, R_DDFSTOP, DISP_DDFSTOP);
    cop_move(&c, R_BPL1MOD, DISP_MOD(FS_LINE, FS_PROW));
    cop_move(&c, R_BPL2MOD, DISP_MOD(FS_LINE, FS_PROW));
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, buf + DISP_ROW0(field) * FS_LINE + p * FS_PROW - DISP_FETCH_OFF);
    for (n = 0; n < 8; n++)
        cop_ptr(&c, R_SPRPT + 4 * n, use_pointer && pointer_sprite(n, field) ? pointer_sprite(n, field) : (UWORD *)null_sprite);
    cop_end(&c);
}

/* Colour 0 and the cycling entries the copper lists load, from palette p. */
static void copper_colours(const UBYTE *p)
{
    int i;
    color0_hi = (UWORD)(((p[0] & 0xF0) << 4) | (p[1] & 0xF0) | (p[2] >> 4));
    color0_lo = (UWORD)(((p[0] & 0x0F) << 8) | ((p[1] & 0x0F) << 4) | (p[2] & 0x0F));
    for (i = 1; i <= 17; i++) {
        const UBYTE *c = p + i * 3;
        cycle_hi[i] = (UWORD)(((c[0] & 0xF0) << 4) | (c[1] & 0xF0) | (c[2] >> 4));
        cycle_lo[i] = (UWORD)(((c[0] & 0x0F) << 8) | ((c[1] & 0x0F) << 4) | (c[2] & 0x0F));
    }
}

void fs_fade(int level)
{
    static UBYTE p[768];
    int i;
    if (level < 0)
        level = 0;
    if (level > 256)
        level = 256;
    fade_level = level;
    for (i = 0; i < 768; i++)
        p[i] = (UBYTE)((palette[i] * (UWORD)level) >> 8);
    copper_colours(p);
    display_palette(p);
}

#endif

int fs_fade_level(void) { return fade_level; }

void fs_fade_to(int level, int frames)
{
    int from = fade_level, i;
    for (i = 1; i < frames && fade_level != level; i++) {
        fs_frame();
        fs_fade(from + (level - from) * i / frames);
    }
    fs_frame();
    fs_fade(level);
}

#ifndef H2_RTG
static void show_buffer(int b)
{
    build_list(lists[b][0], chip_mem[b], 0);
    if (DISP_ROWS > 1)
        build_list(lists[b][1], chip_mem[b], 1);
    display_show(lists[b][0], lists[b][1]);
}
#endif

/* ---------------------------------------------------------------- input */

static void push(UBYTE kind, UWORD code, UWORD qual, WORD x, WORD y)
{
    int n = (q_head + 1) % QUEUE;
    if (n == q_tail)
        return;
    queue[q_head].kind = kind;
    queue[q_head].code = code;
    queue[q_head].qual = qual;
    queue[q_head].x = x;
    queue[q_head].y = y;
    q_head = n;
}

BOOL fs_pop(FsInput *in)
{
    if (q_tail == q_head)
        return FALSE;
    *in = queue[q_tail];
    q_tail = (q_tail + 1) % QUEUE;
    return TRUE;
}

void fs_flush_input(void) { q_tail = q_head; }

static void set_mouse(WORD x, WORD y)
{
    mx = x < 0 ? 0 : x > FS_W - 1 ? FS_W - 1 : x;
    my = y < 0 ? 0 : y > FS_H - 1 ? FS_H - 1 : y;
    if (use_pointer)
        pointer_move(mx, my);
}

static void pump(void)
{
    struct Window *w = display_window();
    struct IntuiMessage *m;
    if (!w)
        return;
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        ULONG cls = m->Class;
        UWORD code = m->Code, qual = m->Qualifier;
        WORD x = m->MouseX, y = m->MouseY;
        ReplyMsg((struct Message *)m);
        if (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS)
            set_mouse(x, y);
        if (cls == IDCMP_MOUSEBUTTONS) {
            if (code == SELECTDOWN)
                lmb = TRUE, push(FS_IN_DOWN, 0, qual, mx, my);
            else if (code == SELECTUP)
                lmb = FALSE, push(FS_IN_UP, 0, qual, mx, my);
            else if (code == MENUDOWN)
                rmb = TRUE, push(FS_IN_RIGHT, 0, qual, mx, my);
            else if (code == MENUUP)
                rmb = FALSE, push(FS_IN_RIGHT_UP, 0, qual, mx, my);
        } else if (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX))
            push(FS_IN_KEY, code, qual, mx, my);
    }
}

void fs_set_hook(FsHookFn h, void *user)
{
    hook = h;
    hook_user = user;
}

void fs_set_phase(int p) { phase = p; }
int fs_phase(void) { return phase; }
WORD fs_mouse_x(void) { return mx; }
WORD fs_mouse_y(void) { return my; }
BOOL fs_lmb(void) { return lmb; }
BOOL fs_rmb(void) { return rmb; }
ULONG fs_frames(void) { return display_frames() - frame0; }

int fs_key_char(UWORD code, UWORD qual)
{
    struct InputEvent ie;
    char buf[4];
    if (!KeymapBase)
        return 0;
    memset(&ie, 0, sizeof ie);
    ie.ie_Class = IECLASS_RAWKEY;
    ie.ie_Code = code;
    ie.ie_Qualifier = qual;
    return MapRawKey(&ie, buf, sizeof buf, NULL) == 1 ? (UBYTE)buf[0] : 0;
}

void fs_frame(void)
{
    FsInput in;
    int i;
#ifdef H2_RTG
    /* one screen on the card: what changed goes there now (both lists hold the same) */
    for (i = 0; i < npend[0]; i++)
        write_rect(&pend[0][i]);
    npend[0] = npend[1] = 0;
    display_pointer_show(use_pointer);
    display_pointer_update();
    display_wait_frame();
#else
    for (i = 0; i < npend[back]; i++)
        copy_rect(chip_mem[back], comp.base, &pend[back][i]);
    npend[back] = 0;
    show_buffer(back);
    back ^= 1;
    display_wait_frame();
#endif
    if (strip && ++strip_frames >= 2) { /* its lists are no longer shown */
        FreeMem(strip, strip_size);
        FreeVec(strip_list[0]);
        FreeVec(strip_list[1]);
        strip = NULL;
    }
    pump();
    if (hook) {
        memset(&in, 0, sizeof in);
        if (hook(hook_user, phase, &in) && in.kind != FS_IN_NONE) {
            if (in.kind != FS_IN_KEY)
                set_mouse(in.x, in.y);
            if (in.kind == FS_IN_DOWN)
                lmb = TRUE;
            else if (in.kind == FS_IN_UP)
                lmb = FALSE;
            else if (in.kind == FS_IN_RIGHT)
                rmb = TRUE;
            else if (in.kind == FS_IN_RIGHT_UP)
                rmb = FALSE;
            if (in.kind != FS_IN_MOVE)
                push(in.kind, in.code, in.qual, mx, my);
        }
    }
}

/* ---------------------------------------------------------------- dialogs */

/* Rows of the dialog's place (x, y), bpr canvas bytes per row (RTG: pixels) and h rows: the
 * composite into the canvas (and into save, if any: the canvas' layout), the canvas or save into
 * the composite. */
#ifdef H2_RTG
#define CV_PX(bpr) (bpr)
static void cv_get(UBYTE *save, WORD x, WORD y, UWORD bpr, UWORD h)
{
    UWORD row;
    for (row = 0; row < h; row++) {
        UBYTE *c = comp.base + (ULONG)(y + row) * FS_LINE + x;
        CopyMem(c, dlg.cv.plane[0] + (ULONG)row * dlg.cv.bpr, bpr);
        if (save)
            CopyMem(c, save + (ULONG)row * dlg.cv.bpr, bpr);
    }
}
static void cv_put(const UBYTE *from, WORD x, WORD y, UWORD bpr, UWORD h)
{
    UWORD row;
    for (row = 0; row < h; row++)
        CopyMem((APTR)(from + (ULONG)row * dlg.cv.bpr), comp.base + (ULONG)(y + row) * FS_LINE + x, bpr);
}
#define CV_SAVE_BYTES ((ULONG)dlg.cv.bpr * dlg.cv.h)
#else
#define CV_PX(bpr) ((bpr) * 8)
static void cv_get(UBYTE *save, WORD x, WORD y, UWORD bpr, UWORD h)
{
    UWORD row;
    int p;
    for (row = 0; row < h; row++)
        for (p = 0; p < 8; p++) {
            UBYTE *c = comp.base + (ULONG)(y + row) * FS_LINE + p * FS_PROW + (x >> 3);
            CopyMem(c, dlg.cv.plane[p] + (ULONG)row * dlg.cv.bpr, bpr);
            if (save)
                CopyMem(c, save + ((ULONG)p * dlg.cv.h + row) * dlg.cv.bpr, bpr);
        }
}
/* from: the canvas (NULL) or a save buffer */
static void cv_put(const UBYTE *from, WORD x, WORD y, UWORD bpr, UWORD h)
{
    UWORD row;
    int p;
    for (row = 0; row < h; row++)
        for (p = 0; p < 8; p++)
            CopyMem((APTR)(from ? from + ((ULONG)p * dlg.cv.h + row) * dlg.cv.bpr : dlg.cv.plane[p] + (ULONG)row * dlg.cv.bpr),
                    comp.base + (ULONG)(y + row) * FS_LINE + p * FS_PROW + (x >> 3), bpr);
}
#define CV_SAVE_BYTES ((ULONG)dlg.cv.bpr * dlg.cv.h * 8)
#endif

/* The dialog's rectangle of the composite saved before, put back after (castlescreen.c
 * run_dialog, with the composite as the overlay). */
int fs_dialog(const DlgSpec *spec, int ph)
{
    return fs_dialog_ex(spec, ph, NULL, NULL, NULL);
}

int fs_dialog_ex(const DlgSpec *spec, int ph, void (*picture)(Dialog *d, void *user),
                 int (*input)(Dialog *d, const FsInput *in, void *user), void *user)
{
    FsInput in;
    int result = DLG_NONE, was = phase;
    BOOL held = rmb; /* opened by a right-click that is still held */
    UBYTE *save = NULL;
    UWORD bpr, h;
    WORD x, y;
    if (!dialog_layout(&dlg, spec, FS_H))
        return spec->buttons == DLG_OK ? DLG_BUTTON_OK : DLG_BUTTON_CANCEL;
    x = dlg.x, y = dlg.y, bpr = dlg.cv.bpr, h = dlg.cv.h;
    if (x + CV_PX(bpr) > FS_W)
        bpr = (UWORD)(CV_PX(1) == 1 ? FS_W - x : (FS_W - x) >> 3);
    if (y + h > FS_H)
        h = (UWORD)(FS_H - y);
    save = AllocVec(CV_SAVE_BYTES, MEMF_ANY);
    cv_get(save, x, y, bpr, h);
    dialog_render(&dlg);
    if (picture)
        picture(&dlg, user);
    dlg_open = TRUE;
    phase = ph;
    fs_flush_input();
    for (;;) {
        cv_put(CV_PX(1) == 1 ? dlg.cv.plane[0] : NULL, x, y, bpr, h);
        fs_mark(x, y, (WORD)CV_PX(bpr), (WORD)h);
        if (result != DLG_NONE)
            break;
        fs_frame();
        if (spec->buttons == DLG_NO_BUTTONS && held && !rmb)
            result = DLG_BUTTON_OK; /* the right button let go */
        while (result == DLG_NONE && fs_pop(&in)) {
            int t = input ? input(&dlg, &in, user) : FS_DLG_PASS;
            if (t >= 0) {
                result = t;
                break;
            }
            if (t == FS_DLG_REDRAW) {
                dialog_render(&dlg);
                if (picture)
                    picture(&dlg, user);
                break; /* shown at the top of the loop */
            }
            if (in.kind == FS_IN_DOWN && dialog_hit(&dlg, in.x, in.y) != DLG_NONE) {
                dialog_press(&dlg, dialog_hit(&dlg, in.x, in.y));
                if (picture)
                    picture(&dlg, user);
                break; /* shown at the top of the loop */
            } else if (in.kind == FS_IN_UP && dlg.pressed != DLG_NONE) {
                if (dialog_hit(&dlg, in.x, in.y) == dlg.pressed)
                    result = dlg.pressed;
                else {
                    dialog_press(&dlg, DLG_NONE);
                    if (picture)
                        picture(&dlg, user);
                }
            } else if ((in.kind == FS_IN_UP || in.kind == FS_IN_RIGHT_UP) && spec->buttons == DLG_NO_BUTTONS)
                result = DLG_BUTTON_OK;
            else if (in.kind == FS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == FS_K_RETURN || k == FS_K_ENTER)
                    result = DLG_BUTTON_OK;
                else if (k == FS_K_ESC)
                    result = spec->buttons == DLG_OK ? DLG_BUTTON_OK : DLG_BUTTON_CANCEL;
            }
        }
    }
    /* The screen below comes back. */
    if (save)
        cv_put(save, x, y, bpr, h);
    fs_mark(x, y, (WORD)CV_PX(bpr), (WORD)h);
    FreeVec(save);
    dlg_open = FALSE;
    dialog_free(&dlg);
    phase = was;
    fs_flush_input();
    return result;
}

void fs_message(const DlgSpec *spec)
{
    UWORD bpr, h;
    WORD x, y;
    if (!opened || !dialog_layout(&dlg, spec, FS_H))
        return;
    x = dlg.x, y = dlg.y, bpr = dlg.cv.bpr, h = dlg.cv.h;
    if (x + CV_PX(bpr) > FS_W)
        bpr = (UWORD)(CV_PX(1) == 1 ? FS_W - x : (FS_W - x) >> 3);
    if (y + h > FS_H)
        h = (UWORD)(FS_H - y);
    cv_get(NULL, x, y, bpr, h);
    dialog_render(&dlg);
    cv_put(CV_PX(1) == 1 ? dlg.cv.plane[0] : NULL, x, y, bpr, h);
    dialog_free(&dlg);
    fs_mark(x, y, (WORD)CV_PX(bpr), (WORD)h);
    /* into both buffers: shown now and after the next swap */
    {
        FsHookFn hk = hook;
        hook = NULL;
        fs_frame();
        fs_frame();
        hook = hk;
    }
}

BOOL fs_is_open(void) { return opened; }

void fs_set_pointer(BOOL on)
{
    use_pointer = on;
#ifdef H2_RTG
    display_pointer_show(on);
#endif
}
BOOL fs_pointer(void) { return use_pointer; }

#ifdef H2_RTG
void fs_present_rows(WORD y0, WORD h)
{
    static const FsRect all = { 0, 0, FS_W, FS_H };
    FsRect r = all;
    if (y0 < 0 || h <= 0 || y0 + h > FS_H)
        return;
    display_blank();
    r.y0 = y0, r.y1 = (WORD)(y0 + h);
    write_rect(&r);
}

void fs_present(void)
{
    static const FsRect all = { 0, 0, FS_W, FS_H };
    write_rect(&all);
    npend[0] = npend[1] = 0;
}
#else
/* Rows y0 .. y0 + h of the composite shown at once, the rest of the screen black: a small
 * chip buffer and a copper list that turns the planes on for those lines only (a loading
 * picture before display_open costs tens of KB of chip writes, not two screens). */
void fs_present_rows(WORD y0, WORD h)
{
    int f, p, n;
    if (strip || y0 < 0 || h <= 0 || y0 + h > FS_H)
        return;
    strip_size = (ULONG)FS_LINE * h + 16;
    if (!(strip = AllocMem(strip_size, MEMF_CHIP | MEMF_REVERSE)))
        return;
    strip_list[0] = AllocVec(COP_WORDS * 2, MEMF_CHIP);
    strip_list[1] = AllocVec(COP_WORDS * 2, MEMF_CHIP);
    if (!strip_list[0] || !strip_list[1]) {
        FreeVec(strip_list[0]), FreeVec(strip_list[1]);
        FreeMem(strip, strip_size);
        strip = NULL;
        return;
    }
    CopyMemQuick(comp.base + (ULONG)y0 * FS_LINE, strip, (ULONG)FS_LINE * h);
    for (f = 0; f < 2; f++) {
        Cop c;
        /* this field's first line in the strip: frame row 2 L + f >= y0 (DblPAL: L >= y0) */
        WORD l0 = (WORD)DISP_LINE_AT(y0, f), l1 = (WORD)DISP_LINE_AT(y0 + h, f);
        /* The vertical display window does it: no bitplane fetch outside it, the border
         * (colour 0) instead; nothing changes in the middle of the frame. */
        UWORD diw[3];
        display_diw((UWORD)(DISP_FIRST_LINE + l0), (UWORD)(DISP_FIRST_LINE + l1), &diw[0], &diw[1], &diw[2]);
        cop_init(&c, strip_list[f], COP_WORDS);
        cop_move(&c, R_FMODE, 0x000F);
        cop_move(&c, R_BPLCON0, DISP_BPLCON0);
        cop_move(&c, R_BPLCON1, DISP_BPLCON1);
        cop_move(&c, R_BPLCON2, 0x0224);
        cop_move(&c, R_BPLCON3, DISP_BPLCON3);
        cop_move(&c, R_COLOR, color0_hi);
        cop_move(&c, R_BPLCON3, DISP_BPLCON3 | 0x0200);
        cop_move(&c, R_COLOR, color0_lo);
        cop_move(&c, R_BPLCON3, DISP_BPLCON3);
        cop_move(&c, R_BPLCON4, 0x00FF);
        cop_move(&c, R_DIWSTRT, diw[0]);
        cop_move(&c, R_DIWSTOP, diw[1]);
        cop_move(&c, R_DIWHIGH, diw[2]);
        cop_move(&c, R_DDFSTRT, DISP_DDFSTRT);
        cop_move(&c, R_DDFSTOP, DISP_DDFSTOP);
        cop_move(&c, R_BPL1MOD, DISP_MOD(FS_LINE, FS_PROW));
        cop_move(&c, R_BPL2MOD, DISP_MOD(FS_LINE, FS_PROW));
        for (p = 0; p < 8; p++)
            cop_ptr(&c, R_BPLPT + 4 * p, strip + (ULONG)(DISP_ROWS * l0 + DISP_ROW0(f) - y0) * FS_LINE + p * FS_PROW - DISP_FETCH_OFF);
        for (n = 0; n < 8; n++)
            cop_ptr(&c, R_SPRPT + 4 * n, (UWORD *)null_sprite);
        cop_end(&c);
    }
    strip_frames = 0;
    display_show(strip_list[0], strip_list[1]);
}

void fs_present(void)
{
    copy_rect(chip_mem[0], comp.base, &(FsRect){ 0, 0, FS_W, FS_H });
    copy_rect(chip_mem[1], comp.base, &(FsRect){ 0, 0, FS_W, FS_H });
    npend[0] = npend[1] = 0;
    build_list(lists[0][0], chip_mem[0], 0);
    if (DISP_ROWS > 1)
        build_list(lists[0][1], chip_mem[0], 1);
    display_show(lists[0][0], lists[0][1]);
    back = 1;
}
#endif

const Dialog *fs_dialog_open(void) { return dlg_open ? &dlg : NULL; }

BOOL fs_dialog_button_pos(int b, WORD *x, WORD *y)
{
    if (!dlg_open || b < 0 || b >= dlg.nbuttons)
        return FALSE;
    *x = (WORD)(dlg.x + dlg.button_x[b] + dlg.button_w / 2);
    *y = (WORD)(dlg.y + dlg.button_y + dlg.button_h / 2);
    return TRUE;
}

/* ---------------------------------------------------------------- open / close */

BOOL fs_chip_ok(void)
{
#ifdef H2_RTG
    return TRUE; /* no chip RAM: the screen is on the card */
#endif
    return AvailMem(MEMF_CHIP | MEMF_LARGEST) >= BUF_BYTES + 16 && AvailMem(MEMF_CHIP) >= NEED_CHIP + 4096;
}

static void release(void)
{
    int b, k;
    for (b = 0; b < 2; b++) {
        if (chip_mem[b])
            FreeMem(chip_mem[b], BUF_BYTES + 16);
        chip_mem[b] = NULL;
        for (k = 0; k < 2; k++) {
            FreeVec(lists[b][k]);
            lists[b][k] = NULL;
        }
    }
    if (null_sprite)
        FreeMem(null_sprite, 64);
    null_sprite = NULL;
    if (strip) {
        FreeMem(strip, strip_size);
        FreeVec(strip_list[0]);
        FreeVec(strip_list[1]);
        strip = NULL;
    }
    surf_free(&comp);
    surf_free(&back_surf);
    banks_free();
    if (KeymapBase)
        CloseLibrary(KeymapBase);
    KeymapBase = NULL;
    opened = FALSE;
}

BOOL fs_open(const char *dir, const UBYTE *pal_rgb, BOOL pointer)
{
    int b, k;
    if (opened)
        return TRUE;
    data_dir = dir;
    use_pointer = pointer;
#ifdef H2_RTG
    display_pointer_show(pointer);
    display_claim();
#endif
    npend[0] = npend[1] = 0;
    q_head = q_tail = 0;
    lmb = rmb = FALSE;
    hook = NULL;
    phase = 0;
    if (!fs_chip_ok())
        return FALSE;
#ifdef H2_RTG
    (void)b, (void)k;
    if (!surf_alloc(&comp) || !surf_alloc(&back_surf))
        goto fail;
#else
    for (b = 0; b < 2; b++) {
        /* AllocMem: the 64-bit fetch needs 8-byte aligned bitplanes. From the top of chip
         * RAM: the small allocations made while the screen is up (effects, modules) go to the
         * bottom, so the buffers' room is in one piece again when they are freed. */
        if (!(chip_mem[b] = AllocMem(BUF_BYTES + 16, MEMF_CHIP | MEMF_REVERSE))) /* no clearing: 0.2 s of chip writes */
            goto fail;
        for (k = 0; k < 2; k++)
            if (!(lists[b][k] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                goto fail;
    }
    if (!(null_sprite = AllocMem(64, MEMF_CHIP | MEMF_CLEAR)) || !surf_alloc(&comp) || !surf_alloc(&back_surf))
        goto fail;
#endif
    KeymapBase = OpenLibrary("keymap.library", 37);
    opened = TRUE;
    CopyMem((APTR)pal_rgb, palette, 768);
#ifndef H2_RTG
    copper_colours(palette);
#endif
    fade_level = 256;
    display_palette(palette);
    back = 0;
    /* What is shown stays until the first frame: the screens draw everything at once (and mark
     * it), so neither buffer is shown before it has been filled. */
    {
        struct Window *w = display_window();
        if (w)
            mx = w->MouseX, my = w->MouseY;
        set_mouse(mx, my);
        frame0 = display_frames();
        if (w) /* else display_open is still to come (fs_present) */
            display_wait_frame();
    }
    return TRUE;
fail:
    Printf("menu: not enough memory for the screen (chip %ld KB free, %ld KB needed)\n", AvailMem(MEMF_CHIP) / 1024,
           NEED_CHIP / 1024);
    release();
    return FALSE;
}

static void show_blank(void)
{
#ifdef H2_RTG
    display_blank();
    return;
#endif
    if (!blank_mem && (blank_mem = AllocMem(256, MEMF_CHIP | MEMF_CLEAR))) {
        Cop c;
        int n;
        UWORD *null_spr = blank_mem + 112;
        cop_init(&c, blank_mem, 104);
        cop_move(&c, R_FMODE, 0x000F);
        cop_move(&c, R_BPLCON0, 0x0200);
        cop_move(&c, R_BPLCON3, 0x0C00);
        cop_move(&c, R_COLOR, 0x0000);
        for (n = 0; n < 8; n++)
            cop_ptr(&c, R_SPRPT + 4 * n, null_spr);
        cop_end(&c);
    }
    display_show(blank_mem, blank_mem);
}

void fs_close(void (*restore)(void *user), void *user)
{
    int t;
    if (!opened)
        return;
    /* a blank display, the screen's memory freed, then the caller's display (the adventure map
     * takes back the memory it lent the screen) */
    show_blank();
    display_wait_frame();
    display_wait_frame();
    display_wait_frame();
    /* the buttons up, the port drained */
    for (t = 0; t < 100 && lmb; t++) {
        display_wait_frame();
        pump();
    }
    pump();
    q_head = q_tail = 0;
    hook = NULL;
    release();
    if (restore)
        restore(user);
}

void fs_free(void)
{
    if (blank_mem)
        FreeMem(blank_mem, 256);
    blank_mem = NULL;
}
