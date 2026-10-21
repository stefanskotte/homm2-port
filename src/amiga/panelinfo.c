#include "panelinfo.h"

#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "assets.h"
#include "dialog.h"
#include "text.h"

#define TEXT_MAX 48
#define NFIELDS (UI_NUM_PANEL_FIELDS + UI_NUM_MINI_FIELDS)

typedef struct {
    WORD x, y, w, h; /* plane pixels */
    UBYTE font, colour, align, mini;
} FieldDef;

typedef struct {
    UBYTE *bg[8]; /* the background: 8 planes of bpr bytes x h */
    UWORD bpr;
    WORD sx;      /* the box's left edge within them */
    BOOL valid;   /* shown matches the screen */
    char shown[TEXT_MAX];
} Field;

#define UI_FIELD_DEF_P(id, x, y, w, h, font, colour, align) { (x) + UI_PANEL_PLANE_X, y, w, h, font, colour, align, 0 },
#define UI_FIELD_DEF_M(id, x, y, w, h, font, colour, align) { (x) + UI_PANEL_PLANE_X, y, w, h, font, colour, align, 1 },
static const FieldDef defs[NFIELDS] = { UI_PANEL_FIELDS(UI_FIELD_DEF_P) UI_MINI_FIELDS(UI_FIELD_DEF_M) };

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
static UBYTE *status_save; /* 8 planes of STATUS_W / 8 x STATUS_H */
static BOOL ai_turn;

BOOL panelinfo_init(UBYTE *const panel[8], UWORD panel_bpr, UBYTE *const mini[8], UWORD mini_bpr)
{
    ULONG total = 0;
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
                total += 8UL * nb * d->h;
                continue;
            }
            f->bpr = nb;
            f->sx = (WORD)(d->x - b0 * 8);
            f->valid = FALSE;
            f->shown[0] = 0;
            for (p = 0; p < 8; p++, m += (ULONG)nb * d->h)
                f->bg[p] = m;
            rect_copy(f->bg, nb, 0, 0, planes[d->mini], plane_bpr[d->mini], (WORD)(b0 * 8), d->y, (WORD)(nb * 8), d->h);
        }
        if (!pass) {
            if (!(mem = AllocVec(total, MEMF_ANY)))
                return FALSE;
        }
    }
    return TRUE;
}

void panelinfo_free(void)
{
    if (mem)
        FreeVec(mem);
    mem = NULL;
    FreeVec(status_save);
    status_save = NULL;
    ai_turn = FALSE;
    memset(fields, 0, sizeof fields);
}

void panelinfo_invalidate(void)
{
    int i;
    for (i = 0; i < NFIELDS; i++)
        fields[i].valid = FALSE;
}

static void set_field(int i, const char *s)
{
    const FieldDef *d = &defs[i];
    Field *f = &fields[i];
    UBYTE *const *pl = planes[d->mini];
    if (!mem || !f->bg[0] || (f->valid && !strcmp(f->shown, s)))
        return;
    rect_copy(pl, plane_bpr[d->mini], d->x, d->y, f->bg, f->bpr, f->sx, 0, d->w, d->h);
    if (*s)
        text_draw_box(pl, plane_bpr[d->mini], d->x, d->y, d->w, d->h, s, d->font, d->colour, d->align);
    strncpy(f->shown, s, TEXT_MAX - 1);
    f->shown[TEXT_MAX - 1] = 0;
    f->valid = TRUE;
}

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
    static const UBYTE res_field[6] = { PF_WOOD, PF_MERCURY, PF_ORE, PF_SULFUR, PF_CRYSTAL, PF_GEMS };
    Str s;
    int i;
    BOOL hero = pi->hero_name != NULL;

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
        return;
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
}

/* The planes of the status box's save (save) or of the panel. */
static void status_planes(UBYTE *pl[8], BOOL save)
{
    int p;
    for (p = 0; p < 8; p++)
        pl[p] = save ? status_save + (ULONG)p * (STATUS_W / 8) * STATUS_H : planes[0][p];
}

/* The sprite record of bank's image index, NULL if there is none. The images are put without
 * their offsets, as fheroes2::Blit does; the code places them by the offsets as fheroes2 does. */
static const SpriteRec *rec(UWORD bank, UWORD index)
{
    LONG id = sprite_id(bank, index);
    return id >= 0 ? &sprites[id] : NULL;
}

void panelinfo_ai_turn(int colour, unsigned progress, ULONG grains)
{
    static Canvas cv;
    UBYTE *sv[8];
    const SpriteRec *glass, *r;
    WORD x, y;
    UWORD i;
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
        return;
    }
    if (!status_save && !(status_save = AllocVec(8UL * (STATUS_W / 8) * STATUS_H, MEMF_ANY)))
        return;
    if (!ai_turn) {
        status_planes(sv, TRUE);
        rect_copy(sv, STATUS_W / 8, 0, 0, planes[0], plane_bpr[0], STATUS_X, STATUS_Y, STATUS_W, STATUS_H);
        ai_turn = TRUE;
    }
    for (p = 0; p < 8; p++)
        cv.plane[p] = planes[0][p];
    cv.bpr = plane_bpr[0];
    cv.w = (UWORD)(plane_bpr[0] * 8);
    cv.h = STATUS_Y + STATUS_H;
    canvas_sprite(&cv, BANK_STONBACK, 0, STATUS_X, STATUS_Y, FALSE); /* _drawBackground */
    if (!(glass = rec(BANK_HOURGLAS, 0)))
        return;
    x = (WORD)(STATUS_X + (STATUS_W - (WORD)glass->w) / 2);
    y = (WORD)(STATUS_Y + (STATUS_H - (WORD)glass->h) / 2);
    canvas_sprite(&cv, BANK_HOURGLAS, 0, x, y, FALSE);
    canvas_sprite(&cv, BANK_BRCREST, (UWORD)(colour < 6 ? colour : 0), (WORD)(x + 2), (WORD)(y + 2), FALSE);
    x = (WORD)(x + 2 + glass->w - 3);
    y = (WORD)(y + 2);
    /* the grains: 11..20 as they start falling, then 21..30 over and over */
    i = (UWORD)(grains < 10 ? 11 + grains % 10 : 21 + grains % 10);
    if ((r = rec(BANK_HOURGLAS, i)))
        canvas_sprite(&cv, BANK_HOURGLAS, i, (WORD)(x - (WORD)r->w - r->ox), (WORD)(y + r->oy), FALSE);
    i = (UWORD)(1 + progress % 10);
    if ((r = rec(BANK_HOURGLAS, i)))
        canvas_sprite(&cv, BANK_HOURGLAS, i, (WORD)(x - (WORD)r->w - r->ox), (WORD)(y + r->oy), FALSE);
}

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
