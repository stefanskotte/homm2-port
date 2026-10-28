/* The castle screen (see castlescreen.h). Ported from fheroes2 (GPL-2.0-or-later):
 * castle/castle_dialog.cpp (Castle::OpenDialog: layout, status texts, building clicks,
 * RedrawIcons), castle/castle_building.cpp (redrawCastleBuildings and its special cases),
 * gui/ui_castle.cpp (drawResourcePanel, drawCastleName), army/army_bar.cpp and
 * gui/ui_monster.cpp (the army bars), castle/castle_town.cpp (_openConstructionDialog),
 * castle/buildinginfo.cpp (BuildingInfo::Redraw / DialogBuyBuilding /
 * GetConditionDescription), castle/castle.cpp (DrawImageCastle, RecruitMonster),
 * dialog/dialog_recruit.cpp (Dialog::RecruitMonster), castle/castle_town.cpp (DialogBuyHero,
 * the heroes for hire), castle/castle_mageguild.cpp and gui/ui_mage_guild.cpp (the mage guild,
 * SpellsInOneRow), gui/ui_dialog.cpp (SpellDialogElement, AnimationDialogElement),
 * castle/castle_tavern.cpp, dialog/dialog_marketplace.cpp (TradeWindowGUI, Dialog::Marketplace),
 * dialog/dialog_buyboat.cpp and castle/castle_well.cpp (_openWell, _wellRedrawBackground). */
#include <hardware/custom.h>
#include "blit.h"
#include "blitq.h"
#define CUSTOM_CS ((volatile struct Custom *)0xdff000)
#include "cpumerge.h"
#include "profile.h"
#include "castlescreen.h"

#include <devices/inputevent.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdarg.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/action.h"
#include "../game/battle.h"
#include "../game/ground.h"
#include "../game/mageguild.h"
#include "../game/monster.h"
#include "../game/objinfo.h"
#include "../game/tilestate.h"
#include "../game/townrules.h"
#include "assets.h"
#include "audio.h"
#include "castleinfo.h"
#include "chunky.h"
#include "dialog.h"
#include "display.h"
#include "fpsmeter.h"
#include "fscreen.h"
#include "heroscreen.h"
#include "pointer.h"
#include "recruitdlg.h"
#include "text.h"

#define SCR_W 640
#define SCR_H 480
#define PROW FS_PROW          /* bytes per plane row: the 704 pixels the display fetches (RTG: 640 chunky) */
#define LINE (8 * PROW)
#define BUF_BYTES ((ULONG)LINE * SCR_H)
#define PAD 32                /* guard bytes: edge longwords are read and written back */
#define COP_WORDS 160
#define NEED_CHIP (2 * (BUF_BYTES + 16) + 4 * COP_WORDS * 2 + 64)
#define TOWN_H 256            /* the town picture; the bottom bar below */
#define BOT_Y 256
#define BOT_H (SCR_H - BOT_Y)
#define BAR_Y 461             /* the status bar (SMALLBAR) */
#define MAX_RECTS 48
#define MAX_ANIM 40
#define MAX_BANKS 112
#define MAX_OVERLAYS 3
#define FRAME_MS 40           /* 25 fps: two vertical blanks per frame */
#define ANIM_VBL 10           /* CASTLE_AROUND_DELAY: 200 ms */
#define QUEUE 32

/* raw key codes */
#define K_ENTER 0x43
#define K_RETURN 0x44
#define K_ESC 0x45
#define K_UP 0x4C
#define K_DOWN 0x4D

/* the bottom bar (castle_dialog.cpp) */
#define SIGN_X 5
#define SIGN1_Y 262
#define SIGN2_Y 361
#define BAR_X 112
#define SLOT_W 82
#define SLOT_H 93
#define SLOT_STEP (SLOT_W + 6)
#define RES_X 552
#define RES_Y 262
#define RES_W 82
#define RES_H 192
#define EXIT_X 553
#define EXIT_Y 428
#define EXIT_W 80
#define EXIT_H 25

typedef struct {
    WORD x0, y0, x1, y1; /* half open */
} BRect;

/* An interleaved bitmap in fast RAM (fscreen.h's): row y of plane p at base + y * 8 * prow + p * prow. */
typedef FsSurf Surf;

typedef struct {
    char name[10];
    ULONG key[3];     /* the name, zero padded (bk's lookup) */
    UBYTE *file;
    ULONG len;
    UWORD n;
    SpriteRec *img;
    BOOL tried;
    UWORD visit;      /* the visit that used it last: banks are kept for the next visit */
} Bank;

/* ---------------------------------------------------------------- state */

static CastleScreenCtx *ctx;
static World *wd;
static Castle *cs;
static Kingdom *kg;
static int race, guest;
static UBYTE palette[768];

static UBYTE *chip_mem[2];
/* The hidden buffer catches up with the one on screen by the blitter (blitq.h), while the
 * CPU goes on; anything that writes or frees the chip buffers waits for it first. */
static void copy_blit_done(void) { bq_wait(); }
static UWORD *lists[2][2];
static UBYTE *null_sprite;
static UWORD *blank_mem;
static Surf comp, bot;
static AGA_ONLY int back;
static ULONG shown_at;
static BOOL showing;
/* The copper list pair in use and what each was built from (the battle screen's scheme): a
 * frame with nothing new shows the same buffer, with new lists if only the colours changed. */
static int lp;
static ULONG cop_sig[2];
static ULONG frame_at;
/* Rectangles composed some other way (an overlay's background put back): to the chip
 * buffers only. */
static BRect fresh[MAX_RECTS];
static int nfresh;
static UWORD cycle_hi[18], cycle_lo[18], color0_hi, color0_lo;
static ULONG cycle_step, cycle_vbl;

static Bank banks[MAX_BANKS];
static int nbanks;

static AGA_ONLY BRect dirty[MAX_RECTS], pend[2][MAX_RECTS];
static int ndirty, npend[2];

static struct {
    BOOL on;
    UBYTE *plane[8];
    UWORD bpr;
    BRect r;
    UBYTE *save;  /* the composite under it when it came (interleaved rows of r), NULL: none */
    BOOL stale;   /* what is under it changed since: composed afresh when it goes */
} ov[MAX_OVERLAYS];

static BRect anim_rect[MAX_ANIM];
static int nanim;
static ULONG anim_f, anim_vbl;
static UWORD anim_period; /* ctx->anim_vbl: vertical blanks per animation frame, 0 none */
static BOOL frozen;

static char status_text[96];
static BOOL exit_down;
static int sel_bar = -1, sel_slot = -1; /* selected troop: bar 0 garrison, 1 hero */

/* input */
static CsInput queue[QUEUE];
static int q_head, q_tail;
static WORD mx = 320, my = 240;
static BOOL lmb;
static int phase;
static BOOL quit;

/* statistics */
static ULONG st_frames, st_late, st_us, st_worst;
static ULONG fast_low;

static const BRect screen_rect = { 0, 0, SCR_W, SCR_H };
static const BRect town_rect = { 0, 0, SCR_W, TOWN_H };

/* ---------------------------------------------------------------- small helpers */

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static void note_fast(void)
{
    ULONG a = AvailMem(MEMF_FAST);
    if (a < fast_low)
        fast_low = a;
}

/* a small sprintf for %s and %ld (LONG / ULONG arguments) */
static void fmt(char *out, int n, const char *f, ...)
{
    va_list ap;
    int o = 0;
    va_start(ap, f);
    while (*f && o < n - 1) {
        if (f[0] == '%' && f[1] == 's') {
            const char *s = (const char *)va_arg(ap, ULONG);
            while (*s && o < n - 1)
                out[o++] = *s++;
            f += 2;
        } else if (f[0] == '%' && f[1] == 'l' && f[2] == 'd') {
            char num[12];
            int k = 0;
            LONG v = (LONG)va_arg(ap, ULONG);
            ULONG u = v < 0 ? (ULONG)-v : (ULONG)v;
            do
                num[k++] = (char)('0' + u % 10);
            while ((u /= 10) && k < 11);
            if (v < 0 && o < n - 1)
                out[o++] = '-';
            while (k && o < n - 1)
                out[o++] = num[--k];
            f += 3;
        } else
            out[o++] = *f++;
    }
    va_end(ap);
    out[o] = 0;
}

static void lower_into(char *d, const char *s, int n)
{
    int i;
    for (i = 0; s[i] && i < n - 1; i++)
        d[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    d[i] = 0;
}

static BOOL built(ULONG b) { return (cs->buildings & b) != 0; }

/* ---------------------------------------------------------------- rectangles */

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

static BOOL rect_and(BRect *a, const BRect *b)
{
    if (b->x0 > a->x0) a->x0 = b->x0;
    if (b->y0 > a->y0) a->y0 = b->y0;
    if (b->x1 < a->x1) a->x1 = b->x1;
    if (b->y1 < a->y1) a->y1 = b->y1;
    return a->x0 < a->x1 && a->y0 < a->y1;
}

/* Clamp to the screen and align horizontally to 32 pixels (longword copies). */
static BOOL rect_fix(BRect *r)
{
    if (r->x0 < 0) r->x0 = 0;
    if (r->y0 < 0) r->y0 = 0;
    if (r->x1 > SCR_W) r->x1 = SCR_W;
    if (r->y1 > SCR_H) r->y1 = SCR_H;
    r->x0 &= ~31;
    r->x1 = (WORD)((r->x1 + 31) & ~31);
    return r->x0 < r->x1 && r->y0 < r->y1;
}

static void add_rect(BRect *list, int *n, BRect r)
{
    int i;
    if (!rect_fix(&r))
        return;
    for (;;) {
        BOOL merged = FALSE;
        for (i = 0; i < *n; i++)
            if (rect_hit(&list[i], &r) ||
                (list[i].x0 <= r.x1 && r.x0 <= list[i].x1 && list[i].y0 <= r.y1 + 8 && r.y0 <= list[i].y1 + 8)) {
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

/* Something under the overlays changed in r: their saved backgrounds there are stale. */
static void ov_touch(const BRect *r, int above)
{
    int i;
    for (i = 0; i < MAX_OVERLAYS; i++)
        if (ov[i].on && ov[i].save && i != above && rect_hit(&ov[i].r, r))
            ov[i].stale = TRUE;
}

/* r is to be composed again (the town, the bottom bar: under the overlays). */
static void dirty_rect(BRect r)
{
    ov_touch(&r, -1);
    add_rect(dirty, &ndirty, r);
}

static void mark(WORD x, WORD y, WORD w, WORD h)
{
    BRect r;
    r.x0 = x, r.y0 = y, r.x1 = (WORD)(x + w), r.y1 = (WORD)(y + h);
    dirty_rect(r);
}

/* ---------------------------------------------------------------- surfaces */

/* prow 0: the width rounded up to 32 pixels */
/* prow 0: rows of w pixels (cleared); else rows of prow bytes, not cleared (the composite:
 * composed whole before it is shown), only the bytes past w in each row zeroed. */
static BOOL surf_alloc_prow(Surf *s, UWORD w, UWORD h, UWORD prow)
{
    s->prow = prow ? prow : (UWORD)(((w + 31) & ~31) / 8);
    s->w = w;
    s->h = h;
    s->mem = AllocVec((ULONG)s->prow * 8 * h + 2 * PAD, prow ? MEMF_ANY : MEMF_ANY | MEMF_CLEAR);
#ifdef H2_RTG
    if (s->mem && prow) { /* chunky rows of prow * 8 bytes: the bytes past w zeroed, and the guards */
        UWORD r;
        memset(s->mem, 0, PAD);
        memset(s->mem + PAD + (ULONG)s->prow * 8 * h, 0, PAD);
        for (r = 0; r < h && (UWORD)(s->prow * 8) > w; r++)
            memset(s->mem + PAD + (ULONG)r * s->prow * 8 + w, 0, (ULONG)(s->prow * 8 - w));
    }
#else
    if (s->mem && prow) {
        UWORD r, n = (UWORD)(h * 8), wb = (UWORD)(w >> 3);
        UBYTE *t = s->mem + PAD + wb;
        memset(s->mem, 0, PAD);
        memset(s->mem + PAD + (ULONG)s->prow * n, 0, PAD);
        if (!((prow - wb) & 3))
            for (r = 0; r < n; r++, t += prow) {
                UWORD k;
                for (k = 0; k < prow - wb; k += 4)
                    *(ULONG *)(t + k) = 0;
            }
        else
            for (r = 0; r < n; r++, t += prow)
                memset(t, 0, (ULONG)(prow - wb));
    }
#endif
    s->base = s->mem ? s->mem + PAD : NULL;
    note_fast();
    return s->mem != NULL;
}

static BOOL surf_alloc(Surf *s, UWORD w, UWORD h) { return surf_alloc_prow(s, w, h, 0); }

static void surf_free(Surf *s)
{
    FreeVec(s->mem);
    s->mem = s->base = NULL;
}

static void surf_planes(const Surf *s, UBYTE *pl[8])
{
    int p;
    for (p = 0; p < 8; p++)
#ifdef H2_RTG
        pl[p] = s->base; /* chunky: text.c and the rectangles use pl[0] */
#else
        pl[p] = s->base + p * s->prow;
#endif
}

static UWORD surf_bpr(const Surf *s) { return (UWORD)(s->prow * 8); }

/* A dialog.h Canvas view of a surface (for canvas_sprite and the global banks). */
static void surf_canvas(const Surf *s, Canvas *cv)
{
    surf_planes(s, cv->plane);
    cv->w = s->w;
    cv->h = s->h;
    cv->bpr = surf_bpr(s);
    cv->mem = NULL;
}

/* ---------------------------------------------------------------- banks */

static void bank_free(Bank *b)
{
    FreeVec(b->img);
    file_put(b->file);
    memset(b, 0, sizeof *b);
}

/* The H2OB bank <name>.obj, loaded on first use; NULL if it is missing. */
static UWORD visit_no; /* castlescreen_run's */

/* name's first 12 bytes, zero padded, as 3 longwords: FALSE if it is longer */
__attribute__((optimize("no-tree-loop-distribute-patterns")))
static BOOL name_key(const char *name, ULONG k[3])
{
    union {
        char c[12];
        ULONG l[3];
    } u;
    int i;
    for (i = 0; i < 12 && name[i]; i++)
        u.c[i] = name[i];
    if (i == 12)
        return FALSE;
    for (; i < 12; i++)
        u.c[i] = 0;
    k[0] = u.l[0], k[1] = u.l[1], k[2] = u.l[2];
    return TRUE;
}

static Bank *bk(const char *name)
{
    int i;
    Bank *b;
    char fn[20];
    UBYTE *blob;
    ULONG k[3];
    if (name_key(name, k)) { /* the stored names are at most 9 characters: a longer one never matches */
        for (i = 0; i < nbanks; i++)
            if (banks[i].key[0] == k[0] && banks[i].key[1] == k[1] && banks[i].key[2] == k[2]) {
                banks[i].visit = visit_no;
                return banks[i].file ? &banks[i] : NULL;
            }
    } else
        for (i = 0; i < nbanks; i++)
            if (!strcmp(banks[i].name, name)) {
                banks[i].visit = visit_no;
                return banks[i].file ? &banks[i] : NULL;
            }
    if (nbanks == MAX_BANKS)
        return NULL;
    b = &banks[nbanks++];
    memset(b, 0, sizeof *b);
    b->visit = visit_no;
    strncpy(b->name, name, sizeof b->name - 1);
    name_key(b->name, b->key);
    b->tried = TRUE;
    strcpy(fn, name);
    strcat(fn, ".obj");
    if (!(b->file = file_get(ctx->dir, fn, &b->len)))
        return NULL;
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
    note_fast();
    return b;
bad:
    Printf("castle: %s is not an H2OB bank\n", (ULONG)fn);
    file_put(b->file);
    b->file = NULL;
    return NULL;
}

static const SpriteRec *spr(const char *bank, unsigned index)
{
    Bank *b = bk(bank);
    if (!b || index >= b->n || !b->img[index].w)
        return NULL;
    return &b->img[index];
}

/* Free a bank that is no longer needed (the build menu's, the recruit dialog's). */
static void bank_drop(const char *name)
{
    int i;
    for (i = 0; i < nbanks; i++)
        if (!strcmp(banks[i].name, name)) {
            bank_free(&banks[i]);
            banks[i] = banks[--nbanks];
            return;
        }
}

/* The bottom bar's STRIP as it is drawn on a fresh (zero) bar, kept with the banks: an
 * opening copies it instead of drawing it (the bar is not cleared then, the copy covers it all). */
static UBYTE *strip_pix;
static BOOL bot_fresh; /* bot is all zero: just allocated */
#define BOT_BYTES ((ULONG)bot.prow * 8 * BOT_H)

static void banks_free(void)
{
    int i;
    FreeVec(strip_pix);
    strip_pix = NULL;
    for (i = 0; i < nbanks; i++)
        bank_free(&banks[i]);
    nbanks = 0;
}

/* At the end of a visit: the banks this visit did not use go (another town's), the others
 * stay for the next visit, unless fast RAM runs short. Loading them costs most of an opening
 * (a few hundred ms on the 68030/25, more from a real hard disk). */
#define KEEP_BANKS_FAST (3UL << 20)
static void banks_trim(void)
{
    int i;
    if (AvailMem(MEMF_FAST) < KEEP_BANKS_FAST) {
        banks_free();
        return;
    }
    for (i = 0; i < nbanks;)
        if (banks[i].visit != visit_no) {
            bank_free(&banks[i]);
            banks[i] = banks[--nbanks];
        } else
            i++;
}

void castlescreen_flush(void)
{
    banks_free();
}

/* ---------------------------------------------------------------- drawing into a surface */

/* Sprite r with its top left at (x, y) of s, clipped to c (x0, x1 multiples of 16, inside
 * s). Image through its mask, shadow pixels darkened (plane 7 set). Each source word covers
 * two destination words, written as one longword at a word address (battlegfx.c put_img). */
/* 32 bits of a bit row of n bytes from bit off (any value; outside the row reads as 0). */
static inline ULONG win32(const UBYTE *row, LONG n, LONG off)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3), k;
    UWORD sh = (UWORD)(off - b * 8);
    ULONG hi = 0, lo;
    if (b >= 0 && b + 4 < n) /* inside: one (misaligned) longword and a byte */
        return (*(const ULONG *)(row + b) << sh) | ((ULONG)row[b + 4] >> (8 - sh));
    for (k = 0; k < 4; k++, b++)
        hi = (hi << 8) | (b >= 0 && b < n ? row[b] : 0);
    if (!sh)
        return hi;
    lo = b >= 0 && b < n ? row[b] : 0;
    return (hi << sh) | (lo >> (8 - sh));
}


/* Is sr one of the banks' sprites (its data in a bank's file)? */
static AGA_ONLY BOOL bank_sprite(const SpriteRec *sr)
{
    int i;
    for (i = 0; i < nbanks; i++)
        if (banks[i].img && sr >= banks[i].img && sr < banks[i].img + banks[i].n)
            return TRUE;
    return FALSE;
}

/* Draw sr's image through its mask, then its shadow (plane 7 set), at (x, y) clipped to c:
 * per destination longword, each touched once (8 planes read, merged, written). */
#ifdef H2_RTG
static void put_img(const Surf *s, const SpriteRec *sr, WORD x, WORD y, const BRect *c)
{
    Chunky k;
    k.base = s->base, k.pitch = (ULONG)s->prow * 8, k.w = (WORD)s->w, k.h = (WORD)s->h;
    ck_sprite(&k, (const CkClip *)c, sr, x, y, sr && sr->flip);
}
#else
static void put_img(const Surf *s, const SpriteRec *sr, WORD x, WORD y, const BRect *c)
{
    const UBYTE *img, *mask, *shadow;
    UWORD srow;
    ULONG line, pl;
    WORD r0 = 0, r1, px0, px1, j0, j1, j, r, ja, jb;
    ULONG em0, em1;
    LONG off0;
    if (!sr || !sr->w)
        return;
    img = sr->img != NO_DATA ? sr->fast + sr->img : NULL;
    mask = sr->img != NO_DATA ? sr->fast + sr->mask : NULL;
    shadow = sr->shadow != NO_DATA ? sr->fast + sr->shadow : NULL;
    srow = sr->srow;
    line = (ULONG)s->prow * 8;
    pl = s->prow / 4; /* longwords from one plane row to the next */
    r1 = (WORD)sr->h;
    if (y < c->y0)
        r0 = (WORD)(c->y0 - y);
    if (y + r1 > c->y1)
        r1 = (WORD)(c->y1 - y);
    px0 = x > c->x0 ? x : c->x0;
    px1 = x + (WORD)(srow * 8) < c->x1 ? (WORD)(x + srow * 8) : c->x1; /* the whole source row */
    if (r0 >= r1 || px0 >= px1)
        return;
    j0 = (WORD)(px0 >> 5), j1 = (WORD)((px1 - 1) >> 5);
    em0 = 0xFFFFFFFFUL >> (px0 & 31);
    em1 = 0xFFFFFFFFUL << (31 - ((px1 - 1) & 31));
    if (j0 == j1)
        em0 &= em1;
    off0 = (LONG)j0 * 32 - x;
    if (bank_sprite(sr)) {
        /* A bank's sprite: all of it by merge_run3, straight from the bank (the left edge, the
         * middle, the right edge in one pass). It reads up to 4 bytes before and after a row: inside
         * the bank's file (its header before the data, load_data's 4 spare bytes after); the
         * bits from outside the row are masked off by the edge masks. */
        LONG b = off0 >= 0 ? off0 >> 3 : -((7 - off0) >> 3);
        MergeRun3 m3;
        m3.r.dest = (ULONG *)(s->base + (LONG)(y + r0) * (LONG)line) + j0;
        m3.r.dstep = (LONG)pl * 4;
        m3.r.img = img ? img + (LONG)r0 * srow * 8 + b : NULL;
        m3.r.mask = img ? mask + (LONG)r0 * srow + b : NULL;
        m3.r.shadow = shadow ? shadow + (LONG)r0 * srow + b : NULL;
        m3.r.sstep = srow;
        m3.r.n = (UWORD)(j1 - j0 + 1);
        m3.r.sh = (UWORD)(off0 - b * 8);
        m3.r.emask = em0;
        m3.elast = em1;
        m3.r.rows = (UWORD)(r1 - r0);
        m3.r.dnext = (LONG)line;
        m3.r.mnext = srow;
        m3.r.inext = (LONG)srow * 8;
        merge_run3(&m3);
        return;
    }
    /* The columns between the edges whose 5 source bytes lie inside the row go to merge_run. */
    {
        LONG a = (LONG)x + 31, bnd = (LONG)x + 8L * (srow - 4) - 1;
        ja = (WORD)(a >= 0 ? a / 32 : -((-a + 31) / 32)); /* first j with 32 j >= x */
        jb = (WORD)(bnd >= 0 ? bnd / 32 : -((-bnd + 31) / 32)); /* last j with 32 j - x < 8 (srow - 4) */
        if (ja <= j0)
            ja = (WORD)(j0 + 1);
        if (jb >= j1)
            jb = (WORD)(j1 - 1);
    }
    if (ja <= jb) {
        MergeRun mr;
        LONG off = off0 + 32L * (ja - j0), b = off >> 3;
        mr.dest = (ULONG *)(s->base + (LONG)(y + r0) * (LONG)line) + ja;
        mr.dstep = (LONG)pl * 4;
        mr.mask = mask ? mask + (ULONG)r0 * srow + b : NULL;
        mr.img = img ? img + (ULONG)r0 * srow * 8 + b : NULL;
        mr.shadow = shadow ? shadow + (ULONG)r0 * srow + b : NULL;
        mr.sstep = srow;
        mr.n = (UWORD)(jb - ja + 1);
        mr.sh = (UWORD)(off & 7);
        mr.emask = 0xFFFFFFFFUL;
        mr.rows = (UWORD)(r1 - r0);
        mr.dnext = (LONG)line;
        mr.mnext = srow;
        mr.inext = (LONG)srow * 8;
        merge_run(&mr);
    }
    for (r = r0; r < r1; r++) {
        ULONG *dl = (ULONG *)(s->base + (LONG)(y + r) * (LONG)line) + j0;
        const UBYTE *mrow = mask ? mask + (ULONG)r * srow : NULL, *irow = img ? img + (ULONG)r * srow * 8 : NULL;
        const UBYTE *srw = shadow ? shadow + (ULONG)r * srow : NULL;
        LONG off = off0;
        for (j = j0; j <= j1; j++, off += 32, dl++) {
            ULONG em = j == j0 ? em0 : j == j1 ? em1 : 0xFFFFFFFFUL;
            if (j == ja && ja <= jb) { /* merge_run's (all rows at once, below) */
                off += 32L * (jb - ja), dl += jb - ja, j = jb;
                continue;
            }
            if (mrow) {
                ULONG m = win32(mrow, srow, off) & em;
                if (m) {
                    ULONG nm = ~m, *d = dl;
                    const UBYTE *ip = irow;
                    int p;
                    for (p = 0; p < 8; p++, d += pl, ip += srow)
                        *d = (*d & nm) | (win32(ip, srow, off) & m);
                }
            }
            if (srw) {
                ULONG v = win32(srw, srow, off) & em;
                if (v)
                    dl[7 * pl] |= v;
            }
        }
    }
}


#endif

static BRect surf_rect(const Surf *s)
{
    BRect r;
    r.x0 = 0, r.y0 = 0, r.x1 = (WORD)(s->w & ~15), r.y1 = (WORD)s->h;
    return r;
}

/* Bank image at (x, y) (its top left), clipped to the surface. */
static void draw(const Surf *s, const char *bank, unsigned index, WORD x, WORD y)
{
    BRect c = surf_rect(s);
    put_img(s, spr(bank, index), x, y, &c);
}

/* Always clipped to the surface's width: text.c converts whole clip rows, and in an
 * interleaved surface the bytes past a plane row are the next plane's. */
static void text(const Surf *s, WORD x, WORD y, const char *t, int font, int colour)
{
    UBYTE *pl[8];
    TextClip tc;
    surf_planes(s, pl);
    tc.x0 = 0, tc.y0 = 0, tc.x1 = (WORD)s->w, tc.y1 = (WORD)s->h;
    text_draw_clip(pl, surf_bpr(s), &tc, x, y, t, font, colour);
}

static void text_centre(const Surf *s, WORD cx, WORD y, const char *t, int font, int colour)
{
    text(s, (WORD)(cx - (WORD)text_width(t, font) / 2), y, t, font, colour);
}

/* rect_fill's fill (the same clipping), the middle of each plane row by longwords */
/* no memset calls for the short rows (gcc turns the loop into one per row) */
__attribute__((optimize("no-tree-loop-distribute-patterns")))
#ifdef H2_RTG
static void fill(const Surf *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    Chunky k;
    k.base = s->base, k.pitch = (ULONG)s->prow * 8, k.w = (WORD)(s->prow * 8), k.h = 0x7FFF;
    ck_fill(&k, x, y, w, h, colour);
}
#else
static void fill(const Surf *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    WORD lim = (WORD)(surf_bpr(s) * 8), yy;
    UWORD b0, b1, n;
    UBYTE *row;
    UBYTE lm, rm;
    int p;
    if (x < 0)
        w += x, x = 0;
    if (x + w > lim)
        w = (WORD)(lim - x);
    if (y < 0)
        h += y, y = 0;
    if (w <= 0 || h <= 0)
        return;
    b0 = (UWORD)(x >> 3);
    b1 = (UWORD)((x + w - 1) >> 3);
    lm = (UBYTE)(0xFF >> (x & 7));
    rm = (UBYTE)(0xFF << (7 - ((x + w - 1) & 7)));
    if (b0 == b1)
        lm &= rm;
    n = (UWORD)(b1 > b0 ? b1 - b0 - 1 : 0);
    row = s->base + (ULONG)y * s->prow * 8 + b0;
    for (yy = 0; yy < h; yy++)
        for (p = 0; p < 8; p++, row += s->prow) {
            UBYTE *d = row, on = (colour >> p) & 1 ? 0xFF : 0x00;
            ULONG on4 = on ? 0xFFFFFFFFUL : 0;
            UWORD k = n;
            *d = (UBYTE)((*d & ~lm) | (on & lm));
            if (b1 > b0) {
                d++;
                for (; k >= 4; k -= 4, d += 4)
                    *(ULONG *)d = on4; /* misaligned is fine on a 68020+ */
                for (; k; k--)
                    *d++ = on;
                *d = (UBYTE)((*d & ~rm) | (on & rm));
            }
        }
}

#endif

static void num(char *s, LONG v) { fmt(s, 12, "%ld", v); }

/* ---------------------------------------------------------------- the town view (castle_building.cpp) */

static const char *town_bkg(void)
{
    static char n[10];
    strcpy(n, "TOWNBKG0");
    n[7] = (char)('0' + race);
    return n;
}

/* getUpgradeForBuilding, as far as drawing goes: what replaces b in the picture. */
static ULONG upgrade_of(ULONG b)
{
    if (b == BUILD_TENT)
        return BUILD_CASTLE;
    if (b >= BUILD_MAGEGUILD1 && b <= BUILD_MAGEGUILD4)
        return b << 1;
    if (b >= DWELLING_MONSTER2 && b <= DWELLING_MONSTER6)
        return b << 5;
    if (b == DWELLING_UPGRADE6)
        return DWELLING_UPGRADE7;
    return b;
}

static BOOL shown(ULONG b)
{
    ULONG up;
    if (!built(b))
        return FALSE;
    up = upgrade_of(b);
    return up == b || !built(up);
}

static BOOL knight_flags_case(void)
{
    return race == R_KNIGHT && built(BUILD_RIGHTTURRET) && built(BUILD_CASTLE);
}

/* One picture of the town: image index of icn at its offsets (drawCastleDialogBuilding).
 * With r NULL the image's rectangle is added to the animation list instead. */
static void piece(const char *icn, unsigned index, const BRect *c, BRect *grow)
{
    const SpriteRec *s = spr(icn, index);
    if (!s)
        return;
    if (grow) {
        BRect r;
        r.x0 = s->ox, r.y0 = s->oy, r.x1 = (WORD)(s->ox + s->w), r.y1 = (WORD)(s->oy + s->h);
        if (grow->x0 >= grow->x1)
            *grow = r;
        else
            rect_union(grow, &r);
        return;
    }
    put_img(&comp, s, s->ox, s->oy, c);
}

/* An animation over icn's image start at frame f (all frames when grow is set). */
static void anim_piece(const char *icn, unsigned start, ULONG f, const BRect *c, BRect *grow)
{
    unsigned k, i;
    if (!grow) {
        if ((i = ci_anim_index(icn, start, (unsigned)f)))
            piece(icn, i, c, NULL);
        return;
    }
    for (k = 0; k < 9; k++)
        if ((i = ci_anim_index(icn, start, k)))
            piece(icn, i, NULL, grow);
}

/* redrawCastleBuilding + redrawCastleBuildingExtended + redrawBuildingConnection for b. */
static void draw_building(ULONG b, const BRect *c, BRect *grow)
{
    const char *icn = ci_icn(race, b);
    unsigned index = ci_index(race, b);
    if (b == BUILD_TENT || !icn)
        return; /* the tent is on the background */
    /* Sorceress: statue and crystal garden together are one picture (TWNSEXT1). */
    if (race == R_SORCERESS && (b == BUILD_STATUE || b == BUILD_WEL2) && built(BUILD_STATUE) && built(BUILD_WEL2)) {
        if (b == BUILD_WEL2) {
            if (!grow)
                piece("TWNSEXT1", 0, c, NULL);
            anim_piece("TWNSEXT1", 0, anim_f, c, grow);
        }
        return;
    }
    if (!grow)
        piece(icn, index, c, NULL);
    /* redrawCastleBuildingExtended: a boat at the shipyard instead of its animation */
    if (b == BUILD_SHIPYARD && castle_has_boat(wd, ctx->castle)) {
        if (!grow)
            piece(ci_boat_icn(race), 0, c, NULL);
        anim_piece(ci_boat_icn(race), 0, anim_f, c, grow);
        return;
    }
    /* Knight: the castle's flags are behind the right turret, so they come after it. */
    if (!(knight_flags_case() && b == BUILD_CASTLE))
        anim_piece(icn, index, anim_f, c, grow);
    if (knight_flags_case() && b == BUILD_RIGHTTURRET)
        anim_piece(ci_icn(race, BUILD_CASTLE), 0, anim_f, c, grow);
    /* TODO: the pieces fheroes2 paints itself (knight's left farm, the barbarian and
     * sorceress captain's left sides, the necromancer's bridge). */
    if (race == R_BARBARIAN && !grow) {
        int lvl = castle_mage_guild_level(cs);
        if (lvl > 0 && b == (BUILD_MAGEGUILD1 << (lvl - 1)) && built(BUILD_SPEC))
            piece("TWNBEXT2", 0, c, NULL);
        if (b == BUILD_THIEVESGUILD && built(DWELLING_MONSTER3))
            piece("TWNBEXT3", 0, c, NULL);
    }
}

/* redrawCastleBuildings, clipped to c (inside the town picture); with grow set, collect the
 * animated rectangles instead. */
static void draw_town(const BRect *c, BRect *grow, int *ngrow)
{
    const ULONG *pr = ci_priorities(race);
    BRect g;
    int i;
#define GROW_START() (g.x0 = g.x1 = 0, &g)
#define GROW_END()                                                                      \
    do {                                                                                \
        if (g.x0 < g.x1 && *ngrow < MAX_ANIM)                                           \
            grow[(*ngrow)++] = g;                                                       \
    } while (0)
    if (race == R_BARBARIAN) { /* the river */
        if (grow) {
            anim_piece("TWNBEXT1", 0, 0, NULL, GROW_START());
            GROW_END();
        } else
            anim_piece("TWNBEXT1", 0, anim_f, c, NULL);
    } else if (race == R_WIZARD) {
        if (grow) {
            anim_piece("TWNZEXT0", 0, 0, NULL, GROW_START());
            GROW_END();
        } else
            anim_piece("TWNZEXT0", 0, anim_f, c, NULL);
    }
    /* The bay: the barbarians always show it with sea access, the others until the shipyard
     * stands. TODO: the wizard's bay (WIZARD_CASTLE_BAY is painted by fheroes2). */
    if ((cs->flags & CF_SEA) && race != R_WIZARD && (race == R_BARBARIAN || !built(BUILD_SHIPYARD))) {
        const char *bay = ci_bay_icn(race);
        if (grow) {
            anim_piece(bay, 0, 0, NULL, GROW_START());
            GROW_END();
        } else {
            piece(bay, 0, c, NULL);
            anim_piece(bay, 0, anim_f, c, NULL);
        }
    }
    for (i = 0; pr[i] != BUILD_NOTHING; i++) {
        if (!shown(pr[i]))
            continue;
        if (grow) {
            draw_building(pr[i], c, GROW_START());
            GROW_END();
        } else
            draw_building(pr[i], c, NULL);
    }
#undef GROW_START
#undef GROW_END
}

/* The rectangles that change with the animation frame. */
static void anim_setup(void)
{
    nanim = 0;
    draw_town(NULL, anim_rect, &nanim);
}

/* drawCastleName: TOWNNAME at 320 - w/2, 248, the name on it */
static BRect name_rect(void)
{
    BRect r = { 0, 0, 0, 0 };
    const SpriteRec *s = spr("TOWNNAME", 0);
    if (s) {
        r.x0 = (WORD)(320 - s->w / 2), r.y0 = 248;
        r.x1 = (WORD)(r.x0 + s->w), r.y1 = (WORD)(248 + s->h);
    }
    return r;
}

static void draw_name(const BRect *c)
{
    BRect r = name_rect();
    UBYTE *pl[8];
    TextClip tc;
    if (r.x0 >= r.x1)
        return;
    put_img(&comp, spr("TOWNNAME", 0), r.x0, r.y0, c);
    surf_planes(&comp, pl);
    tc.x0 = c->x0, tc.y0 = c->y0, tc.x1 = c->x1, tc.y1 = c->y1;
    text_draw_clip(pl, LINE, &tc, (WORD)(320 - (WORD)text_width(cs->name, UI_FONT_SMALL) / 2), 250, cs->name,
                   UI_FONT_SMALL, UI_TEXT_WHITE);
}

/* ---------------------------------------------------------------- composing */

/* A short row: longwords (misaligned is fine on a 68020+), then bytes; no CopyMem call. */
static inline void copy_bytes(UBYTE *d, const UBYTE *s, ULONG n)
{
    for (; n >= 4; n -= 4, d += 4, s += 4)
        *(ULONG *)d = *(const ULONG *)s;
    while (n--)
        *d++ = *s++;
}

#ifdef H2_RTG
/* chunky: columns x0..x1 of rows rows (dline, sline bytes apart) */
static void copy_rows(UBYTE *dst, ULONG dline, UWORD dprow, const UBYTE *src, ULONG sline, UWORD sprow, WORD x0,
                      WORD x1, WORD rows)
{
    WORD y;
    (void)dprow, (void)sprow;
    for (y = 0; y < rows; y++, dst += dline, src += sline)
        copy_bytes(dst + x0, src + x0, (ULONG)(x1 - x0));
}
#else
static void copy_rows(UBYTE *dst, ULONG dline, UWORD dprow, const UBYTE *src, ULONG sline, UWORD sprow, WORD x0,
                      WORD x1, WORD rows)
{
    WORD y, p;
    ULONG n = (ULONG)((x1 - x0) >> 3), off = (ULONG)(x0 >> 3);
    if (!((x0 | x1) & 31)) { /* whole longwords (compose's rectangles): no CopyMem call per plane row */
        WORD nl = (WORD)(n >> 2), i;
        for (y = 0; y < rows; y++, dst += dline, src += sline)
            for (p = 0; p < 8; p++) {
                const ULONG *s = (const ULONG *)(src + p * sprow + off);
                ULONG *d = (ULONG *)(dst + p * dprow + off);
                for (i = nl; i >= 4; i -= 4, s += 4, d += 4)
                    d[0] = s[0], d[1] = s[1], d[2] = s[2], d[3] = s[3];
                while (i-- > 0)
                    *d++ = *s++;
            }
        return;
    }
    for (y = 0; y < rows; y++, dst += dline, src += sline)
        for (p = 0; p < 8; p++)
            copy_bytes(dst + p * dprow + off, src + p * sprow + off, n);
}
#endif

/* The town, the bottom bar and the name in r (x 32-aligned): what is under the overlays. */
static void compose_under(const BRect *r)
{
    BRect t = *r, nr;
    if (rect_and(&t, &town_rect)) {
        const SpriteRec *b = spr(town_bkg(), 0);
#ifdef H2_RTG /* (the picture's runs drawn: opaque) */
        if (b && b->img != NO_DATA && b->w >= SCR_W)
            put_img(&comp, b, 0, 0, &t);
        else
#else
        if (b && b->img != NO_DATA && b->w >= SCR_W)
            copy_rows(comp.base + (ULONG)t.y0 * LINE, LINE, PROW, b->fast + b->img + (ULONG)t.y0 * b->srow * 8,
                      (ULONG)b->srow * 8, b->srow, t.x0, t.x1, (WORD)(t.y1 - t.y0));
        else
#endif
            fill(&comp, t.x0, t.y0, (WORD)(t.x1 - t.x0), (WORD)(t.y1 - t.y0), 0);
        draw_town(&t, NULL, NULL);
    }
    if (r->y1 > BOT_Y) {
        WORD y0 = r->y0 > BOT_Y ? r->y0 : BOT_Y;
        copy_rows(comp.base + (ULONG)y0 * LINE, LINE, PROW, bot.base + (ULONG)(y0 - BOT_Y) * bot.prow * 8,
                  (ULONG)bot.prow * 8, bot.prow, r->x0, r->x1, (WORD)(r->y1 - y0));
    }
    nr = name_rect();
    if (rect_and(&nr, r)) {
        nr = *r;
        draw_name(&nr);
    }
}

/* Recompose rectangle r of the composite (x 32-aligned). The overlays are opaque: under the
 * one that covers most of r nothing is drawn (only the parts of r around its 32-aligned
 * inside are composed), then they all go on top. */
static void compose(const BRect *r)
{
    BRect in, best;
    LONG area = 0;
    int i;
    for (i = 0; i < MAX_OVERLAYS; i++)
        if (ov[i].on) {
            in.x0 = (WORD)((ov[i].r.x0 + 31) & ~31), in.x1 = (WORD)(ov[i].r.x1 & ~31);
            in.y0 = ov[i].r.y0, in.y1 = ov[i].r.y1;
            if (rect_and(&in, r) && (LONG)(in.x1 - in.x0) * (in.y1 - in.y0) > area)
                area = (LONG)(in.x1 - in.x0) * (in.y1 - in.y0), best = in;
        }
    if (area) {
        BRect p;
        if (r->y0 < best.y0)
            p = *r, p.y1 = best.y0, compose_under(&p);
        if (best.y1 < r->y1)
            p = *r, p.y0 = best.y1, compose_under(&p);
        p.y0 = best.y0, p.y1 = best.y1;
        if (r->x0 < best.x0)
            p.x0 = r->x0, p.x1 = best.x0, compose_under(&p);
        if (best.x1 < r->x1)
            p.x0 = best.x1, p.x1 = r->x1, compose_under(&p);
    } else
        compose_under(r);
    for (i = 0; i < MAX_OVERLAYS; i++)
        if (ov[i].on && rect_hit(&ov[i].r, r)) {
            WORD x0 = r->x0 > ov[i].r.x0 ? r->x0 : ov[i].r.x0, x1 = r->x1 < ov[i].r.x1 ? r->x1 : ov[i].r.x1;
            WORD y0 = r->y0 > ov[i].r.y0 ? r->y0 : ov[i].r.y0, y1 = r->y1 < ov[i].r.y1 ? r->y1 : ov[i].r.y1, y;
#ifdef H2_RTG
            for (y = y0; y < y1; y++)
                copy_bytes(comp.base + (ULONG)y * LINE + x0, ov[i].plane[0] + (ULONG)(y - ov[i].r.y0) * ov[i].bpr + (x0 - ov[i].r.x0),
                           (ULONG)(x1 - x0));
#else
            int p;
            for (y = y0; y < y1; y++)
                for (p = 0; p < 8; p++)
                    copy_bytes(comp.base + (ULONG)y * LINE + p * PROW + (x0 >> 3),
                               ov[i].plane[p] + (ULONG)(y - ov[i].r.y0) * ov[i].bpr + ((x0 - ov[i].r.x0) >> 3), (ULONG)((x1 - x0) >> 3));
#endif
        }
}

/* The composite's rows from bot_fill_y down are still to come from the bottom bar (show_first
 * put them into the chip buffer straight from it); comp_fill brings them, a few each frame or
 * all before anything reads them. Overlays come only after (ov_push fills it all). */
static WORD bot_fill_y = SCR_H;
static int cdefer; /* frames in a row whose flip waited for the blitter (cs_frame) */
static ULONG cdefer_px; /* the pixels they changed (only small changes wait: they add up) */
#define CDEFER_PX 40000UL
static void comp_fill(WORD upto)
{
    if (upto > SCR_H)
        upto = SCR_H;
    if (upto <= bot_fill_y)
        return;
    copy_rows(comp.base + (ULONG)bot_fill_y * LINE, LINE, PROW, bot.base + (ULONG)(bot_fill_y - BOT_Y) * bot.prow * 8,
              (ULONG)bot.prow * 8, bot.prow, 0, SCR_W, (WORD)(upto - bot_fill_y));
    bot_fill_y = upto;
}

#ifndef H2_RTG
/* Copy rectangle r (x 32-aligned) between two interleaved full-screen buffers. */
static void copy_rect(UBYTE *dst, const UBYTE *src, const BRect *r)
{
    WORD y, p, n = (WORD)((r->x1 - r->x0) >> 5);
    ULONG off = (ULONG)r->y0 * LINE + (r->x0 >> 3);
    if (r->x0 == 0 && r->x1 == SCR_W) {
        CopyMemQuick((APTR)(src + off), dst + off, (ULONG)(r->y1 - r->y0) * LINE - (PROW - SCR_W / 8));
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

/* Rectangle r (x 32-aligned) of the composite into chip buffer b. (A fast RAM mirror of the
 * chip buffers, to write only the longwords that changed, cost more than it saved once the
 * second buffer came from the blitter: copying the mirror along with it.) */
static void to_chip(int b, const BRect *r)
{
    copy_rect(chip_mem[b], comp.base, r);
}

/* ---------------------------------------------------------------- display */

static void build_list(UWORD *list, UBYTE *buf, int field)
{
    Cop c;
    int p, n;
    cop_init(&c, list, COP_WORDS);
    cop_move(&c, R_FMODE, 0x000F);
    cop_move(&c, R_BPLCON0, DISP_BPLCON0);
    cop_move(&c, R_BPLCON1, DISP_BPLCON1);
    cop_move(&c, R_BPLCON2, 0x0224);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3);
    cop_move(&c, R_COLOR, color0_hi);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_hi[p]);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3 | 0x0200);
    cop_move(&c, R_COLOR, color0_lo);
    for (p = 1; p <= 17; p++)
        cop_move(&c, R_COLOR + 2 * p, cycle_lo[p]);
    cop_move(&c, R_BPLCON3, DISP_BPLCON3);
    cop_move(&c, R_BPLCON4, fps_bplcon4()); /* the pointer's bank, the FPS counter's */
    cop_move(&c, R_DIWSTRT, DISP_DIWSTRT);
    cop_move(&c, R_DIWSTOP, DISP_DIWSTOP);
    cop_move(&c, R_DIWHIGH, DISP_DIWHIGH);
    cop_move(&c, R_DDFSTRT, DISP_DDFSTRT);
    cop_move(&c, R_DDFSTOP, DISP_DDFSTOP);
    cop_move(&c, R_BPL1MOD, DISP_MOD(LINE, PROW));
    cop_move(&c, R_BPL2MOD, DISP_MOD(LINE, PROW));
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, buf + DISP_ROW0(field) * LINE + p * PROW - DISP_FETCH_OFF);
    for (n = 0; n < 8; n++)
        cop_ptr(&c, R_SPRPT + 4 * n, ctx->pointer && pointer_sprite(n, field) ? pointer_sprite(n, field)
                                     : n == FPS_SPRITE && fps_sprite(field) ? fps_sprite(field) : (UWORD *)null_sprite);
    cop_end(&c);
}

#endif

#ifdef H2_RTG
/* The colour cycling of the original palette's ranges, as on the adventure map. */
static void cycle_colours(ULONG step)
{
    static const UBYTE sets[4][3] = { { 214, 4, 0 }, { 218, 4, 0 }, { 231, 5, 1 }, { 238, 4, 0 } };
    static UBYTE cp[768];
    static ULONG done = 0xFFFFFFFFUL;
    int s;
    if (step == done)
        return;
    done = step;
    CopyMem((APTR)(palette + 214 * 3), cp + 214 * 3, (241 - 214 + 1) * 3); /* (the entries between the ranges as they are) */
    for (s = 0; s < 4; s++) {
        UWORD start = sets[s][0], len = sets[s][1], last = (UWORD)(len - 1), id;
        for (id = 0; id < len; id++) {
            UWORD src = sets[s][2] ? (UWORD)((id + step) % len) : (UWORD)(last - ((step + last - id) % len));
            CopyMem(palette + (start + src) * 3, cp + (start + id) * 3, 3);
        }
    }
    (void)cycle_hi, (void)cycle_lo;
    display_palette_range(cp, 214, 241 - 214 + 1);
}
#else
/* The colour cycling of palette entries 1..17, as on the adventure map. */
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

#endif

/* One displayed frame: animate, recompose what changed, show it from the next blank on. */
/* The hidden buffer's pending rectangles copied from the one on screen (front) by the
 * blitter, in bands of BQ_BAND lines, so that the CPU can take over the ones not started yet
 * (steal_catch_up). What does not fit the list stays pending. */
#define BQ_BAND 32
#ifdef H2_RTG
/* RTG: what changed is composed and written to the card at once. */
static void cs_frame(void)
{
    ULONG t0, us, f0, vbl;
    int i;
    while (showing && display_frames() == frame_at)
        display_wait_frame();
    f0 = display_frames();
    t0 = now();
    prof_begin();
    comp_fill((WORD)(bot_fill_y + 48));
    vbl = display_frames();
    if (frozen || !anim_period)
        anim_vbl = vbl;
    else if (vbl - anim_vbl >= anim_period) {
        anim_vbl = vbl;
        anim_f++;
        for (i = 0; i < nanim; i++)
            dirty_rect(anim_rect[i]);
    }
    if (vbl - cycle_vbl >= 11) {
        cycle_vbl = vbl;
        cycle_step++;
    }
    if (ndirty || nfresh)
        comp_fill(SCR_H); /* the writes below read the composite */
    for (i = 0; i < ndirty; i++) {
        compose(&dirty[i]);
        display_write(comp.base + (ULONG)dirty[i].y0 * LINE + dirty[i].x0, LINE, dirty[i].x0, dirty[i].y0,
                      (WORD)(dirty[i].x1 - dirty[i].x0), (WORD)(dirty[i].y1 - dirty[i].y0));
    }
    ndirty = 0;
    for (i = 0; i < nfresh; i++)
        display_write(comp.base + (ULONG)fresh[i].y0 * LINE + fresh[i].x0, LINE, fresh[i].x0, fresh[i].y0,
                      (WORD)(fresh[i].x1 - fresh[i].x0), (WORD)(fresh[i].y1 - fresh[i].y0));
    nfresh = 0;
    cycle_colours(cycle_step);
    display_pointer_show(ctx->pointer);
    display_pointer_update();
    shown_at = display_frames();
    showing = TRUE;
    frame_at = display_frames();
    us = us_since(t0);
    prof_end();
    st_frames++;
    st_us += us;
    if (us > st_worst)
        st_worst = us;
    if (us > FRAME_MS * 1000UL || display_frames() - f0 > FRAME_MS / 20) {
        st_late++;
        fps_tick(TRUE);
    } else
        fps_tick(FALSE);
    (void)cdefer, (void)cdefer_px, (void)lp, (void)cop_sig;
}
#else
static BRect bq_rect[BQ_MAX];
static void catch_up(int front)
{
    int i, k = 0;
    bq_reset();
    for (i = 0; i < npend[back]; i++) {
        BRect r = pend[back][i];
        WORD y;
        for (y = r.y0; y < r.y1; y += BQ_BAND) {
            BRect b = r;
            b.y0 = y;
            if (b.y1 > y + BQ_BAND)
                b.y1 = (WORD)(y + BQ_BAND);
            if (bq.n >= BQ_MAX)
                break;
            bq_rect[bq.n] = b;
            bq_add(chip_mem[front], chip_mem[back], PROW, b.x0, b.y0, b.x1, b.y1);
            r.y0 = b.y1;
        }
        if (r.y0 < r.y1) /* the rest stays the CPU's */
            pend[back][k++] = r;
    }
    npend[back] = k;
    bq_start();
}

/* Before the CPU writes the hidden buffer: the copies the blitter has not started yet it does
 * itself, from the composite (what the buffer is to show in the end). They do not overlap
 * the one running. */
static void steal_catch_up(void)
{
    int i, n;
    if (!bq_busy())
        return;
    for (i = bq_steal(&n); i < n; i++)
        to_chip(back, &bq_rect[i]);
}

/* What the copper lists depend on besides the buffer. */
static ULONG copper_sig(void)
{
    return cycle_step * 2654435761u ^ ((ULONG)fps_bplcon4() << 8) ^ (ULONG)fps_sprite(0);
}

static void cs_frame(void)
{
    ULONG t0, us, f0, vbl, sig, frame_px;
    int i, front = back ^ 1;
    BOOL flip;
    /* one frame on from the last (the other buffer and list pair are free then) */
    while (showing && display_frames() == frame_at)
        display_wait_frame();
    f0 = display_frames();
    t0 = now();
    prof_begin();
    /* The hidden buffer catches up with the one on screen by the blitter while this frame
     * is composed (the one on screen is the composite then: nothing pending for it). */
    if (showing && npend[back] && !npend[front] && !bq_busy())
        catch_up(front);
    comp_fill((WORD)(bot_fill_y + 48)); /* after an opening: the composite's bottom rows, a few a frame */
    vbl = display_frames();
    if (frozen || !anim_period)
        anim_vbl = vbl;
    else if (vbl - anim_vbl >= anim_period) {
        anim_vbl = vbl;
        anim_f++;
        for (i = 0; i < nanim; i++)
            dirty_rect(anim_rect[i]);
    }
    if (vbl - cycle_vbl >= 11) { /* 220 ms, as the map's */
        cycle_vbl = vbl;
        cycle_step++;
    }
    flip = ndirty > 0 || nfresh > 0 || !showing || cdefer > 0; /* cdefer: an earlier frame's change waits */
    for (i = 0, frame_px = 0; i < ndirty; i++)
        frame_px += (ULONG)(dirty[i].x1 - dirty[i].x0) * (dirty[i].y1 - dirty[i].y0);
    for (i = 0; i < nfresh; i++)
        frame_px += (ULONG)(fresh[i].x1 - fresh[i].x0) * (fresh[i].y1 - fresh[i].y0);
    for (i = 0; i < ndirty; i++) {
        compose(&dirty[i]);
        add_rect(pend[0], &npend[0], dirty[i]);
        add_rect(pend[1], &npend[1], dirty[i]);
    }
    ndirty = 0;
    for (i = 0; i < nfresh; i++) { /* composed already */
        add_rect(pend[0], &npend[0], fresh[i]);
        add_rect(pend[1], &npend[1], fresh[i]);
    }
    nfresh = 0;
    if (flip && showing && bq_busy() && bq.n - bq.next > 2 && cdefer < 3 && cdefer_px + frame_px < CDEFER_PX) {
        /* The blitter is still well into making the hidden buffer (after an opening): this
         * frame's small change is shown with the next one (at most 3 frames later) rather than
         * the CPU copying the rest now. */
        flip = FALSE;
        cdefer++;
        cdefer_px += frame_px;
    } else if (flip)
        cdefer = 0, cdefer_px = 0;
    if (flip) {
        comp_fill(SCR_H); /* the copies below read the composite */
        steal_catch_up(); /* the copies the blitter has not started: the CPU's */
        bq_wait();        /* the blitter is done with this buffer */
        for (i = 0; i < npend[back]; i++)
            to_chip(back, &pend[back][i]);
        npend[back] = 0;
    }
    cycle_colours(cycle_step);
    sig = copper_sig();
    if (flip || sig != cop_sig[lp]) {
        int b = flip ? back : front;
        lp ^= 1;
        build_list(lists[lp][0], chip_mem[b], 0);
        if (DISP_ROWS > 1)
            build_list(lists[lp][1], chip_mem[b], 1);
        cop_sig[lp] = sig;
        display_show(lists[lp][0], lists[lp][1]);
        shown_at = display_frames();
        showing = TRUE;
        if (flip)
            back ^= 1;
    }
    frame_at = display_frames();
    us = us_since(t0);
    prof_end();
    st_frames++;
    st_us += us;
    if (us > st_worst)
        st_worst = us;
    if (us > FRAME_MS * 1000UL || display_frames() - f0 > FRAME_MS / 20) {
        st_late++;
        fps_tick(TRUE);
    } else
        fps_tick(FALSE);
}

#endif

/* ---------------------------------------------------------------- input */

static void push(UBYTE kind, UWORD code, WORD x, WORD y)
{
    int n = (q_head + 1) % QUEUE;
    if (n == q_tail)
        return;
    queue[q_head].kind = kind;
    queue[q_head].code = code;
    queue[q_head].x = x;
    queue[q_head].y = y;
    q_head = n;
}

static BOOL pop(CsInput *in)
{
    if (q_tail == q_head)
        return FALSE;
    *in = queue[q_tail];
    q_tail = (q_tail + 1) % QUEUE;
    return TRUE;
}

static void set_mouse(WORD x, WORD y)
{
    mx = x < 0 ? 0 : x > SCR_W - 1 ? SCR_W - 1 : x;
    my = y < 0 ? 0 : y > SCR_H - 1 ? SCR_H - 1 : y;
    if (ctx->pointer)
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
        UWORD code = m->Code;
        WORD x = m->MouseX, y = m->MouseY;
        ReplyMsg((struct Message *)m);
        if (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS)
            set_mouse(x, y);
        if (cls == IDCMP_MOUSEBUTTONS) {
            if (code == SELECTDOWN)
                lmb = TRUE, push(CS_IN_DOWN, 0, mx, my);
            else if (code == SELECTUP)
                lmb = FALSE, push(CS_IN_UP, 0, mx, my);
            else if (code == MENUDOWN)
                push(CS_IN_RIGHT, 0, mx, my);
        } else if (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX))
            push(CS_IN_KEY, code, mx, my);
    }
}

/* One frame, then the input and the test hook. */
static void frame(void)
{
    CsInput in;
    cs_frame();
    display_wait_frame();
    pump();
    if (ctx->hook) {
        memset(&in, 0, sizeof in);
        if (ctx->hook(ctx->hook_user, phase, &in) && in.kind != CS_IN_NONE) {
            if (in.kind != CS_IN_KEY)
                set_mouse(in.x, in.y);
            if (in.kind == CS_IN_DOWN)
                lmb = TRUE;
            else if (in.kind == CS_IN_UP)
                lmb = FALSE;
            if (in.kind != CS_IN_MOVE)
                push(in.kind, in.code, mx, my);
        }
    }
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

/* ---------------------------------------------------------------- overlays */

static int ov_push(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h)
{
    int i;
    comp_fill(SCR_H);
    for (i = 0; i < MAX_OVERLAYS && ov[i].on; i++)
        ;
    if (i == MAX_OVERLAYS)
        return -1;
    CopyMem((APTR)plane, ov[i].plane, sizeof ov[i].plane);
    ov[i].bpr = bpr;
    ov[i].r.x0 = (WORD)(x & ~7);
    ov[i].r.y0 = y;
    ov[i].r.x1 = (WORD)(ov[i].r.x0 + w);
    ov[i].r.y1 = (WORD)(y + h);
    if (ov[i].r.x1 > SCR_W) ov[i].r.x1 = SCR_W;
    if (ov[i].r.y1 > SCR_H) ov[i].r.y1 = SCR_H;
    if (ov[i].r.y0 < 0) ov[i].r.y0 = 0;
    /* What it covers is kept, to be put back when it goes (if nothing under it changed
     * meanwhile and nothing still covers it): no composing the town again for that. */
    ov[i].stale = FALSE;
    ov[i].save = NULL;
    if (ov[i].r.x0 < ov[i].r.x1 && ov[i].r.y0 < ov[i].r.y1) {
        UWORD wb = (UWORD)((ov[i].r.x1 - ov[i].r.x0) >> 3), y;
        int p, k;
        if ((ov[i].save = AllocVec((ULONG)wb * 8 * (ov[i].r.y1 - ov[i].r.y0), MEMF_ANY))) {
            UBYTE *d = ov[i].save;
            for (y = (UWORD)ov[i].r.y0; y < (UWORD)ov[i].r.y1; y++)
#ifdef H2_RTG /* (chunky: wb * 8 pixels a row) */
                for (p = 0; p < 1; p++, d += wb * 8)
                    copy_bytes(d, comp.base + (ULONG)y * LINE + ov[i].r.x0, (ULONG)wb * 8);
#else
                for (p = 0; p < 8; p++, d += wb)
                    copy_bytes(d, comp.base + (ULONG)y * LINE + p * PROW + (ov[i].r.x0 >> 3), wb);
#endif
            for (k = 0; k < ndirty; k++) /* not composed yet: the composite there is old */
                if (rect_hit(&dirty[k], &ov[i].r))
                    ov[i].stale = TRUE;
        }
    }
    ov[i].on = TRUE;
    add_rect(dirty, &ndirty, ov[i].r);
    return i;
}

static void ov_redraw(int i)
{
    int k;
    if (i < 0 || !ov[i].on)
        return;
    for (k = 0; k < MAX_OVERLAYS; k++) /* the ones above i saved i's old picture */
        if (k != i && ov[k].on && ov[k].save && rect_hit(&ov[k].r, &ov[i].r))
            ov[k].stale = TRUE;
    add_rect(dirty, &ndirty, ov[i].r);
}

static void ov_pop(int i)
{
    int k;
    BOOL put_back;
    if (i < 0 || !ov[i].on)
        return;
    ov[i].on = FALSE;
    ov_touch(&ov[i].r, i); /* the others above it saved its picture */
    put_back = ov[i].save && !ov[i].stale;
    for (k = 0; k < MAX_OVERLAYS; k++)
        if (ov[k].on && rect_hit(&ov[k].r, &ov[i].r))
            put_back = FALSE; /* still under another one */
    if (put_back) {
        UWORD wb = (UWORD)((ov[i].r.x1 - ov[i].r.x0) >> 3), y;
        const UBYTE *sv = ov[i].save;
        BRect r = ov[i].r;
        int p;
        for (y = (UWORD)r.y0; y < (UWORD)r.y1; y++)
#ifdef H2_RTG
            for (p = 0; p < 1; p++, sv += wb * 8)
                copy_bytes(comp.base + (ULONG)y * LINE + r.x0, sv, (ULONG)wb * 8);
#else
            for (p = 0; p < 8; p++, sv += wb)
                copy_bytes(comp.base + (ULONG)y * LINE + p * PROW + (r.x0 >> 3), sv, wb);
#endif
        add_rect(fresh, &nfresh, r);
    } else
        add_rect(dirty, &ndirty, ov[i].r);
    FreeVec(ov[i].save);
    ov[i].save = NULL;
}

/* What the screen shows at (x, y), w x h (x a multiple of 8), into separate planes. */
static void grab(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h)
{
    UWORD row;
    int p;
    comp_fill(SCR_H);
    for (row = 0; row < h; row++) {
        WORD sy = (WORD)(y + row);
        if (sy < 0 || sy >= SCR_H)
            continue;
#ifdef H2_RTG
        for (p = 0; p < 1; p++)
            copy_bytes(plane[0] + (ULONG)row * bpr, comp.base + (ULONG)sy * LINE + x, (ULONG)w);
#else
        for (p = 0; p < 8; p++)
            copy_bytes(plane[p] + (ULONG)row * bpr, comp.base + (ULONG)sy * LINE + p * PROW + (x >> 3), (ULONG)(w >> 3));
#endif
    }
}

/* ---------------------------------------------------------------- the bottom bar */

static const char *mon_portrait(unsigned m)
{
    static char n[10];
    fmt(n, sizeof n, "MONH00%s%ld", (ULONG)(m - 1 < 10 ? "0" : ""), (LONG)(m - 1));
    return n;
}

static const char *hero_portrait(unsigned id)
{
    static char n[10];
    unsigned p = PORTRAIT_INDEX(id);
    fmt(n, sizeof n, "PORT00%s%ld", (ULONG)(p < 10 ? "0" : ""), (LONG)p);
    return n;
}

static Army *bar_army(int bar)
{
    if (bar == 0)
        return &cs->army;
    return guest >= 0 ? &wd->heroes[guest].st.army : NULL;
}

/* ArmyBar::RedrawBackground / RedrawItem (big sprites) for one slot. */
static void draw_slot(int bar, int i)
{
    WORD x = (WORD)(BAR_X + i * SLOT_STEP), y = (WORD)((bar ? SIGN2_Y : SIGN1_Y) - BOT_Y);
    const Army *a = bar_army(bar);
    const Troop *t = a ? &a->t[i] : NULL;
    draw(&bot, "STRIP", 2, x, y);
    if (t && troop_is_valid(t)) {
        const MonsterInfo *mi = monster_info(t->monster);
        const SpriteRec *s;
        char n[12];
        BRect c;
        draw(&bot, "STRIP", (unsigned)(mi->race < 6 ? 4 + mi->race : 10), x, y);
        /* the portrait stays in its frame */
        c.x0 = (WORD)(x & ~15), c.y0 = y, c.x1 = (WORD)((x + SLOT_W + 15) & ~15), c.y1 = (WORD)(y + SLOT_H);
        if ((s = spr(mon_portrait(t->monster), 0)))
            put_img(&bot, s, (WORD)(x + s->ox), (WORD)(y + s->oy), &c);
        num(n, t->count);
        text(&bot, (WORD)(x + SLOT_W - (WORD)text_width(n, UI_FONT_NORMAL) - 3),
             (WORD)(y + SLOT_H - (WORD)text_height(UI_FONT_NORMAL) + 1), n, UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
    if (bar == sel_bar && i == sel_slot)
        draw(&bot, "STRIP", 1, x, y);
    mark(x, (WORD)(y + BOT_Y), SLOT_W, SLOT_H);
}

static void draw_armies(void)
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++) {
        draw_slot(0, i);
        if (guest >= 0)
            draw_slot(1, i);
    }
}

/* RedrawIcons: the crest (or captain) and the hero */
static void draw_signs(void)
{
    if (built(BUILD_CAPTAIN)) {
        char n[10];
        fmt(n, sizeof n, "PORT00%ld", (LONG)(90 + race)); /* Captain::GetPortrait */
        draw(&bot, n, 0, SIGN_X, SIGN1_Y - BOT_Y);
    } else
        draw(&bot, "CREST", cs->color < 6 ? cs->color : 0, SIGN_X, SIGN1_Y - BOT_Y);
    if (guest >= 0)
        draw(&bot, hero_portrait(wd->heroes[guest].portrait), 0, SIGN_X, SIGN2_Y - BOT_Y);
    else {
        draw(&bot, "STRIP", 3, SIGN_X, SIGN2_Y - BOT_Y);
        draw(&bot, "STRIP", 11, BAR_X, SIGN2_Y - BOT_Y);
    }
    mark(0, BOT_Y, BAR_X + 4, SCR_H - BOT_Y);
}

/* drawResourcePanel into s with the panel's top left at (x, y) */
static void draw_resources_into(const Surf *s, WORD x, WORD y)
{
    static const UBYTE icon[7] = { 0, 3, 4, 1, 2, 5, 6 };  /* wood sulfur crystal mercury ore gems gold */
    static const UBYTE res[7] = { RS_WOOD, RS_SULFUR, RS_CRYSTAL, RS_MERCURY, RS_ORE, RS_GEMS, RS_GOLD };
    const WORD fh = 11, mw = 39, mh = 32;
    WORD oy[4], left = (WORD)(x + 1), right = (WORD)(x + 1 + mw + 2);
    int k;
    oy[0] = 0;
    oy[1] = (WORD)(mh + fh + 2);
    oy[2] = (WORD)((mh + fh) * 2 - 1);
    oy[3] = (WORD)((mh + fh) * 3 + 1);
    fill(s, x, y, RES_W, RES_H, 0);
    for (k = 0; k < 7; k++) {
        const SpriteRec *r = spr("RESOURCE", icon[k]);
        char n[12];
        WORD col = k == 6 ? x : (k & 1) ? right : left, cw = k == 6 ? RES_W : mw, row = oy[k / 2];
        if (!r)
            continue;
        num(n, kg->res[res[k]]);
        if (k == 6) {
            draw(s, "RESOURCE", icon[k], (WORD)(col + (cw - (WORD)r->w) / 2), (WORD)(y + row));
            text_centre(s, (WORD)(col + cw / 2), (WORD)(y + row + r->h + 1), n, UI_FONT_SMALL, UI_TEXT_WHITE);
        } else {
            draw(s, "RESOURCE", icon[k], (WORD)(col + (cw - (WORD)r->w) / 2), (WORD)(y + row + mh - (WORD)r->h));
            text_centre(s, (WORD)(col + cw / 2), (WORD)(y + row + mh + 1), n, UI_FONT_SMALL, UI_TEXT_WHITE);
        }
    }
}

static void draw_exit(void)
{
    draw(&bot, "TREASURY", exit_down ? 2 : 1, EXIT_X, EXIT_Y - BOT_Y);
    mark(EXIT_X, EXIT_Y, EXIT_W, EXIT_H);
}

static void draw_resources(void)
{
    draw_resources_into(&bot, RES_X, RES_Y - BOT_Y);
    mark(RES_X, RES_Y, RES_W, RES_H);
    draw_exit();
}

/* The status bar: SMALLBAR with the previous / next town buttons, the text in between. */
static void draw_status(void)
{
    const SpriteRec *b = spr("SMALLBAR", 0);
    WORD bw = b ? (WORD)b->w : 598, by = BAR_Y - BOT_Y;
    TextClip tc;
    UBYTE *pl[8];
    draw(&bot, "SMALLBAR", 1, 0, by);
    draw(&bot, "SMALLBAR", 0, 21, by);
    draw(&bot, "SMALLBAR", 3, (WORD)(21 + bw), by);
    surf_planes(&bot, pl);
    tc.x0 = 21 + 16, tc.x1 = (WORD)(21 + bw - 16), tc.y0 = by, tc.y1 = (WORD)(by + 19);
    text_draw_clip(pl, surf_bpr(&bot), &tc, (WORD)(320 - (WORD)text_width(status_text, UI_FONT_NORMAL) / 2),
                   (WORD)(by + 2), status_text, UI_FONT_NORMAL, UI_TEXT_WHITE);
    mark(0, BAR_Y, SCR_W, SCR_H - BAR_Y);
}

static void set_status(const char *s)
{
    if (!strcmp(s, status_text))
        return;
    strncpy(status_text, s, sizeof status_text - 1);
    status_text[sizeof status_text - 1] = 0;
    draw_status();
}

static void draw_strip(void)
{
    if (bot_fresh && strip_pix) {
        CopyMemQuick(strip_pix, bot.base, BOT_BYTES);
        bot_fresh = FALSE;
        return;
    }
    if (!bot_fresh) {
        draw(&bot, "STRIP", 0, 0, 0);
        return;
    }
    memset(bot.base, 0, BOT_BYTES); /* not cleared at allocation */
    draw(&bot, "STRIP", 0, 0, 0);
    bot_fresh = FALSE;
    if ((strip_pix = AllocVec(BOT_BYTES, MEMF_ANY)))
        CopyMemQuick(bot.base, strip_pix, BOT_BYTES);
}

static void draw_bottom(void)
{
    draw_strip();
    draw_signs();
    draw_armies();
    draw_resources();
    draw_status();
    mark(0, BOT_Y, SCR_W, BOT_H);
}

static void date_text(char *s, int n, const char *prefix)
{
    fmt(s, n, "%sMonth: %ld, Week: %ld, Day: %ld", (ULONG)prefix, (LONG)date_month(wd->day),
        (LONG)date_week_of_month(wd->day), (LONG)date_day_of_week(wd->day));
}

/* ---------------------------------------------------------------- message dialogs */

static Dialog dlg; /* 1.7 KB: not on the stack */
static BOOL dlg_open;
/* An animated picture in the next dialog (AnimationDialogElement): called every animation
 * tick with the frame number, then the dialog is shown again. Reset by run_dialog. */
static void (*dlg_anim)(Dialog *d, void *u, ULONG f);

/* A dialog.h dialog over the screen until a button is clicked (or Return / Esc). picture,
 * if set, draws into the dialog's canvas after it is rendered. */
static int run_dialog(const DlgSpec *spec, int ph, void (*picture)(Dialog *d, void *u), void *u)
{
    CsInput in;
    int result = DLG_NONE, was = phase, o;
    BOOL was_frozen = frozen;
    void (*anim)(Dialog *, void *, ULONG) = dlg_anim;
    ULONG anim_frame = 0, anim_at = display_frames();
    dlg_anim = NULL;
    if (!dialog_layout(&dlg, spec, SCR_H))
        return spec->buttons == DLG_OK ? DLG_BUTTON_OK : DLG_BUTTON_CANCEL;
    note_fast();
    frozen = TRUE;
    grab(dlg.cv.plane, dlg.cv.bpr, dlg.x, dlg.y, dlg.cv.w, dlg.cv.h);
    dialog_render(&dlg);
    if (picture)
        picture(&dlg, u);
    o = ov_push(dlg.cv.plane, dlg.cv.bpr, dlg.x, dlg.y, dlg.cv.w, dlg.cv.h);
    dlg_open = TRUE;
    phase = ph;
    q_tail = q_head;
    if (anim)
        anim(&dlg, u, anim_frame++);
    while (result == DLG_NONE && !quit) {
        frame();
        if (anim && anim_period && display_frames() - anim_at >= ANIM_VBL) {
            anim_at = display_frames();
            anim(&dlg, u, anim_frame++);
            ov_redraw(o);
        }
        while (result == DLG_NONE && pop(&in)) {
            if (in.kind == CS_IN_DOWN && dialog_hit(&dlg, in.x, in.y) != DLG_NONE) {
                dialog_press(&dlg, dialog_hit(&dlg, in.x, in.y));
                if (picture)
                    picture(&dlg, u);
                ov_redraw(o);
            } else if (in.kind == CS_IN_UP && dlg.pressed != DLG_NONE) {
                if (dialog_hit(&dlg, in.x, in.y) == dlg.pressed)
                    result = dlg.pressed;
                else {
                    dialog_press(&dlg, DLG_NONE);
                    ov_redraw(o);
                }
            } else if (in.kind == CS_IN_UP && spec->buttons == DLG_NO_BUTTONS)
                result = DLG_BUTTON_OK;
            else if (in.kind == CS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == K_RETURN || k == K_ENTER)
                    result = DLG_BUTTON_OK;
                else if (k == K_ESC)
                    result = spec->buttons == DLG_OK ? DLG_BUTTON_OK : DLG_BUTTON_CANCEL;
            }
        }
    }
    ov_pop(o);
    dlg_open = FALSE;
    dialog_free(&dlg);
    frame();
    frozen = was_frozen;
    phase = was;
    q_tail = q_head;
    return result;
}

static void message(const char *title, const char *body)
{
    DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = DLG_OK;
    run_dialog(&s, CS_PHASE_MESSAGE, NULL, NULL);
}

/* fheroes2::showKingdomIncome: the kingdom's income per day (Kingdom::GetIncome), with OK or
 * (right-click) without buttons. */
static void income_dialog(BOOL ok)
{
    static char cap[RS_COUNT][12];
    int32_t inc[RS_COUNT];
    DlgSpec s;
    int k;
    world_kingdom_income(wd, cs->color, inc);
    memset(&s, 0, sizeof s);
    s.title = "Kingdom Income";
    s.body = "Kingdom Income per day.";
    s.buttons = ok ? DLG_OK : DLG_NO_BUTTONS;
    s.icons_wrap = 1;
    for (k = 0; k < RS_COUNT; k++) /* Resource::BoxSprite: those with an income; RESOURCE.ICN is in RS_* order */
        if (inc[k] && s.nicons < DLG_MAX_ICONS) {
            num(cap[k], inc[k]);
            s.icons[s.nicons].bank = BANK_RESOURCE;
            s.icons[s.nicons].index = (UWORD)k;
            strcpy(s.icons[s.nicons].caption, cap[k]);
            s.nicons++;
        }
    run_dialog(&s, CS_PHASE_MESSAGE, NULL, NULL);
}

/* ---------------------------------------------------------------- building info (buildinginfo.cpp) */

typedef struct {
    ULONG b;      /* what the box offers (BuildingInfo::_buildingType) */
    int status;   /* BS_* */
    WORD x, y;
} BInfo;

static ULONG box_building(ULONG b)
{
    if (b & DWELLING_MONSTERS)
        b = castle_actual_dwelling(cs, b);
    b = built(b) ? castle_upgrade_building(cs, b) : b;
    if (b == BUILD_TAVERN && race == R_NECROMANCER)
        b = (cs->flags & CF_POL) ? BUILD_SHRINE : BUILD_NOTHING;
    return b;
}

static void binfo(BInfo *bi, ULONG b, WORD x, WORD y)
{
    bi->b = box_building(b);
    bi->status = bi->b == BUILD_NOTHING ? BS_BUILD_DISABLE : castle_can_build(cs, kg, bi->b);
    bi->x = x;
    bi->y = y;
}

/* BuildingInfo::GetConditionDescription */
static void condition(const BInfo *bi, char *s, int n)
{
    const char *name = ci_name(race, bi->b);
    s[0] = 0;
    switch (bi->status) {
    case BS_NOT_TODAY: fmt(s, n, "Cannot build. You have already built here today."); break;
    case BS_NEED_CASTLE: fmt(s, n, "For this action it is necessary to build a castle first."); break;
    case BS_SHIPYARD_NOT_ALLOWED: fmt(s, n, "Cannot build %s. The castle is too far away from an ocean.", (ULONG)name); break;
    case BS_BUILD_DISABLE: fmt(s, n, "This building has been disabled."); break;
    case BS_LACK_RESOURCES: fmt(s, n, "Cannot afford the %s.", (ULONG)name); break;
    case BS_ALREADY_BUILT: fmt(s, n, "The %s is already built.", (ULONG)name); break;
    case BS_REQUIRES_BUILD: fmt(s, n, "Cannot build the %s.", (ULONG)name); break;
    case BS_ALLOW_BUILD: fmt(s, n, "Build %s.", (ULONG)name); break;
    default: break;
    }
}

static void canvas_spr(Canvas *cv, const SpriteRec *r, WORD x, WORD y)
{
    if (r)
        canvas_blit(cv, r, x, y);
}

/* The BLDGXTRA frame with the building's picture and name (DialogBuyBuilding's top). */
static void info_picture(Dialog *d, void *u)
{
    const BInfo *bi = (const BInfo *)u;
    const SpriteRec *f = spr("BLDGXTRA", 0), *p = spr(ci_picture_icn(race), ci_picture(bi->b));
    WORD fw = f ? (WORD)f->w : 137, x = (WORD)(d->area_x + (d->area_w - fw) / 2), y = (WORD)(d->top_y + 8);
    const char *name = ci_name(race, bi->b);
    canvas_spr(&d->cv, f, x, y);
    if (p)
        canvas_spr(&d->cv, p, (WORD)(d->area_x + (d->area_w - (WORD)p->w) / 2), (WORD)(y + 1));
    text_draw(d->cv.plane, d->cv.bpr, (WORD)(d->area_x + (d->area_w - (WORD)text_width(name, UI_FONT_SMALL)) / 2),
              (WORD)(y + 1 + 58 + 2), name, UI_FONT_SMALL, UI_TEXT_WHITE);
}

/* BuildingInfo::DialogBuyBuilding: TRUE if the player chose to build. */
static BOOL buy_dialog(const BInfo *bi, BOOL buttons)
{
    static char body[640];
    char cond[128];
    static char cap[RS_COUNT][16];
    DlgSpec s;
    int32_t cost[RS_COUNT];
    ULONG req;
    int k, rc;
    static const UBYTE res_icon[RS_COUNT] = { 0, 1, 2, 3, 4, 5, 6 }; /* RESOURCE.ICN is in RS_* order */

    if (bi->b == BUILD_NOTHING)
        return FALSE;
    ci_description(race, bi->b, body, sizeof body);
    if (bi->status != BS_ALLOW_BUILD) {
        condition(bi, cond, sizeof cond);
        if (cond[0] && strcmp(cond, body)) {
            strcat(body, "\n\n");
            strcat(body, cond);
        }
    }
    req = bi->status != BS_BUILD_DISABLE ? building_requirement(race, bi->b) : 0;
    if (req) {
        ULONG bit;
        strcat(body, "\n\nRequires:");
        for (bit = 1; bit; bit <<= 1)
            if (req & bit) {
                strcat(body, "\n");
                strcat(body, ci_name(race, bit));
            }
    }
    memset(&s, 0, sizeof s);
    s.body = body;
    s.buttons = buttons ? DLG_OK_CANCEL : DLG_NO_BUTTONS;
    s.top_h = 72 + 10 + 4;
    s.icons_wrap = 1;
    building_cost(bi->b, race, cost);
    for (k = 0; k < RS_COUNT; k++)
        if (cost[k] && s.nicons < DLG_MAX_ICONS) {
            num(cap[k], cost[k]);
            s.icons[s.nicons].bank = BANK_RESOURCE;
            s.icons[s.nicons].index = res_icon[k];
            strcpy(s.icons[s.nicons].caption, cap[k]);
            s.nicons++;
        }
    rc = run_dialog(&s, CS_PHASE_INFO, info_picture, (void *)bi);
    return buttons && rc == DLG_BUTTON_OK && castle_can_build(cs, kg, bi->b) == BS_ALLOW_BUILD;
}

/* ---------------------------------------------------------------- after building */

static void town_changed(void)
{
    anim_setup();
    dirty_rect(town_rect);
    draw_signs();
    draw_resources();
}

/* Map tiles the screen changed, for the adventure map to redraw. */
static void note_changed(const int32_t *t, int n)
{
    int k, j;
    for (k = 0; k < n; k++) {
        for (j = 0; j < ctx->nchanged && ctx->changed[j] != t[k]; j++)
            ;
        if (j == ctx->nchanged && ctx->nchanged < (int)(sizeof ctx->changed / sizeof ctx->changed[0]))
            ctx->changed[ctx->nchanged++] = t[k];
    }
}

static BOOL do_build(ULONG b)
{
    int32_t ch[40];
    int n = 0;
    /* BuyBuilding: the map's castle sprite for a new castle, the guest hero's guild spells */
    if (!world_castle_build(wd, ctx->castle, b, ch, 40, &n))
        return FALSE;
    note_changed(ch, n);
    ctx->built = 1;
    sfx_play(M82_BUILDTWN, SFX_ANY, SFX_PRI_NORMAL); /* Castle::OpenDialog: BuyBuilding */
    Printf("castle: built %s\n", (ULONG)ci_name(race, b));
    town_changed();
    return TRUE;
}

/* ---------------------------------------------------------------- heroes for hire (castle_town.cpp) */

static const char *const race_names[6] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard", "Necromancer" };

static const char *race_name(int r) { return r >= 0 && r < 6 ? race_names[r] : "Hero"; }

static UBYTE recruits[2];          /* the kingdom's offers while the build menu is open */
static HeroStats recruit_st[2];    /* their stats as hired */
static int hire_status, menu_hired = -1;

/* Castle::AllowBuyHero's message */
static const char *hire_refusal(int st)
{
    switch (st) {
    case HIRE_GUEST: return "Cannot recruit - you already have a Hero in this town.";
    case HIRE_TOO_MANY: return "Cannot recruit - you have too many Heroes.";
    case HIRE_NO_GOLD: return "Cannot afford a Hero.";
    default: return "";
    }
}

/* "Recruit Hero", the portrait in its frame (SURRENDR 4) */
static void hire_picture(Dialog *d, void *u)
{
    const HeroStats *s = (const HeroStats *)u;
    const SpriteRec *f = spr("SURRENDR", 4), *p = spr(hero_portrait(s->portrait), 0);
    WORD fw = f ? (WORD)f->w : 111, x = (WORD)(d->area_x + (d->area_w - fw) / 2), y = (WORD)(d->top_y + 17 + 10);
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, d->top_y, d->area_w, 17, "Recruit Hero", UI_FONT_NORMAL, UI_TEXT_YELLOW,
                  UI_ALIGN_CENTRE);
    canvas_spr(&d->cv, f, x, y);
    canvas_spr(&d->cv, p, (WORD)(x + 5), (WORD)(y + 6));
}

/* Castle::DialogBuyHero: TRUE if the player hires him (OK is not offered when he cannot be hired). */
static BOOL buy_hero_dialog(const HeroStats *s, int status)
{
    static char body[160], cap[16];
    DlgSpec sp;
    int k, arts = 0;
    for (k = 0; k < HERO_ARTIFACTS; k++)
        if (s->artifacts[k] != ART_UNKNOWN && s->artifacts[k] != ART_MAGIC_BOOK)
            arts++;
    fmt(body, sizeof body, "%s is a level %ld %s ", (ULONG)s->name, (LONG)s->level, (ULONG)race_name(s->race));
    if (arts > 1)
        fmt(body + strlen(body), (int)(sizeof body - strlen(body)), "with %ld artifacts.", (LONG)arts);
    else
        strcat(body, arts ? "with 1 artifact." : "without artifacts.");
    memset(&sp, 0, sizeof sp);
    sp.body = body;
    sp.top_h = 17 + 10 + 105 + 10;
    sp.buttons = status == HIRE_OK ? DLG_OK_CANCEL : DLG_OK;
    num(cap, RECRUIT_HERO_COST);
    sp.nicons = 1;
    sp.icons[0].bank = BANK_RESOURCE;
    sp.icons[0].index = RS_GOLD;
    strcpy(sp.icons[0].caption, cap);
    return run_dialog(&sp, CS_PHASE_INFO, hire_picture, (void *)s) == DLG_BUTTON_OK && status == HIRE_OK;
}

/* The right-click view of a hero for hire (fheroes2 opens the hero screen read-only). */
static void hire_info(const HeroStats *s)
{
    static char body[200];
    int k, n = 0;
    fmt(body, sizeof body, "Level %ld %s\n\nAttack Skill %ld\nDefense Skill %ld\nSpell Power %ld\nKnowledge %ld\n\nExperience %ld",
        (LONG)s->level, (ULONG)race_name(s->race), (LONG)herostats_attack(s), (LONG)herostats_defense(s), (LONG)herostats_power(s),
        (LONG)herostats_knowledge(s), (LONG)s->experience);
    for (k = 0; k < HERO_SEC_SKILLS; k++)
        if (s->sec_skill[k] != SK_NONE && s->sec_level[k] != SKL_NONE)
            n++;
    if (n)
        fmt(body + strlen(body), (int)(sizeof body - strlen(body)), "\nSecondary skills: %ld", (LONG)n);
    {
        DlgSpec sp;
        memset(&sp, 0, sizeof sp);
        sp.title = s->name;
        sp.body = body;
        sp.buttons = DLG_NO_BUTTONS;
        run_dialog(&sp, CS_PHASE_MESSAGE, NULL, NULL);
    }
}

/* The hero is in the castle now: the bottom bar shows him (RecruitHero in OpenDialog). */
static void hired(int h)
{
    guest = h;
    ctx->hired = h;
    sfx_play(M82_BUILDTWN, SFX_ANY, SFX_PRI_NORMAL);
    Printf("castle: hired %s\n", (ULONG)wd->heroes[h].name);
    draw_signs();
    draw_armies();
    draw_resources();
}

/* ---------------------------------------------------------------- the construction dialog (castle_town.cpp) */

static const UWORD menu_x[3] = { 5, 149, 293 };
static const UWORD menu_y[6] = { 2, 77, 157, 232, 307, 387 };
#define MENU_BOXES 19 /* 18 buildings and the captain */
static BInfo boxes[MENU_BOXES];
static Surf menu;
static int menu_ov = -1;

static ULONG menu_building(int i)
{
    static const ULONG order[18] = { DWELLING_MONSTER1, DWELLING_MONSTER2, DWELLING_MONSTER3, DWELLING_MONSTER4,
                                     DWELLING_MONSTER5, DWELLING_MONSTER6, 0 /* mage guild */, BUILD_TAVERN,
                                     BUILD_THIEVESGUILD, BUILD_SHIPYARD, BUILD_STATUE, BUILD_MARKETPLACE, BUILD_WELL,
                                     BUILD_WEL2, BUILD_SPEC, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT };
    int lvl;
    if (i == 18)
        return BUILD_CAPTAIN;
    if (i != 6)
        return order[i];
    lvl = castle_mage_guild_level(cs);
    return lvl >= 4 ? BUILD_MAGEGUILD5 : BUILD_MAGEGUILD1 << lvl;
}

/* BuildingInfo::Redraw / RedrawCaptain */
static void draw_box(const BInfo *bi, BOOL captain)
{
    const SpriteRec *f = spr("BLDGXTRA", 0);
    WORD fw = f ? (WORD)f->w : 137, x = bi->x, y = bi->y;
    char name[40];
    if (captain) {
        const SpriteRec *cap = spr(ci_captain_icn(race), bi->status == BS_ALREADY_BUILT ? 1 : 0);
        draw(&menu, ci_captain_icn(race), bi->status == BS_ALREADY_BUILT ? 1 : 0, x, y);
        /* TODO: the owner's flag on the captain (HEROFL0x at GetFlagOffset) */
        if (cap) {
            if (bi->status == BS_ALREADY_BUILT)
                draw(&menu, "TOWNWIND", 11, (WORD)(x + 83 - 4 - 16), (WORD)(y + 79 - 2 - 16));
            else if (bi->status == BS_LACK_RESOURCES)
                draw(&menu, "TOWNWIND", 13, (WORD)(x + 83 - 4 + 1 - 16), (WORD)(y + 79 - 3 - 16));
            else if (bi->status != BS_ALLOW_BUILD)
                draw(&menu, "TOWNWIND", 12, (WORD)(x + 83 - 4 + 1 - 15), (WORD)(y + 79 - 2 - 16));
        }
        return;
    }
    draw(&menu, "BLDGXTRA", 0, x, y);
    if (bi->b == BUILD_NOTHING) {
        draw(&menu, "CASLXTRA", 0, x, y);
        return;
    }
    draw(&menu, ci_picture_icn(race), ci_picture(bi->b), (WORD)(x + 1), (WORD)(y + 1));
    if (bi->status == BS_ALREADY_BUILT)
        draw(&menu, "TOWNWIND", 11, (WORD)(x + fw - 5 - 16), (WORD)(y + 58 - 2 - 15));
    else if (bi->status == BS_BUILD_DISABLE || bi->status == BS_SHIPYARD_NOT_ALLOWED)
        draw(&menu, "TOWNWIND", 12, (WORD)(x + fw - 5 + 1 - 15), (WORD)(y + 58 - 2 - 16)); /* TODO: greyed out */
    else if (bi->status != BS_ALLOW_BUILD) {
        if (bi->status == BS_LACK_RESOURCES)
            draw(&menu, "TOWNWIND", 13, (WORD)(x + fw - 5 + 1 - 16), (WORD)(y + 58 - 3 - 16));
        else
            draw(&menu, "TOWNWIND", 12, (WORD)(x + fw - 5 + 1 - 15), (WORD)(y + 58 - 2 - 16));
        draw(&menu, "CASLXTRA", 2, x, (WORD)(y + 58));
    } else
        draw(&menu, "CASLXTRA", 1, x, (WORD)(y + 58));
    strncpy(name, ci_name(race, bi->b), sizeof name - 1);
    name[sizeof name - 1] = 0;
    while (name[0] && text_width(name, UI_FONT_SMALL) > 125) /* fitToOneRow(125) */
        name[strlen(name) - 1] = 0;
    text_centre(&menu, (WORD)(x + 68), (WORD)(y + 61), name, UI_FONT_SMALL, UI_TEXT_WHITE);
}

/* DrawImageCastle: the castle as on the map, standing on its ground */
static void draw_castle_image(WORD px, WORD py)
{
    Canvas cv;
    int i, k, gi;
    unsigned g = ground_of_terrain(wd->map.tiles[world_index(wd, cs->x, cs->y)].terrain), index;
    static const struct {
        UWORD g;
        UBYTE i;
    } grounds[8] = { { G_GRASS, 0 }, { G_SNOW, 10 }, { G_SWAMP, 20 }, { G_LAVA, 30 },
                     { G_DESERT, 40 }, { G_DIRT, 50 }, { G_WASTELAND, 60 }, { G_BEACH, 70 } };
    surf_canvas(&menu, &cv);
    for (gi = -1, k = 0; k < 8; k++)
        if (grounds[k].g == g)
            gi = grounds[k].i;
    if (gi >= 0)
        for (i = 0; i < 5; i++) {
            canvas_sprite(&cv, 36 /* OBJNTWBA */, (UWORD)(gi + i), (WORD)(px + i * 32), (WORD)(py + 3 * 32), TRUE);
            canvas_sprite(&cv, 36, (UWORD)(gi + 5 + i), (WORD)(px + i * 32), (WORD)(py + 4 * 32), TRUE);
        }
    index = (unsigned)race * 32 + (built(BUILD_CASTLE) ? 0 : 16);
    canvas_sprite(&cv, 35 /* OBJNTOWN */, (UWORD)index, (WORD)(px + 2 * 32), py, TRUE);
    for (k = 0; k < 3; k++)
        for (i = 0; i < 5; i++)
            canvas_sprite(&cv, 35, (UWORD)(index + 1 + k * 5 + i), (WORD)(px + i * 32), (WORD)(py + (k + 1) * 32), TRUE);
}

static void menu_render(void)
{
    BRect c = surf_rect(&menu);
    int i;
    draw(&menu, "CASLWIND", 0, 0, 0);
    bank_drop("CASLWIND"); /* the menu is drawn once: the two big pictures go at once */
    if (!built(BUILD_CAPTAIN)) {
        /* hide the captain's options: STONEBAK over (530, 163, 110, 84) */
        BRect r = { 528, 163, 640, 163 + 84 };
        rect_and(&r, &c);
        put_img(&menu, spr("STONEBAK", 0), 0, 0, &r);
        bank_drop("STONEBAK");
    }
    draw_castle_image(459, 6);
    text_centre(&menu, 538, 2, cs->name, UI_FONT_SMALL, UI_TEXT_WHITE);
    for (i = 0; i < MENU_BOXES; i++) {
        if (i < 18)
            binfo(&boxes[i], menu_building(i), (WORD)menu_x[i % 3], (WORD)menu_y[i / 3]);
        else
            binfo(&boxes[i], BUILD_CAPTAIN, 444, 165);
        draw_box(&boxes[i], i == 18);
    }
    if (built(BUILD_CAPTAIN)) {
        static const char *const skill[4] = { "Attack Skill", "Defense Skill", "Spell Power", "Knowledge" };
        HeroStats cap;
        LONG v[4];
        char n[8];
        /* Captain::LoadDefaults' skills (Captain::GetAttack ...). TODO: the army formation */
        battle_captain_stats(&cap, (unsigned)race, cs->name);
        v[0] = cap.attack, v[1] = cap.defense, v[2] = cap.power, v[3] = cap.knowledge;
        for (i = 0; i < 4; i++) {
            text(&menu, 535, (WORD)(170 + 12 * i), skill[i], UI_FONT_SMALL, UI_TEXT_WHITE);
            num(n, v[i]);
            text(&menu, 535 + 90, (WORD)(170 + 12 * i), n, UI_FONT_SMALL, UI_TEXT_WHITE);
        }
    }
    /* the kingdom's two heroes for hire (Kingdom::GetRecruits), marked when not possible */
    kingdom_recruits(wd, cs->color, recruits);
    hire_status = castle_hire_status(wd, ctx->castle);
    for (i = 0; i < 2; i++) {
        WORD hy = i ? 363 : 260;
        const SpriteRec *deny = spr("TOWNWIND", 12);
        if (recruits[i]) {
            recruit_stats(wd, recruits[i], &recruit_st[i]);
            draw(&menu, hero_portrait(recruit_st[i].portrait), 0, 443, hy);
        } else
            draw(&menu, "STRIP", 3, 443, hy);
        if ((!recruits[i] || hire_status != HIRE_OK) && deny)
            draw(&menu, "TOWNWIND", 12, (WORD)(443 + 102 - 4 + 1 - (WORD)deny->w), (WORD)(hy + 93 - 2 - (WORD)deny->h));
    }
    draw_resources_into(&menu, RES_X, RES_Y);
    draw(&menu, "TREASURY", exit_down ? 2 : 1, EXIT_X, EXIT_Y);
}

static int menu_box_at(WORD x, WORD y)
{
    int i;
    for (i = 0; i < MENU_BOXES; i++) {
        WORD w = 137, h = 72;
        if (i == 18) {
            const SpriteRec *s = spr(ci_captain_icn(race), 0);
            w = s ? (WORD)s->w : 84, h = s ? (WORD)s->h : 81;
        }
        if (in_box(x, y, boxes[i].x, boxes[i].y, w, h))
            return i;
    }
    return -1;
}

/* rectHero1 / rectHero2 */
static int menu_hero_at(WORD x, WORD y)
{
    return in_box(x, y, 443, 260, 102, 93) ? 0 : in_box(x, y, 443, 363, 102, 94) ? 1 : -1;
}

/* Castle::_openConstructionDialog: returns the building to buy, BUILD_NOTHING if none; a hero
 * hired here is in menu_hired (-1 if none). */
static ULONG construction_dialog(void)
{
    CsInput in;
    ULONG result = BUILD_NOTHING;
    BOOL done = FALSE, was_down = FALSE;
    char t[128];
    menu_hired = -1;
    if (!surf_alloc(&menu, SCR_W, BAR_Y))
        return BUILD_NOTHING;
    frozen = TRUE;
    exit_down = FALSE;
    menu_render();
    {
        UBYTE *pl[8];
        surf_planes(&menu, pl);
        menu_ov = ov_push(pl, surf_bpr(&menu), 0, 0, SCR_W, BAR_Y);
    }
    phase = CS_PHASE_MENU;
    q_tail = q_head;
    while (!done && !quit) {
        int i;
        BOOL down;
        frame();
        /* status bar */
        i = menu_box_at(mx, my);
        if (in_box(mx, my, EXIT_X, EXIT_Y, EXIT_W, EXIT_H))
            strcpy(t, "Exit Castle Options");
        else if (menu_hero_at(mx, my) >= 0 && recruits[menu_hero_at(mx, my)]) {
            const HeroStats *hs = &recruit_st[menu_hero_at(mx, my)];
            if (hire_status != HIRE_OK)
                strcpy(t, hire_refusal(hire_status));
            else
                fmt(t, sizeof t, "Recruit %s the %s", (ULONG)hs->name, (ULONG)race_name(hs->race));
        } else if (i >= 0 && boxes[i].b != BUILD_NOTHING)
            condition(&boxes[i], t, sizeof t);
        else
            date_text(t, sizeof t, "Castle Options. ");
        set_status(t);
        down = lmb && in_box(mx, my, EXIT_X, EXIT_Y, EXIT_W, EXIT_H);
        if (down != was_down) {
            exit_down = down;
            draw(&menu, "TREASURY", exit_down ? 2 : 1, EXIT_X, EXIT_Y);
            ov_redraw(menu_ov);
            was_down = down;
        }
        while (!done && pop(&in)) {
            if (in.kind == CS_IN_KEY && (in.code & 0x7F) == K_ESC)
                done = TRUE;
            else if (in.kind == CS_IN_UP) {
                if (in_box(in.x, in.y, EXIT_X, EXIT_Y, EXIT_W, EXIT_H))
                    done = TRUE;
                else if ((i = menu_hero_at(in.x, in.y)) >= 0 && recruits[i]) {
                    /* recruitHeroDialog: DialogBuyHero, then RecruitHero */
                    if (buy_hero_dialog(&recruit_st[i], hire_status) &&
                        (menu_hired = castle_hire_hero(wd, ctx->castle, recruits[i])) >= 0)
                        done = TRUE;
                    phase = CS_PHASE_MENU;
                } else if ((i = menu_box_at(in.x, in.y)) >= 0 &&
                         (boxes[i].status == BS_LACK_RESOURCES || boxes[i].status == BS_ALLOW_BUILD)) {
                    if (buy_dialog(&boxes[i], TRUE)) {
                        result = boxes[i].b;
                        done = TRUE;
                    }
                    phase = CS_PHASE_MENU;
                }
            } else if (in.kind == CS_IN_RIGHT && (i = menu_hero_at(in.x, in.y)) >= 0 && recruits[i]) {
                hire_info(&recruit_st[i]);
                phase = CS_PHASE_MENU;
            } else if (in.kind == CS_IN_RIGHT && (i = menu_box_at(in.x, in.y)) >= 0) {
                buy_dialog(&boxes[i], FALSE);
                phase = CS_PHASE_MENU;
            }
        }
    }
    note_fast();
    ov_pop(menu_ov);
    menu_ov = -1;
    exit_down = FALSE;
    frame(); /* the town is back on screen before the menu's memory goes */
    frame();
    surf_free(&menu);
    {
        static const char *const big[] = { "CASLWIND", "STONEBAK", "CASLXTRA", "TOWNWIND" };
        int k;
        for (k = 0; k < 4; k++)
            bank_drop(big[k]);
        bank_drop(ci_picture_icn(race));
        bank_drop(ci_captain_icn(race));
        bank_drop("SURRENDR");
        for (k = 0; k < 2; k++)
            if (recruits[k])
                bank_drop(hero_portrait(recruit_st[k].portrait));
    }
    frozen = FALSE;
    phase = CS_PHASE_TOWN;
    status_text[0] = 1;
    return result;
}

/* ---------------------------------------------------------------- the recruit dialog (dialog_recruit.cpp) */

static Surf rec;

static void rec_button_rect(int b, WORD *x, WORD *y, WORD *w, WORD *h)
{
    recruit_button_rect(spr, b, x, y, w, h);
    *x = (WORD)(*x + REC_X);
    *y = (WORD)(*y + REC_Y);
}

/* RedrawMonsterInfo + RedrawCurrentInfo (recruitdlg.c) */
static void rec_render(unsigned mon, ULONG avail, ULONG count, int pressed)
{
    recruit_render(&rec, spr, mon, avail, count, kg->res, pressed);
}

/* Dialog::RecruitMonster for dwelling level (0..5); returns how many to buy. */
static ULONG recruit_dialog(unsigned level)
{
    unsigned mon = castle_level_monster(cs, level);
    ULONG avail = cs->dwelling[level], max = castle_recruit_limit(cs, kg, level), count = max;
    CsInput in;
    int o, pressed = -1, was = phase;
    BOOL done = FALSE, ok = FALSE;
    UBYTE *pl[8];
    if (!mon || !surf_alloc(&rec, REC_W, REC_H))
        return 0;
    frozen = TRUE;
    surf_planes(&rec, pl);
    grab(pl, surf_bpr(&rec), REC_X, REC_Y, REC_W, REC_H);
    rec_render(mon, avail, count, -1);
    o = ov_push(pl, surf_bpr(&rec), REC_X, REC_Y, REC_W, REC_H);
    phase = CS_PHASE_RECRUIT;
    q_tail = q_head;
    while (!done && !quit) {
        frame();
        while (!done && pop(&in)) {
            ULONG was_count = count;
            int was_pressed = pressed, r;
            r = recruit_input(spr, in.kind, in.code, (WORD)(in.x - REC_X), (WORD)(in.y - REC_Y), &count, max, &pressed);
            done = r != 0;
            ok = r > 0;
            if (!done && (count != was_count || pressed != was_pressed)) {
                rec_render(mon, avail, count, pressed);
                ov_redraw(o);
            }
        }
    }
    note_fast();
    ov_pop(o);
    frame();
    frame();
    surf_free(&rec);
    bank_drop("RECRBKG");
    frozen = FALSE;
    phase = was;
    return ok ? count : 0;
}

/* the monster's portrait over the dwelling info's title */
static void dwelling_picture(Dialog *d, void *u)
{
    const SpriteRec *p = spr(mon_portrait((unsigned)(ULONG)u), 0);
    if (p)
        canvas_spr(&d->cv, p, (WORD)(d->area_x + (d->area_w - (WORD)p->w) / 2), d->top_y);
}

/* Dialog::DwellingInfo (the right-click view of a dwelling): the monster, how many wait there,
 * the cost per troop. fheroes2 draws it in a window of its own (StandardWindow) with the
 * recruit dialog's monster info; here the standard frame. */
static void dwelling_info(unsigned level)
{
    static char body[48], cap[2][12];
    static const UBYTE res_icon[7] = { RS_GOLD, RS_WOOD, RS_MERCURY, RS_ORE, RS_SULFUR, RS_CRYSTAL, RS_GEMS }; /* RES_* */
    unsigned mon = castle_level_monster(cs, level);
    const MonsterInfo *mi = monster_info(mon);
    const SpriteRec *p = spr(mon_portrait(mon), 0);
    DlgSpec s;
    if (!mon)
        return;
    memset(&s, 0, sizeof s);
    s.title = mi->plural;
    fmt(body, sizeof body, "Available: %ld", (LONG)cs->dwelling[level]);
    s.body = body;
    s.top_h = (WORD)((p ? p->h : 0) + 6);
    s.buttons = DLG_NO_BUTTONS;
    num(cap[0], mi->gold);
    s.icons[0].bank = BANK_RESOURCE, s.icons[0].index = RS_GOLD, strcpy(s.icons[0].caption, cap[0]);
    s.nicons = 1;
    if (mi->res != RES_NONE) {
        num(cap[1], mi->res_amount);
        s.icons[1].bank = BANK_RESOURCE, s.icons[1].index = res_icon[mi->res], strcpy(s.icons[1].caption, cap[1]);
        s.nicons = 2;
    }
    run_dialog(&s, CS_PHASE_MESSAGE, dwelling_picture, (void *)(ULONG)mon);
}

/* Castle::RecruitMonster: into the garrison, or the guest hero's army if it is full. */
static void recruit(unsigned level)
{
    ULONG n = recruit_dialog(level), got;
    if (!n)
        return;
    got = castle_recruit(cs, kg, level, n, NULL);
    if (!got && guest >= 0)
        got = castle_recruit(cs, kg, level, n, &wd->heroes[guest].st.army);
    if (!got) {
        message(NULL, "There is no room in the garrison for this army.");
        return;
    }
    ctx->recruited += got;
    Printf("castle: recruited %ld %s\n", (LONG)got, (ULONG)monster_info(castle_level_monster(cs, level))->plural);
    draw_armies();
    draw_resources();
}

/* ---------------------------------------------------------------- full-screen windows: guild, well */

static Surf full;      /* the mage guild's and the well's 640 x 480 picture */
static int full_ov = -1;

/* The window's picture changed (it is an overlay over the town). */
static void full_redraw(void)
{
    if (full_ov >= 0)
        ov_redraw(full_ov);
    else
        mark(0, 0, SCR_W, SCR_H);
}
static const char *full_status = "";
static BOOL full_exit_down;

#define GW_EXIT_X 579  /* WELLXTRA's EXIT: 640 - its width, on the status bar line */

/* Copy w x h pixels from (sx, sy) of a bank image into the window at (dx, dy), no mask (for
 * parts of opaque pieces at any x). */
static void full_part(const char *bank, unsigned index, WORD sx, WORD sy, WORD w, WORD h, WORD dx, WORD dy)
{
    const SpriteRec *r = spr(bank, index);
    Surf t;
    UBYTE *src[8], *dst[8];
    if (!r || !surf_alloc(&t, (UWORD)r->w, (UWORD)r->h))
        return;
    draw(&t, bank, index, 0, 0);
    surf_planes(&t, src);
    surf_planes(&full, dst);
    rect_copy(dst, surf_bpr(&full), dx, dy, src, surf_bpr(&t), sx, sy, w, h);
    surf_free(&t);
}

/* The status bar text, centred in the bar from x0 to x1 */
static void full_text_bar(WORD x0, WORD x1, const char *t)
{
    UBYTE *pl[8];
    TextClip tc;
    surf_planes(&full, pl);
    tc.x0 = x0, tc.x1 = x1, tc.y0 = BAR_Y, tc.y1 = BAR_Y + 19;
    text_draw_clip(pl, surf_bpr(&full), &tc, (WORD)((x0 + x1) / 2 - (WORD)text_width(t, UI_FONT_NORMAL) / 2), BAR_Y + 2, t,
                   UI_FONT_NORMAL, UI_TEXT_WHITE);
}

static BOOL full_open(void)
{
    UBYTE *pl[8];
    if (!surf_alloc(&full, SCR_W, SCR_H))
        return FALSE;
    frozen = TRUE;
    full_exit_down = FALSE;
    surf_planes(&full, pl);
    full_ov = ov_push(pl, surf_bpr(&full), 0, 0, SCR_W, SCR_H);
    return TRUE;
}

static void full_close(void)
{
    note_fast();
    ov_pop(full_ov);
    full_ov = -1;
    frame(); /* the town is back on screen before the window's memory goes */
    frame();
    surf_free(&full);
    frozen = FALSE;
    status_text[0] = 1;
}

/* ---------------------------------------------------------------- the mage guild (castle_mageguild.cpp) */

/* Spell::IndexSprite in SPELLS.ICN; fheroes2 made the mass spells' pictures (60..65, 73)
 * itself: the single spell's instead (as battlebook.c). */
static unsigned spell_icon(unsigned sp)
{
    unsigned i = spell_info(sp)->sprite;
    switch (i) {
    case 60: return 6;
    case 61: return 14;
    case 62: return 1;
    case 63: return 7;
    case 64: return 3;
    case 65: return 15;
    case 73: return 18;
    default: return i < 60 ? i : 0;
    }
}

/* Spell::GetDescription with %{count} as the spell's extra value (no hero: getSpellDescription). */
static void spell_text(unsigned sp, char *out, int n)
{
    const char *d = spell_description(sp), *p = strstr(d, "%{count}");
    if (p) {
        char v[12];
        int k = (int)(p - d) < n - 1 ? (int)(p - d) : n - 1;
        memcpy(out, d, (size_t)k);
        out[k] = 0;
        num(v, spell_info(sp)->extra);
        strncat(out, v, (size_t)(n - 1 - (int)strlen(out)));
        strncat(out, p + 8, (size_t)(n - 1 - (int)strlen(out)));
    } else {
        strncpy(out, d, (size_t)n - 1);
        out[n - 1] = 0;
    }
}

static void spell_picture(Dialog *d, void *u)
{
    unsigned sp = (unsigned)(ULONG)u;
    const SpriteRec *r = spr("SPELLS", spell_icon(sp));
    char cap[48];
    WORD y = d->top_y;
    if (r)
        canvas_spr(&d->cv, r, (WORD)(d->area_x + (d->area_w - (WORD)r->w) / 2), y);
    fmt(cap, sizeof cap, "%s [%ld]", (ULONG)spell_info(sp)->name, (LONG)spell_info(sp)->cost);
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(y + (r ? (WORD)r->h : 0) + 4), d->area_w, 11, cap, UI_FONT_SMALL,
                  UI_TEXT_WHITE, UI_ALIGN_CENTRE);
}

/* SpellDialogElement::showPopup: OK for a left click, none for the right-click view. */
static void spell_popup(unsigned sp, BOOL ok)
{
    static char body[300];
    const SpriteRec *r = spr("SPELLS", spell_icon(sp));
    DlgSpec s;
    spell_text(sp, body, sizeof body);
    memset(&s, 0, sizeof s);
    s.body = body;
    s.top_h = (WORD)((r ? r->h : 0) + 4 + 11 + 6);
    s.buttons = ok ? DLG_OK : DLG_NO_BUTTONS;
    run_dialog(&s, CS_PHASE_MESSAGE, spell_picture, (void *)(ULONG)sp);
}

static struct {
    UBYTE spell[GUILD_LEVELS][4];
    UBYTE count[GUILD_LEVELS];   /* scrolls per row */
} gd;

/* SpellsInOneRow::setPosition: the scroll's top left (open or folded) */
static void guild_scroll(int lvl, int i, BOOL open, WORD *x, WORD *y, WORD *w, WORD *h)
{
    const SpriteRec *s = spr("TOWNWIND", open ? 0 : 1);
    WORD sw = s ? (WORD)s->w : (open ? 106 : 61), sh = s ? (WORD)s->h : (open ? 94 : 79);
    *x = (WORD)(250 + i * 110 - sw / 2);
    *y = (WORD)(365 - 90 * (lvl - 1) + (open ? 0 : 7));
    *w = sw, *h = sh;
}

static int guild_spell_at(WORD x, WORD y, int *lvl)
{
    int l, i;
    for (l = 1; l <= GUILD_LEVELS; l++)
        for (i = 0; i < gd.count[l - 1]; i++) {
            WORD sx, sy, sw, sh;
            if (!gd.spell[l - 1][i])
                continue;
            guild_scroll(l, i, TRUE, &sx, &sy, &sw, &sh);
            if (in_box(x, y, sx, sy, sw, sh)) {
                *lvl = l;
                return gd.spell[l - 1][i];
            }
        }
    return 0;
}

/* The spell's name under its icon, on up to two lines 78 pixels wide (Text::draw with a width). */
static void guild_name(WORD x, WORD y, const char *name)
{
    char a[40], b[40];
    int k, cut = -1;
    UBYTE *pl[8];
    surf_planes(&full, pl);
    strncpy(a, name, sizeof a - 1);
    a[sizeof a - 1] = 0;
    b[0] = 0;
    if (text_width(a, UI_FONT_SMALL) > 78) {
        for (k = 0; a[k]; k++)
            if (a[k] == ' ') {
                char t = a[k];
                a[k] = 0;
                if (text_width(a, UI_FONT_SMALL) <= 78)
                    cut = k;
                a[k] = t;
            }
        if (cut > 0) {
            strcpy(b, a + cut + 1);
            a[cut] = 0;
        }
    }
    text_draw_box(pl, surf_bpr(&full), x, y, 78, 11, a, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
    if (b[0])
        text_draw_box(pl, surf_bpr(&full), x, (WORD)(y + 11), 78, 11, b, UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
}

static void guild_bar(void)
{
    const SpriteRec *b = spr("SMALLBAR", 0);
    WORD bw = (WORD)(GW_EXIT_X - 21 - 21), bx = 21; /* between the previous / next town buttons */
    WORD half = (WORD)(bw / 2);
    draw(&full, "SMALLBAR", 1, 0, BAR_Y);
    if (b) {
        /* SMALLBAR's first column is black: the bar from its column 1, its right end at the end */
        full_part("SMALLBAR", 0, 1, 0, half, 19, bx, BAR_Y);
        full_part("SMALLBAR", 0, (WORD)(b->w - (bw - half)), 0, (WORD)(bw - half), 19, (WORD)(bx + half), BAR_Y);
    }
    draw(&full, "SMALLBAR", 3, (WORD)(GW_EXIT_X - 21), BAR_Y);
    draw(&full, "WELLXTRA", full_exit_down ? 1 : 0, GW_EXIT_X, BAR_Y);
    /* the text's room: 16 pixels in from the left button, the bar's width (StatusBar::setRoi) */
    full_text_bar(16, (WORD)(16 + bw), full_status);
    mark(0, BAR_Y, SCR_W, SCR_H - BAR_Y);
}

static void guild_render(void)
{
    static const char *const icn[6] = { "MAGEGLDK", "MAGEGLDB", "MAGEGLDS", "MAGEGLDW", "MAGEGLDZ", "MAGEGLDN" };
    int lvl = castle_mage_guild_level(cs), l, i;
    const SpriteRec *g = spr(icn[race], (unsigned)(lvl - 1));
    draw(&full, "STONEBAK", 0, 0, 0);
    /* renderMageGuildBuilding: centred on x 100, standing on line 290 */
    if (g)
        draw(&full, icn[race], (unsigned)(lvl - 1), (WORD)(100 - (WORD)g->w / 2), (WORD)(290 - (WORD)g->h));
    for (l = 1; l <= GUILD_LEVELS; l++) {
        int n = castle_guild_spells(cs, l, gd.spell[l - 1]);
        gd.count[l - 1] = (UBYTE)mageguild_max_spells(l, castle_has_library_capability(cs));
        for (i = n; i < 4; i++)
            gd.spell[l - 1][i] = 0;
        for (i = 0; i < gd.count[l - 1]; i++) {
            WORD x, y, w, h;
            unsigned sp = gd.spell[l - 1][i];
            guild_scroll(l, i, sp != 0, &x, &y, &w, &h);
            draw(&full, "TOWNWIND", sp ? 0 : 1, x, y);
            if (sp) {
                const SpriteRec *ic = spr("SPELLS", spell_icon(sp));
                if (ic)
                    draw(&full, "SPELLS", spell_icon(sp), (WORD)(x + 3 + (w - (WORD)ic->w) / 2), (WORD)(y + 31 - (WORD)ic->h / 2));
                guild_name((WORD)(x + 18), (WORD)(y + 57), spell_info(sp)->name);
            }
        }
    }
    guild_bar();
    full_redraw();
}

/* purchaseSpellBookIfNecessary + Heroes::BuySpellBook's dialogs */
static void offer_spell_book(void)
{
    static char body[200];
    Hero *h;
    DlgSpec s;
    int32_t cost[RS_COUNT];
    if (guest < 0 || herostats_has_spell_book(&(h = &wd->heroes[guest])->st))
        return;
    memset(&s, 0, sizeof s);
    s.title = h->name;
    s.body = body;
    {
        int k, used = 0;
        for (k = 0; k < HERO_ARTIFACTS; k++)
            used += h->st.artifacts[k] != ART_UNKNOWN;
        if (used >= HERO_ARTIFACTS) {
            message(h->name, "You must purchase a spell book to use the mage guild, but you currently have no room for a spell book. "
                             "Try giving one of your artifacts to another hero.");
            return;
        }
    }
    s.nicons = 1;
    s.icons[0].bank = BANK_ARTIFACT;
    s.icons[0].index = ART_MAGIC_BOOK;
    strcpy(s.icons[0].caption, "Magic Book");
    memset(cost, 0, sizeof cost);
    cost[RS_GOLD] = SPELL_BOOK_GOLD;
    fmt(body, sizeof body, "To cast spells, you must first buy a spell book for %ld gold.", (LONG)SPELL_BOOK_GOLD);
    if (!kingdom_can_pay(kg, cost)) {
        strcat(body, " Unfortunately, you seem to be a little short of cash at the moment.");
        s.buttons = DLG_OK;
        run_dialog(&s, CS_PHASE_INFO, NULL, NULL);
        return;
    }
    strcat(body, " Do you wish to buy one?");
    s.buttons = DLG_YES_NO;
    if (run_dialog(&s, CS_PHASE_INFO, NULL, NULL) != DLG_BUTTON_YES)
        return;
    if (castle_give_spell_book(cs, &h->st)) {
        kingdom_pay(kg, cost);
        Printf("castle: %s bought a spell book\n", (ULONG)h->name);
        draw_resources();
    }
}

/* Castle::_openMageGuild */
static void guild_screen(void)
{
    CsInput in;
    BOOL done = FALSE, was_down = FALSE;
    const char *dflt = guest >= 0 && herostats_has_spell_book(&wd->heroes[guest].st)
                           ? "The spells the hero can learn have been added to their book."
                           : "The above spells are available here.";
    if (castle_mage_guild_level(cs) < 1 || !full_open())
        return;
    full_status = dflt;
    guild_render();
    phase = CS_PHASE_GUILD;
    q_tail = q_head;
    while (!done && !quit) {
        const char *st;
        BOOL down;
        int l;
        frame();
        st = in_box(mx, my, GW_EXIT_X, BAR_Y, 61, 19) ? "Exit Mage Guild" : dflt;
        down = lmb && in_box(mx, my, GW_EXIT_X, BAR_Y, 61, 19);
        if (st != full_status || down != was_down) {
            full_status = st;
            full_exit_down = was_down = down;
            guild_bar();
            ov_redraw(full_ov);
        }
        while (!done && pop(&in)) {
            unsigned sp;
            if (in.kind == CS_IN_KEY && ((in.code & 0x7F) == K_ESC || (in.code & 0x7F) == K_RETURN))
                done = TRUE;
            else if (in.kind == CS_IN_UP && in_box(in.x, in.y, GW_EXIT_X, BAR_Y, 61, 19))
                done = TRUE;
            else if ((in.kind == CS_IN_UP || in.kind == CS_IN_RIGHT) && (sp = (unsigned)guild_spell_at(in.x, in.y, &l))) {
                spell_popup(sp, in.kind == CS_IN_UP);
                phase = CS_PHASE_GUILD;
            }
        }
    }
    full_close();
    {
        static const char *const big[] = { "STONEBAK", "SPELLS", "WELLXTRA", "MAGEGLDK", "MAGEGLDB", "MAGEGLDS", "MAGEGLDW",
                                           "MAGEGLDZ", "MAGEGLDN" };
        int k;
        for (k = 0; k < 9; k++)
            bank_drop(big[k]);
    }
    phase = CS_PHASE_TOWN;
}

/* ---------------------------------------------------------------- the tavern (castle_tavern.cpp) */

#define TAV_W 188
#define TAV_H 100

/* AnimationDialogElement( TAVWIN, { 0, 1 }, 0 ): the frame, the room, the barkeep's frame f */
static void tavern_picture(Dialog *d, void *u, ULONG f)
{
    const SpriteRec *room = spr("TAVWIN", 1), *a;
    WORD x = (WORD)(d->area_x + (d->area_w - TAV_W) / 2), y = (WORD)(d->top_y + 17 + 10), ix = 3, iy = 3;
    unsigned k = ci_anim_index("TAVWIN", 0, (unsigned)f);
    (void)u;
    if (f == 0) {
        text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, d->top_y, d->area_w, 17, ci_name(race, BUILD_TAVERN), UI_FONT_NORMAL,
                      UI_TEXT_YELLOW, UI_ALIGN_CENTRE);
        canvas_spr(&d->cv, spr("TAVWIN", 0), x, y);
    }
    if (room) {
        ix = (WORD)((TAV_W - (WORD)room->w) / 2), iy = (WORD)((TAV_H - (WORD)room->h) / 2);
        canvas_spr(&d->cv, room, (WORD)(x + ix), (WORD)(y + iy));
    }
    if (k && (a = spr("TAVWIN", k)))
        canvas_spr(&d->cv, a, (WORD)(x + ix + a->ox), (WORD)(y + iy + a->oy));
}

static void tavern_dialog(void)
{
    static char body[400];
    char rumour[256];
    DlgSpec s;
    world_rumour(wd, rumour, sizeof rumour);
    strcpy(body, "A generous tip for the barkeep yields the following rumor:\n\n");
    strncat(body, rumour, sizeof body - strlen(body) - 1);
    memset(&s, 0, sizeof s);
    s.body = body;
    s.top_h = 17 + 10 + TAV_H + 10;
    s.buttons = DLG_OK;
    dlg_anim = tavern_picture;
    run_dialog(&s, CS_PHASE_MESSAGE, NULL, NULL);
    bank_drop("TAVWIN");
}

/* ---------------------------------------------------------------- the marketplace (dialog_marketplace.cpp) */

static struct {
    int from, to;          /* RS_*, -1 none (Resource::UNKNOWN) */
    ULONG seek, max_seek;  /* the scrollbar: trades of one unit (of what is bought, or sold for gold) */
    ULONG max_sell, max_buy;
    BOOL first;            /* firstExchange */
    int pressed;           /* CS_MK_* held down, -1 none */
    Dialog *d;
} mk;

#define MK_W 244

static ULONG mk_rate(void) { return trade_cost(kingdom_marketplaces(wd, cs->color), mk.from, mk.to); }
static BOOL mk_trading(void)
{
    return mk.from >= 0 && mk.to >= 0 && mk.from != mk.to && kg->res[mk.from] > 0 && (mk.to == RS_GOLD || mk.max_buy);
}
static ULONG mk_sell(void) { return mk.to == RS_GOLD ? mk.seek : mk.seek * mk_rate(); }
static ULONG mk_buy(void) { return mk.to == RS_GOLD ? mk.seek * mk_rate() : mk.seek; }

/* The clickable places, canvas relative (the dialog's text area is TradeWindowGUI's pos_rt). */
static BOOL mk_rect(int what, WORD *x, WORD *y, WORD *w, WORD *h)
{
    static const UBYTE cell[7][2] = { { 0, 0 }, { 37, 0 }, { 74, 0 }, { 0, 37 }, { 37, 37 }, { 74, 37 }, { 37, 74 } };
    Dialog *d = mk.d;
    WORD ox = d->area_x, oy = d->area_y;
    *w = 34, *h = 34;
    if (what < CS_MK_TO) {
        *x = (WORD)(ox + cell[what][0]), *y = (WORD)(oy + 190 + cell[what][1]);
        return TRUE;
    }
    if (what < CS_MK_LEFT) {
        *x = (WORD)(ox + 136 + cell[what - CS_MK_TO][0]), *y = (WORD)(oy + 190 + cell[what - CS_MK_TO][1]);
        return TRUE;
    }
    switch (what) {
    case CS_MK_LEFT: *x = (WORD)(ox + 11), *y = (WORD)(oy + 129), *w = 14, *h = 14; return mk_trading();
    case CS_MK_RIGHT: *x = (WORD)(ox + 220), *y = (WORD)(oy + 129), *w = 14, *h = 14; return mk_trading();
    case CS_MK_MAX:
        *w = (WORD)text_width("Max", UI_FONT_SMALL), *h = 11;
        *x = (WORD)(ox + (MK_W - *w) / 2 - 5), *y = (WORD)(oy + 80);
        return mk_trading();
    case CS_MK_TRADE: *x = (WORD)(ox + (MK_W - 96) / 2), *y = (WORD)(oy + 150), *w = 96, *h = 25; return mk_trading();
    case CS_MK_EXIT: *x = (WORD)(ox + 68 + (MK_W - 96) / 2), *y = (WORD)(oy + d->area_h - 25), *w = 96, *h = 25; return TRUE;
    default: return FALSE;
    }
}

static int mk_at(WORD sx, WORD sy)
{
    int k;
    for (k = 0; k <= CS_MK_EXIT; k++) {
        WORD x, y, w, h;
        if (mk_rect(k, &x, &y, &w, &h) && in_box((WORD)(sx - mk.d->x), (WORD)(sy - mk.d->y), x, y, w, h))
            return k;
    }
    return -1;
}

static void cv_text(Canvas *cv, WORD x, WORD y, const char *t, int font, int colour)
{
    text_draw(cv->plane, cv->bpr, x, y, t, font, colour);
}

/* fheroes2 multi-line Text::draw( x, y, width ): word-wrapped lines, each centred */
static void cv_wrapped(Canvas *cv, WORD x, WORD y, WORD w, const char *t)
{
    char line[64];
    while (*t) {
        int len = 0, last = -1;
        while (t[len] && len < 63) {
            line[len] = t[len];
            line[len + 1] = 0;
            if (t[len] == ' ')
                last = len;
            if (text_width(line, UI_FONT_NORMAL) > (UWORD)w) {
                if (last > 0)
                    len = last;
                break;
            }
            len++;
        }
        line[len] = 0;
        text_draw_box(cv->plane, cv->bpr, x, y, w, 17, line, UI_FONT_NORMAL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
        y += 17;
        t += len;
        while (*t == ' ')
            t++;
    }
}

static const char *const res_name[RS_COUNT] = { "wood", "mercury", "ore", "sulfur", "crystal", "gems", "gold" };

static void mk_draw(Dialog *d, void *u)
{
    Canvas *cv = &d->cv;
    WORD ox = d->area_x, oy = d->area_y, x, y, w, h;
    char t[120];
    int k;
    ULONG rate = mk_rate();
    (void)u;
    text_draw_box(cv->plane, cv->bpr, ox, (WORD)(oy + 2), MK_W, 17, "Marketplace", UI_FONT_NORMAL, UI_TEXT_YELLOW, UI_ALIGN_CENTRE);
    if (!mk_trading()) {
        cv_wrapped(cv, ox, (WORD)(oy + 32 + 2), MK_W,
                   mk.first && (mk.from == mk.to || !mk.max_buy || mk.from < 0 || mk.to < 0)
                       ? "Please inspect our fine wares. If you feel like offering a trade, click on the items you wish to trade with and for."
                       : "You have received quite a bargain. I expect to make no profit on the deal. Can I interest you in any of my other wares?");
    } else {
        const SpriteRec *bar = spr("TRADPOST", 1), *rf = spr("RESOURCE", (unsigned)mk.from), *rt = spr("RESOURCE", (unsigned)mk.to);
        WORD bw = bar ? (WORD)bar->w : 230, sx = (WORD)(ox + (MK_W - bw) / 2 + 22);
        canvas_spr(cv, bar, (WORD)(ox + (MK_W - bw) / 2 - 2), (WORD)(oy + 128));
        /* the slider over the scrollbar's 187 pixels */
        canvas_spr(cv, spr("TRADPOST", 2), (WORD)(sx + (mk.max_seek ? (LONG)(187 - 17) * (LONG)mk.seek / (LONG)mk.max_seek : 0)),
                   (WORD)(oy + 131 + 1));
        if (mk.to == RS_GOLD)
            fmt(t, sizeof t, "I can offer you %ld for 1 unit of %s.", (LONG)rate, (ULONG)res_name[mk.from]);
        else
            fmt(t, sizeof t, "I can offer you 1 unit of %s for %ld units of %s.", (ULONG)res_name[mk.to], (LONG)rate,
                (ULONG)res_name[mk.from]);
        cv_wrapped(cv, ox, (WORD)(oy + 32 + 2), MK_W, t);
        if (rf)
            canvas_spr(cv, rf, (WORD)(ox + (MK_W - (WORD)rf->w + 1) / 2 - 70), (WORD)(oy + 115 - (WORD)rf->h));
        if (rt)
            canvas_spr(cv, rt, (WORD)(ox + (MK_W - (WORD)rt->w + 1) / 2 + 70), (WORD)(oy + 115 - (WORD)rt->h));
        canvas_spr(cv, spr("TRADPOST", 0), (WORD)(ox + (MK_W - 43) / 2), (WORD)(oy + 90));
        cv_text(cv, (WORD)(ox + (MK_W - (WORD)text_width("Max", UI_FONT_SMALL)) / 2 - 5), (WORD)(oy + 80 + 2), "Max", UI_FONT_SMALL,
                UI_TEXT_YELLOW);
        cv_text(cv, (WORD)(ox + (MK_W - (WORD)text_width("Min", UI_FONT_SMALL)) / 2 - 5), (WORD)(oy + 103 + 2), "Min", UI_FONT_SMALL,
                UI_TEXT_YELLOW);
        cv_text(cv, (WORD)(ox + (MK_W - (WORD)text_width("Qty to trade", UI_FONT_SMALL)) / 2), (WORD)(oy + 115 + 2), "Qty to trade",
                UI_FONT_SMALL, UI_TEXT_WHITE);
        mk_rect(CS_MK_LEFT, &x, &y, &w, &h);
        canvas_spr(cv, spr("TRADPOST", mk.pressed == CS_MK_LEFT ? 4 : 3), x, y);
        mk_rect(CS_MK_RIGHT, &x, &y, &w, &h);
        canvas_spr(cv, spr("TRADPOST", mk.pressed == CS_MK_RIGHT ? 6 : 5), x, y);
        mk_rect(CS_MK_TRADE, &x, &y, &w, &h);
        canvas_spr(cv, spr("TRADPOST", mk.pressed == CS_MK_TRADE ? 16 : 15), x, y);
        /* RedrawInfoBuySell */
        fmt(t, sizeof t, "-%ld (%ld)", (LONG)mk_sell(), (LONG)(mk.max_sell - mk_sell()));
        cv_text(cv, (WORD)(ox + MK_W / 2 - 70 - ((WORD)text_width(t, UI_FONT_SMALL) + 1) / 2), (WORD)(oy + 116), t, UI_FONT_SMALL,
                UI_TEXT_WHITE);
        fmt(t, sizeof t, "+%ld (%ld)", (LONG)mk_buy(), (LONG)(kg->res[mk.to] + (LONG)mk_buy()));
        cv_text(cv, (WORD)(ox + MK_W / 2 + 70 - ((WORD)text_width(t, UI_FONT_SMALL) + 1) / 2), (WORD)(oy + 116), t, UI_FONT_SMALL,
                UI_TEXT_WHITE);
    }
    /* the two resource panels (RedrawFromResource, RedrawToResource) */
    cv_text(cv, (WORD)(ox + (108 - (WORD)text_width("Your Resources", UI_FONT_SMALL)) / 2), (WORD)(oy + 190 - 15 + 2), "Your Resources",
            UI_FONT_SMALL, UI_TEXT_WHITE);
    cv_text(cv, (WORD)(ox + 136 + (108 - (WORD)text_width("Available Trades", UI_FONT_SMALL)) / 2), (WORD)(oy + 190 - 15 + 2),
            "Available Trades", UI_FONT_SMALL, UI_TEXT_WHITE);
    for (k = 0; k < RS_COUNT; k++) {
        mk_rect(CS_MK_FROM + k, &x, &y, &w, &h);
        canvas_spr(cv, spr("TRADPOST", (unsigned)(7 + k)), x, y);
        num(t, kg->res[k]);
        cv_text(cv, (WORD)(x + (34 - (WORD)text_width(t, UI_FONT_SMALL)) / 2), (WORD)(y + 23), t, UI_FONT_SMALL, UI_TEXT_WHITE);
        if (mk.from == k)
            canvas_spr(cv, spr("TRADPOST", 14), (WORD)(x - 2), (WORD)(y - 2));
        mk_rect(CS_MK_TO + k, &x, &y, &w, &h);
        canvas_spr(cv, spr("TRADPOST", (unsigned)(7 + k)), x, y);
        if (mk.from >= 0) {
            if (mk.from == k)
                strcpy(t, "n/a");
            else
                fmt(t, sizeof t, "1/%ld", (LONG)trade_cost(kingdom_marketplaces(wd, cs->color), mk.from, k));
            cv_text(cv, (WORD)(x + (34 - (WORD)text_width(t, UI_FONT_SMALL)) / 2), (WORD)(y + 23), t, UI_FONT_SMALL, UI_TEXT_WHITE);
        }
        if (mk.to == k && mk.from >= 0)
            canvas_spr(cv, spr("TRADPOST", 14), (WORD)(x - 2), (WORD)(y - 2));
    }
    mk_rect(CS_MK_EXIT, &x, &y, &w, &h);
    canvas_spr(cv, spr("TRADPOST", mk.pressed == CS_MK_EXIT ? 18 : 17), x, y);
}

/* the click from / to: the new maxima, the quantity back to nothing */
static void mk_select(void)
{
    ULONG rate = mk_rate();
    mk.max_sell = mk.from >= 0 && kg->res[mk.from] > 0 ? (ULONG)kg->res[mk.from] : 0;
    mk.max_buy = rate ? (mk.to == RS_GOLD ? mk.max_sell * rate : mk.max_sell / rate) : 0;
    mk.max_seek = mk.to == RS_GOLD ? mk.max_sell : mk.max_buy;
    mk.seek = 0;
}

/* One input of Dialog::Marketplace's loop: 1 redraw, -1 close, 0 nothing. */
static int mk_input(const CsInput *in)
{
    int k = mk_at(in->x, in->y);
    if (in->kind == CS_IN_KEY)
        return (in->code & 0x7F) == K_ESC || (in->code & 0x7F) == K_RETURN ? -1 : 0;
    if (in->kind == CS_IN_DOWN) {
        if (k == CS_MK_LEFT || k == CS_MK_RIGHT || k == CS_MK_TRADE || k == CS_MK_EXIT) {
            mk.pressed = k;
            return 1;
        }
        /* the scrollbar: the slider to where it was clicked */
        if (mk_trading() && mk.max_seek) {
            WORD sx = (WORD)(mk.d->x + mk.d->area_x + (MK_W - 230) / 2 + 22), sy = (WORD)(mk.d->y + mk.d->area_y + 131);
            if (in_box(in->x, in->y, sx, sy, 187, 11)) {
                LONG p = in->x - sx - 8;
                mk.seek = p <= 0 ? 0 : (ULONG)((p * (LONG)mk.max_seek + (187 - 17) / 2) / (187 - 17));
                if (mk.seek > mk.max_seek)
                    mk.seek = mk.max_seek;
                return 1;
            }
        }
        return 0;
    }
    if (in->kind == CS_IN_RIGHT)
        return 0;
    if (in->kind != CS_IN_UP)
        return 0;
    if (mk.pressed >= 0 && k != mk.pressed) {
        mk.pressed = -1;
        return 1;
    }
    mk.pressed = -1;
    if (k == CS_MK_EXIT)
        return -1;
    if (k >= CS_MK_FROM && k < CS_MK_TO) {
        mk.from = k - CS_MK_FROM;
        mk_select();
    } else if (k >= CS_MK_TO && k < CS_MK_LEFT) {
        mk.to = k - CS_MK_TO;
        mk_select();
    } else if (k == CS_MK_LEFT) {
        if (mk.seek)
            mk.seek--;
    } else if (k == CS_MK_RIGHT) {
        if (mk.seek < mk.max_seek)
            mk.seek++;
    } else if (k == CS_MK_MAX) {
        mk.seek = mk.max_seek;
    } else if (k == CS_MK_TRADE && mk.seek) {
        ULONG sell = mk_sell(), buy = mk_buy();
        kg->res[mk.from] -= (LONG)sell;
        kg->res[mk.to] += (LONG)buy;
        Printf("castle: traded %ld %s for %ld %s\n", (LONG)sell, (ULONG)res_name[mk.from], (LONG)buy, (ULONG)res_name[mk.to]);
        mk.first = FALSE;
        mk.from = mk.to = -1;
        mk_select();
    } else
        return 0;
    return 1;
}

static void market_dialog(void)
{
    DlgSpec s;
    CsInput in;
    int o, was = phase, r = 0;
    BOOL was_frozen = frozen;
    memset(&mk, 0, sizeof mk);
    mk.from = mk.to = -1;
    mk.first = TRUE;
    mk.pressed = -1;
    memset(&s, 0, sizeof s);
    s.buttons = DLG_NO_BUTTONS;
    s.top_h = 297 + 40 - 10; /* FrameBox( 297, true ): the box and its buttons' row */
    if (!dialog_layout(&dlg, &s, SCR_H))
        return;
    mk.d = &dlg;
    note_fast();
    frozen = TRUE;
    grab(dlg.cv.plane, dlg.cv.bpr, dlg.x, dlg.y, dlg.cv.w, dlg.cv.h);
    dialog_render(&dlg);
    mk_draw(&dlg, NULL);
    o = ov_push(dlg.cv.plane, dlg.cv.bpr, dlg.x, dlg.y, dlg.cv.w, dlg.cv.h);
    dlg_open = TRUE;
    phase = CS_PHASE_MARKET;
    q_tail = q_head;
    while (r >= 0 && !quit) {
        frame();
        while (r >= 0 && pop(&in))
            if ((r = mk_input(&in)) > 0) {
                dialog_render(&dlg); /* the frame is opaque inside: drawing it again clears the box */
                mk_draw(&dlg, NULL);
                ov_redraw(o);
            }
    }
    ov_pop(o);
    dlg_open = FALSE;
    mk.d = NULL;
    dialog_free(&dlg);
    frame();
    frozen = was_frozen;
    phase = was;
    q_tail = q_head;
    bank_drop("TRADPOST");
    draw_resources();
}

/* ---------------------------------------------------------------- the shipyard (dialog_buyboat.cpp) */

static void boat_picture(Dialog *d, void *u)
{
    const SpriteRec *b = spr("BOATWIND", 0);
    WORD y = d->top_y, bh = b ? (WORD)b->h : 58;
    (void)u;
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, y, d->area_w, 17, "Build a new ship:", UI_FONT_NORMAL, UI_TEXT_WHITE,
                  UI_ALIGN_CENTRE);
    if (b)
        canvas_spr(&d->cv, b, (WORD)(d->area_x + (d->area_w - (WORD)b->w) / 2), (WORD)(y + 17 + 10));
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(y + 17 + 10 + bh + 10), d->area_w, 17, "Resource cost:",
                  UI_FONT_NORMAL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
}

/* Dialog::BuyBoat( AllowBuyBoat( true ) ), then Castle::BuyBoat */
static void shipyard_dialog(void)
{
    static char cap[2][12];
    DlgSpec s;
    int32_t cost[RS_COUNT], ch[2];
    const SpriteRec *b = spr("BOATWIND", 0);
    BOOL allow;
    int n;
    memset(cost, 0, sizeof cost);
    cost[RS_GOLD] = BOAT_COST_GOLD;
    cost[RS_WOOD] = BOAT_COST_WOOD;
    allow = kingdom_can_pay(kg, cost) && !castle_has_boat(wd, ctx->castle) && castle_boat_tile(wd, ctx->castle) >= 0;
    memset(&s, 0, sizeof s);
    s.top_h = (WORD)(17 + 10 + (b ? b->h : 58) + 10 + 17);
    s.buttons = allow ? DLG_OK_CANCEL : DLG_OK;
    num(cap[0], BOAT_COST_GOLD);
    num(cap[1], BOAT_COST_WOOD);
    s.nicons = 2;
    s.icons[0].bank = BANK_RESOURCE, s.icons[0].index = RS_GOLD, strcpy(s.icons[0].caption, cap[0]);
    s.icons[1].bank = BANK_RESOURCE, s.icons[1].index = RS_WOOD, strcpy(s.icons[1].caption, cap[1]);
    if (run_dialog(&s, CS_PHASE_INFO, boat_picture, NULL) == DLG_BUTTON_OK && allow &&
        (n = castle_buy_boat(wd, ctx->castle, ch, 2)) > 0) {
        note_changed(ch, n);
        sfx_play(M82_BUILDTWN, SFX_ANY, SFX_PRI_NORMAL);
        Printf("castle: bought a boat\n");
        town_changed();
    }
    bank_drop("BOATWIND");
}

/* ---------------------------------------------------------------- the well (castle_well.cpp) */

static const UWORD well_off[CASTLE_DWELLINGS][2] = { { 0, 1 }, { 0, 151 }, { 0, 301 }, { 314, 1 }, { 314, 151 }, { 314, 301 } };

static const char *speed_name(unsigned s) /* Speed::String */
{
    static const char *const n[10] = { "Standing", "Crawling", "Very Slow", "Slow", "Average", "Fast", "Very Fast", "Ultra Fast",
                                       "Blazing", "Instant" };
    return s < 10 ? n[s] : "";
}

static void well_text_c(WORD cx, WORD y, const char *t, int font, int colour)
{
    text_centre(&full, cx, y, t, font, colour);
}

/* _wellRedrawBackground and _wellRedrawAvailableMonsters */
static void well_render(void)
{
    static const UBYTE pic[CASTLE_DWELLINGS] = { 19, 20, 21, 22, 23, 24 };
    int l;
    char t[48];
    draw(&full, "WELLBKG", 0, 0, 0);
    draw(&full, "WELLXTRA", full_exit_down ? 1 : 0, GW_EXIT_X, BAR_Y);
    full_text_bar(0, GW_EXIT_X, "Town Population Information and Statistics");
    for (l = 0; l < CASTLE_DWELLINGS; l++) {
        ULONG base = DWELLING_MONSTER1 << l, d = castle_actual_dwelling(cs, base);
        unsigned m = dwelling_monster(race, d), idx = pic[l];
        const MonsterInfo *mi = monster_info(m);
        const SpriteRec *p = spr(mon_portrait(m), 0);
        WORD ox = (WORD)well_off[l][0], oy = (WORD)well_off[l][1], cx = (WORD)(ox + 269), y = (WORD)(oy + 22);
        if (l > 0 && (cs->buildings & (DWELLING_UPGRADE2 << (l - 1))))
            idx = (unsigned)(25 + l - 1);
        if (l == 5 && (cs->buildings & DWELLING_UPGRADE7))
            idx = 30;
        draw(&full, ci_picture_icn(race), idx, (WORD)(ox + 21), (WORD)(oy + 35));
        well_text_c((WORD)(ox + 86), (WORD)(oy + 104), ci_name(race, d), UI_FONT_SMALL, UI_TEXT_WHITE);
        well_text_c((WORD)(ox + 122), (WORD)(oy + 19), mi->plural, UI_FONT_SMALL, UI_TEXT_WHITE);
        /* fheroes2 animates the monster here (RandomMonsterAnimation): its portrait instead */
        if (p) {
            BRect c;
            c.x0 = (WORD)((ox + 160) & ~15), c.y0 = (WORD)(oy + 20), c.x1 = (WORD)((ox + 240) & ~15), c.y1 = (WORD)(oy + 125);
            put_img(&full, p, (WORD)(ox + 193 - (WORD)p->w / 2 + 8), (WORD)(oy + 124 - (WORD)p->h), &c);
        }
        fmt(t, sizeof t, "Attack: %ld", (LONG)mi->attack);
        well_text_c(cx, y, t, UI_FONT_SMALL, UI_TEXT_WHITE), y += 11;
        fmt(t, sizeof t, "Defense: %ld", (LONG)mi->defense);
        well_text_c(cx, y, t, UI_FONT_SMALL, UI_TEXT_WHITE), y += 11;
        if (mi->dmg_min != mi->dmg_max)
            fmt(t, sizeof t, "Damage: %ld-%ld", (LONG)mi->dmg_min, (LONG)mi->dmg_max);
        else
            fmt(t, sizeof t, "Damage: %ld", (LONG)mi->dmg_min);
        well_text_c(cx, y, t, UI_FONT_SMALL, UI_TEXT_WHITE), y += 11;
        fmt(t, sizeof t, "HP: %ld", (LONG)mi->hp);
        well_text_c(cx, y, t, UI_FONT_SMALL, UI_TEXT_WHITE), y += 22;
        well_text_c(cx, y, "Speed:", UI_FONT_SMALL, UI_TEXT_WHITE), y += 11;
        well_text_c(cx, y, speed_name(mi->speed), UI_FONT_SMALL, UI_TEXT_WHITE), y += 22;
        if (cs->buildings & base) {
            ULONG g = mi->growth + (built(BUILD_WELL) ? 2 : 0) + (l == 0 && built(BUILD_WEL2) ? 8 : 0);
            well_text_c(cx, y, "Growth", UI_FONT_SMALL, UI_TEXT_WHITE), y += 11;
            fmt(t, sizeof t, "+ %ld / week", (LONG)g);
            well_text_c(cx, y, t, UI_FONT_SMALL, UI_TEXT_WHITE);
            /* "Available:" and the population */
            num(t, cs->dwelling[l]);
            text(&full, (WORD)(ox + 20 + 109 - (WORD)text_width(t, UI_FONT_NORMAL) / 2), (WORD)(oy + 120), t, UI_FONT_NORMAL,
                 UI_TEXT_YELLOW);
            text(&full, (WORD)(ox + 20 + (106 - (WORD)text_width("Available:", UI_FONT_SMALL)) / 2), (WORD)(oy + 122), "Available:",
                 UI_FONT_SMALL, UI_TEXT_WHITE);
        }
    }
    full_redraw();
}

static int well_dwelling_at(WORD x, WORD y)
{
    int l;
    for (l = 0; l < CASTLE_DWELLINGS; l++)
        if (in_box(x, y, (WORD)(20 + well_off[l][0]), (WORD)(18 + well_off[l][1] - 1), 288, 124))
            return l;
    return -1;
}

/* Castle::_openWell (without the MAX button fheroes2 added) */
static void well_screen(void)
{
    CsInput in;
    BOOL done = FALSE, was_down = FALSE;
    if (!full_open())
        return;
    well_render();
    phase = CS_PHASE_WELL;
    q_tail = q_head;
    while (!done && !quit) {
        BOOL down;
        int l;
        frame();
        down = lmb && in_box(mx, my, GW_EXIT_X, BAR_Y, 61, 19);
        if (down != was_down) {
            full_exit_down = was_down = down;
            draw(&full, "WELLXTRA", down ? 1 : 0, GW_EXIT_X, BAR_Y);
            mark(GW_EXIT_X, BAR_Y, 61, 19);
            ov_redraw(full_ov);
        }
        while (!done && pop(&in)) {
            if (in.kind == CS_IN_KEY && ((in.code & 0x7F) == K_ESC || (in.code & 0x7F) == K_RETURN))
                done = TRUE;
            else if (in.kind == CS_IN_UP && in_box(in.x, in.y, GW_EXIT_X, BAR_Y, 61, 19))
                done = TRUE;
            else if (in.kind == CS_IN_UP && (l = well_dwelling_at(in.x, in.y)) >= 0 && built(DWELLING_MONSTER1 << l)) {
                recruit((unsigned)l);
                phase = CS_PHASE_WELL;
                well_render();
                ov_redraw(full_ov);
            }
        }
    }
    full_close();
    bank_drop("WELLBKG");
    bank_drop("WELLXTRA");
    bank_drop(ci_picture_icn(race));
    phase = CS_PHASE_TOWN;
}

/* ---------------------------------------------------------------- the thieves' guild (dialog_thievesguild.cpp) */

/* Kingdom::GetBestHero (the strongest army), -1 if the kingdom has no hero */
static int tg_best_hero(UBYTE c)
{
    int i, best = -1;
    ULONG s = 0;
    for (i = 0; i < wd->nheroes; i++) {
        const Hero *h = &wd->heroes[i];
        if (h->gone || h->color != c)
            continue;
        if (best < 0 || army_strength(&h->st.army) > s)
            best = i, s = army_strength(&h->st.army);
    }
    return best;
}

/* Kingdom::GetStrongestMonster over the heroes' and the castles' armies */
static unsigned tg_best_monster(UBYTE c)
{
    unsigned best = MON_UNKNOWN, k;
    int i;
    for (i = -wd->ncastles; i < wd->nheroes; i++) {
        const Army *a;
        if (i < 0) {
            if (wd->castles[-i - 1].color != c)
                continue;
            a = &wd->castles[-i - 1].army;
        } else {
            if (wd->heroes[i].gone || wd->heroes[i].color != c)
                continue;
            a = &wd->heroes[i].st.army;
        }
        for (k = 0; k < ARMY_SLOTS; k++)
            if (troop_is_valid(&a->t[k]) && monster_info(a->t[k].monster)->strength100 > monster_info(best)->strength100)
                best = a->t[k].monster;
    }
    return best;
}

/* The value of ranking row r for kingdom c */
static LONG tg_value(int r, UBYTE c)
{
    const Kingdom *k = &wd->kingdoms[c];
    LONG v = 0;
    int i, j;
    switch (r) {
    case 0: case 1: /* towns, castles */
        for (i = 0; i < wd->ncastles; i++)
            if (wd->castles[i].color == c && (castle_is_castle(&wd->castles[i]) != 0) == (r == 1))
                v++;
        return v;
    case 2: return kingdom_hero_count(wd, c);
    case 3: return k->res[RS_GOLD];
    case 4: return k->res[RS_WOOD] + k->res[RS_ORE];
    case 5: return k->res[RS_GEMS] + k->res[RS_CRYSTAL] + k->res[RS_SULFUR] + k->res[RS_MERCURY];
    case 6: { /* CountVisitedObjects( OBJ_OBELISK ) */
        const TileState *ts = tilestate_of(wd);
        if (ts)
            for (i = 0; i < ts->kingdom_visits[c].n; i++)
                v += ts->kingdom_visits[c].v[i].type == OBJ_OBELISK;
        return v;
    }
    case 7: /* GetCountArtifacts: what the heroes carry, the spell book not counted */
        for (i = 0; i < wd->nheroes; i++)
            if (!wd->heroes[i].gone && wd->heroes[i].color == c)
                for (j = 0; j < HERO_ARTIFACTS; j++)
                    v += wd->heroes[i].st.artifacts[j] != ART_UNKNOWN && wd->heroes[i].st.artifacts[j] != ART_MAGIC_BOOK;
        return v;
    case 8: /* GetArmiesStrength */
        for (i = 0; i < wd->nheroes; i++)
            if (!wd->heroes[i].gone && wd->heroes[i].color == c)
                v += (LONG)army_strength(&wd->heroes[i].st.army);
        for (i = 0; i < wd->ncastles; i++)
            if (wd->castles[i].color == c)
                v += (LONG)army_strength(&wd->castles[i].army);
        return v;
    default: { /* GetIncome().gold */
        UBYTE mines[RS_COUNT];
        int32_t inc[RS_COUNT];
        action_mines_owned(wd, c, mines);
        kingdom_income(k, wd->castles, wd->ncastles, mines, 0, inc);
        return inc[RS_GOLD];
    }
    }
}

/* drawFlags: the kingdoms grouped by value, best first, a column of flags per group */
static void tg_flags(int r, const UBYTE *colors, int n, WORD y)
{
    LONG val[6];
    UBYTE used[6];
    int i, g = 0;
    const SpriteRec *f = spr("TOWNWIND", 22);
    WORD fw = f ? (WORD)f->w : 18;
    for (i = 0; i < n; i++)
        val[i] = tg_value(r, colors[i]), used[i] = 0;
    for (g = 0; g < n; g++) {
        int best = -1, cnt = 0;
        WORD x;
        for (i = 0; i < n; i++)
            if (!used[i] && (best < 0 || val[i] > val[best]))
                best = i;
        if (best < 0)
            break;
        for (i = 0; i < n; i++)
            cnt += !used[i] && val[i] == val[best];
        x = (WORD)(264 + g * 68 - cnt * fw / 2 + 3);
        for (i = 0; i < n; i++)
            if (!used[i] && val[i] == val[best]) {
                draw(&full, "TOWNWIND", (unsigned)(22 + colors[i]), x, (WORD)(y - 4));
                x += fw;
                used[i] = 1;
            }
    }
}

static void tg_render(void)
{
    static const char *const order[6] = { "1st", "2nd", "3rd", "4th", "5th", "6th" };
    static const char *const rows[10] = { "Number of Towns:", "Number of Castles:", "Number of Heroes:", "Gold in Treasury:",
                                          "Wood & Ore:", "Gems, Cr, Slf & Mer:", "Obelisks Found:", "Artifacts:",
                                          "Total Army Strength:", "Income:" };
    static const UBYTE need[10] = { 0, 0, 0, 1, 1, 2, 2, 3, 3, 4 }; /* guilds the row needs, more than */
    static const char *const cname[6] = { "Blue", "Green", "Red", "Yellow", "Orange", "Purple" };
    UBYTE colors[6];
    int n = 0, c, r, guilds = 0, i;
    WORD y, x;
    Canvas cv;
    for (c = 0; c < 6; c++)
        if (wd->kingdoms[c].playing)
            colors[n++] = (UBYTE)c;
    for (i = 0; i < wd->ncastles; i++)
        guilds += wd->castles[i].color == cs->color && (wd->castles[i].buildings & BUILD_THIEVESGUILD) != 0;
    draw(&full, "STONEBAK", 0, 0, 0);
    for (i = 0; i < n; i++)
        text_centre(&full, (WORD)(264 + i * 68), 3, order[i], UI_FONT_NORMAL, UI_TEXT_WHITE);
    /* the status bar: SMALLBAR in two halves around the EXIT button */
    full_part("SMALLBAR", 0, 1, 0, SCR_W / 2, 19, 0, BAR_Y);
    {
        const SpriteRec *b = spr("SMALLBAR", 0);
        WORD bw = b ? (WORD)b->w : 598;
        full_part("SMALLBAR", 0, (WORD)(bw - SCR_W / 2 + 61 - 1), 0, (WORD)(SCR_W / 2 - 61 + 1), 19, SCR_W / 2, BAR_Y);
    }
    draw(&full, "WELLXTRA", full_exit_down ? 1 : 0, GW_EXIT_X, BAR_Y);
    text(&full, (WORD)((SCR_W - 61 - (WORD)text_width("Thieves' Guild: Player Rankings", UI_FONT_NORMAL)) / 2), 464,
         "Thieves' Guild: Player Rankings", UI_FONT_NORMAL, UI_TEXT_WHITE);
    for (r = 0, y = 31; r < 10; r++, y += 24) {
        text(&full, (WORD)(207 - (WORD)text_width(rows[r], UI_FONT_NORMAL)), y, rows[r], UI_FONT_NORMAL, UI_TEXT_WHITE);
        if (guilds > need[r])
            tg_flags(r, colors, n, y);
    }
    for (i = 0; i < n; i++)
        text_centre(&full, (WORD)(264 + i * 68), (WORD)(y + ((i & 1) ? 15 : 0)), cname[colors[i]], UI_FONT_NORMAL, UI_TEXT_WHITE);
    y += 38;
    text(&full, (WORD)(207 - (WORD)text_width("Best Hero:", UI_FONT_NORMAL)), y, "Best Hero:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    y -= 4;
    surf_canvas(&full, &cv);
    for (i = 0, x = 264 + 1; i < n; i++, x += 68) {
        int h = tg_best_hero(colors[i]);
        LONG id;
        const HeroStats *s;
        if (h < 0)
            continue;
        s = &wd->heroes[h].st;
        if ((id = sprite_id(BANK_LOCATORS, 22)) >= 0)
            canvas_sprite(&cv, BANK_LOCATORS, 22, (WORD)(x - (WORD)sprites[id].w / 2), (WORD)(y - 4), FALSE);
        if ((id = sprite_id(BANK_MINIPORT, PORTRAIT_INDEX(wd->heroes[h].portrait))) >= 0)
            canvas_sprite(&cv, BANK_MINIPORT, PORTRAIT_INDEX(wd->heroes[h].portrait), (WORD)(x - (WORD)sprites[id].w / 2), y, FALSE);
        if (guilds > 1) { /* drawHeroStats */
            static const char *const st[4] = { "Att.", "Def.", "Power", "Knowl" };
            LONG v[4];
            int k;
            char t[8];
            v[0] = herostats_attack(s), v[1] = herostats_defense(s), v[2] = herostats_power(s), v[3] = herostats_knowledge(s);
            for (k = 0; k < 4; k++) {
                text(&full, (WORD)(x - 26), (WORD)(y + 34 + 11 * k), st[k], UI_FONT_SMALL, UI_TEXT_WHITE);
                num(t, v[k]);
                text(&full, (WORD)(x - 26 + 50 - (WORD)text_width(t, UI_FONT_SMALL)), (WORD)(y + 34 + 11 * k), t, UI_FONT_SMALL,
                     UI_TEXT_WHITE);
            }
        }
    }
    y += 47;
    text(&full, (WORD)(207 - (WORD)text_width("Best Hero Stats:", UI_FONT_NORMAL)), y, "Best Hero Stats:", UI_FONT_NORMAL,
         UI_TEXT_WHITE);
    y += 42;
    text(&full, (WORD)(207 - (WORD)text_width("Personality:", UI_FONT_NORMAL)), y, "Personality:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    y += 3;
    if (guilds > 2) /* fheroes2's AI personalities (Warrior, Builder, Explorer) are not ported: "Computer" */
        for (i = 0; i < n; i++)
            text_centre(&full, (WORD)(264 + i * 68), y, wd->kingdoms[colors[i]].control == CONTROL_HUMAN ? "Human" : "Computer",
                        UI_FONT_SMALL, UI_TEXT_WHITE);
    y += 32;
    text(&full, (WORD)(207 - (WORD)text_width("Best Monster:", UI_FONT_NORMAL)), y, "Best Monster:", UI_FONT_NORMAL, UI_TEXT_WHITE);
    y += 8;
    if (guilds > 3)
        for (i = 0; i < n; i++) {
            unsigned m = tg_best_monster(colors[i]);
            LONG id = m ? sprite_id(ICN_MONS32, m - 1) : -1;
            if (id >= 0)
                canvas_sprite(&cv, ICN_MONS32, (UWORD)(m - 1), (WORD)(264 + i * 68 - (WORD)sprites[id].w / 2),
                              (WORD)(y - (WORD)sprites[id].h / 2), FALSE);
        }
    full_redraw();
}

/* Dialog::ThievesGuild( false ) */
static void thieves_screen(void)
{
    CsInput in;
    BOOL done = FALSE, was_down = FALSE;
    if (!full_open())
        return;
    tg_render();
    phase = CS_PHASE_WELL; /* (the same kind of window: EXIT at the same place) */
    q_tail = q_head;
    while (!done && !quit) {
        BOOL down;
        frame();
        down = lmb && in_box(mx, my, GW_EXIT_X, BAR_Y, 61, 19);
        if (down != was_down) {
            full_exit_down = was_down = down;
            draw(&full, "WELLXTRA", down ? 1 : 0, GW_EXIT_X, BAR_Y);
            mark(GW_EXIT_X, BAR_Y, 61, 19);
            ov_redraw(full_ov);
        }
        while (!done && pop(&in))
            if ((in.kind == CS_IN_KEY && ((in.code & 0x7F) == K_ESC || (in.code & 0x7F) == K_RETURN)) ||
                (in.kind == CS_IN_UP && in_box(in.x, in.y, GW_EXIT_X, BAR_Y, 61, 19)))
                done = TRUE;
    }
    full_close();
    bank_drop("STONEBAK");
    bank_drop("WELLXTRA");
    phase = CS_PHASE_TOWN;
}

/* ---------------------------------------------------------------- the town's buildings */

/* The building under (x, y): the last in drawing order whose area holds it (built ones). */
static ULONG building_at(WORD x, WORD y)
{
    const ULONG *pr = ci_priorities(race);
    int n, i, k;
    for (n = 0; pr[n] != BUILD_NOTHING; n++)
        ;
    for (i = n - 1; i >= 0; i--) {
        CiRect a[2];
        int na;
        if (!built(pr[i]))
            continue;
        na = ci_areas(race, pr[i], a);
        for (k = 0; k < na; k++)
            if (in_box(x, y, a[k].x, a[k].y, a[k].w, a[k].h))
                return pr[i];
    }
    return BUILD_NOTHING;
}

static void building_message(ULONG b, const char *todo)
{
    static char body[400];
    ci_description(race, b, body, sizeof body);
    if (todo) {
        strcat(body, "\n\n");
        strcat(body, todo);
    }
    message(ci_name(race, b), body);
}

/* The castle dialog's reaction to a click on a building. */
static void building_click(ULONG b)
{
    ULONG d = castle_actual_dwelling(cs, b);
    int lvl;
    if (b & BUILD_MAGEGUILD) {
        offer_spell_book(); /* purchaseSpellBookIfNecessary */
        guild_screen();
        return;
    }
    if (d != BUILD_NOTHING && (lvl = castle_dwelling_level(d)) >= 0) {
        recruit((unsigned)lvl);
        return;
    }
    switch (b) {
    case BUILD_THIEVESGUILD: thieves_screen(); break;
    case BUILD_TAVERN: tavern_dialog(); break;
    case BUILD_SHIPYARD: shipyard_dialog(); break;
    case BUILD_MARKETPLACE: market_dialog(); break;
    case BUILD_WELL: well_screen(); break;
    case BUILD_TENT: {
        BInfo bi;
        if (!castle_may_build_castle(cs)) {
            message("Town", "This town may not be upgraded to a castle.");
            break;
        }
        binfo(&bi, BUILD_CASTLE, 0, 0);
        if (buy_dialog(&bi, TRUE))
            do_build(BUILD_CASTLE);
        break;
    }
    case BUILD_CASTLE: {
        ULONG nb = construction_dialog();
        if (nb != BUILD_NOTHING)
            do_build(nb);
        else if (menu_hired >= 0)
            hired(menu_hired);
        break;
    }
    default: /* captain, statue, WEL2, moat, SPEC, shrine */
        building_message(b, NULL);
        break;
    }
}

/* buildingStatusMessage */
static void building_status(ULONG b, char *s, int n)
{
    if (b & (DWELLING_MONSTERS | DWELLING_UPGRADES)) {
        char m[32];
        lower_into(m, monster_info(dwelling_monster(race, b))->plural, sizeof m);
        fmt(s, n, "Recruit %s", (ULONG)m);
    } else
        fmt(s, n, "%s", (ULONG)ci_name(race, b));
}

/* ---------------------------------------------------------------- the army bars (ArmyBar) */

static BOOL slot_at(WORD x, WORD y, int *bar, int *slot)
{
    int b, i;
    for (b = 0; b < 2; b++) {
        if (b == 1 && guest < 0)
            break;
        for (i = 0; i < ARMY_SLOTS; i++)
            if (in_box(x, y, (WORD)(BAR_X + i * SLOT_STEP), b ? SIGN2_Y : SIGN1_Y, SLOT_W, SLOT_H)) {
                *bar = b;
                *slot = i;
                return TRUE;
            }
    }
    return FALSE;
}

/* ArmyBar::ActionBarLeftMouseSingleClick between the garrison and the hero: select a troop,
 * then click another slot to move, merge or swap. The hero keeps at least one troop. */
static void army_click(int bar, int slot)
{
    Army *a, *b;
    Troop *s, *t;
    if (sel_bar < 0) {
        a = bar_army(bar);
        if (a && troop_is_valid(&a->t[slot])) {
            sel_bar = bar, sel_slot = slot;
            draw_slot(bar, slot);
        }
        return;
    }
    a = bar_army(sel_bar);
    b = bar_army(bar);
    s = &a->t[sel_slot];
    t = &b->t[slot];
    if (!(bar == sel_bar && slot == sel_slot)) {
        BOOL hero_loses = sel_bar == 1 && bar == 0 && army_troop_count(a) == 1 &&
                          (!troop_is_valid(t) || t->monster == s->monster);
        if (hero_loses)
            message(NULL, "The hero cannot be left without an army.");
        else if (troop_is_valid(t) && t->monster == s->monster) {
            ULONG n = (ULONG)t->count + s->count;
            t->count = (uint16_t)(n > 65535 ? 65535 : n);
            s->count = 0;
            s->monster = MON_UNKNOWN;
        } else {
            Troop tmp = *t;
            *t = *s;
            *s = tmp;
        }
    }
    sel_bar = sel_slot = -1;
    draw_armies();
}

/* ---------------------------------------------------------------- the hero screen */

static BOOL chip_take(void);
static void chip_give(void);
static void show_first(void);
static void show_blank(void);

/* The visiting hero's screen (heroscreen.h) on the fscreen.h display: the castle screen hands
 * its chip buffers over (the hero screen takes two of its own) and shows the town again after.
 * Its fast RAM (the composite, the bottom bar, the banks) stays. */
static void hero_screen(void)
{
    static HeroScreenCtx hc;
    memset(&hc, 0, sizeof hc);
    hc.dir = ctx->dir;
    hc.palette = ctx->palette;
    hc.pointer = ctx->pointer;
    hc.world = wd;
    hc.hero = guest;
    hc.hook = ctx->hero_hook;
    hc.hook_user = ctx->hero_hook_user;
    if (sel_bar >= 0) {
        sel_bar = sel_slot = -1;
        draw_armies();
    }
    show_blank();
    display_wait_frame();
    display_wait_frame();
    copy_blit_done();
    chip_give();
    if (heroscreen_run(&hc) < 0)
        PutStr("castle: no memory for the hero screen\n");
    else
        Printf("castle: hero screen open %ld ms, %ld frames; fast %ld KB\n", hc.open_us / 1000, hc.frames, hc.fast_used / 1024);
    if (!chip_take()) { /* the town cannot come back: the castle screen ends */
        quit = TRUE;
        return;
    }
    if (hc.changed)
        ctx->hero_changed = 1;
    draw_bottom(); /* the hero's army and portrait may have changed */
    show_first();
    q_tail = q_head;
    phase = CS_PHASE_TOWN;
}

/* ---------------------------------------------------------------- the town loop */

static void town_status(void)
{
    char t[96];
    ULONG b;
    int bar, slot;
    t[0] = 0;
    if (in_box(mx, my, EXIT_X, EXIT_Y, EXIT_W, EXIT_H))
        strcpy(t, castle_is_castle(cs) ? "Exit Castle" : "Exit Town");
    else if (in_box(mx, my, RES_X, RES_Y, RES_W, EXIT_Y - RES_Y - 3))
        strcpy(t, "Show Income");
    else if (guest >= 0 && in_box(mx, my, SIGN_X, SIGN2_Y, 100, 92))
        strcpy(t, "View Hero");
    else if (my < TOWN_H && (b = building_at(mx, my)) != BUILD_NOTHING)
        building_status(b, t, sizeof t);
    else if (slot_at(mx, my, &bar, &slot)) {
        const Army *a = bar_army(bar);
        if (a && troop_is_valid(&a->t[slot]))
            fmt(t, sizeof t, sel_bar >= 0 ? "Move or swap %s" : "Select %s", (ULONG)monster_info(a->t[slot].monster)->plural);
    }
    if (!t[0])
        date_text(t, sizeof t, "");
    set_status(t);
}

static void town_loop(void)
{
    CsInput in;
    BOOL was_down = FALSE;
    phase = CS_PHASE_TOWN;
    q_tail = q_head;
    while (!quit) {
        BOOL down;
        frame();
        town_status();
        down = lmb && in_box(mx, my, EXIT_X, EXIT_Y, EXIT_W, EXIT_H);
        if (down != was_down) {
            exit_down = down;
            draw_exit();
            was_down = down;
        }
        while (!quit && pop(&in)) {
            ULONG b;
            int bar, slot;
            if (in.kind == CS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == K_ESC || k == K_RETURN || k == K_ENTER)
                    quit = TRUE;
            } else if (in.kind == CS_IN_UP) {
                if (in_box(in.x, in.y, EXIT_X, EXIT_Y, EXIT_W, EXIT_H))
                    quit = TRUE;
                else if (in.y < TOWN_H && (b = building_at(in.x, in.y)) != BUILD_NOTHING) {
                    if (sel_bar >= 0) {
                        sel_bar = sel_slot = -1;
                        draw_armies();
                    }
                    building_click(b);
                    phase = CS_PHASE_TOWN;
                } else if (slot_at(in.x, in.y, &bar, &slot))
                    army_click(bar, slot);
                else if (in_box(in.x, in.y, RES_X, RES_Y, RES_W, EXIT_Y - RES_Y - 3))
                    income_dialog(TRUE);
                else if (guest >= 0 && in_box(in.x, in.y, SIGN_X, SIGN2_Y, 100, 92))
                    hero_screen(); /* Game::OpenHeroesDialog(hero, false, false) */
            } else if (in.kind == CS_IN_RIGHT && in_box(in.x, in.y, RES_X, RES_Y, RES_W, EXIT_Y - RES_Y - 3)) {
                income_dialog(FALSE);
                phase = CS_PHASE_TOWN;
            } else if (in.kind == CS_IN_RIGHT && in.y < TOWN_H && (b = building_at(in.x, in.y)) != BUILD_NOTHING) {
                ULONG d = castle_actual_dwelling(cs, b);
                if (d != BUILD_NOTHING && castle_dwelling_level(d) >= 0)
                    dwelling_info((unsigned)castle_dwelling_level(d)); /* Dialog::DwellingInfo */
                else
                    building_message(b, NULL);
                phase = CS_PHASE_TOWN;
            }
        }
    }
}

/* ---------------------------------------------------------------- entry */

ULONG castlescreen_need_chip(void) { return NEED_CHIP; }

BOOL castlescreen_chip_ok(void)
{
    return AvailMem(MEMF_CHIP | MEMF_LARGEST) >= BUF_BYTES + 16 && AvailMem(MEMF_CHIP) >= NEED_CHIP + 4096;
}

static void show_blank(void)
{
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

void castlescreen_free(void)
{
    if (blank_mem)
        FreeMem(blank_mem, 256);
    blank_mem = NULL;
    banks_free();
}

static void release(void)
{
    copy_blit_done();
    int b, k;
    for (k = 0; k < MAX_OVERLAYS; k++) {
        FreeVec(ov[k].save);
        ov[k].save = NULL;
        ov[k].on = FALSE;
    }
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
    surf_free(&comp);
    surf_free(&bot);
    surf_free(&menu);
    surf_free(&rec);
    surf_free(&full);
    banks_trim();
}

/* The two chip RAM bitmaps and their copper lists. */
static BOOL chip_take(void)
{
    int b, k;
    for (b = 0; b < 2; b++) {
        /* AllocMem: the 64-bit fetch needs 8-byte aligned bitplanes */
        /* not cleared (175 ms of CPU writes to chip RAM): show_first fills it all before it is shown */
        if (!(chip_mem[b] = AllocMem(BUF_BYTES + 16, MEMF_CHIP)))
            return FALSE;
        for (k = 0; k < 2; k++)
            if (!(lists[b][k] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                return FALSE;
    }
    return TRUE;
}

/* ... handed back while the display shows something else (the hero screen) */
static void chip_give(void)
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
    showing = FALSE;
}

static BOOL open_screen(void)
{
#ifdef H2_RTG /* (the screen is on the card: no chip RAM) */
    (void)chip_take;
    display_claim();
#else
    if (!chip_take() || !(null_sprite = AllocMem(64, MEMF_CHIP | MEMF_CLEAR)))
        return FALSE;
#endif
    /* the composite has the display's rows: 88 bytes per plane */
    /* the bottom bar: not cleared (draw_strip fills it all first), its guard bytes zeroed */
    if (!surf_alloc_prow(&comp, SCR_W, SCR_H, PROW) || !surf_alloc_prow(&bot, SCR_W, BOT_H, SCR_W / 8))
        return FALSE;
    bot_fresh = TRUE;
    return TRUE;
}

#ifdef H2_RTG
static void show_first(void)
{
    ndirty = npend[0] = npend[1] = nfresh = 0;
    bot_fill_y = SCR_H;
    compose(&screen_rect);
    display_palette(palette);
    display_write(comp.base, LINE, 0, 0, SCR_W, SCR_H);
    frame_at = shown_at = display_frames();
    showing = TRUE;
    anim_vbl = cycle_vbl = display_frames();
}
#else
/* The whole screen composed into both buffers and shown. */
static void show_first(void)
{
    int i;
    BOOL overlays = FALSE;
    BRect top = screen_rect, nr = name_rect();
    for (i = 0; i < MAX_OVERLAYS; i++)
        overlays |= ov[i].on;
    ndirty = npend[0] = npend[1] = 0;
    /* Without overlays the rows under the name come from the bottom bar alone: those go into
     * the chip buffer straight from it, the composite gets them later (comp_fill). */
    if (!overlays)
        top.y1 = nr.y1 > BOT_Y ? nr.y1 : BOT_Y;
    bot_fill_y = SCR_H;
    cdefer = 0, cdefer_px = 0;
    add_rect(dirty, &ndirty, top);
    for (i = 0; i < ndirty; i++)
        compose(&dirty[i]);
    ndirty = 0;
    copy_blit_done();
    to_chip(1, &top); /* the one shown first, by the CPU */
    if (top.y1 < SCR_H) {
        copy_rows(chip_mem[1] + (ULONG)top.y1 * LINE, LINE, PROW, bot.base + (ULONG)(top.y1 - BOT_Y) * bot.prow * 8,
                  (ULONG)bot.prow * 8, bot.prow, 0, SCR_W, (WORD)(SCR_H - top.y1));
        bot_fill_y = top.y1;
    }
    nfresh = 0;
    back = 0;
    /* and the blitter makes the other one from it, while the CPU goes on */
    npend[0] = 0;
    add_rect(pend[0], &npend[0], screen_rect);
    catch_up(1);
    showing = FALSE;
    display_palette(palette);
    lp = 1;
    build_list(lists[1][0], chip_mem[1], 0);
    if (DISP_ROWS > 1)
        build_list(lists[1][1], chip_mem[1], 1);
    cop_sig[1] = copper_sig();
    display_show(lists[1][0], lists[1][1]);
    frame_at = shown_at = display_frames();
    showing = TRUE;
    anim_vbl = cycle_vbl = display_frames();
}
#endif

int castlescreen_run(CastleScreenCtx *c)
{
    ULONG t0 = now();
    visit_no++;
    prof_begin(); /* the opening */
    ctx = c;
    wd = c->world;
    cs = &wd->castles[c->castle];
    kg = &wd->kingdoms[cs->color < 6 ? cs->color : 0];
    race = cs->race < 6 ? cs->race : R_KNIGHT;
    guest = c->hero;
    anim_period = c->anim_vbl;
    c->built = 0;
    c->recruited = 0;
    c->hired = -1;
    c->hero_changed = 0;
    c->nchanged = 0;
    c->chip_free_before = AvailMem(MEMF_CHIP);
    fast_low = AvailMem(MEMF_FAST);
    {
        ULONG fast_before = fast_low;
        q_head = q_tail = 0;
        lmb = FALSE;
        quit = FALSE;
        frozen = FALSE;
        exit_down = FALSE;
        sel_bar = sel_slot = -1;
        st_frames = st_late = st_us = st_worst = 0;
        ndirty = npend[0] = npend[1] = 0;
        memset(ov, 0, sizeof ov);
        status_text[0] = 1;

        if (!castlescreen_chip_ok() || !open_screen()) {
            Printf("castle: not enough memory for the castle screen (chip %ld KB free, %ld KB needed)\n",
                   AvailMem(MEMF_CHIP) / 1024, NEED_CHIP / 1024);
            release();
            return -1;
        }
        CopyMem((APTR)c->palette, palette, 768);
        color0_hi = (UWORD)(((palette[0] & 0xF0) << 4) | (palette[1] & 0xF0) | (palette[2] >> 4));
        color0_lo = (UWORD)(((palette[0] & 0x0F) << 8) | ((palette[1] & 0x0F) << 4) | (palette[2] & 0x0F));
        cycle_colours(0);
#define OT(n) ((void)0)
        if (!spr(town_bkg(), 0))
            PutStr("castle: the town banks are missing (run the converter's town step)\n");
        OT(1);
        anim_f = 0;
        anim_setup();
        OT(2);
        draw_bottom();
        OT(3);
        status_text[0] = 0;
        town_status();
        OT(4);
        show_first(); /* the first picture straight into both buffers, then show it */
        OT(5);
        {
            struct Window *w = display_window();
            if (w)
                mx = w->MouseX, my = w->MouseY;
            set_mouse(mx, my);
        }
        c->open_us = us_since(t0);
        prof_end();
        note_fast();

        town_loop();

        c->frames = st_frames;
        c->late = st_late;
        c->draw_us = st_us;
        c->worst_us = st_worst;
        c->chip_used = NEED_CHIP;
        c->fast_used = fast_before > fast_low ? fast_before - fast_low : 0;
    }
    /* a blank display, the screen's memory freed, then the caller's display (the adventure map
     * takes back the memory it lent the screen) */
    show_blank();
    display_wait_frame();
    display_wait_frame();
    display_wait_frame();
    release();
    if (c->restore)
        c->restore(c->restore_user);
    {
        int t;
        for (t = 0; t < 100 && lmb; t++) {
            display_wait_frame();
            pump();
        }
        pump();
        q_head = q_tail = 0;
    }
    return 0;
}

/* ---------------------------------------------------------------- positions for test scripts */

BOOL castlescreen_building_pos(int r, ULONG building, WORD *x, WORD *y)
{
    CiRect a[2];
    if (!ci_areas(r, building, a))
        return FALSE;
    *x = (WORD)(a[0].x + a[0].w / 2);
    *y = (WORD)(a[0].y + a[0].h / 2);
    return TRUE;
}

BOOL castlescreen_menu_pos(ULONG building, WORD *x, WORD *y)
{
    static const ULONG order[18] = { DWELLING_MONSTER1, DWELLING_MONSTER2, DWELLING_MONSTER3, DWELLING_MONSTER4,
                                     DWELLING_MONSTER5, DWELLING_MONSTER6, BUILD_MAGEGUILD, BUILD_TAVERN,
                                     BUILD_THIEVESGUILD, BUILD_SHIPYARD, BUILD_STATUE, BUILD_MARKETPLACE, BUILD_WELL,
                                     BUILD_WEL2, BUILD_SPEC, BUILD_LEFTTURRET, BUILD_RIGHTTURRET, BUILD_MOAT };
    int i;
    if (building & DWELLING_UPGRADES)
        building = building == DWELLING_UPGRADE7 ? DWELLING_MONSTER6 : building >> 5;
    if (building & BUILD_MAGEGUILD)
        building = BUILD_MAGEGUILD;
    if (building == BUILD_CAPTAIN) {
        *x = 444 + 42, *y = 165 + 40;
        return TRUE;
    }
    for (i = 0; i < 18; i++)
        if (order[i] == building) {
            *x = (WORD)(menu_x[i % 3] + 68);
            *y = (WORD)(menu_y[i / 3] + 30);
            return TRUE;
        }
    return FALSE;
}

void castlescreen_recruit_pos(int button, WORD *x, WORD *y)
{
    WORD bx, by, bw, bh;
    rec_button_rect(button, &bx, &by, &bw, &bh);
    *x = (WORD)(bx + bw / 2);
    *y = (WORD)(by + bh / 2);
}

void castlescreen_exit_pos(WORD *x, WORD *y)
{
    *x = EXIT_X + EXIT_W / 2;
    *y = EXIT_Y + EXIT_H / 2;
}

BOOL castlescreen_dialog_ok_pos(WORD *x, WORD *y)
{
    if (!dlg_open || dlg.nbuttons < 1)
        return FALSE;
    *x = (WORD)(dlg.x + dlg.button_x[0] + dlg.button_w / 2);
    *y = (WORD)(dlg.y + dlg.button_y + dlg.button_h / 2);
    return TRUE;
}

void castlescreen_hire_pos(int i, WORD *x, WORD *y)
{
    *x = 443 + 51;
    *y = (WORD)((i ? 363 : 260) + 46);
}

void castlescreen_guild_pos(int level, int i, WORD *x, WORD *y)
{
    WORD sx, sy, sw, sh;
    guild_scroll(level, i, TRUE, &sx, &sy, &sw, &sh);
    *x = (WORD)(sx + sw / 2);
    *y = (WORD)(sy + sh / 2);
}

void castlescreen_guild_exit_pos(WORD *x, WORD *y)
{
    *x = GW_EXIT_X + 30;
    *y = BAR_Y + 9;
}

void castlescreen_well_exit_pos(WORD *x, WORD *y) { castlescreen_guild_exit_pos(x, y); }

BOOL castlescreen_market_pos(int what, WORD *x, WORD *y)
{
    WORD rx, ry, rw, rh;
    if (!mk.d || !mk_rect(what, &rx, &ry, &rw, &rh))
        return FALSE;
    *x = (WORD)(mk.d->x + rx + rw / 2);
    *y = (WORD)(mk.d->y + ry + rh / 2);
    return TRUE;
}

/* ---------------------------------------------------------------- the test rig's tour */

static const ULONG tour_list[] = { BUILD_MAGEGUILD, BUILD_TAVERN, BUILD_MARKETPLACE, BUILD_WELL, BUILD_SHIPYARD,
                                   BUILD_THIEVESGUILD, BUILD_CASTLE, BUILD_NOTHING };
static const char *const tour_name[] = { "guild", "tavern", "market", "well", "shipyard", "thieves", "menu" };

static void tour_click(CsTour *t, WORD x, WORD y)
{
    t->ev[0].kind = CS_IN_MOVE, t->ev[0].x = x, t->ev[0].y = y;
    t->ev[1].kind = CS_IN_DOWN, t->ev[1].x = x, t->ev[1].y = y;
    t->ev[2].kind = CS_IN_UP, t->ev[2].x = x, t->ev[2].y = y;
    t->nev = 3;
    t->iev = 0;
    t->wait = 12;
}

static void tour_shot(CsTour *t, const char *what)
{
    char label[32];
    fmt(label, sizeof label, "%s%s%s", (ULONG)tour_name[t->step], (ULONG)(what[0] ? "-" : ""), (ULONG)what);
    display_wait_frame();
    display_wait_frame();
    if (t->shot)
        t->shot(label);
}

int castlescreen_tour(void *u, int ph, CsInput *in)
{
    CsTour *t = (CsTour *)u;
    WORD x, y;
    if (t->iev < t->nev) {
        *in = t->ev[t->iev++];
        return 1;
    }
    if (++t->frames > 8000) { /* stuck: leave */
        in->kind = CS_IN_KEY, in->code = K_ESC;
        return 1;
    }
    if (t->wait > 0) {
        t->wait--;
        return 0;
    }
    switch (ph) {
    case CS_PHASE_TOWN:
        if (t->sub) { /* back from a building */
            if (tour_list[t->step] == BUILD_CASTLE)
                tour_shot(t, "after");
            t->step++;
            t->sub = 0;
        }
        for (; tour_list[t->step] != BUILD_NOTHING; t->step++) {
            ULONG b = tour_list[t->step];
            if (b == BUILD_MAGEGUILD)
                b = castle_mage_guild_level(cs) ? BUILD_MAGEGUILD1 << (castle_mage_guild_level(cs) - 1) : 0;
            if (b == BUILD_CASTLE && !castle_is_castle(cs))
                b = 0;
            if (b && built(b) && castlescreen_building_pos(race, b, &x, &y)) {
                Printf("castle tour: %s at (%ld,%ld)\n", (ULONG)tour_name[t->step], (LONG)x, (LONG)y);
                tour_click(t, x, y);
                t->sub = 1;
                return 0;
            }
        }
        tour_shot(t, "");
        castlescreen_exit_pos(&x, &y);
        tour_click(t, x, y);
        break;
    case CS_PHASE_INFO:
    case CS_PHASE_MESSAGE: {
        char what[8];
        fmt(what, sizeof what, "%ld", (LONG)t->sub);
        tour_shot(t, what);
        t->sub++;
        if (castlescreen_dialog_ok_pos(&x, &y))
            tour_click(t, x, y);
        else
            tour_click(t, 320, 200); /* a right-click view: any click closes it */
        break;
    }
    case CS_PHASE_GUILD:
        if (t->sub < 100) { /* (the spell book offer may have come first) */
            tour_shot(t, "");
            castlescreen_guild_pos(1, 0, &x, &y);
            tour_click(t, x, y);
            t->sub = 100;
        } else {
            castlescreen_guild_exit_pos(&x, &y);
            tour_click(t, x, y);
        }
        break;
    case CS_PHASE_WELL:
        tour_shot(t, "");
        castlescreen_well_exit_pos(&x, &y);
        tour_click(t, x, y);
        break;
    case CS_PHASE_MARKET: {
        static const BYTE script[] = { CS_MK_FROM + RS_WOOD, CS_MK_TO + RS_ORE, -1, CS_MK_RIGHT, CS_MK_RIGHT, -2,
                                       CS_MK_TRADE, -3, CS_MK_FROM + RS_GOLD, CS_MK_TO + RS_GEMS, CS_MK_MAX, -4, CS_MK_EXIT };
        int k = t->sub - 1;
        if (k < 0 || k >= (int)sizeof script) {
            castlescreen_market_pos(CS_MK_EXIT, &x, &y);
            tour_click(t, x, y);
            break;
        }
        t->sub++;
        if (script[k] < 0) {
            static const char *const label[4] = { "chosen", "qty", "traded", "max" };
            tour_shot(t, label[-script[k] - 1]);
        } else if (castlescreen_market_pos(script[k], &x, &y))
            tour_click(t, x, y);
        break;
    }
    case CS_PHASE_MENU:
        if (t->sub == 1) {
            tour_shot(t, "");
            castlescreen_hire_pos(0, &x, &y);
            tour_click(t, x, y);
            t->sub = 2;
        } else {
            castlescreen_exit_pos(&x, &y);
            tour_click(t, x, y);
        }
        break;
    case CS_PHASE_RECRUIT: /* from the well: cancel */
        castlescreen_recruit_pos(CS_RB_CANCEL, &x, &y);
        tour_click(t, x, y);
        break;
    default:
        break;
    }
    return 0;
}
