#include "panelinfo.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <stddef.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "dialog.h"
#include "display.h"
#include "text.h"

#define TEXT_MAX 48
#define NFIELDS (UI_NUM_PANEL_FIELDS + UI_NUM_MINI_FIELDS)

typedef struct {
    WORD x, y, w, h; /* plane pixels */
    UBYTE font, colour, align, mini;
} FieldDef;

typedef struct {
    UBYTE *bg[8]; /* the background: 8 planes of bpr bytes x h */
    UBYTE *last;  /* what was copied to the panel last (as bg, the planes back to back) */
    UWORD bpr;
    WORD sx;      /* the box's left edge within them */
    BOOL valid;   /* shown matches the screen */
    char shown[TEXT_MAX];
} Field;

#define UI_FIELD_DEF_P(id, x, y, w, h, font, colour, align) { (x) + UI_PANEL_PLANE_X, y, w, h, font, colour, align, 0 },
#define UI_FIELD_DEF_M(id, x, y, w, h, font, colour, align) { (x) + UI_PANEL_PLANE_X, y, w, h, font, colour, align, 1 },
static const FieldDef defs[NFIELDS] = { UI_PANEL_FIELDS(UI_FIELD_DEF_P) UI_MINI_FIELDS(UI_FIELD_DEF_M) };

static BOOL last_ok; /* panelinfo_draw drew last_pi (and the fields are valid since) */
static PanelInfo last_pi;
static char last_name[TEXT_MAX], last_info[TEXT_MAX];
static BOOL last_ai;
static Field fields[NFIELDS];
static UBYTE *planes[2][8];
static UWORD plane_bpr[2];
static UBYTE *mem;

/* The status box (src/conv/ui.c: STONBACK and SUNMOON at 336, 88), plane pixels; its picture
 * is kept while the computer players' hourglass is drawn over it. */
#define STATUS_X (336 + UI_PANEL_PLANE_X)
#define STATUS_Y 88
#define STATUS_W 144
#define STATUS_H 72
static UBYTE *status_save; /* 8 planes of STATUS_W / 8 x STATUS_H; then three more such images
                            * (glass_planes): the hourglass without grains and crest, with
                            * glass_colour's crest, and the frame being made */
static BOOL ai_turn;
/* The computer players' hourglass is composed once (the glass, then a copy with the crest of the
 * player whose turn it is); a frame is that with the two grain sprites, made in fast RAM where it
 * changes and copied to the screen there (blitting the whole box for each frame took about 0.1 s
 * on the 68030/25, several times per computer player's turn). */
static BOOL glass_ok, glass_full;
static int glass_colour = -1;
static WORD dmg_x0, dmg_y0, dmg_x1, dmg_y1; /* what changes next frame (box pixels, x1/y1 excluded) */
static AGA_ONLY WORD crest_x, crest_y, crest_w, crest_h; /* the crest on the glass now (box pixels) */

/* The hourglass's grain sprites (HOURGLAS 1..30) as they land on the canvas: per destination
 * byte its mask, the 8 masked plane bytes and the shadow byte, as canvas_sprite's blit puts them
 * (dialog.c blit_rows). Drawing one is then a masked copy; the blit's bit extraction per byte
 * and plane took about 15 ms per grain sprite on the 68030/25. */
#define PRE_N 31 /* HOURGLAS 0..30 */
#define PRE_CRESTS 6
typedef struct {
    WORD x, y;      /* where it was made for */
    const UBYTE *src; /* and from which sprite data */
    UWORD bx0, nb;  /* first destination byte, bytes per row */
    UWORD h;
    UBYTE *d;       /* h rows of nb x 10 bytes; NULL: not made */
} PreSprite;
static PreSprite pre[PRE_N], pre_crest[PRE_CRESTS]; /* the crests: on the glass in fast RAM */

static void pre_free(void)
{
    int i;
    for (i = 0; i < PRE_N; i++)
        FreeVec(pre[i].d);
    for (i = 0; i < PRE_CRESTS; i++)
        FreeVec(pre_crest[i].d);
    memset(pre, 0, sizeof pre);
    memset(pre_crest, 0, sizeof pre_crest);
}

/* dialog.c bits8: 8 bits of a bit row of n bytes from bit off (outside reads as 0). */
static UBYTE pre_bits8(const UBYTE *row, LONG n, LONG off)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3);
    UWORD sh = (UWORD)(off - b * 8);
    UWORD v = (UWORD)(((b >= 0 && b < n) ? row[b] : 0) << 8 | ((b + 1 >= 0 && b + 1 < n) ? row[b + 1] : 0));
    return (UBYTE)(v >> (8 - sh));
}

static BOOL pre_make(PreSprite *ps, const Canvas *cv, const SpriteRec *r, WORD x, WORD y)
{
    UWORD srow = r->srow, sy, bx, bx0, bx1;
    UBYTE *d;
    int p;
    FreeVec(ps->d);
    ps->d = NULL;
    if (x < 0)
        return FALSE; /* not for the status box */
    bx0 = (UWORD)(x >> 3);
    bx1 = (UWORD)((x + (WORD)r->w + 7) >> 3);
    if (bx1 > cv->bpr)
        bx1 = cv->bpr;
    if (bx1 <= bx0 || !r->h)
        return FALSE;
    if (!(d = AllocVec((ULONG)(bx1 - bx0) * r->h * 10, MEMF_ANY)))
        return FALSE;
    ps->src = r->fast, ps->x = x, ps->y = y, ps->bx0 = bx0, ps->nb = (UWORD)(bx1 - bx0), ps->h = r->h, ps->d = d;
    for (sy = 0; sy < r->h; sy++)
        for (bx = bx0; bx < bx1; bx++, d += 10) {
            LONG off = (LONG)bx * 8 - x;
            UBYTE m = 0;
            if (r->img != NO_DATA && (m = pre_bits8(r->fast + r->mask + (ULONG)sy * srow, srow, off))) {
                const UBYTE *src = r->fast + r->img + (ULONG)sy * srow * 8;
                for (p = 0; p < 8; p++, src += srow)
                    d[1 + p] = (UBYTE)(pre_bits8(src, srow, off) & m);
            }
            d[0] = m;
            d[9] = r->shadow != NO_DATA ? pre_bits8(r->fast + r->shadow + (ULONG)sy * srow, srow, off) : 0;
        }
    return TRUE;
}

/* canvas_sprite(cv, bank, i, x, y, FALSE) by the pre-rendered bytes ps (made if need be). */
static void pre_blit(Canvas *cv, const SpriteRec *r, UWORD bank, UWORD i, WORD x, WORD y, PreSprite *ps)
{
    const UBYTE *d;
    UWORD sy, b;
    int p;
    if (!ps || ((!ps->d || ps->x != x || ps->y != y || ps->src != r->fast) && !pre_make(ps, cv, r, x, y))) {
        canvas_sprite(cv, bank, i, x, y, FALSE);
        return;
    }
    d = ps->d;
    for (sy = 0; sy < ps->h; sy++) {
        WORD dy = (WORD)(y + sy);
        ULONG o = (ULONG)dy * cv->bpr + ps->bx0;
        if (dy < 0 || dy >= (WORD)cv->h) {
            d += (ULONG)ps->nb * 10;
            continue;
        }
        for (b = 0; b < ps->nb; b++, d += 10, o++) {
            UBYTE m = d[0];
            if (m)
                for (p = 0; p < 8; p++)
                    cv->plane[p][o] = (UBYTE)((cv->plane[p][o] & ~m) | d[1 + p]);
            cv->plane[7][o] |= d[9];
        }
    }
}

/* A field is drawn here first (its background, then the text), then copied to the panel:
 * the text's chunky conversion reads and writes every plane byte, slow in chip RAM. */
static UBYTE *scratch;

#ifdef H2_RTG
/* RTG: the panels are chunky (planes[k][0], plane_bpr pixels per row) in fast RAM: a field's
 * background (bg[0], f->bpr pixels per row) is kept, its text drawn on a copy of it straight into
 * the panel, and the change told to scroll.c (panel_changed). */
BOOL panelinfo_init(UBYTE *const panel[8], UWORD panel_bpr, UBYTE *const mini[8], UWORD mini_bpr)
{
    ULONG total = 0, biggest = 0;
    UBYTE *m;
    int i, p;
    panelinfo_free();
    for (p = 0; p < 8; p++) {
        planes[0][p] = panel[0];
        planes[1][p] = mini ? mini[0] : NULL;
    }
    plane_bpr[0] = panel_bpr;
    plane_bpr[1] = mini_bpr;
    for (i = 0; i < NFIELDS; i++)
        if (!defs[i].mini || mini) {
            total += (ULONG)defs[i].w * defs[i].h;
            if ((ULONG)defs[i].w * defs[i].h > biggest)
                biggest = (ULONG)defs[i].w * defs[i].h;
        }
    if (!(mem = AllocVec(total + biggest, MEMF_ANY)))
        return FALSE;
    scratch = mem + total;
    for (i = 0, m = mem; i < NFIELDS; i++) {
        const FieldDef *d = &defs[i];
        Field *f = &fields[i];
        if (d->mini && !mini)
            continue;
        f->bpr = (UWORD)d->w;
        f->sx = 0;
        f->valid = FALSE;
        f->shown[0] = 0;
        for (p = 0; p < 8; p++)
            f->bg[p] = m;
        f->last = NULL;
        rect_copy(f->bg, f->bpr, 0, 0, planes[d->mini], plane_bpr[d->mini], d->x, d->y, d->w, d->h);
        m += (ULONG)d->w * d->h;
    }
    return TRUE;
}
#else
BOOL panelinfo_init(UBYTE *const panel[8], UWORD panel_bpr, UBYTE *const mini[8], UWORD mini_bpr)
{
    ULONG total = 0, biggest = 0;
    UBYTE *m;
    int i, p, pass;
    panelinfo_free();
    for (p = 0; p < 8; p++) {
        planes[0][p] = panel[p];
        planes[1][p] = mini ? mini[p] : NULL;
    }
    plane_bpr[0] = panel_bpr;
    plane_bpr[1] = mini_bpr;
    for (pass = 0; pass < 2; pass++) {
        m = mem;
        for (i = 0; i < NFIELDS; i++) {
            const FieldDef *d = &defs[i];
            Field *f = &fields[i];
            UWORD b0 = (UWORD)(d->x >> 3), nb = (UWORD)(((d->x + d->w - 1) >> 3) - b0 + 1);
            if (d->mini && !mini)
                continue;
            if (!pass) {
                total += 2 * 8UL * nb * d->h;
                if (8UL * nb * d->h > biggest)
                    biggest = 8UL * nb * d->h;
                continue;
            }
            f->bpr = nb;
            f->sx = (WORD)(d->x - b0 * 8);
            f->valid = FALSE;
            f->shown[0] = 0;
            for (p = 0; p < 8; p++, m += (ULONG)nb * d->h)
                f->bg[p] = m;
            f->last = m;
            m += 8UL * nb * d->h;
            rect_copy(f->bg, nb, 0, 0, planes[d->mini], plane_bpr[d->mini], (WORD)(b0 * 8), d->y, (WORD)(nb * 8), d->h);
        }
        if (!pass) {
            if (!(mem = AllocVec(total + biggest, MEMF_ANY)))
                return FALSE;
            scratch = mem + total;
        }
    }
    return TRUE;
}

#endif

void panelinfo_free(void)
{
    if (mem)
        FreeVec(mem);
    mem = NULL;
    scratch = NULL;
    FreeVec(status_save);
    status_save = NULL;
    pre_free();
    ai_turn = FALSE;
    glass_ok = FALSE;
    glass_colour = -1;
    memset(fields, 0, sizeof fields);
    last_ok = FALSE;
}


void panelinfo_invalidate(void)
{
    int i;
    last_ok = FALSE;
    glass_full = TRUE;
    for (i = 0; i < NFIELDS; i++)
        fields[i].valid = FALSE;
}

static int field_budget; /* fields set_field may still draw in this panelinfo_draw_some call */

#ifdef H2_RTG
static void set_field(int i, const char *s)
{
    const FieldDef *d = &defs[i];
    Field *f = &fields[i];
    UBYTE *sp[8];
    int p;
    if (!mem || !f->bg[0] || (f->valid && !strcmp(f->shown, s)))
        return;
    if (field_budget <= 0) {
        last_ok = FALSE; /* the rest at the next call */
        return;
    }
    field_budget--;
    for (p = 0; p < 8; p++)
        sp[p] = scratch;
    CopyMem(f->bg[0], scratch, (ULONG)f->bpr * d->h);
    if (*s)
        text_draw_box(sp, f->bpr, 0, 0, d->w, d->h, s, d->font, d->colour, d->align);
    rect_copy(planes[d->mini], plane_bpr[d->mini], d->x, d->y, sp, f->bpr, 0, 0, d->w, d->h);
    panel_changed(planes[d->mini][0], d->x, d->y, d->w, d->h);
    strncpy(f->shown, s, TEXT_MAX - 1);
    f->shown[TEXT_MAX - 1] = 0;
    f->valid = TRUE;
}
#else
static void set_field(int i, const char *s)
{
    const FieldDef *d = &defs[i];
    Field *f = &fields[i];
    UBYTE *const *pl = planes[d->mini];
    UBYTE *sp[8];
    int p;
    if (!mem || !f->bg[0] || (f->valid && !strcmp(f->shown, s)))
        return;
    if (field_budget <= 0) {
        last_ok = FALSE; /* the rest at the next call */
        return;
    }
    field_budget--;
    for (p = 0; p < 8; p++)
        sp[p] = scratch + (ULONG)p * f->bpr * d->h;
    CopyMem(f->bg[0], scratch, 8UL * f->bpr * d->h); /* the planes lie back to back in both */
    if (*s)
        text_draw_box(sp, f->bpr, f->sx, 0, d->w, d->h, s, d->font, d->colour, d->align);
    if (!f->valid) /* the panel may hold anything there: all of it */
        rect_copy(pl, plane_bpr[d->mini], d->x, d->y, sp, f->bpr, f->sx, 0, d->w, d->h);
    else {
        /* only the byte columns that changed since the last copy (chip RAM is slow to write:
         * "Move 1200" to "Move 1100" changes one digit) */
        const UBYTE *a = scratch, *l = f->last;
        UWORD r, c, c0 = f->bpr, c1 = 0, rows = (UWORD)(8 * d->h);
        for (r = 0; r < rows; r++, a += f->bpr, l += f->bpr)
            for (c = 0; c < f->bpr; c++)
                if (a[c] != l[c]) {
                    if (c < c0) c0 = c;
                    if (c > c1) c1 = c;
                }
        if (c0 <= c1) {
            WORD px0 = (WORD)(c0 * 8), px1 = (WORD)(c1 * 8 + 8);
            if (px0 < f->sx) px0 = f->sx;
            if (px1 > f->sx + d->w) px1 = (WORD)(f->sx + d->w);
            if (px0 < px1)
                rect_copy(pl, plane_bpr[d->mini], (WORD)(d->x + px0 - f->sx), d->y, sp, f->bpr, px0, 0, (WORD)(px1 - px0), d->h);
        }
    }
    CopyMem(scratch, f->last, 8UL * f->bpr * d->h);
    strncpy(f->shown, s, TEXT_MAX - 1);
    f->shown[TEXT_MAX - 1] = 0;
    f->valid = TRUE;
}

#endif

/* ---------------------------------------------------------------- formatting */

typedef struct {
    char buf[TEXT_MAX];
    int n;
} Str;

static Str *s_clear(Str *s)
{
    s->n = 0;
    s->buf[0] = 0;
    return s;
}

static Str *s_cat(Str *s, const char *t)
{
    while (t && *t && s->n < TEXT_MAX - 1)
        s->buf[s->n++] = *t++;
    s->buf[s->n] = 0;
    return s;
}

static Str *s_num(Str *s, LONG v)
{
    char d[12];
    int k = 0;
    ULONG u = v < 0 ? (ULONG)-v : (ULONG)v;
    if (v < 0)
        s_cat(s, "-");
    do
        d[k++] = (char)('0' + u % 10);
    while ((u /= 10) && k < 11);
    while (k && s->n < TEXT_MAX - 1)
        s->buf[s->n++] = d[--k];
    s->buf[s->n] = 0;
    return s;
}

/* fheroes2 abbreviateNumber: 12345 -> "12K", 3456789 -> "3M". */
static Str *s_abbrev(Str *s, LONG v)
{
    LONG a = v < 0 ? -v : v;
    if (a >= 1000000)
        return s_cat(s_num(s, v / 1000000), "M");
    if (a >= 1000)
        return s_cat(s_num(s, v / 1000), "K");
    return s_num(s, v);
}

void panelinfo_draw(const PanelInfo *pi)
{
    panelinfo_draw_some(pi, 0x7FFF);
}

BOOL panelinfo_draw_some(const PanelInfo *pi, int max_fields)
{
    static const UBYTE res_field[6] = { PF_WOOD, PF_MERCURY, PF_ORE, PF_SULFUR, PF_CRYSTAL, PF_GEMS };
    Str s;
    int i;
    BOOL hero = pi->hero_name != NULL;
    /* the same as drawn last (a hero's every step asks): nothing to do */
    if (last_ok && last_ai == ai_turn && !memcmp(&pi->move, &last_pi.move, sizeof *pi - offsetof(PanelInfo, move)) &&
        (pi->hero_name != NULL) == (last_pi.hero_name != NULL) && (pi->hero_info != NULL) == (last_pi.hero_info != NULL) &&
        (!pi->hero_name || !strcmp(pi->hero_name, last_name)) && (!pi->hero_info || !strcmp(pi->hero_info, last_info)))
        return TRUE;
    field_budget = max_fields;
    last_pi = *pi;
    last_ai = ai_turn;
    last_name[0] = last_info[0] = 0;
    if (pi->hero_name)
        strncpy(last_name, pi->hero_name, TEXT_MAX - 1);
    if (pi->hero_info)
        strncpy(last_info, pi->hero_info, TEXT_MAX - 1);
    last_name[TEXT_MAX - 1] = last_info[TEXT_MAX - 1] = 0;
    last_ok = TRUE;

    set_field(PF_CASTLES, s_num(s_clear(&s), pi->castles)->buf);
    set_field(PF_TOWNS, s_num(s_clear(&s), pi->towns)->buf);
    set_field(PF_GOLD, s_num(s_clear(&s), pi->res[RES_GOLD])->buf);
    for (i = 0; i < 6; i++)
        set_field(res_field[i], s_abbrev(s_clear(&s), pi->res[i])->buf);
    if (!ai_turn) {
        s_num(s_cat(s_clear(&s), "Month: "), pi->month);
        set_field(PF_DATE, s_num(s_cat(&s, " Week: "), pi->week)->buf);
        set_field(PF_DAY, s_num(s_cat(s_clear(&s), "Day: "), pi->day)->buf);
    }

    set_field(PF_HERO_NAME, hero ? pi->hero_name : "");
    set_field(PF_HERO_INFO, hero && pi->hero_info ? pi->hero_info : "");
    set_field(PF_HERO_MOVE, hero ? s_num(s_cat(s_clear(&s), "Move "), pi->move)->buf : "");
    s_clear(&s);
    if (hero)
        s_num(s_cat(s_num(s_cat(&s, "Mana "), pi->mana), "/"), pi->mana_max);
    set_field(PF_HERO_MANA, s.buf);
    s_clear(&s);
    if (hero)
        s_cat(s_num(s_cat(&s, "Army: "), pi->army), pi->army == 1 ? " unit" : " units");
    set_field(PF_HERO_ARMY, s.buf);

    if (!planes[1][0])
        return last_ok;
    set_field(UI_NUM_PANEL_FIELDS + MF_HERO_NAME, hero ? pi->hero_name : "");
    s_clear(&s);
    if (hero)
        s_num(s_cat(s_num(s_cat(s_num(s_cat(&s, "Move "), pi->move), "  Mana "), pi->mana), "/"), pi->mana_max);
    set_field(UI_NUM_PANEL_FIELDS + MF_HERO_STATS, s.buf);
    set_field(UI_NUM_PANEL_FIELDS + MF_GOLD, s_num(s_cat(s_clear(&s), "Gold "), pi->res[RES_GOLD])->buf);
    s_abbrev(s_cat(s_clear(&s), "Wood "), pi->res[RES_WOOD]);
    set_field(UI_NUM_PANEL_FIELDS + MF_RESOURCES, s_abbrev(s_cat(&s, "  Ore "), pi->res[RES_ORE])->buf);
    s_num(s_cat(s_clear(&s), "Month "), pi->month);
    set_field(UI_NUM_PANEL_FIELDS + MF_DATE, s_num(s_cat(&s, ", Week "), pi->week)->buf);
    set_field(UI_NUM_PANEL_FIELDS + MF_DAY, s_num(s_cat(s_clear(&s), "Day "), pi->day)->buf);
    return last_ok;
}

/* The planes of the status box's save (save) or of the panel. */
static void status_planes(UBYTE *pl[8], BOOL save)
{
    int p;
    for (p = 0; p < 8; p++)
        pl[p] = save ? status_save + (ULONG)p * (STATUS_W / 8) * STATUS_H : planes[0][p];
}

static void glass_planes(UBYTE *pl[8], int k)
{
    int p;
    for (p = 0; p < 8; p++)
        pl[p] = status_save + (ULONG)(8 * k + p) * (STATUS_W / 8) * STATUS_H;
}

/* The sprite record of bank's image index, NULL if there is none. The images are put without
 * their offsets, as fheroes2::Blit does; the code places them by the offsets as fheroes2 does. */
static const SpriteRec *rec(UWORD bank, UWORD index)
{
    LONG id = sprite_id(bank, index);
    return id >= 0 ? &sprites[id] : NULL;
}

static void glass_damage(WORD bx, WORD by, WORD w, WORD h);

/* A grain sprite of the hourglass at (x, y) of the frame canvas (box pixels), its box noted as
 * damaged. */
static void glass_grains(Canvas *cv, const SpriteRec *r, UWORD i, WORD x, WORD y)
{
    pre_blit(cv, r, BANK_HOURGLAS, i, x, y, i < PRE_N ? &pre[i] : NULL);
    glass_damage(x, y, (WORD)r->w, (WORD)r->h);
}

/* The box's rectangle (x, y, w, h) changes in this frame: copied from the glass next time. */
static void glass_damage(WORD bx, WORD by, WORD w, WORD h)
{
    if (bx < dmg_x0)
        dmg_x0 = bx;
    if (by < dmg_y0)
        dmg_y0 = by;
    if (bx + w > dmg_x1)
        dmg_x1 = (WORD)(bx + w);
    if (by + h > dmg_y1)
        dmg_y1 = (WORD)(by + h);
}

#ifdef H2_RTG
/* RTG: the status box kept (status_save, chunky), the hourglass drawn over it each frame straight
 * into the panel: the glass, the crest of the player whose turn it is, the grains. */
void panelinfo_ai_turn(int colour, unsigned progress, ULONG grains)
{
    static Canvas cv;
    UBYTE *sv[8], *pl[8];
    const SpriteRec *glass, *cr, *r1, *r2;
    WORD x, y, gx, gy;
    UWORD i1, i2;
    int p;
    if (!planes[0][0])
        return;
    for (p = 0; p < 8; p++)
        pl[p] = planes[0][0];
    if (!status_save && !(status_save = AllocVec((ULONG)STATUS_W * STATUS_H, MEMF_ANY)))
        return;
    for (p = 0; p < 8; p++)
        sv[p] = status_save;
    if (colour < 0) {
        if (ai_turn) {
            rect_copy(pl, plane_bpr[0], STATUS_X, STATUS_Y, sv, STATUS_W, 0, 0, STATUS_W, STATUS_H);
            panel_changed(planes[0][0], STATUS_X, STATUS_Y, STATUS_W, STATUS_H);
        }
        ai_turn = FALSE;
        fields[PF_DATE].valid = fields[PF_DAY].valid = FALSE;
        last_ok = FALSE;
        return;
    }
    if (!ai_turn) {
        rect_copy(sv, STATUS_W, 0, 0, pl, plane_bpr[0], STATUS_X, STATUS_Y, STATUS_W, STATUS_H);
        ai_turn = TRUE;
    }
    if (!(glass = rec(BANK_HOURGLAS, 0)))
        return;
    for (p = 0; p < 8; p++)
        cv.plane[p] = planes[0][0];
    cv.bpr = plane_bpr[0];
    cv.w = plane_bpr[0];
    cv.h = STATUS_Y + STATUS_H;
    x = (WORD)(STATUS_X + (STATUS_W - (WORD)glass->w) / 2);
    y = (WORD)(STATUS_Y + (STATUS_H - (WORD)glass->h) / 2);
    rect_copy(pl, plane_bpr[0], STATUS_X, STATUS_Y, sv, STATUS_W, 0, 0, STATUS_W, STATUS_H);
    canvas_sprite(&cv, BANK_STONBACK, 0, STATUS_X, STATUS_Y, FALSE); /* _drawBackground */
    canvas_sprite(&cv, BANK_HOURGLAS, 0, x, y, FALSE);
    if ((cr = rec(BANK_BRCREST, (UWORD)(colour < 6 ? colour : 0))))
        canvas_blit(&cv, cr, (WORD)(x + 2), (WORD)(y + 2));
    gx = (WORD)(x + 2 + glass->w - 3), gy = (WORD)(y + 2);
    /* the grains: 11..20 as they start falling, then 21..30 over and over; then the progress */
    i1 = (UWORD)(grains < 10 ? 11 + grains % 10 : 21 + grains % 10), i2 = (UWORD)(1 + progress % 10);
    if ((r1 = rec(BANK_HOURGLAS, i1)))
        canvas_blit(&cv, r1, (WORD)(gx - (WORD)r1->w - r1->ox), (WORD)(gy + r1->oy));
    if ((r2 = rec(BANK_HOURGLAS, i2)))
        canvas_blit(&cv, r2, (WORD)(gx - (WORD)r2->w - r2->ox), (WORD)(gy + r2->oy));
    panel_changed(planes[0][0], STATUS_X, STATUS_Y, STATUS_W, STATUS_H);
    (void)glass_damage;
    (void)glass_grains;
    (void)glass_planes;
    (void)status_planes;
}
#else
void panelinfo_ai_turn(int colour, unsigned progress, ULONG grains)
{
    static Canvas cv;
    UBYTE *sv[8];
    const SpriteRec *glass;
    WORD x, y;
    int p;
    if (!planes[0][0])
        return;
    if (colour < 0) {
        if (ai_turn && status_save) {
            status_planes(sv, TRUE);
            rect_copy(planes[0], plane_bpr[0], STATUS_X, STATUS_Y, sv, STATUS_W / 8, 0, 0, STATUS_W, STATUS_H);
        }
        ai_turn = FALSE;
        fields[PF_DATE].valid = fields[PF_DAY].valid = FALSE;
        last_ok = FALSE;
        return;
    }
    if (!status_save && !(status_save = AllocVec(32UL * (STATUS_W / 8) * STATUS_H, MEMF_ANY)))
        return;
    if (!ai_turn) {
        status_planes(sv, TRUE);
        rect_copy(sv, STATUS_W / 8, 0, 0, planes[0], plane_bpr[0], STATUS_X, STATUS_Y, STATUS_W, STATUS_H);
        ai_turn = TRUE;
        glass_full = TRUE;
    }
    for (p = 0; p < 8; p++)
        cv.plane[p] = planes[0][p];
    cv.bpr = plane_bpr[0];
    cv.w = (UWORD)(plane_bpr[0] * 8);
    cv.h = STATUS_Y + STATUS_H;
    if (!(glass = rec(BANK_HOURGLAS, 0)))
        return;
    x = (WORD)(STATUS_X + (STATUS_W - (WORD)glass->w) / 2);
    y = (WORD)(STATUS_Y + (STATUS_H - (WORD)glass->h) / 2);
    if (!glass_ok) {
        /* over the status box's own picture, as the first frame of a turn is */
        status_planes(sv, TRUE);
        rect_copy(planes[0], plane_bpr[0], STATUS_X, STATUS_Y, sv, STATUS_W / 8, 0, 0, STATUS_W, STATUS_H);
        canvas_sprite(&cv, BANK_STONBACK, 0, STATUS_X, STATUS_Y, FALSE); /* _drawBackground */
        canvas_sprite(&cv, BANK_HOURGLAS, 0, x, y, FALSE);
        glass_planes(sv, 1);
        rect_copy(sv, STATUS_W / 8, 0, 0, planes[0], plane_bpr[0], STATUS_X, STATUS_Y, STATUS_W, STATUS_H);
        glass_ok = TRUE;
        glass_colour = -1;
    }
    if (glass_colour != colour) {
        /* the glass with this colour's crest made in fast RAM (a copy of the glass, the crest
         * on it); the screen gets only the crests' places unless it gets all of it anyway */
        static Canvas gc;
        UWORD ci = (UWORD)(colour < 6 ? colour : 0);
        const SpriteRec *cr = rec(BANK_BRCREST, ci);
        UBYTE *g1[8];
        glass_planes(g1, 1);
        glass_planes(sv, 2);
        CopyMem(g1[0], sv[0], 8UL * (STATUS_W / 8) * STATUS_H); /* the 8 planes are back to back */
        for (p = 0; p < 8; p++)
            gc.plane[p] = sv[p];
        gc.bpr = STATUS_W / 8;
        gc.w = STATUS_W;
        gc.h = STATUS_H;
        if (cr) {
            WORD cx = (WORD)(x + 2 - STATUS_X), cy = (WORD)(y + 2 - STATUS_Y);
            pre_blit(&gc, cr, BANK_BRCREST, ci, cx, cy, ci < PRE_CRESTS ? &pre_crest[ci] : NULL);
            if (crest_w)
                glass_damage(crest_x, crest_y, crest_w, crest_h); /* where the last one was */
            crest_x = cx, crest_y = cy, crest_w = (WORD)cr->w, crest_h = (WORD)cr->h;
            glass_damage(cx, cy, crest_w, crest_h);
        }
        glass_colour = colour;
    }
    {
        /* The frame is made in fast RAM (the image in glass_planes 3): the glass with the crest
         * where it changes (the last frame's grains, a crest), the grains drawn on it, then put on
         * the screen in whole bytes: the chip RAM is only written, once per byte. */
        static Canvas fc;
        UBYTE *fr[8];
        WORD gx = (WORD)(x + 2 + glass->w - 3 - STATUS_X), gy = (WORD)(y + 2 - STATUS_Y), x0, x1, y0, y1;
        const SpriteRec *r1, *r2;
        UWORD i1 = (UWORD)(grains < 10 ? 11 + grains % 10 : 21 + grains % 10), i2 = (UWORD)(1 + progress % 10);
        ULONG row;
        glass_planes(sv, 2);
        glass_planes(fr, 3);
        r1 = rec(BANK_HOURGLAS, i1);
        r2 = rec(BANK_HOURGLAS, i2);
        /* the grains: 11..20 as they start falling, then 21..30 over and over; then the progress */
        if (r1)
            glass_damage((WORD)(gx - (WORD)r1->w - r1->ox), (WORD)(gy + r1->oy), (WORD)r1->w, (WORD)r1->h);
        if (r2)
            glass_damage((WORD)(gx - (WORD)r2->w - r2->ox), (WORD)(gy + r2->oy), (WORD)r2->w, (WORD)r2->h);
        if (glass_full)
            x0 = 0, y0 = 0, x1 = STATUS_W, y1 = STATUS_H;
        else
            x0 = dmg_x0 < 0 ? 0 : dmg_x0 & ~7, y0 = dmg_y0 < 0 ? 0 : dmg_y0, x1 = dmg_x1 > STATUS_W ? STATUS_W : (WORD)((dmg_x1 + 7) & ~7),
            y1 = dmg_y1 > STATUS_H ? STATUS_H : dmg_y1;
        glass_full = FALSE;
        dmg_x0 = dmg_y0 = 0x7FFF;
        dmg_x1 = dmg_y1 = -0x7FFF;
        if (x1 <= x0 || y1 <= y0)
            return;
        for (p = 0; p < 8; p++)
            for (row = (ULONG)y0; row < (ULONG)y1; row++)
                memcpy(fr[p] + row * (STATUS_W / 8) + x0 / 8, sv[p] + row * (STATUS_W / 8) + x0 / 8, (size_t)((x1 - x0) / 8));
        for (p = 0; p < 8; p++)
            fc.plane[p] = fr[p];
        fc.bpr = STATUS_W / 8;
        fc.w = STATUS_W;
        fc.h = STATUS_H;
        if (r1)
            glass_grains(&fc, r1, i1, (WORD)(gx - (WORD)r1->w - r1->ox), (WORD)(gy + r1->oy));
        if (r2)
            glass_grains(&fc, r2, i2, (WORD)(gx - (WORD)r2->w - r2->ox), (WORD)(gy + r2->oy));
        rect_copy(planes[0], plane_bpr[0], (WORD)(STATUS_X + x0), (WORD)(STATUS_Y + y0), fr, STATUS_W / 8, x0, y0, (WORD)(x1 - x0),
                  (WORD)(y1 - y0));
    }
}

#endif

void panelinfo_selftest(int variant)
{
    static const PanelInfo sample[3] = {
        { "Lord Kilburn", "Knight, level 1", 1500, 1500, 10, 10, 5, 1, 1, 1, 2, 1, { 20, 5, 20, 5, 5, 5, 7500 } },
        { "Sir Gallant", "Knight, level 12", 875, 1600, 3, 25, 1, 3, 4, 7, 12, 5,
          { 12345, 999, 1500000, 0, 42, 7, 1234567 } },
        { NULL, NULL, 0, 0, 0, 0, 0, 1, 2, 3, 0, 0, { 0, 0, 0, 0, 0, 0, 0 } },
    };
    panelinfo_draw(&sample[variant < 0 || variant > 2 ? 0 : variant]);
}
