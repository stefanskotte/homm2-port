/* The castle screen (see castlescreen.h). Ported from fheroes2 (GPL-2.0-or-later):
 * castle/castle_dialog.cpp (Castle::OpenDialog: layout, status texts, building clicks,
 * RedrawIcons), castle/castle_building.cpp (redrawCastleBuildings and its special cases),
 * gui/ui_castle.cpp (drawResourcePanel, drawCastleName), army/army_bar.cpp and
 * gui/ui_monster.cpp (the army bars), castle/castle_town.cpp (_openConstructionDialog),
 * castle/buildinginfo.cpp (BuildingInfo::Redraw / DialogBuyBuilding /
 * GetConditionDescription), castle/castle.cpp (DrawImageCastle, RecruitMonster) and
 * dialog/dialog_recruit.cpp (Dialog::RecruitMonster). */
#include "castlescreen.h"

#include <devices/inputevent.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdarg.h>
#include <string.h>

#include "../common/layout.h"
#include "../game/ground.h"
#include "../game/monster.h"
#include "assets.h"
#include "audio.h"
#include "castleinfo.h"
#include "dialog.h"
#include "display.h"
#include "pointer.h"
#include "text.h"

#define SCR_W 640
#define SCR_H 480
#define PROW 88               /* bytes per plane row: the 704 pixels the display fetches */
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

/* An interleaved bitmap in fast RAM: row y of plane p at base + y * 8 * prow + p * prow. */
typedef struct {
    UBYTE *mem, *base;
    UWORD prow, w, h;
} Surf;

typedef struct {
    char name[10];
    UBYTE *file;
    ULONG len;
    UWORD n;
    SpriteRec *img;
    BOOL tried;
} Bank;

/* ---------------------------------------------------------------- state */

static CastleScreenCtx *ctx;
static World *wd;
static Castle *cs;
static Kingdom *kg;
static int race, guest;
static UBYTE palette[768];

static UBYTE *chip_mem[2];
static UWORD *lists[2][2];
static UBYTE *null_sprite;
static UWORD *blank_mem;
static Surf comp, bot;
static int back;
static ULONG shown_at;
static BOOL showing;
static UWORD cycle_hi[18], cycle_lo[18], color0_hi, color0_lo;
static ULONG cycle_step, cycle_vbl;

static Bank banks[MAX_BANKS];
static int nbanks;

static BRect dirty[MAX_RECTS], pend[2][MAX_RECTS];
static int ndirty, npend[2];

static struct {
    BOOL on;
    UBYTE *plane[8];
    UWORD bpr;
    BRect r;
} ov[MAX_OVERLAYS];

static BRect anim_rect[MAX_ANIM];
static int nanim;
static ULONG anim_f, anim_vbl;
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

static void mark(WORD x, WORD y, WORD w, WORD h)
{
    BRect r;
    r.x0 = x, r.y0 = y, r.x1 = (WORD)(x + w), r.y1 = (WORD)(y + h);
    add_rect(dirty, &ndirty, r);
}

/* ---------------------------------------------------------------- surfaces */

/* prow 0: the width rounded up to 32 pixels */
static BOOL surf_alloc_prow(Surf *s, UWORD w, UWORD h, UWORD prow)
{
    s->prow = prow ? prow : (UWORD)(((w + 31) & ~31) / 8);
    s->w = w;
    s->h = h;
    s->mem = AllocVec((ULONG)s->prow * 8 * h + 2 * PAD, MEMF_ANY | MEMF_CLEAR);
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
        pl[p] = s->base + p * s->prow;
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
    FreeVec(b->file);
    memset(b, 0, sizeof *b);
}

/* The H2OB bank <name>.obj, loaded on first use; NULL if it is missing. */
static Bank *bk(const char *name)
{
    int i;
    Bank *b;
    char fn[20];
    UBYTE *blob;
    for (i = 0; i < nbanks; i++)
        if (!strcmp(banks[i].name, name))
            return banks[i].file ? &banks[i] : NULL;
    if (nbanks == MAX_BANKS)
        return NULL;
    b = &banks[nbanks++];
    memset(b, 0, sizeof *b);
    strncpy(b->name, name, sizeof b->name - 1);
    b->tried = TRUE;
    strcpy(fn, name);
    strcat(fn, ".obj");
    if (!(b->file = load_data(ctx->dir, fn, &b->len, MEMF_ANY)))
        return NULL;
    if (b->len < 12 || memcmp(b->file, "H2OB", 4))
        goto bad;
    b->n = be16(b->file + 4);
    if (b->len < 8 + b->n * 24UL + 4)
        goto bad;
    blob = b->file + 8 + b->n * 24UL + 4;
    if (!(b->img = AllocVec(b->n * (ULONG)sizeof(SpriteRec) + 4, MEMF_ANY | MEMF_CLEAR)))
        goto bad;
    for (i = 0; i < b->n; i++) {
        const UBYTE *r = b->file + 8 + i * 24UL;
        SpriteRec *s = &b->img[i];
        s->ox = (WORD)be16(r);
        s->oy = (WORD)be16(r + 2);
        s->w = be16(r + 4);
        s->h = be16(r + 6);
        s->frames = r[8] & 0x1F;
        s->srow = (UWORD)(((s->w + 15) >> 4) * 2);
        s->fast = blob;
        s->img = be32(r + 12);
        s->mask = s->img != NO_DATA ? be32(r + 16) : NO_DATA;
        s->shadow = be32(r + 20);
    }
    note_fast();
    return b;
bad:
    Printf("castle: %s is not an H2OB bank\n", (ULONG)fn);
    FreeVec(b->file);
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

static void banks_free(void)
{
    int i;
    for (i = 0; i < nbanks; i++)
        bank_free(&banks[i]);
    nbanks = 0;
}

/* ---------------------------------------------------------------- drawing into a surface */

/* Sprite r with its top left at (x, y) of s, clipped to c (x0, x1 multiples of 16, inside
 * s). Image through its mask, shadow pixels darkened (plane 7 set). Each source word covers
 * two destination words, written as one longword at a word address (battlegfx.c put_img). */
static void put_img(const Surf *s, const SpriteRec *sr, WORD x, WORD y, const BRect *c)
{
    const UBYTE *img, *mask, *shadow;
    UWORD prow = s->prow, srow;
    ULONG line = (ULONG)prow * 8;
    WORD r0 = 0, r1, ws = (WORD)(x >> 4), sh = (WORD)(16 - (x & 15)), nw;
    WORD cw0 = (WORD)(c->x0 >> 4), cw1 = (WORD)(c->x1 >> 4), k0, k1, k, r;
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

static void fill(const Surf *s, WORD x, WORD y, WORD w, WORD h, UBYTE colour)
{
    UBYTE *pl[8];
    surf_planes(s, pl);
    rect_fill(pl, surf_bpr(s), x, y, w, h, colour);
}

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
    /* Knight: the castle's flags are behind the right turret, so they come after it. */
    if (!(knight_flags_case() && b == BUILD_CASTLE))
        anim_piece(icn, index, anim_f, c, grow);
    if (knight_flags_case() && b == BUILD_RIGHTTURRET)
        anim_piece(ci_icn(race, BUILD_CASTLE), 0, anim_f, c, grow);
    /* TODO: the pieces fheroes2 paints itself (knight's left farm, the barbarian and
     * sorceress captain's left sides, the necromancer's bridge), boats at the shipyard. */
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

static void copy_rows(UBYTE *dst, ULONG dline, UWORD dprow, const UBYTE *src, ULONG sline, UWORD sprow, WORD x0,
                      WORD x1, WORD rows)
{
    WORD y, p;
    ULONG n = (ULONG)((x1 - x0) >> 3), off = (ULONG)(x0 >> 3);
    for (y = 0; y < rows; y++, dst += dline, src += sline)
        for (p = 0; p < 8; p++)
            CopyMem((APTR)(src + p * sprow + off), dst + p * dprow + off, n);
}

/* Recompose rectangle r of the composite (x 32-aligned). */
static void compose(const BRect *r)
{
    BRect t = *r, nr;
    int i;
    if (rect_and(&t, &town_rect)) {
        const SpriteRec *b = spr(town_bkg(), 0);
        if (b && b->img != NO_DATA && b->w >= SCR_W)
            copy_rows(comp.base + (ULONG)t.y0 * LINE, LINE, PROW, b->fast + b->img + (ULONG)t.y0 * b->srow * 8,
                      (ULONG)b->srow * 8, b->srow, t.x0, t.x1, (WORD)(t.y1 - t.y0));
        else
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
    for (i = 0; i < MAX_OVERLAYS; i++)
        if (ov[i].on && rect_hit(&ov[i].r, r)) {
            WORD x0 = r->x0 > ov[i].r.x0 ? r->x0 : ov[i].r.x0, x1 = r->x1 < ov[i].r.x1 ? r->x1 : ov[i].r.x1;
            WORD y0 = r->y0 > ov[i].r.y0 ? r->y0 : ov[i].r.y0, y1 = r->y1 < ov[i].r.y1 ? r->y1 : ov[i].r.y1, y;
            int p;
            for (y = y0; y < y1; y++)
                for (p = 0; p < 8; p++)
                    CopyMem(ov[i].plane[p] + (ULONG)(y - ov[i].r.y0) * ov[i].bpr + ((x0 - ov[i].r.x0) >> 3),
                            comp.base + (ULONG)y * LINE + p * PROW + (x0 >> 3), (ULONG)((x1 - x0) >> 3));
        }
}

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
    cop_move(&c, R_BPL1MOD, (UWORD)(2 * LINE - PROW));
    cop_move(&c, R_BPL2MOD, (UWORD)(2 * LINE - PROW));
    for (p = 0; p < 8; p++)
        cop_ptr(&c, R_BPLPT + 4 * p, buf + field * LINE + p * PROW);
    for (n = 0; n < 8; n++)
        cop_ptr(&c, R_SPRPT + 4 * n, n == UI_POINTER_SPRITE && ctx->pointer ? pointer_sprite(field) : (UWORD *)null_sprite);
    cop_end(&c);
}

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

/* One displayed frame: animate, recompose what changed, show it from the next blank on. */
static void cs_frame(void)
{
    ULONG t0, us, f0, vbl;
    int i;
    while (showing && display_frames() == shown_at)
        display_wait_frame();
    f0 = display_frames();
    t0 = now();
    vbl = display_frames();
    if (frozen)
        anim_vbl = vbl;
    else if (vbl - anim_vbl >= ANIM_VBL) {
        anim_vbl = vbl;
        anim_f++;
        for (i = 0; i < nanim; i++)
            add_rect(dirty, &ndirty, anim_rect[i]);
    }
    if (vbl - cycle_vbl >= 11) { /* 220 ms, as the map's */
        cycle_vbl = vbl;
        cycle_step++;
    }
    for (i = 0; i < ndirty; i++) {
        compose(&dirty[i]);
        add_rect(pend[0], &npend[0], dirty[i]);
        add_rect(pend[1], &npend[1], dirty[i]);
    }
    ndirty = 0;
    for (i = 0; i < npend[back]; i++)
        copy_rect(chip_mem[back], comp.base, &pend[back][i]);
    npend[back] = 0;
    cycle_colours(cycle_step);
    build_list(lists[back][0], chip_mem[back], 0);
    build_list(lists[back][1], chip_mem[back], 1);
    display_show(lists[back][0], lists[back][1]);
    shown_at = display_frames();
    showing = TRUE;
    back ^= 1;
    us = us_since(t0);
    st_frames++;
    st_us += us;
    if (us > st_worst)
        st_worst = us;
    if (us > FRAME_MS * 1000UL || display_frames() - f0 > FRAME_MS / 20)
        st_late++;
}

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
    ov[i].on = TRUE;
    add_rect(dirty, &ndirty, ov[i].r);
    return i;
}

static void ov_redraw(int i)
{
    if (i >= 0 && ov[i].on)
        add_rect(dirty, &ndirty, ov[i].r);
}

static void ov_pop(int i)
{
    if (i < 0 || !ov[i].on)
        return;
    ov[i].on = FALSE;
    add_rect(dirty, &ndirty, ov[i].r);
}

/* What the screen shows at (x, y), w x h (x a multiple of 8), into separate planes. */
static void grab(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h)
{
    UWORD row;
    int p;
    for (row = 0; row < h; row++) {
        WORD sy = (WORD)(y + row);
        if (sy < 0 || sy >= SCR_H)
            continue;
        for (p = 0; p < 8; p++)
            CopyMem(comp.base + (ULONG)sy * LINE + p * PROW + (x >> 3), plane[p] + (ULONG)row * bpr, (ULONG)(w >> 3));
    }
}

/* ---------------------------------------------------------------- the bottom bar */

static const char *mon_portrait(unsigned m)
{
    static char n[10];
    fmt(n, sizeof n, "MONH00%s%ld", (ULONG)(m - 1 < 10 ? "0" : ""), (LONG)(m - 1));
    return n;
}

static const char *hero_portrait(unsigned p)
{
    static char n[10];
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

static void draw_bottom(void)
{
    draw(&bot, "STRIP", 0, 0, 0);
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

/* A dialog.h dialog over the screen until a button is clicked (or Return / Esc). picture,
 * if set, draws into the dialog's canvas after it is rendered. */
static int run_dialog(const DlgSpec *spec, int ph, void (*picture)(Dialog *d, void *u), void *u)
{
    CsInput in;
    int result = DLG_NONE, was = phase, o;
    BOOL was_frozen = frozen;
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
    while (result == DLG_NONE && !quit) {
        frame();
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
    add_rect(dirty, &ndirty, town_rect);
    draw_signs();
    draw_resources();
}

static BOOL do_build(ULONG b)
{
    if (!castle_build(cs, kg, b))
        return FALSE;
    ctx->built = 1;
    sfx_play(M82_BUILDTWN, SFX_ANY, SFX_PRI_NORMAL); /* Castle::OpenDialog: BuyBuilding */
    Printf("castle: built %s\n", (ULONG)ci_name(race, b));
    town_changed();
    return TRUE;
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
        for (i = 0; i < 4; i++) {
            text(&menu, 535, (WORD)(170 + 12 * i), skill[i], UI_FONT_SMALL, UI_TEXT_WHITE);
            /* TODO: the captain's own skills (Captain::GetAttack ...) and the army formation */
            text(&menu, 535 + 90, (WORD)(170 + 12 * i), "1", UI_FONT_SMALL, UI_TEXT_WHITE);
        }
    }
    /* TODO: the kingdom's two heroes for hire (Kingdom::GetRecruits) */
    draw(&menu, "STRIP", 3, 443, 260);
    draw(&menu, "STRIP", 3, 443, 363);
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

/* Castle::_openConstructionDialog: returns the building to buy, BUILD_NOTHING if none. */
static ULONG construction_dialog(void)
{
    CsInput in;
    ULONG result = BUILD_NOTHING;
    BOOL done = FALSE, was_down = FALSE;
    char t[128];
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
        else if (i >= 0 && boxes[i].b != BUILD_NOTHING)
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
                else if ((i = menu_box_at(in.x, in.y)) >= 0 &&
                         (boxes[i].status == BS_LACK_RESOURCES || boxes[i].status == BS_ALLOW_BUILD)) {
                    if (buy_dialog(&boxes[i], TRUE)) {
                        result = boxes[i].b;
                        done = TRUE;
                    }
                    phase = CS_PHASE_MENU;
                }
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
    }
    frozen = FALSE;
    phase = CS_PHASE_TOWN;
    status_text[0] = 1;
    return result;
}

/* ---------------------------------------------------------------- the recruit dialog (dialog_recruit.cpp) */

/* Positions in RECRBKG's own coordinates (its image is drawn 16 pixels into the surface). */
#define REC_W 352
#define REC_H 304
#define REC_X 144                 /* (640 - REC_W) / 2, a multiple of 8 */
#define REC_Y ((SCR_H - REC_H) / 2 - 65) /* fheroes2 windowOffsetY -65: the bars stay visible */
#define REC_IX 16
static const struct {
    WORD x, y;
    UBYTE icn; /* RECRUIT.ICN released image; pressed is the next */
} rec_buttons[5] = { { 208, 156, 0 }, { 208, 169, 2 }, { 229, 156, 4 }, { 34, 249, 8 }, { 187, 249, 6 } };

static Surf rec;

static void rec_button_rect(int b, WORD *x, WORD *y, WORD *w, WORD *h)
{
    const SpriteRec *s = spr("RECRUIT", rec_buttons[b].icn);
    *x = (WORD)(REC_X + REC_IX + rec_buttons[b].x);
    *y = (WORD)(REC_Y + rec_buttons[b].y);
    *w = s ? (WORD)s->w : 20;
    *h = s ? (WORD)s->h : 10;
}

static int rec_button_at(WORD x, WORD y)
{
    int b;
    for (b = 0; b < 5; b++) {
        WORD bx, by, bw, bh;
        rec_button_rect(b, &bx, &by, &bw, &bh);
        if (in_box(x, y, bx, by, bw, bh))
            return b;
    }
    return -1;
}

/* A resource icon standing on line iy, centred at cx. */
static void rec_icon(unsigned icon, WORD cx, WORD iy)
{
    const SpriteRec *r = spr("RESOURCE", icon);
    if (r)
        draw(&rec, "RESOURCE", icon, (WORD)(REC_IX + cx - (WORD)r->w / 2), (WORD)(iy - (WORD)r->h));
}

/* RedrawResourceInfo: the icon with an amount under it. */
static void rec_res(unsigned icon, LONG v, WORD cx, WORD iy, WORD ty)
{
    char n[16];
    rec_icon(icon, cx, iy);
    num(n, v);
    text_centre(&rec, (WORD)(REC_IX + cx), ty, n, UI_FONT_SMALL, UI_TEXT_WHITE);
}

/* RedrawMonsterInfo + RedrawCurrentInfo */
static void rec_render(unsigned mon, ULONG avail, ULONG count, int pressed)
{
    const MonsterInfo *mi = monster_info(mon);
    const SpriteRec *p = spr(mon_portrait(mon), 0);
    char t[64];
    int b, extra = mi->res != RES_NONE ? mi->res : 0;
    static const UBYTE res_icon[7] = { 6, 0, 1, 2, 3, 4, 5 }; /* RES_* -> RESOURCE.ICN */
    draw(&rec, "RECRBKG", 0, REC_IX, 0);
    fmt(t, sizeof t, "Recruit %s", (ULONG)mi->plural);
    text_centre(&rec, REC_IX + 160, 20, t, UI_FONT_NORMAL, UI_TEXT_YELLOW);
    /* TODO: fheroes2 shows the monster's battle sprite (its static frame) here */
    if (p) {
        BRect c = { REC_IX + 32, 36, REC_IX + 128, 144 };
        put_img(&rec, p, (WORD)(REC_IX + 40 + p->ox), (WORD)(36 + p->oy), &c);
    }
    fmt(t, sizeof t, "Available: %ld", (LONG)avail);
    text_centre(&rec, REC_IX + 80, 146, t, UI_FONT_SMALL, UI_TEXT_WHITE);
    /* cost per troop, in the box at 138..270 x 54..120 */
    if (extra) {
        rec_res(res_icon[0], mi->gold, 172, 100, 103);
        rec_res(res_icon[extra], mi->res_amount, 238, 100, 103);
    } else
        rec_res(res_icon[0], mi->gold, 204, 100, 103);
    text(&rec, (WORD)(REC_IX + 128 - (WORD)text_width("Number to buy:", UI_FONT_SMALL)), 163, "Number to buy:", UI_FONT_SMALL,
         UI_TEXT_WHITE);
    num(t, (LONG)count);
    text_centre(&rec, REC_IX + 168, 160, t, UI_FONT_NORMAL, UI_TEXT_WHITE);
    /* the total and what is left of the funds */
    {
        char a[40];
        fmt(a, sizeof a, "%ld (%ld)", (LONG)(mi->gold * count), (LONG)(kg->res[RS_GOLD] - (LONG)(mi->gold * count)));
        if (extra) {
            int rs = extra - 1; /* RES_WOOD.. = RS_WOOD + 1.. */
            rec_icon(res_icon[0], 120, 222);
            text_centre(&rec, REC_IX + 120, 226, a, UI_FONT_SMALL, UI_TEXT_WHITE);
            fmt(a, sizeof a, "%ld (%ld)", (LONG)(mi->res_amount * count), (LONG)(kg->res[rs] - (LONG)(mi->res_amount * count)));
            rec_icon(res_icon[extra], 210, 222);
            text_centre(&rec, REC_IX + 210, 226, a, UI_FONT_SMALL, UI_TEXT_WHITE);
        } else {
            rec_icon(res_icon[0], 160, 222);
            text_centre(&rec, REC_IX + 160, 226, a, UI_FONT_SMALL, UI_TEXT_WHITE);
        }
    }
    for (b = 0; b < 5; b++)
        draw(&rec, "RECRUIT", (unsigned)(rec_buttons[b].icn + (b == pressed)), (WORD)(REC_IX + rec_buttons[b].x),
             rec_buttons[b].y);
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
            int b = rec_button_at(in.x, in.y);
            ULONG was_count = count;
            int was_pressed = pressed;
            if (in.kind == CS_IN_DOWN && b >= 0)
                pressed = b;
            else if (in.kind == CS_IN_UP) {
                if (b >= 0 && b == pressed) {
                    switch (b) {
                    case CS_RB_UP: if (count < max) count++; break;
                    case CS_RB_DOWN: if (count > 0) count--; break;
                    case CS_RB_MAX: count = max; break;
                    case CS_RB_OK: if (count) done = ok = TRUE; break;
                    default: done = TRUE; break;
                    }
                }
                pressed = -1;
            } else if (in.kind == CS_IN_KEY) {
                switch (in.code & 0x7F) {
                case K_UP: if (count < max) count++; break;
                case K_DOWN: if (count > 0) count--; break;
                case K_RETURN: case K_ENTER: if (count) done = ok = TRUE; break;
                case K_ESC: done = TRUE; break;
                }
            }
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
        building_message(b, "(The mage guild is not in this version yet.)"); /* TODO: _openMageGuild */
        return;
    }
    if (d != BUILD_NOTHING && (lvl = castle_dwelling_level(d)) >= 0) {
        recruit((unsigned)lvl);
        return;
    }
    switch (b) {
    case BUILD_THIEVESGUILD: building_message(b, "(The thieves' guild is not in this version yet.)"); break; /* TODO */
    case BUILD_TAVERN: building_message(b, "(The tavern is not in this version yet.)"); break;              /* TODO */
    case BUILD_SHIPYARD: building_message(b, "(Buying boats is not in this version yet.)"); break;          /* TODO */
    case BUILD_MARKETPLACE: building_message(b, "(The marketplace is not in this version yet.)"); break;    /* TODO */
    case BUILD_WELL: building_message(b, "(The well's overview is not in this version yet.)"); break;       /* TODO */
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
                    message("Income", "The kingdom's income overview is not in this version yet."); /* TODO */
                else if (guest >= 0 && in_box(in.x, in.y, SIGN_X, SIGN2_Y, 100, 92))
                    message(wd->heroes[guest].name, "The hero screen is not in this version yet."); /* TODO */
            } else if (in.kind == CS_IN_RIGHT && in.y < TOWN_H && (b = building_at(in.x, in.y)) != BUILD_NOTHING)
                building_message(b, NULL);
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
    surf_free(&comp);
    surf_free(&bot);
    surf_free(&menu);
    surf_free(&rec);
    banks_free();
}

static BOOL open_screen(void)
{
    int b, k;
    for (b = 0; b < 2; b++) {
        /* AllocMem: the 64-bit fetch needs 8-byte aligned bitplanes */
        if (!(chip_mem[b] = AllocMem(BUF_BYTES + 16, MEMF_CHIP | MEMF_CLEAR)))
            return FALSE;
        for (k = 0; k < 2; k++)
            if (!(lists[b][k] = AllocVec(COP_WORDS * 2, MEMF_CHIP)))
                return FALSE;
    }
    if (!(null_sprite = AllocMem(64, MEMF_CHIP | MEMF_CLEAR)))
        return FALSE;
    /* the composite has the display's rows: 88 bytes per plane */
    return surf_alloc_prow(&comp, SCR_W, SCR_H, PROW) && surf_alloc(&bot, SCR_W, BOT_H);
}

int castlescreen_run(CastleScreenCtx *c)
{
    ULONG t0 = now();
    int i;
    ctx = c;
    wd = c->world;
    cs = &wd->castles[c->castle];
    kg = &wd->kingdoms[cs->color < 6 ? cs->color : 0];
    race = cs->race < 6 ? cs->race : R_KNIGHT;
    guest = c->hero;
    c->built = 0;
    c->recruited = 0;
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
        if (!spr(town_bkg(), 0))
            PutStr("castle: the town banks are missing (run the converter's town step)\n");

        anim_f = 0;
        anim_setup();
        draw_bottom();
        status_text[0] = 0;
        town_status();
        add_rect(dirty, &ndirty, screen_rect);
        /* the first picture straight into both buffers, then show it */
        for (i = 0; i < ndirty; i++)
            compose(&dirty[i]);
        ndirty = 0;
        copy_rect(chip_mem[0], comp.base, &screen_rect);
        copy_rect(chip_mem[1], comp.base, &screen_rect);
        back = 0;
        showing = FALSE;
        display_palette(palette);
        build_list(lists[1][0], chip_mem[1], 0);
        build_list(lists[1][1], chip_mem[1], 1);
        display_show(lists[1][0], lists[1][1]);
        shown_at = display_frames();
        showing = TRUE;
        anim_vbl = cycle_vbl = display_frames();
        {
            struct Window *w = display_window();
            if (w)
                mx = w->MouseX, my = w->MouseY;
            set_mouse(mx, my);
        }
        c->open_us = us_since(t0);
        note_fast();

        town_loop();

        c->frames = st_frames;
        c->late = st_late;
        c->draw_us = st_us;
        c->worst_us = st_worst;
        c->chip_used = NEED_CHIP;
        c->fast_used = fast_before > fast_low ? fast_before - fast_low : 0;
    }
    if (c->restore)
        c->restore(c->restore_user);
    else
        show_blank();
    display_wait_frame();
    display_wait_frame();
    display_wait_frame();
    release();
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
