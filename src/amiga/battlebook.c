/* The spell book, the hero dialog and the surrender offer of the battle screen. Ported from
 * fheroes2 (GPL-2.0-or-later): spell/spell_book.cpp (SpellBook::Open, spellBookRedrawLists,
 * SpellBookRedrawSpells, SpellBookRedrawManaPoints; the combat spells only), spell/spell.cpp
 * and spell_info.cpp (the descriptions, getSpellDescription), battle/battle_dialogs.cpp
 * (Arena::DialogBattleHero, DialogBattleSurrender), battle/battle_interface.cpp
 * (ProcessingHeroDialogResult's checks), battle/battle_arena.cpp (isDisableCastSpell's
 * messages) and heroes/heroes_base.cpp (CanCastSpell's).
 *
 * Each is drawn by the CPU into a canvas in fast RAM over a copy of the battlefield under it
 * (bgfx_grab) and shown as the battle screen's overlay; the battle clock stands still. */
#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "../conv/battledef.h"
#include "../common/xform.h"
#include "../game/herodata.h"
#include "../game/heroinfo.h"
#include "../game/monster.h"
#include "assets.h"
#include "battlegfx.h"
#include "bscreen_int.h"
#include "chunky.h"
#include "dialog.h"
#include "text.h"

#define SMALL_LINE 11 /* fheroes2 small font line height (8 + 2 + 1) */
#define PER_PAGE 6

/* ---------------------------------------------------------------- banks */

typedef struct {
    char name[12];
    UBYTE *file;
    ULONG len;
    UWORD n;
    SpriteRec *img;
} UBank;

#define MAX_UBANKS 10
static UBank ubanks[MAX_UBANKS];
static int nubanks;
static SpriteRec page_left;  /* BOOK 0 mirrored: the left page */
static SpriteRec corner_left; /* BOOK 7 mirrored */
static UBYTE *mirror_mem[2];

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

static void ubank_free(UBank *b)
{
    FreeVec(b->img);
    file_put(b->file);
    memset(b, 0, sizeof *b);
}

/* <name>.obj of the installed data (fscreen.c bk), loaded on first use. */
static UBank *ubank(const char *name)
{
    int i;
    UBank *b;
    char fn[20];
    UBYTE *blob;
    for (i = 0; i < nubanks; i++)
        if (!strcmp(ubanks[i].name, name))
            return ubanks[i].file ? &ubanks[i] : NULL;
    if (nubanks == MAX_UBANKS) { /* the portraits come and go: drop the last */
        ubank_free(&ubanks[nubanks - 1]);
        nubanks--;
    }
    b = &ubanks[nubanks++];
    memset(b, 0, sizeof *b);
    strncpy(b->name, name, sizeof b->name - 1);
    strcpy(fn, name);
    strcat(fn, ".obj");
    if (!(b->file = file_get(bs_ctx->dir, fn, &b->len)))
        return NULL;
    if (b->len < 12 || memcmp(b->file, "H2OB", 4) || b->len < 8 + be16(b->file + 4) * 24UL + 4)
        goto bad;
    b->n = be16(b->file + 4);
    blob = b->file + 8 + b->n * 24UL + 4;
    if (!(b->img = AllocVec(b->n * (ULONG)sizeof(SpriteRec) + 4, MEMF_ANY | MEMF_CLEAR)))
        goto bad;
    for (i = 0; i < b->n; i++)
        sprite_rec(&b->img[i], b->file + 8 + i * 24UL, blob);
    return b;
bad:
    Printf("battle: %s is not an H2OB bank\n", (ULONG)fn);
    file_put(b->file);
    b->file = NULL;
    return NULL;
}

static const SpriteRec *spr(const char *bank, unsigned index)
{
    UBank *b = ubank(bank);
    if (!b || index >= b->n || !b->img[index].w)
        return NULL;
    return &b->img[index];
}

void bs_book_free(void)
{
    int i;
    for (i = 0; i < nubanks; i++)
        ubank_free(&ubanks[i]);
    nubanks = 0;
    for (i = 0; i < 2; i++) {
        FreeVec(mirror_mem[i]);
        mirror_mem[i] = NULL;
    }
    memset(&page_left, 0, sizeof page_left);
    memset(&corner_left, 0, sizeof corner_left);
}

/* a row of srow bytes holding w pixels, mirrored */
static void mirror_row(const UBYTE *s, UBYTE *d, UWORD srow, UWORD w)
{
    static const UBYTE rev4[16] = { 0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15 };
    UBYTE tmp[64];
    UWORD sh = (UWORD)(srow * 8 - w), by = sh >> 3, bi = sh & 7, i;
    for (i = 0; i < srow && i < 64; i++) {
        UBYTE v = s[srow - 1 - i];
        tmp[i] = (UBYTE)(rev4[v >> 4] | (rev4[v & 15] << 4));
    }
    for (i = 0; i < srow; i++) {
        UWORD a = (UWORD)(i + by) < srow ? tmp[i + by] : 0, c = (UWORD)(i + by + 1) < srow ? tmp[i + by + 1] : 0;
        d[i] = (UBYTE)(bi ? (a << bi) | (c >> (8 - bi)) : a);
    }
}

/* A mirrored copy of a sprite (the left page of the book is the right one turned over). */
static BOOL mirror(const SpriteRec *s, SpriteRec *out, UBYTE **mem)
{
#ifdef H2_RTG
    (void)mem, (void)mirror_row; /* RTG: drawn mirrored from the same runs */
    if (!s || s->img == NO_DATA)
        return FALSE;
    *out = *s;
    out->flip = (UBYTE)!s->flip;
    out->ox = (WORD)-s->ox;
    return TRUE;
#else
    ULONG ps, r;
    if (!s || s->img == NO_DATA || s->srow > 64)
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

/* ---------------------------------------------------------------- canvas */

#ifdef H2_RTG
/* RTG: the picture (chunky, plane[0]), the coverage (a byte a pixel), what was under it: w bytes a
 * row each. */
static BOOL cv_alloc(Canvas *cv, UWORD w, UWORD h)
{
    int p;
    cv->w = (UWORD)((w + 15) & ~15);
    cv->h = h;
    cv->bpr = cv->w;
    if (!(cv->mem = AllocVec((ULONG)cv->bpr * h * 3, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (p = 0; p < 8; p++)
        cv->plane[p] = cv->mem;
    return TRUE;
}
#define CV_PICTURE(cv) ((ULONG)(cv)->bpr * (cv)->h)        /* bytes of the picture */
#define CV_UNDER(cv) ((cv)->mem + 2 * CV_PICTURE(cv))       /* what was under it */
#else
#define CV_PICTURE(cv) ((ULONG)(cv)->bpr * (cv)->h * 8)
#define CV_UNDER(cv) ((cv)->mem + (ULONG)(cv)->bpr * (cv)->h * 9)
static BOOL cv_alloc(Canvas *cv, UWORD w, UWORD h)
{
    int p;
    cv->w = (UWORD)((w + 15) & ~15);
    cv->h = h;
    cv->bpr = (UWORD)(cv->w / 8);
    /* 8 planes, the coverage plane, 8 planes of what was under it */
    if (!(cv->mem = AllocVec((ULONG)cv->bpr * h * 17, MEMF_ANY | MEMF_CLEAR)))
        return FALSE;
    for (p = 0; p < 8; p++)
        cv->plane[p] = cv->mem + (ULONG)p * cv->bpr * h;
    return TRUE;
}
#endif

static void cv_free(Canvas *cv)
{
    FreeVec(cv->mem);
    cv->mem = NULL;
}

/* the coverage plane after the 8 planes: where the book is opaque (for its shadow) */
static UBYTE *cv_cover(Canvas *cv) { return cv->mem + CV_PICTURE(cv); }

/* What the canvas covers on screen, taken once (the overlay itself must not be in it). */
static void cv_grab(Canvas *cv, WORD x, WORD y)
{
    UBYTE *pl[8];
    int p;
    for (p = 0; p < 8; p++)
#ifdef H2_RTG
        pl[p] = CV_UNDER(cv);
#else
        pl[p] = cv->mem + (ULONG)cv->bpr * cv->h * (9 + p);
#endif
    bgfx_grab(pl, cv->bpr, x, y, cv->w, cv->h);
}

/* ... and back into the canvas before each drawing */
static void cv_under(Canvas *cv)
{
    CopyMem(CV_UNDER(cv), cv->mem, CV_PICTURE(cv));
    memset(cv_cover(cv), 0, (ULONG)cv->bpr * cv->h);
}

static UBYTE bits8(const UBYTE *row, LONG n, LONG off)
{
    LONG b = off >= 0 ? off >> 3 : -((7 - off) >> 3);
    UWORD sh = (UWORD)(off - b * 8);
    UWORD v = (UWORD)(((b >= 0 && b < n) ? row[b] : 0) << 8 | ((b + 1 >= 0 && b + 1 < n) ? row[b + 1] : 0));
    return (UBYTE)(v >> (8 - sh));
}

/* canvas_blit, and the sprite's mask into the coverage plane */
#ifdef H2_RTG
static Chunky cv_ck(Canvas *cv, UBYTE *base)
{
    Chunky k;
    k.base = base, k.pitch = cv->bpr, k.w = (WORD)cv->w, k.h = (WORD)cv->h;
    return k;
}
#endif

static void put(Canvas *cv, const SpriteRec *r, WORD x, WORD y, BOOL cover)
{
    WORD sy, bx;
    if (!r)
        return;
    canvas_blit(cv, r, x, y);
    if (!cover || r->img == NO_DATA)
        return;
#ifdef H2_RTG /* its silhouette into the coverage */
    {
        Chunky k = cv_ck(cv, cv_cover(cv));
        (void)sy, (void)bx;
        ck_sprite_colour(&k, NULL, r, x, y, r->flip, 1);
        return;
    }
#endif
    for (sy = 0; sy < (WORD)r->h; sy++) {
        WORD dy = (WORD)(y + sy);
        if (dy < 0 || dy >= (WORD)cv->h)
            continue;
        for (bx = (WORD)(x < 0 ? 0 : x >> 3); bx < (WORD)cv->bpr && bx * 8 < x + (WORD)r->w; bx++)
            cv_cover(cv)[(ULONG)dy * cv->bpr + bx] |= bits8(r->fast + r->mask + (ULONG)sy * r->srow, r->srow, (LONG)bx * 8 - x);
    }
}

/* fheroes2::addShadow(output, (-16, 16)): darken where the book is not but would be 16
 * pixels up and right. */
static void cv_shadow(Canvas *cv)
{
    UBYTE *c = cv_cover(cv);
    UWORD y, b;
#ifdef H2_RTG
    for (y = 16; y < cv->h; y++)
        for (b = 0; b + 16 < cv->bpr; b++)
            if (c[(ULONG)(y - 16) * cv->bpr + b + 16] && !c[(ULONG)y * cv->bpr + b]) {
                UBYTE *d = cv->plane[0] + (ULONG)y * cv->bpr + b;
                *d = h2_xform[0][*d];
            }
    return;
#endif
    for (y = 16; y < cv->h; y++)
        for (b = 0; b + 2 < cv->bpr; b++) {
            UBYTE s = (UBYTE)(c[(ULONG)(y - 16) * cv->bpr + b + 2] & ~c[(ULONG)y * cv->bpr + b]);
            cv->plane[7][(ULONG)y * cv->bpr + b] |= s;
        }
}

/* a sprite drawn darker: disabled buttons */
static void put_dark(Canvas *cv, const SpriteRec *r, WORD x, WORD y)
{
    WORD sy, bx;
    if (!r || r->img == NO_DATA)
        return;
    canvas_blit(cv, r, x, y);
#ifdef H2_RTG
    {
        Chunky k = cv_ck(cv, cv->plane[0]);
        (void)sy, (void)bx;
        ck_sprite_shade(&k, NULL, r, x, y, r->flip, 2);
        return;
    }
#endif
    for (sy = 0; sy < (WORD)r->h; sy++) {
        WORD dy = (WORD)(y + sy);
        if (dy < 0 || dy >= (WORD)cv->h)
            continue;
        for (bx = (WORD)(x < 0 ? 0 : x >> 3); bx < (WORD)cv->bpr && bx * 8 < x + (WORD)r->w; bx++)
            cv->plane[7][(ULONG)dy * cv->bpr + bx] |= bits8(r->fast + r->mask + (ULONG)sy * r->srow, r->srow, (LONG)bx * 8 - x);
    }
}

static void text_c(Canvas *cv, WORD x, WORD w, WORD y, const char *s, int font, int colour)
{
    text_draw(cv->plane, cv->bpr, (WORD)(x + (w - (WORD)text_width(s, font)) / 2), y, s, font, colour);
}

/* Greedy word wrap into lines of at most w pixels; returns the count. */
static int wrap(const char *s, WORD w, int font, char lines[][48], int max)
{
    int n = 0;
    while (*s && n < max) {
        char line[48];
        int len = 0, sp = -1;
        while (*s == ' ')
            s++;
        while (s[len] && s[len] != '\n' && len < 47) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (s[len] == ' ')
                sp = len;
            if (text_width(line, font) > (UWORD)w) {
                if (sp > 0)
                    len = sp;
                break;
            }
            len++;
        }
        memcpy(lines[n], s, (size_t)len);
        lines[n][len] = 0;
        n++;
        s += len;
        if (*s == '\n')
            s++;
    }
    return n;
}

/* the overlay shown, a frame, the input read */
static void cv_show(Canvas *cv, WORD x, WORD y) { bs_overlay(cv->plane, cv->bpr, x, y, cv->w, cv->h); }

static BOOL in(WORD px, WORD py, WORD x, WORD y, WORD w, WORD h) { return px >= x && px < x + w && py >= y && py < y + h; }

/* ---------------------------------------------------------------- spells */

/* Spell::GetDescription */
static const char *describe(int spell)
{
    switch (spell) {
    case SPELL_FIREBALL: return "Causes a giant fireball to strike the selected area, damaging all nearby creatures.";
    case SPELL_FIREBLAST: return "An improved version of fireball, fireblast affects two hexes around the center point of the spell, rather than one.";
    case SPELL_LIGHTNINGBOLT: return "Causes a bolt of electrical energy to strike the selected creature.";
    case SPELL_CHAINLIGHTNING:
        return "Causes a bolt of electrical energy to strike a selected creature, then strike the nearest creature with half damage, then strike the NEXT nearest creature with half again damage, and so on, until it becomes too weak to be harmful. Warning: This spell can hit your own creatures!";
    case SPELL_TELEPORT: return "Teleports the creature you select to any open position on the battlefield.";
    case SPELL_CURE: return "Removes all negative spells cast upon one of your units, and restores up to %{count} HP per level of spell power.";
    case SPELL_MASSCURE: return "Removes all negative spells cast upon your forces, and restores up to %{count} HP per level of spell power, per creature.";
    case SPELL_RESURRECT: return "Resurrects creatures from a damaged or dead unit until end of combat.";
    case SPELL_RESURRECTTRUE: return "Resurrects creatures from a damaged or dead unit permanently.";
    case SPELL_HASTE: return "Increases the speed of any creature by %{count}.";
    case SPELL_MASSHASTE: return "Increases the speed of all of your creatures by %{count}.";
    case SPELL_SLOW: return "Slows target to half movement rate.";
    case SPELL_MASSSLOW: return "Slows all enemies to half movement rate.";
    case SPELL_BLIND: return "Clouds the affected creatures' eyes, preventing them from moving and reduces the damage when retaliating by %{count} percent.";
    case SPELL_BLESS: return "Causes the selected creatures to inflict maximum damage.";
    case SPELL_MASSBLESS: return "Causes all of your units to inflict maximum damage.";
    case SPELL_STONESKIN: return "Magically increases the defense skill of the selected creatures.";
    case SPELL_STEELSKIN: return "Increases the defense skill of the targeted creatures. This is an improved version of Stoneskin.";
    case SPELL_CURSE: return "Causes the selected creatures to inflict minimum damage.";
    case SPELL_MASSCURSE: return "Causes all enemy troops to inflict minimum damage.";
    case SPELL_HOLYWORD: return "Damages all undead in the battle.";
    case SPELL_HOLYSHOUT: return "Damages all undead in the battle. This is an improved version of Holy Word.";
    case SPELL_ANTIMAGIC: return "Prevents any magic against the selected creatures.";
    case SPELL_DISPEL: return "Removes all magic spells from a single target.";
    case SPELL_MASSDISPEL: return "Removes all magic spells from all creatures.";
    case SPELL_ARROW: return "Causes a magic arrow to strike the selected target.";
    case SPELL_BERSERKER: return "Causes a creature to attack its nearest neighbor.";
    case SPELL_ARMAGEDDON: return "Holy terror strikes the battlefield, causing severe damage to all creatures.";
    case SPELL_ELEMENTALSTORM: return "Magical elements pour down on the battlefield, damaging all creatures.";
    case SPELL_METEORSHOWER: return "A rain of rocks strikes an area of the battlefield, damaging all nearby creatures.";
    case SPELL_PARALYZE: return "The targeted creatures are paralyzed, unable to move or retaliate.";
    case SPELL_HYPNOTIZE: return "Brings a single enemy unit under your control if its hits are less than %{count} times the caster's spell power.";
    case SPELL_COLDRAY: return "Drains body heat from a single enemy unit.";
    case SPELL_COLDRING: return "Drains body heat from all units surrounding the center point, but not including the center point.";
    case SPELL_DISRUPTINGRAY: return "Reduces the defense rating of an enemy unit by three.";
    case SPELL_DEATHRIPPLE: return "Damages all living (non-undead) units in the battle.";
    case SPELL_DEATHWAVE: return "Damages all living (non-undead) units in the battle. This spell is an improved version of Death Ripple.";
    case SPELL_DRAGONSLAYER: return "Greatly increases a unit's attack skill vs. Dragons.";
    case SPELL_BLOODLUST: return "Increases a unit's attack skill by 3. The effect lasts for 3 rounds of combat, regardless of spell power.";
    case SPELL_ANIMATEDEAD: return "Resurrects creatures from a damaged or dead undead unit permanently.";
    case SPELL_MIRRORIMAGE:
        return "Creates an illusionary unit that duplicates one of your existing units. This illusionary unit does the same damages as the original, but will vanish if it takes any damage.";
    case SPELL_SHIELD: return "Halves damage received from ranged attacks for a single unit. Does not affect damage received from Turrets or Ballistae.";
    case SPELL_MASSSHIELD: return "Halves damage received from ranged attacks for all of your units. Does not affect damage received from Turrets or Ballistae.";
    case SPELL_SUMMONEELEMENT: return "Summons Earth Elementals to fight for your army.";
    case SPELL_SUMMONAELEMENT: return "Summons Air Elementals to fight for your army.";
    case SPELL_SUMMONFELEMENT: return "Summons Fire Elementals to fight for your army.";
    case SPELL_SUMMONWELEMENT: return "Summons Water Elementals to fight for your army.";
    case SPELL_EARTHQUAKE: return "Damages castle walls.";
    default: return "Unknown spell.";
    }
}

void bs_spell_description(int spell, int side, char *out, int n)
{
    const SpellInfo *s = spell_info((unsigned)spell);
    const char *d = describe(spell), *p = strstr(d, "%{count}");
    unsigned power = side >= 0 && side < 2 && bs_bt->f[side].has_hero ? bs_bt->f[side].power : 0;
    char tail[96];
    int o = 0;
    /* updateSpellDescription: %{count} is the spell's extra value */
    if (p) {
        char num[12];
        int k = (int)(p - d);
        if (k > n - 1)
            k = n - 1;
        memcpy(out, d, (size_t)k);
        bs_fmt(num, sizeof num, "%ld", (ULONG)s->extra);
        out[k] = 0;
        strncat(out, num, (size_t)(n - 1 - strlen(out)));
        strncat(out, p + 8, (size_t)(n - 1 - strlen(out)));
    } else {
        strncpy(out, d, (size_t)n - 1);
        out[n - 1] = 0;
    }
    o = (int)strlen(out);
    tail[0] = 0;
    if (power && (s->flags & SPF_DAMAGE))
        bs_fmt(tail, sizeof tail, "\n\nThis spell does %ld points of damage.", (ULONG)s->extra * power);
    else if (power && (s->flags & SPF_SUMMON))
        bs_fmt(tail, sizeof tail, "\n\nThis spell summons\n%ld elementals.", (ULONG)s->extra * power);
    else if (power && (s->flags & (SPF_RESTORE | SPF_RESURRECT)))
        bs_fmt(tail, sizeof tail, "\n\nThis spell restores %ld HP.", (ULONG)s->extra * power);
    if (tail[0] && o + (int)strlen(tail) < n)
        strcpy(out + o, tail);
}

/* Spell::IndexSprite; fheroes2 made the mass spells' pictures (60..65, 73) itself: the
 * original single spell's instead. */
static unsigned spell_sprite(int spell)
{
    unsigned i = spell_info((unsigned)spell)->sprite;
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

/* the spell's picture and "name [cost]" over the popup's title */
typedef struct {
    int spell;
    unsigned cost;
} SpellPop;

static void pop_decorate(Dialog *d, void *user)
{
    const SpellPop *sp = (const SpellPop *)user;
    const SpriteRec *r = spr("SPELLS", spell_sprite(sp->spell));
    char cap[48];
    WORD cx = (WORD)(d->area_x + d->area_w / 2), y = d->top_y;
    if (r)
        canvas_blit(&d->cv, r, (WORD)(cx - (WORD)r->w / 2), y);
    if (sp->cost)
        bs_fmt(cap, sizeof cap, "%s [%ld]", (ULONG)spell_info((unsigned)sp->spell)->name, (ULONG)sp->cost);
    else
        bs_fmt(cap, sizeof cap, "%s", (ULONG)spell_info((unsigned)sp->spell)->name);
    text_c(&d->cv, d->area_x, d->area_w, (WORD)(y + (r ? r->h : 0) + 4), cap, UI_FONT_SMALL, UI_TEXT_WHITE);
}

/* SpellDialogElement::showPopup */
static void spell_popup(int spell, int side, int buttons)
{
    static char body[512];
    DlgSpec s;
    SpellPop sp;
    const SpriteRec *r = spr("SPELLS", spell_sprite(spell));
    memset(&s, 0, sizeof s);
    bs_spell_description(spell, side, body, sizeof body);
    s.title = spell_info((unsigned)spell)->name;
    s.body = body;
    s.buttons = buttons;
    s.top_h = (WORD)((r ? r->h : 0) + 4 + SMALL_LINE + 6);
    sp.spell = spell;
    sp.cost = spell_cost((unsigned)spell, bs_bt->f[side].has_hero ? &bs_bt->f[side].hero : NULL);
    bs_dialog(&s, BS_PHASE_DIALOG, pop_decorate, &sp);
}

static int sides_sphere(void)
{
    return (bs_bt->f[0].has_hero && herostats_has_artifact(&bs_bt->f[0].hero, ART_SPHERE_NEGATION)) ||
           (bs_bt->f[1].has_hero && herostats_has_artifact(&bs_bt->f[1].hero, ART_SPHERE_NEGATION));
}

/* HeroBase::CanCastSpell (the points); msg filled when not */
static BOOL can_cast(int side, int spell, char *msg, int n)
{
    const HeroStats *h = &bs_bt->f[side].hero;
    unsigned cost = spell_cost((unsigned)spell, h);
    if (!herostats_has_spell_book(h)) {
        bs_fmt(msg, n, "No spell book is present.");
        return FALSE;
    }
    if (h->spell_points < cost) {
        if (!h->spell_points)
            bs_fmt(msg, n, "This spell costs %ld spell points. You have no spell points, so you cannot cast it.", (ULONG)cost);
        else
            bs_fmt(msg, n, "This spell costs %ld spell points. You only have %ld spell points, so you cannot cast it.", (ULONG)cost,
                   (ULONG)h->spell_points);
        return FALSE;
    }
    return TRUE;
}

/* Arena::isDisableCastSpell's messages (spell SPELL_NONE: casting at all) */
static BOOL cast_disabled(int side, int spell, char *msg, int n)
{
    int i;
    if (sides_sphere()) {
        bs_fmt(msg, n, "The Sphere of Negation artifact is in effect for this battle, disabling all combat spells.");
        return TRUE;
    }
    if (!bs_bt->f[side].has_hero) {
        bs_fmt(msg, n, "You cannot cast spells without a commanding hero.");
        return TRUE;
    }
    if (bs_bt->f[side].cast_this_round) {
        bs_fmt(msg, n, "You have already cast a spell this round.");
        return TRUE;
    }
    if (spell == SPELL_NONE)
        return FALSE;
    if (spell_info((unsigned)spell)->flags & SPF_SUMMON) {
        for (i = 0; i < bs_bt->nunits; i++)
            if (bs_bt->u[i].side == side && (bs_bt->u[i].modes & BU_SUMMONED) && bs_bt->u[i].count &&
                !battle_can_cast(bs_bt, (unsigned)spell, -1)) {
                bs_fmt(msg, n, "You may only summon one type of elemental per combat.");
                return TRUE;
            }
        if (!battle_can_cast(bs_bt, (unsigned)spell, -1)) {
            bs_fmt(msg, n, "There is no open space adjacent to your hero where you can summon an Elemental to.");
            return TRUE;
        }
        return FALSE;
    }
    if (!battle_can_cast(bs_bt, (unsigned)spell, -1)) {
        /* (the points are checked by the caller first) */
        if (bs_bt->f[side].hero.spell_points >= spell_cost((unsigned)spell, &bs_bt->f[side].hero)) {
            bs_fmt(msg, n, "That spell will have no effect!");
            return TRUE;
        }
    }
    return FALSE;
}

/* ---------------------------------------------------------------- the spell book */

static int book_index[2]; /* _startSpellIndex, per side */

void bs_book_reset(void) { book_index[0] = book_index[1] = 0; }

typedef struct {
    Canvas cv;
    WORD cx, cy;          /* the canvas on screen */
    WORD px, py;          /* the book (pos) on screen */
    WORD w, h;            /* spellBookSize */
    int spells[64], n;
    WORD rx[12], ry[12], rw[12], rh[12]; /* the spells' click areas on screen */
    int nr;
} Book;

static Book book; /* not on the stack */
static BOOL book_shown;
static int book_side;

int battlescreen_book_point(int spell, WORD *x, WORD *y)
{
    int i, k = -1;
    if (!book_shown)
        return 0;
    for (i = 0; i < book.n; i++)
        if (book.spells[i] == spell)
            k = i;
    if (k < 0)
        return 0;
    if (k < book_index[book_side]) {
        *x = (WORD)(book.px + 45), *y = (WORD)(book.py + 20);
        return 2;
    }
    if (k >= book_index[book_side] + PER_PAGE * 2) {
        *x = (WORD)(book.px + 425), *y = (WORD)(book.py + 20);
        return 2;
    }
    k -= book_index[book_side];
    if (k >= book.nr)
        return 0;
    *x = (WORD)(book.rx[k] + book.rw[k] / 2);
    *y = (WORD)(book.ry[k] + book.rh[k] / 3);
    return 1;
}

/* SpellBookRedrawSpells */
static void book_spells(Book *b, int side, int index, WORD px, BOOL right)
{
    int i;
    for (i = 0; i < PER_PAGE && index + i < b->n; i++) {
        int sp = b->spells[index + i], px2 = i % 2, rows;
        WORD ox = (WORD)(84 + 81 * px2), oy = (WORD)(71 + 78 * (i / 2) - (((px2 == 1) == right) ? 0 : 5));
        const SpriteRec *ic = spr("SPELLS", spell_sprite(sp));
        WORD iw = ic ? (WORD)ic->w : 0, ih = ic ? (WORD)ic->h : 0, vo = (WORD)(49 - ih < 6 ? 49 - ih : 6);
        WORD x = (WORD)(px + ox - (iw + iw % 2) / 2), y = (WORD)(oy - ih - vo + 2);
        unsigned cost = spell_cost((unsigned)sp, &bs_bt->f[side].hero);
        BOOL avail = bs_bt->f[side].hero.spell_points >= cost;
        char lines[4][48], text[64];
        int k;
        WORD bx = (WORD)(b->px - b->cx), by = (WORD)(b->py - b->cy);
        if (ic)
            put(&b->cv, ic, (WORD)(bx + x), (WORD)(by + y), FALSE);
        rows = wrap(spell_info((unsigned)sp)->name, 80, UI_FONT_SMALL, lines, 2);
        bs_fmt(text, sizeof text, rows == 1 ? "%s\n[%ld]" : "%s [%ld]", (ULONG)spell_info((unsigned)sp)->name, (ULONG)cost);
        rows = wrap(text, 80, UI_FONT_SMALL, lines, 4);
        for (k = 0; k < rows; k++)
            text_c(&b->cv, (WORD)(bx + px + ox - 40), 80, (WORD)(by + oy + 2 + k * SMALL_LINE), lines[k], UI_FONT_SMALL,
                   avail ? UI_TEXT_WHITE : UI_TEXT_GREY);
        if (b->nr < 12) {
            b->rx[b->nr] = (WORD)(b->px + x), b->ry[b->nr] = (WORD)(b->py + y);
            b->rw[b->nr] = iw, b->rh[b->nr] = (WORD)(ih + 10);
            b->nr++;
        }
    }
}

/* spellBookRedrawLists */
static void book_draw(Book *b, int side)
{
    const SpriteRec *page = spr("BOOK", 0), *corner = spr("BOOK", 7);
    WORD bx = (WORD)(b->px - b->cx), by = (WORD)(b->py - b->cy), pw = page ? (WORD)page->w : 234;
    int index = book_index[side], p;
    unsigned sp = bs_bt->f[side].hero.spell_points;
    char num[8];
    cv_under(&b->cv); /* the battlefield under it */
    mirror(page, &page_left, &mirror_mem[0]);
    mirror(corner, &corner_left, &mirror_mem[1]);
    put(&b->cv, page_left.w ? &page_left : page, bx, by, TRUE);
    if (index == 0 && corner)
        put(&b->cv, corner_left.w ? &corner_left : corner, (WORD)(bx + pw - corner->ox - (WORD)corner->w), (WORD)(by + corner->oy), TRUE);
    put(&b->cv, page, (WORD)(bx + pw), by, TRUE);
    if (b->n <= index + PER_PAGE * 2 && corner)
        put(&b->cv, corner, (WORD)(bx + pw + corner->ox), (WORD)(by + corner->oy), TRUE);
    put(&b->cv, spr("BOOK", 6), (WORD)(bx + 123), (WORD)(by + 273), TRUE);
    put(&b->cv, spr("BOOK", 4), (WORD)(bx + 299), (WORD)(by + 276), TRUE); /* combat; no adventure bookmark */
    put(&b->cv, spr("BOOK", 5), (WORD)(bx + 416), (WORD)(by + 280), TRUE);
    /* SpellBookRedrawManaPoints */
    if (sp > 999)
        sp = 999;
    for (p = 0; p < 3; p++) {
        WORD x = (WORD)(bx + 123 + 11), y = (WORD)(by + 273 + 11 + p * SMALL_LINE);
        if (p == 0)
            bs_fmt(num, sizeof num, sp >= 100 ? "%ld" : " ", (ULONG)(sp / 100));
        else if (p == 1)
            bs_fmt(num, sizeof num, sp >= 10 ? "%ld" : " ", (ULONG)((sp % 100) / 10));
        else
            bs_fmt(num, sizeof num, "%ld", (ULONG)(sp % 10));
        text_draw(b->cv.plane, b->cv.bpr, (WORD)(x - (WORD)text_width(num, UI_FONT_SMALL) / 2), y, num, UI_FONT_SMALL, UI_TEXT_WHITE);
    }
    b->nr = 0;
    book_spells(b, side, index, 0, FALSE);
    book_spells(b, side, index + PER_PAGE, 220, TRUE);
    cv_shadow(&b->cv);
    cv_show(&b->cv, b->cx, b->cy);
}

static int spell_at(const Book *b, WORD x, WORD y)
{
    int i;
    for (i = 0; i < b->nr; i++)
        if (in(x, y, b->rx[i], b->ry[i], b->rw[i], b->rh[i]))
            return i; /* index within the two pages */
    return -1;
}

/* SpellBook::Open(hero, CMBT, canCastSpell = true): the chosen spell or SPELL_NONE */
static int book_open(int side)
{
    Book *b = &book;
    const HeroStats *h = &bs_bt->f[side].hero;
    const SpriteRec *page = spr("BOOK", 0), *bi = spr("BOOK", 6), *bc = spr("BOOK", 4), *bx = spr("BOOK", 5);
    int i, result = SPELL_NONE, was;
    BOOL redraw = FALSE, done = FALSE;
    BsInput inp;
    char msg[160], status[96];
    WORD pw = page ? (WORD)page->w : 234, ph = page ? (WORD)page->h : 306, maxh;
    if (!herostats_has_spell_book(h)) {
        bs_ask(NULL, "You have no Magic Book, so you cannot cast a spell.", DLG_OK);
        return SPELL_NONE;
    }
    memset(b, 0, sizeof *b);
    /* SetFilter(CMBT): the combat spells, sorted */
    for (i = 1; i < SPELL_COUNT && b->n < 64; i++)
        if ((h->spells[i / 32] >> (i % 32) & 1) && (spell_info((unsigned)i)->flags & SPF_COMBAT))
            b->spells[b->n++] = i;
    if (!b->n) {
        bs_ask(NULL, "No spell to cast.", DLG_OK);
        return SPELL_NONE;
    }
    if (book_index[side] >= b->n)
        book_index[side] = 0;
    /* getSpellBookSize */
    maxh = (WORD)(273 + (bi ? bi->h : 0));
    if (bc && 276 + (WORD)bc->h > maxh)
        maxh = (WORD)(276 + bc->h);
    if (bx && 280 + (WORD)bx->h > maxh)
        maxh = (WORD)(280 + bx->h);
    b->w = (WORD)(pw * 2);
    b->h = maxh;
    b->px = (WORD)((BGFX_W - pw * 2) / 2);
    b->py = (WORD)((BGFX_H - ph) / 2);
    b->cx = (WORD)((b->px - 16) & ~7);
    b->cy = b->py;
    if (b->cy + b->h + 16 > BGFX_H)
        b->cy = (WORD)(BGFX_H - b->h - 16);
    if (!cv_alloc(&b->cv, (UWORD)(b->px + b->w - b->cx), (UWORD)(b->h + 16)))
        return SPELL_NONE;
    bgfx_freeze(TRUE);
    bgfx_cursor(-1);
    was = bs_set_phase(BS_PHASE_BOOK);
    cv_grab(&b->cv, b->cx, b->cy);
    book_draw(b, side);
    book_shown = TRUE;
    book_side = side;
    bs_flush();
    while (!done) {
        WORD mx, my;
        bs_frame();
        mx = bs_mouse_x(), my = bs_mouse_y();
        /* the status callback */
        status[0] = 0;
        if (bi && in(mx, my, (WORD)(b->px + 123), (WORD)(b->py + 273), (WORD)bi->w, (WORD)bi->h))
            bs_fmt(status, sizeof status, "Your hero has %ld spell points remaining out of %ld.", (ULONG)h->spell_points,
                   (ULONG)herostats_max_spell_points(h));
        else if (bc && in(mx, my, (WORD)(b->px + 299), (WORD)(b->py + 276), (WORD)bc->w, (WORD)bc->h))
            strcpy(status, "View Combat Spells");
        else if (book_index[side] > 0 && in(mx, my, (WORD)(b->px + 30), (WORD)(b->py + 8), 30, 25))
            strcpy(status, "View previous page");
        else if (book_index[side] + PER_PAGE * 2 < b->n && in(mx, my, (WORD)(b->px + 410), (WORD)(b->py + 8), 30, 25))
            strcpy(status, "View next page");
        else if (bx && in(mx, my, (WORD)(b->px + 416), (WORD)(b->py + 280), (WORD)bx->w, (WORD)bx->h))
            strcpy(status, "Close Spellbook");
        else if (in(mx, my, b->px, b->py, b->w, b->h)) {
            int k = spell_at(b, mx, my);
            if (k >= 0 && book_index[side] + k < b->n)
                bs_fmt(status, sizeof status, "View %s", (ULONG)spell_info((unsigned)b->spells[book_index[side] + k])->name);
            else
                strcpy(status, "View Combat Spells");
        }
        bs_status_bottom(status);
        while (!done && bs_pop(&inp)) {
            if (inp.kind == BS_IN_KEY) {
                UWORD k = inp.code & 0x7F;
                if (k == BS_K_ESC || k == BS_K_RETURN || k == BS_K_ENTER)
                    done = TRUE;
                else if (k == BS_K_LEFT && book_index[side] > 0)
                    book_index[side] -= PER_PAGE * 2, redraw = TRUE;
                else if (k == BS_K_RIGHT && book_index[side] + PER_PAGE * 2 < b->n)
                    book_index[side] += PER_PAGE * 2, redraw = TRUE;
            } else if (inp.kind == BS_IN_UP) {
                WORD x = inp.x, y = inp.y;
                if (book_index[side] > 0 && in(x, y, (WORD)(b->px + 30), (WORD)(b->py + 8), 30, 25))
                    book_index[side] -= PER_PAGE * 2, redraw = TRUE;
                else if (book_index[side] + PER_PAGE * 2 < b->n && in(x, y, (WORD)(b->px + 410), (WORD)(b->py + 8), 30, 25))
                    book_index[side] += PER_PAGE * 2, redraw = TRUE;
                else if (bi && in(x, y, (WORD)(b->px + 123), (WORD)(b->py + 273), (WORD)bi->w, (WORD)bi->h)) {
                    bs_fmt(msg, sizeof msg, "Your hero has %ld spell points remaining out of %ld.", (ULONG)h->spell_points,
                           (ULONG)herostats_max_spell_points(h));
                    bs_ask(NULL, msg, DLG_OK);
                } else if (bx && in(x, y, (WORD)(b->px + 416), (WORD)(b->py + 280), (WORD)bx->w, (WORD)bx->h))
                    done = TRUE;
                else if (in(x, y, b->px, b->py, b->w, b->h)) {
                    int k = spell_at(b, x, y);
                    if (k >= 0 && book_index[side] + k < b->n) {
                        int sp = b->spells[book_index[side] + k];
                        if (can_cast(side, sp, msg, sizeof msg)) {
                            result = sp;
                            done = TRUE;
                        } else
                            bs_ask(spell_info((unsigned)sp)->name, msg, DLG_OK);
                    }
                }
            } else if (inp.kind == BS_IN_RIGHT) {
                WORD x = inp.x, y = inp.y;
                int k = spell_at(b, x, y);
                if (bi && in(x, y, (WORD)(b->px + 123), (WORD)(b->py + 273), (WORD)bi->w, (WORD)bi->h)) {
                    bs_fmt(msg, sizeof msg, "Your hero has %ld spell points remaining out of %ld.", (ULONG)h->spell_points,
                           (ULONG)herostats_max_spell_points(h));
                    bs_ask(NULL, msg, DLG_NO_BUTTONS);
                } else if (bc && in(x, y, (WORD)(b->px + 299), (WORD)(b->py + 276), (WORD)bc->w, (WORD)bc->h))
                    bs_ask(NULL, "View Combat Spells", DLG_NO_BUTTONS);
                else if (book_index[side] > 0 && in(x, y, (WORD)(b->px + 30), (WORD)(b->py + 8), 30, 25))
                    bs_ask(NULL, "View previous page", DLG_NO_BUTTONS);
                else if (book_index[side] + PER_PAGE * 2 < b->n && in(x, y, (WORD)(b->px + 410), (WORD)(b->py + 8), 30, 25))
                    bs_ask(NULL, "View next page", DLG_NO_BUTTONS);
                else if (k >= 0 && book_index[side] + k < b->n)
                    spell_popup(b->spells[book_index[side] + k], side, DLG_NO_BUTTONS);
            }
        }
        if (redraw && !done) {
            book_draw(b, side);
            redraw = FALSE;
        }
    }
    book_shown = FALSE;
    bs_overlay_off();
    cv_free(&b->cv);
    bs_set_phase(was);
    bs_status_bottom("");
    bs_status_reset();
    bs_frame();
    bgfx_freeze(FALSE);
    return result;
}

int bs_choose_spell(void)
{
    int side = bs_bt->u[bs_bt->cur].side, sp;
    char msg[160];
    if (!bs_bt->f[side].has_hero || !herostats_has_spell_book(&bs_bt->f[side].hero)) {
        bs_ask(NULL, "No spells to cast.", DLG_OK);
        return SPELL_NONE;
    }
    if (cast_disabled(side, SPELL_NONE, msg, sizeof msg)) {
        bs_ask(NULL, msg, DLG_OK);
        return SPELL_NONE;
    }
    if ((sp = book_open(side)) == SPELL_NONE)
        return SPELL_NONE;
    if (cast_disabled(side, sp, msg, sizeof msg)) {
        bs_ask(spell_info((unsigned)sp)->name, msg, DLG_OK);
        return SPELL_NONE;
    }
    if (!can_cast(side, sp, msg, sizeof msg)) {
        bs_ask("Error", msg, DLG_OK);
        return SPELL_NONE;
    }
    return sp;
}

/* ---------------------------------------------------------------- the hero dialog */

static const char *race_name(unsigned r)
{
    static const char *const n[6] = { "Knight", "Barbarian", "Sorceress", "Warlock", "Wizard", "Necromancer" };
    return r < 6 ? n[r] : "Unknown";
}

static const char *morale_name(int m)
{
    static const char *const n[7] = { "Treason", "Awful", "Poor", "Normal", "Good", "Great", "Blood!" };
    return n[(m < -3 ? -3 : m > 3 ? 3 : m) + 3];
}

static const char *luck_name(int l)
{
    static const char *const n[7] = { "Cursed", "Awful", "Bad", "Normal", "Good", "Great", "Irish" };
    return n[(l < -3 ? -3 : l > 3 ? 3 : l) + 3];
}

static const char *portrait_bank(unsigned p)
{
    static char n[12];
    bs_fmt(n, sizeof n, p < 10 ? "PORT000%ld" : "PORT00%ld", (ULONG)p);
    return n;
}

typedef struct {
    Canvas cv;
    WORD cx, cy, x, y; /* canvas, pos_rt after the shadow */
    BOOL enabled[4];
    int pressed;
} HeroDlg;

static HeroDlg hd;

static const WORD hd_bx[4] = { 15, 74, 133, 192 };

static void hero_draw(HeroDlg *d, int side)
{
    const BattleForce *f = &bs_bt->f[side];
    const SpriteRec *bg = spr("VGENBKG", 0);
    char s[64];
    WORD x = (WORD)(d->x - d->cx), y = (WORD)(d->y - d->cy), tx, ty;
    int b, col;
    cv_under(&d->cv);
    put(&d->cv, bg, (WORD)(x - 15), y, FALSE);
    put(&d->cv, spr(portrait_bank(f->captain ? 90 + f->hero.race : PORTRAIT_INDEX(f->hero.portrait)), 0), (WORD)(x + 12), (WORD)(y + 42), FALSE);
    col = f->color < 6 ? f->color + 1 : 1;
    put(&d->cv, spr("VIEWGEN", (unsigned)col), (WORD)(x + 133), (WORD)(y + 36), FALSE);
    if (f->captain)
        bs_fmt(s, sizeof s, "Captain of %s", (ULONG)f->hero.name);
    else
        bs_fmt(s, sizeof s, "%s the %s", (ULONG)f->hero.name, (ULONG)race_name(f->hero.race));
    text_c(&d->cv, x, (WORD)((bg ? bg->w : 266) - 15), (WORD)(y + 13), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    tx = (WORD)(x + 134);
    ty = (WORD)(y + 40);
    bs_fmt(s, sizeof s, "Attack: %ld", (ULONG)f->attack);
    text_c(&d->cv, tx, 109, (WORD)(ty + 2), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    bs_fmt(s, sizeof s, "Defense: %ld", (ULONG)f->defense);
    text_c(&d->cv, tx, 109, (WORD)(ty + 2 + 11), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    bs_fmt(s, sizeof s, "Spell Power: %ld", (ULONG)f->power);
    text_c(&d->cv, tx, 109, (WORD)(ty + 2 + 22), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    bs_fmt(s, sizeof s, "Knowledge: %ld", (ULONG)f->knowledge);
    text_c(&d->cv, tx, 109, (WORD)(ty + 2 + 33), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    bs_fmt(s, sizeof s, "Morale: %s", (ULONG)morale_name(f->morale));
    text_draw(d->cv.plane, d->cv.bpr, tx, (WORD)(ty + 2 + 44), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    bs_fmt(s, sizeof s, "Luck: %s", (ULONG)luck_name(f->luck));
    text_draw(d->cv.plane, d->cv.bpr, tx, (WORD)(ty + 2 + 55), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    bs_fmt(s, sizeof s, "Spell Points: %ld/%ld", (ULONG)f->hero.spell_points, (ULONG)herostats_max_spell_points(&f->hero));
    text_draw(d->cv.plane, d->cv.bpr, tx, (WORD)(ty + 79 + 2), s, UI_FONT_SMALL, UI_TEXT_WHITE);
    for (b = 0; b < 4; b++) {
        const SpriteRec *r = spr("VIEWGEN", (unsigned)(9 + 2 * b + (d->pressed == b)));
        if (d->enabled[b])
            put(&d->cv, r, (WORD)(x + hd_bx[b]), (WORD)(y + 148), FALSE);
        else
            put_dark(&d->cv, spr("VIEWGEN", (unsigned)(9 + 2 * b)), (WORD)(x + hd_bx[b]), (WORD)(y + 148));
    }
    cv_show(&d->cv, d->cx, d->cy);
}

static int hero_button_at(const HeroDlg *d, WORD x, WORD y)
{
    int b;
    for (b = 0; b < 4; b++) {
        const SpriteRec *r = spr("VIEWGEN", (unsigned)(9 + 2 * b));
        if (r && in(x, y, (WORD)(d->x + hd_bx[b]), (WORD)(d->y + 148), (WORD)r->w, (WORD)r->h))
            return b;
    }
    return -1;
}

int bs_hero_dialog(int side, BOOL buttons)
{
    static const char *const tips[4][2] = {
        { "Cast Spell", "Cast a magical spell. You may only cast one spell per combat round. The round is reset when every creature has had a turn." },
        { "Retreat", "Retreat your hero, abandoning your creatures. Your hero will be available for you to recruit again, however, the hero will have only a novice hero's forces." },
        { "Surrender", "Surrendering costs gold. However if you pay the ransom, the hero and all of his or her surviving creatures will be available to recruit again. The cost of surrender is half of the total cost of the non-temporary troops remaining in the army." },
        { "Cancel", "Return to the battle." },
    };
    HeroDlg *d = &hd;
    const SpriteRec *bg;
    int cur_side = bs_bt->cur >= 0 ? bs_bt->u[bs_bt->cur].side : -1, result = 0, was, b;
    BOOL readonly = cur_side != side || !buttons, done = FALSE;
    BsInput inp;
    if (side < 0 || side > 1 || !bs_bt->f[side].has_hero || !(bg = spr("VGENBKG", 0)))
        return 0;
    memset(d, 0, sizeof *d);
    d->x = (WORD)((BGFX_W - (WORD)bg->w - 15) / 2 + 15);
    d->y = (WORD)((BGFX_FIELD_H - (WORD)bg->h - 15) / 2);
    d->cx = (WORD)((d->x - 15) & ~7);
    d->cy = d->y;
    d->pressed = -1;
    d->enabled[0] = !readonly && herostats_has_spell_book(&bs_bt->f[side].hero) && !bs_bt->f[side].cast_this_round;
    d->enabled[1] = !readonly && !bs_bt->f[side].captain && battle_can_retreat(bs_bt);
    d->enabled[2] = !readonly && !bs_bt->f[side].captain && battle_surrender_cost(bs_bt) != 0 && bs_bt->f[1 - side].has_hero;
    d->enabled[3] = buttons;
    if (!cv_alloc(&d->cv, (UWORD)(d->x - 15 + bg->w - d->cx), bg->h))
        return 0;
    bgfx_freeze(TRUE);
    bgfx_cursor(-1);
    was = bs_set_phase(BS_PHASE_HERO);
    cv_grab(&d->cv, d->cx, d->cy);
    hero_draw(d, side);
    bs_flush();
    if (!buttons && !bs_rmb())
        done = TRUE;
    while (!done) {
        WORD mx, my;
        bs_frame();
        mx = bs_mouse_x(), my = bs_mouse_y();
        if (buttons) {
            b = hero_button_at(d, mx, my);
            if (b == 0 && cur_side == side)
                bs_status_bottom("Cast Spell");
            else if (b == 1 && cur_side == side)
                bs_status_bottom("Retreat");
            else if (b == 2 && cur_side == side)
                bs_status_bottom("Surrender");
            else if (b == 3)
                bs_status_bottom("Cancel");
            else
                bs_status_bottom("Hero's Options");
        }
        while (!done && bs_pop(&inp)) {
            if (!buttons) {
                if (inp.kind == BS_IN_RIGHT_UP || inp.kind == BS_IN_UP || inp.kind == BS_IN_KEY)
                    done = TRUE;
                continue;
            }
            if (inp.kind == BS_IN_KEY) {
                UWORD k = inp.code & 0x7F;
                if (k == BS_K_ESC || k == BS_K_RETURN || k == BS_K_ENTER)
                    done = TRUE;
                else if (k == BS_K_C && d->enabled[0])
                    result = 1, done = TRUE;
                else if (k == BS_K_R && d->enabled[1])
                    result = 2, done = TRUE;
                else if (k == BS_K_S && d->enabled[2])
                    result = 3, done = TRUE;
            } else if (inp.kind == BS_IN_DOWN) {
                b = hero_button_at(d, inp.x, inp.y);
                if (b >= 0 && d->enabled[b]) {
                    d->pressed = b;
                    hero_draw(d, side);
                }
            } else if (inp.kind == BS_IN_UP) {
                b = hero_button_at(d, inp.x, inp.y);
                if (d->pressed >= 0 && b == d->pressed) {
                    result = b == 3 ? 0 : b + 1;
                    done = TRUE;
                } else if (d->pressed >= 0) {
                    d->pressed = -1;
                    hero_draw(d, side);
                }
            } else if (inp.kind == BS_IN_RIGHT) {
                b = hero_button_at(d, inp.x, inp.y);
                if (b >= 0 && (b == 3 || cur_side == side))
                    bs_ask(tips[b][0], tips[b][1], DLG_NO_BUTTONS);
            }
        }
    }
    bs_overlay_off();
    cv_free(&d->cv);
    bs_set_phase(was);
    bs_status_bottom("");
    bs_status_reset();
    bs_frame();
    bgfx_freeze(FALSE);
    return result;
}

/* ---------------------------------------------------------------- the surrender offer */

BOOL bs_surrender_dialog(int enemy, ULONG cost)
{
    static Canvas cv;
    const SpriteRec *bg = spr("SURDRBKG", 0), *win = spr("SURRENDR", 4), *acc = spr("SURRENDR", 0), *dec = spr("SURRENDR", 2);
    const BattleForce *f = &bs_bt->f[enemy];
    int side = 1 - enemy, pressed = -1, was, i, n;
    BOOL afford = bs_bt->f[side].gold >= cost, done = FALSE, result = FALSE;
    WORD x, y, cx, ox;
    BsInput inp;
    char s[200], lines[8][48];
    if (!bg || !acc || !dec)
        return FALSE;
    x = (WORD)((BGFX_W - (WORD)bg->w + 16) / 2);
    y = (WORD)((BGFX_H - (WORD)bg->h + 16) / 2);
    cx = (WORD)(x & ~7);
    ox = (WORD)(x - cx);
    if (!cv_alloc(&cv, (UWORD)(bg->w + ox), bg->h))
        return FALSE;
    bgfx_freeze(TRUE);
    bgfx_cursor(-1);
    was = bs_set_phase(BS_PHASE_HERO);
    bs_flush();
    cv_grab(&cv, cx, y);
    while (!done) {
        /* draw */
        cv_under(&cv);
        put(&cv, bg, ox, 0, FALSE);
        if (afford)
            put(&cv, spr("SURRENDR", (unsigned)(pressed == 0)), (WORD)(ox + 91), 152, FALSE);
        else {
            put_dark(&cv, acc, (WORD)(ox + 91), 152);
            bs_fmt(s, sizeof s, "Not enough gold (%ld)", (LONG)(cost - bs_bt->f[side].gold));
            text_c(&cv, (WORD)(ox + 91 + 2), (WORD)acc->w, 152 - 13, s, UI_FONT_SMALL, UI_TEXT_WHITE);
        }
        put(&cv, spr("SURRENDR", (unsigned)(2 + (pressed == 1))), (WORD)(ox + 295), 152, FALSE);
        put(&cv, win, (WORD)(ox + 55), 32, FALSE);
        put(&cv, spr(portrait_bank(f->captain ? 90 + f->hero.race : PORTRAIT_INDEX(f->hero.portrait)), 0), (WORD)(ox + 60), 38, FALSE);
        bs_fmt(s, sizeof s, f->captain ? "Captain of %s states:" : "%s states:", (ULONG)f->hero.name);
        text_draw(cv.plane, cv.bpr, (WORD)(ox + 312 - (WORD)text_width(s, UI_FONT_NORMAL) / 2), 32, s, UI_FONT_NORMAL, UI_TEXT_WHITE);
        bs_fmt(s, sizeof s, "\"I will accept your surrender and grant you and your troops safe passage for the price of %ld gold.\"",
               cost);
        n = wrap(s, 275, UI_FONT_NORMAL, lines, 8);
        for (i = 0; i < n; i++)
            text_c(&cv, (WORD)(ox + 175), 275, (WORD)(52 + i * 17), lines[i], UI_FONT_NORMAL, UI_TEXT_WHITE);
        cv_show(&cv, cx, y);
        for (;;) {
            BOOL redraw = FALSE;
            bs_frame();
            while (!done && !redraw && bs_pop(&inp)) {
                WORD px = inp.x, py = inp.y;
                BOOL on_acc = in(px, py, (WORD)(x + 91), (WORD)(y + 152), (WORD)acc->w, (WORD)acc->h);
                BOOL on_dec = in(px, py, (WORD)(x + 295), (WORD)(y + 152), (WORD)dec->w, (WORD)dec->h);
                if (inp.kind == BS_IN_KEY) {
                    UWORD k = inp.code & 0x7F;
                    if ((k == BS_K_RETURN || k == BS_K_ENTER) && afford)
                        result = done = TRUE;
                    else if (k == BS_K_ESC)
                        done = TRUE;
                } else if (inp.kind == BS_IN_DOWN && ((on_acc && afford) || on_dec)) {
                    pressed = on_acc ? 0 : 1;
                    redraw = TRUE;
                } else if (inp.kind == BS_IN_UP && pressed >= 0) {
                    if ((pressed == 0 && on_acc) || (pressed == 1 && on_dec)) {
                        result = pressed == 0;
                        done = TRUE;
                    } else {
                        pressed = -1;
                        redraw = TRUE;
                    }
                }
            }
            if (done || redraw)
                break;
        }
    }
    bs_overlay_off();
    cv_free(&cv);
    bs_set_phase(was);
    bs_status_reset();
    bs_frame();
    bgfx_freeze(FALSE);
    return result;
}

/* ---------------------------------------------------------------- the battle options */

/* Battle::DialogBattleSettings as the original game's dialog has it (fheroes2's older
 * releases): CSPANBKG with its shadow, six CSPANEL options in two rows of three at (36, 47) of
 * the window, 92 and 110 pixels apart, each with its name and value under it, the Okay button
 * CSPANBTN at (113, 252). A click takes the option's next value (the speed: % 10 + 1), a
 * right-click explains it. Info (the turn order / damage info of fheroes2) is not here. */
#define OD_SLOT_X 36
#define OD_SLOT_Y 47
#define OD_SLOT_W 65
#define OD_OK_X 113
#define OD_OK_Y 252

static WORD od_x, od_y; /* the window (without its shadow) on screen */
static BOOL od_shown;

static void od_place(void)
{
    const SpriteRec *bg = spr("CSPANBKG", 0);
    WORD w = bg ? (WORD)bg->w : 321, h = bg ? (WORD)bg->h : 304;
    od_x = (WORD)((BGFX_W - w - 16) / 2 + 16);
    od_y = (WORD)((BGFX_H - h - 16) / 2);
}

static void od_slot_pos(int i, WORD *x, WORD *y)
{
    *x = (WORD)(od_x + OD_SLOT_X + (i % 3) * 92);
    *y = (WORD)(od_y + OD_SLOT_Y + (i / 3) * 110);
}

static int od_hit(WORD px, WORD py)
{
    int i;
    for (i = 0; i < 6; i++) {
        WORD x, y;
        od_slot_pos(i, &x, &y);
        if (in(px, py, x, y, OD_SLOT_W, OD_SLOT_W))
            return i;
    }
    return in(px, py, (WORD)(od_x + OD_OK_X), (WORD)(od_y + OD_OK_Y), 96, 25) ? 6 : -1;
}

BOOL battlescreen_options_point(int what, WORD *x, WORD *y)
{
    if (!od_shown || what < 0 || what > 6)
        return FALSE;
    if (what == 6)
        *x = (WORD)(od_x + OD_OK_X + 48), *y = (WORD)(od_y + OD_OK_Y + 12);
    else {
        od_slot_pos(what, x, y);
        *x += OD_SLOT_W / 2, *y += OD_SLOT_W / 2;
    }
    return TRUE;
}

static const char *const od_name[6] = { "Speed", "Info", "Auto Spell Casting", "Grid", "Move Shadow", "Cursor Shadow" }; /* fheroes2: Shadow Movement, Shadow Cursor (too wide here) */

static void od_draw(Canvas *cv, WORD cx, WORD cy, const BattleOpts *o, BOOL ok_pressed)
{
    int i;
    char v[24];
    cv_under(cv);
    put(cv, spr("CSPANBKG", 1), (WORD)(od_x - 16 - cx), (WORD)(od_y + 16 - cy), FALSE); /* the shadow */
    put(cv, spr("CSPANBKG", 0), (WORD)(od_x - cx), (WORD)(od_y - cy), FALSE);
    for (i = 0; i < 6; i++) {
        unsigned icon;
        WORD x, y;
        BOOL on = TRUE;
        od_slot_pos(i, &x, &y);
        x = (WORD)(x - cx), y = (WORD)(y - cy);
        switch (i) {
        case 0: /* drawSpeed */
            icon = o->speed >= 8 ? 2 : o->speed >= 5 ? 1 : 0;
            bs_fmt(v, sizeof v, "Speed: %ld", (LONG)o->speed);
            break;
        case 1: icon = 3, strcpy(v, "Not available"); break;
        case 2: on = o->auto_spells, icon = on ? 7 : 6; break;
        case 3: on = o->grid, icon = on ? 9 : 8; break;
        case 4: on = o->shadow_move, icon = on ? 11 : 10; break;
        default: on = o->shadow_cursor, icon = on ? 13 : 12; break;
        }
        if (i >= 2)
            strcpy(v, on ? "On" : "Off");
        put(cv, spr("CSPANEL", icon), x, y, FALSE);
        text_c(cv, (WORD)(x + OD_SLOT_W / 2 - 46), 92, (WORD)(y + OD_SLOT_W + 4), od_name[i], UI_FONT_SMALL, UI_TEXT_YELLOW);
        text_c(cv, (WORD)(x + OD_SLOT_W / 2 - 46), 92, (WORD)(y + OD_SLOT_W + 16), v, UI_FONT_SMALL, UI_TEXT_WHITE);
    }
    if (ok_pressed)
        put(cv, spr("CSPANBTN", 1), (WORD)(od_x + OD_OK_X - cx), (WORD)(od_y + OD_OK_Y - cy), FALSE);
    cv_show(cv, cx, cy);
}

BOOL bs_options_dialog(BattleOpts *o)
{
    static const char *const tips[7] = {
        "Set the speed of combat actions and animations.",
        "Amiga: the turn order and damage information of fheroes2 are not in this version yet.",
        "Toggle whether or not the computer will cast spells for you when auto combat is on. (Note: This does not affect "
        "spell casting for computer players in any way, nor does it affect quick combat.)",
        "Toggle the hex grid on or off.",
        "Toggle on or off shadows showing where your creatures can move and attack.",
        "Toggle on or off a shadow showing the current hex location of the mouse cursor.",
        "Exit this menu.",
    };
    static Canvas cv;
    const SpriteRec *bg = spr("CSPANBKG", 0);
    WORD cx, cy;
    int was, down = -1;
    BOOL done = FALSE, changed = FALSE;
    BsInput inp;
    if (!bg || !spr("CSPANEL", 0)) {
        bs_ask("Battle Options", "The battle options' pictures are missing (run the converter's menu step).", DLG_OK);
        return FALSE;
    }
    od_place();
    cx = (WORD)((od_x - 16) & ~7);
    cy = od_y;
    if (!cv_alloc(&cv, (UWORD)(od_x + bg->w - cx), (UWORD)(bg->h + 16)))
        return FALSE;
    bgfx_freeze(TRUE);
    bgfx_cursor(-1);
    was = bs_set_phase(BS_PHASE_OPTIONS);
    bs_flush();
    cv_grab(&cv, cx, cy);
    od_shown = TRUE;
    od_draw(&cv, cx, cy, o, FALSE);
    bs_status_bottom("Battle Options");
    while (!done) {
        BOOL redraw = FALSE;
        bs_frame();
        while (!done && bs_pop(&inp)) {
            int h = od_hit(inp.x, inp.y);
            if (inp.kind == BS_IN_KEY) {
                UWORD k = inp.code & 0x7F;
                if (k == BS_K_ESC || k == BS_K_RETURN || k == BS_K_ENTER)
                    done = TRUE;
            } else if (inp.kind == BS_IN_DOWN) {
                down = h;
                redraw = h == 6;
            } else if (inp.kind == BS_IN_UP) {
                if (h == down && h == 6)
                    done = TRUE;
                else if (h == down && h >= 0) {
                    switch (h) {
                    case 0:
                        o->speed = (UBYTE)(o->speed % 10 + 1);
                        bgfx_set_speed(o->speed);
                        break;
                    case 1:
                        bs_ask("Info", tips[1], DLG_OK);
                        break;
                    case 2:
                        o->auto_spells ^= 1;
                        battle_set_auto_spellcast(o->auto_spells);
                        break;
                    case 3:
                        o->grid ^= 1;
                        bgfx_set_grid(o->grid);
                        break;
                    case 4: o->shadow_move ^= 1; break;
                    default: o->shadow_cursor ^= 1; break;
                    }
                    changed = changed || h != 1;
                }
                redraw = TRUE;
                down = -1;
            } else if (inp.kind == BS_IN_RIGHT && h >= 0)
                bs_ask(h == 6 ? "Okay" : od_name[h], tips[h], DLG_NO_BUTTONS);
        }
        if (redraw && !done)
            od_draw(&cv, cx, cy, o, down == 6);
    }
    od_shown = FALSE;
    bs_overlay_off();
    cv_free(&cv);
    bs_set_phase(was);
    bs_status_bottom("");
    bs_status_reset();
    bs_frame();
    bgfx_freeze(FALSE);
    return changed;
}

/* ---------------------------------------------------------------- the troop info */
/* Dialog::ArmyInfo for a Battle::Unit (dialog/dialog_armyinfo.cpp: DrawMonsterStats with the
 * unit's own values, DrawBattleStats' spell icons with the rounds left, DrawMonsterInfo,
 * DrawMonster, facing as the unit does; SIMPLIFIED: the monster stands still, and a mirror
 * image is drawn in its own colours). The window of the hero screen (heroscreen.c ai_draw)
 * on the battle screen's canvas. */

#define AI_W 551
#define AI_H 283
#define AI_X ((BGFX_W - AI_W) / 2)
#define AI_Y ((BGFX_H - AI_H) / 2)
#define AI_EXIT_X (AI_X + AI_W - 58 - 96 + 18)
#define AI_EXIT_Y (AI_Y + 221)

static UBYTE *ai_mon_file, *ai_mirror_mem;

/* The static frame of the monster's battle sprites (BSEQ_STATIC of <ICN>.mon, battledef.h). */
static const SpriteRec *ai_mon_static(unsigned monster, SpriteRec *out)
{
    const char *icn = battle_monster_icn(monster);
    char fn[24];
    ULONG len, ob, n, first, k;
    const UBYTE *b;
    memset(out, 0, sizeof *out);
    if (!icn)
        return NULL;
    strcpy(fn, icn);
    strcat(fn, ".mon");
    if (!(ai_mon_file = file_get(bs_ctx->dir, fn, &len)))
        return NULL;
    if (len < 82 + 4 * BSEQ_COUNT || memcmp(ai_mon_file, "H2MN", 4) || (ob = be32(ai_mon_file + 8)) + 12 > len)
        return NULL;
    first = be16(ai_mon_file + 78 + 4 * BSEQ_STATIC);
    if (!be16(ai_mon_file + 80 + 4 * BSEQ_STATIC))
        return NULL;
    k = ai_mon_file[78 + 4 * BSEQ_COUNT + 2 + first];
    b = ai_mon_file + ob;
    if (memcmp(b, "H2OB", 4) || k >= (n = be16(b + 4)))
        return NULL;
    sprite_rec(out, b + 8 + k * 24, (UBYTE *)b + 8 + n * 24 + 4);
    return out->w ? out : NULL;
}

/* GetModesSprite (SPELLINL) in DrawBattleStats' order, and the spell of each (modeToSpell) */
static const struct {
    ULONG mode;
    UBYTE icon, spell;
} ai_modes[15] = {
    { BU_BLOODLUST, 9, SPELL_BLOODLUST }, { BU_BLESS, 3, SPELL_BLESS },         { BU_HASTE, 0, SPELL_HASTE },
    { BU_SHIELD, 10, SPELL_SHIELD },      { BU_STONESKIN, 13, SPELL_STONESKIN }, { BU_DRAGONSLAYER, 8, SPELL_DRAGONSLAYER },
    { BU_STEELSKIN, 14, SPELL_STEELSKIN }, { BU_ANTIMAGIC, 12, SPELL_ANTIMAGIC }, { BU_CURSE, 4, SPELL_CURSE },
    { BU_SLOW, 1, SPELL_SLOW },           { BU_BERSERKER, 5, SPELL_BERSERKER }, { BU_HYPNOTIZE, 7, SPELL_HYPNOTIZE },
    { BU_BLIND, 2, SPELL_BLIND },         { BU_PARALYZE, 6, SPELL_PARALYZE },   { BU_STONE, 11, SPELL_PETRIFY },
};

typedef struct {
    WORD x, y, w, h;
    UBYTE spell;
} AiIcon;

typedef struct {
    Canvas cv;
    WORD cx, cy;
    int unit;
    BOOL buttons, pressed;
    AiIcon icon[15];
    int nicons;
    SpriteRec mon, mon_mirrored; /* the monster's static frame (ai_mon_static), as it faces */
    const SpriteRec *m;
} InfoDlg;

static InfoDlg idl;

static void ai_text(InfoDlg *d, WORD x, WORD y, const char *s, int font, int colour)
{
    text_draw(d->cv.plane, d->cv.bpr, (WORD)(x - d->cx), (WORD)(y - d->cy), s, font, colour);
}

/* DrawMonsterStats: "label : value", the colons at x - 3 */
static void ai_row(InfoDlg *d, WORD x, WORD *y, const char *label, const char *value)
{
    WORD lx = (WORD)(x - 3 - (WORD)text_width(label, UI_FONT_NORMAL));
    if (lx < x - 123)
        lx = (WORD)(x - 123);
    ai_text(d, (WORD)(x - 3), *y, ":", UI_FONT_NORMAL, UI_TEXT_WHITE);
    ai_text(d, lx, *y, label, UI_FONT_NORMAL, UI_TEXT_WHITE);
    ai_text(d, (WORD)(x + 6), *y, value, UI_FONT_NORMAL, UI_TEXT_WHITE);
    *y = (WORD)(*y + 16);
}

/* "4 (7)": the monster's value, then the unit's where it differs (Unit::GetAttackString...) */
static void ai_pair(char *s, int n, ULONG base, ULONG now)
{
    if (base == now)
        bs_fmt(s, n, "%ld", base);
    else
        bs_fmt(s, n, "%ld (%ld)", base, now);
}

static int mode_bitno(ULONG m)
{
    int i = 0;
    while (i < 31 && !(m & (1ul << i)))
        i++;
    return i;
}

/* DrawBattleStats around (dx, dy): the spells on the unit, with the rounds left */
static void ai_spells(InfoDlg *d, const BattleUnit *u, WORD dx, WORD dy)
{
    struct {
        int k, duration, offset, space;
    } in[15], t;
    int n = 0, i, j, ow = 0, sprites = 0;
    for (i = 0; i < 15; i++) {
        const SpriteRec *r;
        int dur, off = 0;
        if (!(u->modes & ai_modes[i].mode) || !(r = spr("SPELLINL", ai_modes[i].icon)))
            continue;
        dur = (u->aff & ai_modes[i].mode) ? u->dur[mode_bitno(ai_modes[i].mode)] : 0;
        if (dur > 0) {
            off = dur >= 10 ? 12 : 7;
            if (ai_modes[i].mode >= BU_BLESS && ai_modes[i].mode <= BU_DRAGONSLAYER)
                off -= 5;
        }
        in[n].k = i, in[n].duration = dur, in[n].offset = off, in[n].space = off == 2 ? 10 : 5;
        ow += r->w + off + in[n].space;
        sprites += r->w;
        n++;
    }
    d->nicons = 0;
    if (!n)
        return;
    for (i = 1; i < n; i++) /* the sort's comparison: first.duration > 0 && first.duration < second.duration */
        for (j = i; j > 0 && in[j].duration > 0 && in[j].duration < in[j - 1].duration; j--)
            t = in[j], in[j] = in[j - 1], in[j - 1] = t;
    ow -= in[n - 1].space;
    if (ow <= 212) {
        ow = dx - ow / 2;
        for (i = 0; i < n; i++) {
            const SpriteRec *r = spr("SPELLINL", ai_modes[in[i].k].icon);
            AiIcon *ic = &d->icon[d->nicons++];
            ic->x = (WORD)ow, ic->y = (WORD)(dy + 32 - r->h), ic->w = (WORD)r->w, ic->h = (WORD)r->h;
            ic->spell = ai_modes[in[i].k].spell;
            put(&d->cv, r, (WORD)(ic->x - d->cx), (WORD)(ic->y - d->cy), FALSE);
            if (in[i].duration > 0) {
                char s[8];
                bs_fmt(s, sizeof s, "%ld", (ULONG)in[i].duration);
                ow += r->w + in[i].offset;
                ai_text(d, (WORD)(ow - (WORD)text_width(s, UI_FONT_SMALL)), (WORD)(dy + 32 - SMALL_LINE + 3), s, UI_FONT_SMALL,
                        UI_TEXT_WHITE);
            }
            ow += in[i].space;
        }
    } else { /* too many: closer together, right to left */
        int space = n > 1 ? (212 - sprites) / (n - 1) : 0;
        if (212 - sprites > 0) {
            if (space > 10)
                space = 10;
            ow = dx + (sprites + space * (n - 1)) / 2;
        } else
            ow = dx + 212 / 2;
        for (i = n - 1; i >= 0; i--) {
            const SpriteRec *r = spr("SPELLINL", ai_modes[in[i].k].icon);
            AiIcon *ic = &d->icon[d->nicons++];
            ic->x = (WORD)(ow - r->w), ic->y = (WORD)(dy + 32 - r->h), ic->w = (WORD)r->w, ic->h = (WORD)r->h;
            ic->spell = ai_modes[in[i].k].spell;
            put(&d->cv, r, (WORD)(ic->x - d->cx), (WORD)(ic->y - d->cy), FALSE);
            if (in[i].duration > 0) {
                char s[8];
                bs_fmt(s, sizeof s, "%ld", (ULONG)in[i].duration);
                ai_text(d, (WORD)(ow - (WORD)text_width(s, UI_FONT_SMALL)), (WORD)(dy + 32 - SMALL_LINE + 3), s, UI_FONT_SMALL,
                        UI_TEXT_WHITE);
            }
            ow -= r->w + space;
        }
    }
}

static void ai_draw(InfoDlg *d)
{
    const BattleUnit *u = &bs_bt->u[d->unit];
    const MonsterInfo *mi = monster_info(u->monster);
    const SpriteRec *bg = spr("VIEWARMY", 0), *shadow = spr("VIEWARMY", 7);
    char v[48], props[300], lines[3][48];
    WORD y = AI_Y + 37 + 2;
    int n, k;
    cv_under(&d->cv);
    if (shadow && bg)
        put(&d->cv, shadow, (WORD)(AI_X + shadow->ox - bg->ox - d->cx), (WORD)(AI_Y + shadow->oy - bg->oy - d->cy), FALSE);
    put(&d->cv, bg, (WORD)(AI_X - d->cx), (WORD)(AI_Y - d->cy), FALSE);
    /* DrawMonsterStats with the unit's values */
    ai_pair(v, sizeof v, mi->attack, battle_unit_attack(bs_bt, d->unit));
    ai_row(d, AI_X + 400, &y, "Attack Skill", v);
    ai_pair(v, sizeof v, mi->defense, battle_unit_defense(bs_bt, d->unit));
    ai_row(d, AI_X + 400, &y, "Defense Skill", v);
    if (mi->shots) {
        ai_pair(v, sizeof v, mi->shots, u->shots);
        ai_row(d, AI_X + 400, &y, "Shots Left", v);
    }
    if (mi->dmg_min != mi->dmg_max)
        bs_fmt(v, sizeof v, "%ld-%ld", (ULONG)mi->dmg_min, (ULONG)mi->dmg_max);
    else
        bs_fmt(v, sizeof v, "%ld", (ULONG)mi->dmg_min);
    ai_row(d, AI_X + 400, &y, "Damage", v);
    bs_fmt(v, sizeof v, "%ld", (ULONG)mi->hp);
    ai_row(d, AI_X + 400, &y, "Hit Points", v);
    if (u->count) {
        bs_fmt(v, sizeof v, "%ld", (ULONG)battle_unit_top_hp(bs_bt, d->unit));
        ai_row(d, AI_X + 400, &y, "Hit Points Left", v);
    }
    speed_text(battle_unit_speed(bs_bt, d->unit), v, sizeof v);
    ai_row(d, AI_X + 400, &y, "Speed", v);
    ai_row(d, AI_X + 400, &y, "Morale", morale_name(battle_unit_morale(bs_bt, d->unit)));
    ai_row(d, AI_X + 400, &y, "Luck", luck_name(battle_unit_luck(bs_bt, d->unit)));
    ai_spells(d, u, AI_X + 395, AI_Y + 184);
    /* DrawMonsterInfo: the name, the properties (up to 3 rows, ending at the third), the count */
    text_c(&d->cv, (WORD)(AI_X + 29 - d->cx), 227, (WORD)(AI_Y + 37 + 2 - d->cy), mi->name, UI_FONT_NORMAL, UI_TEXT_YELLOW);
    monster_properties(u->monster, props, sizeof props);
    n = wrap(props, 210, UI_FONT_SMALL, lines, 3);
    for (k = 0; k < n; k++)
        text_c(&d->cv, (WORD)(AI_X + 37 - d->cx), 210, (WORD)(AI_Y + 185 + (3 - n + k) * SMALL_LINE - d->cy), lines[k], UI_FONT_SMALL,
               UI_TEXT_WHITE);
    if (u->count) {
        bs_fmt(v, sizeof v, "%ld", (ULONG)u->count);
        text_c(&d->cv, (WORD)(AI_X + 80 - d->cx), 125, (WORD)(AI_Y + 223 + (23 - 13) / 2 - d->cy), v, UI_FONT_NORMAL, UI_TEXT_WHITE);
    }
    /* DrawMonster: the static frame, its feet at the window's (520 / 4 + 16, 175), as it faces */
    if (d->m) {
        const SpriteRec *m = d->m;
        WORD wide = (WORD)(mi->flags & MF_DOUBLE_HEX_SIZE ? BATTLE_CELL_W / 2 : 0), x = AI_X + 520 / 4 + 16;
        if (u->reflect && mirror(m, &d->mon_mirrored, &ai_mirror_mem))
            x = (WORD)(x - (m->ox - wide + (WORD)m->w)), m = &d->mon_mirrored;
        else
            x = (WORD)(x + m->ox - wide);
        put(&d->cv, m, (WORD)(x - d->cx), (WORD)(AI_Y + 175 + m->oy - d->cy), FALSE);
    }
    if (d->buttons)
        put(&d->cv, spr("VIEWARMY", d->pressed ? 4 : 3), (WORD)(AI_EXIT_X - d->cx), (WORD)(AI_EXIT_Y - d->cy), FALSE);
    cv_show(&d->cv, d->cx, d->cy);
}

static BOOL ai_on_exit(WORD x, WORD y)
{
    const SpriteRec *r = spr("VIEWARMY", 3);
    return r && in(x, y, AI_EXIT_X, AI_EXIT_Y, (WORD)r->w, (WORD)r->h);
}

void bs_army_info(int unit, BOOL buttons)
{
    InfoDlg *d = &idl;
    BsInput inp;
    BOOL done = FALSE;
    int was, i;
    if (unit < 0 || unit >= bs_bt->nunits || !spr("VIEWARMY", 0))
        return;
    memset(d, 0, sizeof *d);
    d->unit = unit;
    d->buttons = buttons;
    d->cx = (WORD)((AI_X - 24) & ~7);
    d->cy = AI_Y;
    if (!cv_alloc(&d->cv, (UWORD)(AI_X + AI_W - d->cx), AI_H + 24))
        return;
    d->m = ai_mon_static(bs_bt->u[unit].monster, &d->mon);
    bgfx_freeze(TRUE);
    bgfx_cursor(-1);
    was = bs_set_phase(BS_PHASE_INFO);
    cv_grab(&d->cv, d->cx, d->cy);
    ai_draw(d);
    bs_flush();
    if (!buttons && !bs_rmb())
        done = TRUE;
    while (!done) {
        bs_frame();
        if (!buttons && !bs_rmb())
            break;
        if (buttons)
            bs_status_bottom(ai_on_exit(bs_mouse_x(), bs_mouse_y()) ? "Exit" : "");
        while (!done && bs_pop(&inp)) {
            if (!buttons) {
                if (inp.kind == BS_IN_RIGHT_UP || inp.kind == BS_IN_UP || inp.kind == BS_IN_KEY)
                    done = TRUE;
                continue;
            }
            if (inp.kind == BS_IN_KEY) {
                UWORD k = inp.code & 0x7F;
                if (k == BS_K_ESC || k == BS_K_RETURN || k == BS_K_ENTER)
                    done = TRUE;
            } else if (inp.kind == BS_IN_DOWN && ai_on_exit(inp.x, inp.y)) {
                d->pressed = TRUE;
                ai_draw(d);
            } else if (inp.kind == BS_IN_UP && d->pressed) {
                d->pressed = FALSE;
                if (ai_on_exit(inp.x, inp.y))
                    done = TRUE;
                else
                    ai_draw(d);
            } else if (inp.kind == BS_IN_RIGHT) {
                if (ai_on_exit(inp.x, inp.y))
                    bs_ask("Exit", "Exit this menu.", DLG_NO_BUTTONS);
                for (i = 0; i < d->nicons; i++)
                    if (in(inp.x, inp.y, d->icon[i].x, d->icon[i].y, d->icon[i].w, d->icon[i].h)) {
                        static char body[400];
                        bs_spell_description(d->icon[i].spell, bs_bt->u[unit].side, body, sizeof body);
                        bs_ask(spell_info(d->icon[i].spell)->name, body, DLG_NO_BUTTONS);
                    }
            }
        }
    }
    bs_overlay_off();
    cv_free(&d->cv);
    file_put(ai_mon_file);
    ai_mon_file = NULL;
    FreeVec(ai_mirror_mem);
    ai_mirror_mem = NULL;
    bs_set_phase(was);
    bs_status_bottom("");
    bs_status_reset();
    bs_frame();
    bgfx_freeze(FALSE);
}
