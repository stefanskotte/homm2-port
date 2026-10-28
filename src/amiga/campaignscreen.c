/* The campaign screens (see campaignscreen.h). Ported from fheroes2 (GPL-2.0-or-later); the
 * coordinates are those of game_campaign.cpp for the 640 x 480 art at (0, 0). */
#include "campaignscreen.h"

#include <proto/dos.h>
#include <proto/exec.h>
#include <stdio.h>
#include <string.h>

#include "../common/layout.h"
#include "../common/mus.h"
#include "audio.h"
#include "text.h"

static FsSurf *C, *B;

/* ---------------------------------------------------------------- helpers */

static void restore(WORD x, WORD y, WORD w, WORD h)
{
    fs_copy(C, B, x, y, w, h);
    fs_mark(x, y, w, h);
}

static void put(const char *bank, unsigned index, WORD x, WORD y, BOOL offsets)
{
    const SpriteRec *r = fs_sprite(bank, index);
    if (!r)
        return;
    fs_put(C, r, x, y, offsets);
    if (offsets)
        x = (WORD)(x + r->ox), y = (WORD)(y + r->oy);
    fs_mark(x, y, (WORD)r->w, (WORD)r->h);
}

static BOOL in_box(WORD x, WORD y, WORD bx, WORD by, WORD bw, WORD bh)
{
    return x >= bx && x < bx + bw && y >= by && y < by + bh;
}

static BOOL key_is(const FsInput *in, char ch)
{
    return in->kind == FS_IN_KEY && fs_key_char(in->code, 0) == ch;
}

static BOOL key_code(const FsInput *in, UWORD code)
{
    return in->kind == FS_IN_KEY && (in->code & 0x7F) == code;
}

static int message(const char *title, const char *body, int buttons)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = buttons;
    return fs_dialog(&s, CS_PHASE_DIALOG);
}

static void tip(const char *title, const char *body)
{
    message(title, body, DLG_NO_BUTTONS);
}

/* The palette index of a surface's pixel. */
static UBYTE pixel(const FsSurf *s, WORD x, WORD y)
{
#ifdef H2_RTG
    return *fs_at(s, x, y);
#endif
    const UBYTE *row = s->base + (ULONG)y * 8 * s->prow + (x >> 3);
    UBYTE bit = (UBYTE)(0x80 >> (x & 7)), c = 0;
    int p;
    for (p = 0; p < 8; p++)
        if (row[p * s->prow] & bit)
            c |= (UBYTE)(1 << p);
    return c;
}

/* s in lines of at most w pixels; returns the count. */
static int wrap(const char *s, int font, WORD w, char lines[][100], int max)
{
    int n = 0;
    while (*s && n < max) {
        char line[100];
        int len = 0, last_space = -1, k;
        while (*s == ' ')
            s++;
        while (s[len] && s[len] != '\n' && len < 99) {
            line[len] = s[len];
            line[len + 1] = 0;
            if (s[len] == ' ')
                last_space = len;
            if ((WORD)text_width(line, font) > w) {
                if (last_space > 0)
                    len = last_space;
                break;
            }
            len++;
        }
        for (k = 0; k < len; k++)
            lines[n][k] = s[k];
        lines[n][len] = 0;
        n++;
        s += len;
        if (*s == '\n')
            s++;
        if (!len && *s)
            s++;
    }
    return n;
}

/* fitToOneRow: the text cut to w pixels with "..." */
static void fit(char *out, size_t n, const char *s, int font, WORD w)
{
    size_t len;
    snprintf(out, n, "%s", s);
    if ((WORD)text_width(out, font) <= w)
        return;
    len = strlen(out);
    while (len > 0) {
        out[--len] = 0;
        if (len + 4 < n) {
            char t[120];
            snprintf(t, sizeof t, "%s...", out);
            if ((WORD)text_width(t, font) <= w) {
                snprintf(out, n, "%s", t);
                return;
            }
        }
    }
}

/* ---------------------------------------------------------------- the expansion's choice */

static const WORD pol_area[4][4] = { { 192, 23, 248, 163 }, { 19, 120, 166, 193 }, { 450, 120, 166, 193 }, { 192, 240, 248, 163 } };
static const int pol_camp[4] = { CAMP_POL, CAMP_VOYAGE_HOME, CAMP_WIZARDS_ISLE, CAMP_DESCENDANTS };

int campaign_choose_expansion(void)
{
    FsInput in;
    int r = -2, i;
    C = fs_comp();
    B = fs_back();
    fs_set_phase(CS_PHASE_CHOICE);
    fs_fill(B, 0, 0, FS_W, FS_H, 0);
    if (fs_sprite("X_IVY", 1))
        fs_blit_opaque(B, fs_sprite("X_IVY", 1), 0, 0);
    restore(0, 0, FS_W, FS_H);
    put("X_IVY", 0, 0, 0, TRUE);
    fs_copy(B, C, 0, 0, FS_W, FS_H);
    fs_flush_input();
    while (r == -2) {
        fs_frame();
        while (r == -2 && fs_pop(&in)) {
            if (in.kind == FS_IN_UP)
                for (i = 0; i < 4; i++)
                    if (in_box(in.x, in.y, pol_area[i][0], pol_area[i][1], pol_area[i][2], pol_area[i][3]))
                        r = pol_camp[i];
            for (i = 0; i < 4; i++)
                if (key_is(&in, (char)('1' + i)))
                    r = pol_camp[i];
            if (key_code(&in, FS_K_ESC))
                r = -1;
        }
    }
    fs_bank_drop("X_IVY");
    return r;
}

/* ---------------------------------------------------------------- the scenario screen */

#define BETRAYAL_ID 4 /* betrayalScenarioId */
#define BUTTON_Y 431

typedef struct {
    const char *bank;
    UWORD released, pressed;
    WORD x, y; /* where the sprites are drawn with their offsets */
} Btn;

enum { B_VIEW, B_DIFF, B_OK, B_CANCEL, B_COUNT };

static CampaignState *S;
static const CampScenario *SC;
static int camp;
static BOOL restart_mode;
static Btn btn[B_COUNT];
static WORD diff_face_x, diff_face_w;
static int bonus_sel, cur_diff;
static const char *bg_bank, *track_bank;

/* the selectable scenarios' icons */
static struct {
    CampId id;
    const char *bank;
    UWORD released, pressed;
    WORD x, y;
} sel_btn[4];
static int nsel;
static CampId selectable[4];
static int nselectable;

/* getCampaignIconOffsets */
static const signed char *icon_offsets(int c, BOOL lower)
{
    static const signed char roland[] = { 0, 1, 2, 1, 3, 0, 4, 1, 6, 1, 8, 1, 10, 2, 10, 0, 12, 1, 14, 1, 6, 2 };
    static const signed char arch_lower[] = { 0, 1, 2, 1, 4, 0, 4, 2, 6, 1, 8, 1, 9, 0, 10, 1, 12, 0, 12, 2, 14, 1, 6, 2 };
    static const signed char arch[] = { 0, 1, 2, 1, 4, 0, 4, 2, 6, 1, 8, 1, 9, 0, 10, 1, 12, 0, 12, 2, 14, 1, 6, 0 };
    static const signed char pol[] = { 0, 0, 2, 0, 4, 1, 4, 0, 6, 1, 7, 0, 9, 1, 10, 0 };
    static const signed char des[] = { 0, 1, 2, 1, 4, 0, 4, 2, 6, 1, 8, 2, 8, 0, 10, 1 };
    static const signed char wiz[] = { 0, 0, 2, 0, 4, 1, 6, 0 };
    static const signed char voy[] = { 0, 0, 2, 0, 4, 0, 4, 1 };
    switch (c) {
    case CAMP_ROLAND: return roland;
    case CAMP_ARCHIBALD: return lower ? arch_lower : arch;
    case CAMP_POL: return pol;
    case CAMP_DESCENDANTS: return des;
    case CAMP_WIZARDS_ISLE: return wiz;
    default: return voy;
    }
}

/* getScenarioIconId */
static const char *icon_bank(CampId id, unsigned *status, unsigned *selected)
{
    BOOL b = campaign_is_betrayal(id);
    switch (id.campaign) {
    case CAMP_ROLAND: *status = 10, *selected = b ? 17 : 14; return "CAMPXTRG";
    case CAMP_ARCHIBALD: *status = 10, *selected = b ? 14 : 17; return "CAMPXTRE";
    case CAMP_POL: *status = 0, *selected = 4; return "X_CMPEXT";
    case CAMP_DESCENDANTS: *status = 0, *selected = 7; return "X_CMPEXT";
    case CAMP_WIZARDS_ISLE: *status = 0, *selected = 10; return "X_CMPEXT";
    default: *status = 0, *selected = 13; return "X_CMPEXT";
    }
}

static BOOL listed(const CampId *list, int n, CampId id)
{
    int i;
    for (i = 0; i < n; i++)
        if (camp_eq(list[i], id))
            return TRUE;
    return FALSE;
}

/* addScenarioButton (into B: the icons that are not buttons) */
static void add_icon(CampId id, const CampId *avail, int navail, WORD tx, WORD ty, BOOL lower)
{
    const signed char *off = icon_offsets(id.campaign, lower);
    unsigned status, selected;
    const char *bank = icon_bank(id, &status, &selected);
    WORD x = (WORD)(off[id.scenario * 2] * 37), y = (WORD)(off[id.scenario * 2 + 1] * 42);
    if (id.campaign == CAMP_POL && id.scenario >= 5) /* the Price of Loyalty's track is uneven */
        x = (WORD)(x - (id.scenario == 5 ? 2 : id.scenario == 6 ? 1 : 4));
    x -= 2, y -= 2;
    if (listed(avail, navail, id)) {
        if (nsel < 4) {
            sel_btn[nsel].id = id;
            sel_btn[nsel].bank = bank;
            sel_btn[nsel].released = (UWORD)(status + 1);
            sel_btn[nsel].pressed = (UWORD)selected;
            sel_btn[nsel].x = (WORD)(tx + x);
            sel_btn[nsel].y = (WORD)(ty + y);
            nsel++;
        }
    } else if (listed(S->finished, S->nfinished, id)) {
        if (campaign_is_betrayal(id)) {
            const signed char *o = icon_offsets(id.campaign, lower);
            x = (WORD)(o[BETRAYAL_ID * 2] * 37 - 2), y = (WORD)(o[BETRAYAL_ID * 2 + 1] * 42 - 2);
        }
        fs_draw(B, bank, status, (WORD)(tx + x), (WORD)(ty + y), FALSE);
    } else if (!campaign_is_betrayal(id))
        fs_draw(B, bank, status + 2, (WORD)(tx + x), (WORD)(ty + y), FALSE);
}

/* DrawCampaignScenarioIcons */
static void draw_track(int chosen)
{
    CampId avail[4];
    int navail, i;
    BOOL next_betrayal = FALSE, done_betrayal = FALSE, lower = FALSE;
    const char *track;
    const SpriteRec *r;
    WORD tx, ty;
    if (chosen >= 0)
        avail[0] = camp_id(S->current.campaign, chosen), navail = 1;
    else if (campaign_starting_state(S))
        navail = campaign_starting(camp, avail);
    else
        navail = campaign_after(S->finished[S->nfinished - 1], avail);
    for (i = 0; i < navail; i++)
        if (campaign_is_betrayal(avail[i]))
            next_betrayal = TRUE;
    if (!next_betrayal)
        for (i = 0; i < S->nfinished; i++)
            if (campaign_is_betrayal(S->finished[i]))
                done_betrayal = TRUE;
    switch (camp) {
    case CAMP_ROLAND: track = next_betrayal ? "CTRACK04" : done_betrayal ? "CTRACK02" : "CTRACK00"; break;
    case CAMP_ARCHIBALD:
        if (next_betrayal) {
            if (S->nfinished && S->finished[S->nfinished - 1].scenario == 2)
                track = "CTRACK05";
            else
                track = "CTRACK06", lower = TRUE;
        } else
            track = done_betrayal ? "CTRACK01" : "CTRACK03";
        break;
    case CAMP_POL: track = "X_TRACK1"; break;
    case CAMP_DESCENDANTS: track = "X_TRACK2"; break;
    case CAMP_WIZARDS_ISLE: track = "X_TRACK3"; break;
    default: track = "X_TRACK4"; break;
    }
    if (!(r = fs_sprite(track, 0)))
        return;
    tx = r->ox, ty = r->oy;
    fs_put(B, r, 0, 0, TRUE);
    nsel = 0;
    if (done_betrayal) {
        int before = camp == CAMP_ROLAND ? CAMP_ARCHIBALD : CAMP_ROLAND;
        for (i = 0; i < campaign_scenario_count(before); i++)
            if (i <= BETRAYAL_ID || campaign_is_betrayal(camp_id(before, i)))
                add_icon(camp_id(before, i), avail, navail, tx, ty, lower);
        for (i = BETRAYAL_ID + 1; i < campaign_scenario_count(camp); i++)
            add_icon(camp_id(camp, i), avail, navail, tx, ty, lower);
    } else
        for (i = 0; i < campaign_scenario_count(camp); i++)
            add_icon(camp_id(camp, i), avail, navail, tx, ty, lower);
    track_bank = track;
}

static void draw_text_mid(const FsSurf *s, WORD x, WORD y_mid, const char *t, int font)
{
    fs_text(s, x, (WORD)(y_mid - text_height(font) / 2), t, font, UI_TEXT_WHITE);
}

/* DrawCampaignScenarioDescription, drawObtainedCampaignAwards, the days spent: into B */
static void draw_texts(void)
{
    static char lines[16][100];
    char t[120], u[16];
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n, i, id;
    WORD w;
    fit(t, sizeof t, SC->name, UI_FONT_NORMAL, 200);
    w = (WORD)text_width(t, UI_FONT_NORMAL);
    draw_text_mid(B, (WORD)(197 + (200 - w) / 2), 99, t, UI_FONT_NORMAL);
    id = S->current.scenario + 1;
    if (campaign_is_betrayal(S->current))
        id = BETRAYAL_ID + 1;
    snprintf(u, sizeof u, "%d", id);
    draw_text_mid(B, (WORD)(172 - text_width(u, UI_FONT_NORMAL) / 2), 99, u, UI_FONT_NORMAL);
    n = wrap(SC->desc, UI_FONT_NORMAL, 356, lines, 16);
    for (i = 0; i < n; i++)
        fs_text(B, 34, (WORD)(134 + i * (text_height(UI_FONT_NORMAL) + 3)), lines[i], UI_FONT_NORMAL, UI_TEXT_WHITE);
    for (i = 0; i < SC->nbonus; i++) {
        char nm[64];
        campaign_bonus_name(&SC->bonus[i], nm, sizeof nm);
        fit(t, sizeof t, nm, UI_FONT_NORMAL, 160);
        draw_text_mid(B, 425, (WORD)(211 + 22 * i), t, UI_FONT_NORMAL);
    }
    snprintf(u, sizeof u, "%u", campaign_days(S));
    fs_text(B, (WORD)(582 - text_width(u, UI_FONT_NORMAL) / 2), 33, u, UI_FONT_NORMAL, UI_TEXT_WHITE);
    if (campaign_is_betrayal(S->current))
        return;
    n = campaign_obtained_awards(S, a, CAMP_MAX_AWARDS + 1);
    if (!n) {
        draw_text_mid(B, 425, 102, "None", UI_FONT_NORMAL);
        return;
    }
    for (i = 0; i < n && i < 4; i++) {
        char nm[64];
        WORD dy = (WORD)(n > 3 ? 16 : 22);
        if (i < 3 || n == 4)
            campaign_award_name(&a[i], nm, sizeof nm);
        else
            strcpy(nm, "and more...");
        fit(t, sizeof t, nm, UI_FONT_NORMAL, 180);
        draw_text_mid(B, (WORD)(425 + (180 - text_width(t, UI_FONT_NORMAL)) / 2), (WORD)(102 + dy * i), t, UI_FONT_NORMAL);
    }
}

/* The buttons, placed as fheroes2 does: View Intro at the left margin, Cancel at the right,
 * Difficulty and Okay / Restart evenly between (the widths of fheroes2's buttons: the original
 * sprites without their shadows). */
static void place_buttons(void)
{
    const char *bank = camp == CAMP_ROLAND ? "CAMPXTRG" : camp == CAMP_ARCHIBALD ? "CAMPXTRE" : "X_CMPBTN";
    BOOL pol = camp >= CAMP_POL;
    WORD dx = pol ? 8 : 6; /* the face's place in the released sprite */
    const SpriteRec *rv = fs_sprite(bank, 0), *rc = fs_sprite(bank, 6), *ro = fs_sprite(bank, restart_mode ? 2 : 4);
    WORD wv = (WORD)(rv ? rv->w + (pol ? 1 : rv->ox - 6) : 141), wc = (WORD)(rc ? rc->w + (pol ? 1 : rc->ox - 6) : 96);
    WORD wo = (WORD)(ro ? ro->w + (pol ? 1 : ro->ox - 6) : 96), wd = wc;
    WORD xv = 30, xc = (WORD)(FS_W - 30 - wc), margin = (WORD)((xc - (xv + wv) - wd - wo) / 3);
    WORD xd = (WORD)(xv + wv + margin), xo = (WORD)(xd + wd + margin);
    btn[B_VIEW] = (Btn){ bank, 0, 1, (WORD)(xv - dx), BUTTON_Y };
    btn[B_DIFF] = (Btn){ bank, 6, 7, (WORD)(xd - dx), BUTTON_Y };
    btn[B_OK] = (Btn){ bank, (UWORD)(restart_mode ? 2 : 4), (UWORD)(restart_mode ? 3 : 5), (WORD)(xo - dx), BUTTON_Y };
    btn[B_CANCEL] = (Btn){ bank, 6, 7, (WORD)(xc - dx), BUTTON_Y };
    diff_face_x = xd;
    diff_face_w = wd;
}

static BOOL btn_box(int i, WORD *x, WORD *y, WORD *w, WORD *h)
{
    const SpriteRec *r = fs_sprite(btn[i].bank, btn[i].released);
    if (!r)
        return FALSE;
    *x = (WORD)(btn[i].x + r->ox), *y = (WORD)(btn[i].y + r->oy), *w = (WORD)r->w, *h = (WORD)r->h;
    return TRUE;
}

static BOOL btn_hit(int i, WORD x, WORD y)
{
    WORD bx, by, bw, bh;
    return btn_box(i, &bx, &by, &bw, &bh) && in_box(x, y, bx, by, bw, bh);
}

static void draw_btn(int i, BOOL pressed)
{
    WORD bx, by, bw, bh;
    if (!btn_box(i, &bx, &by, &bw, &bh))
        return;
    restore(bx, by, (WORD)(bw + 8), (WORD)(bh + 2));
    put(btn[i].bank, pressed ? btn[i].pressed : btn[i].released, btn[i].x, btn[i].y, TRUE);
    if (i == B_DIFF) { /* fheroes2 makes this button: the Cancel button's face with its own text */
        WORD fx = (WORD)(diff_face_x + (pressed ? -2 : 0) + 6), fy = (WORD)(BUTTON_Y + (pressed ? 4 : 3));
        WORD fw = (WORD)(diff_face_w - 14), fh = 18;
        UBYTE face = pixel(C, (WORD)(fx + 1), (WORD)(fy + 1));
        const char *t = "DIFFICULTY";
        fs_fill(C, fx, fy, fw, fh, face);
        fs_text(C, (WORD)(fx + (fw - (WORD)text_width(t, UI_FONT_SMALL)) / 2), (WORD)(fy + (fh - text_height(UI_FONT_SMALL)) / 2), t,
                UI_FONT_SMALL, pressed ? UI_TEXT_GREY : UI_TEXT_WHITE);
    }
}

static void draw_choices(void)
{
    int i;
    for (i = 0; i < SC->nbonus; i++) {
        restore(588, (WORD)(199 + 22 * i), 20, 20);
        if (i == bonus_sel)
            put("CAMPXTRG", 8, 590, (WORD)(199 + 22 * i), TRUE);
    }
}

static void draw_selectable(void)
{
    int i;
    for (i = 0; i < nsel; i++) {
        const SpriteRec *r = fs_sprite(sel_btn[i].bank, sel_btn[i].released);
        if (r)
            restore(sel_btn[i].x, sel_btn[i].y, (WORD)r->w, (WORD)r->h);
        put(sel_btn[i].bank, camp_eq(sel_btn[i].id, S->current) ? sel_btn[i].pressed : sel_btn[i].released, sel_btn[i].x,
            sel_btn[i].y, FALSE);
    }
}

static void draw_screen(void)
{
    int i;
    const SpriteRec *bg = fs_sprite(bg_bank, 0);
    fs_fill(B, 0, 0, FS_W, FS_H, 0);
    if (bg)
        fs_blit_opaque(B, bg, 0, 0);
    if (camp >= CAMP_POL) /* drawCampaignNameHeader */
        fs_draw(B, "X_CMPEXT", (unsigned)(15 + (camp == CAMP_POL ? 0 : camp == CAMP_DESCENDANTS ? 1 : camp == CAMP_WIZARDS_ISLE ? 2 : 3)), 24, 25,
                FALSE);
    draw_track(restart_mode ? S->current.scenario : -1);
    draw_texts();
    restore(0, 0, FS_W, FS_H);
    for (i = 0; i < B_COUNT; i++)
        draw_btn(i, FALSE);
    draw_choices();
    draw_selectable();
}

/* ---- the difficulty dialog (setCampaignDifficulty): the three levels as a choice, their
 * description below; fheroes2's pawn, horse and rook pictures are not in the original art */

#define DD_ROW 20

static int dd_sel;

static void dd_picture(Dialog *d, void *user)
{
    static char lines[8][100];
    int i, n;
    (void)user;
    text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, d->top_y, d->area_w, 17, "Campaign Difficulty", UI_FONT_NORMAL, UI_TEXT_YELLOW,
                  UI_ALIGN_CENTRE);
    for (i = 0; i < 3; i++)
        text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(d->top_y + 24 + i * DD_ROW), d->area_w, 17,
                      campaign_difficulty_name(i - 1), UI_FONT_NORMAL, i - 1 == dd_sel ? UI_TEXT_YELLOW : UI_TEXT_GREY, UI_ALIGN_CENTRE);
    n = wrap(campaign_difficulty_desc(dd_sel), UI_FONT_SMALL, d->area_w, lines, 8);
    for (i = 0; i < n; i++)
        text_draw_box(d->cv.plane, d->cv.bpr, d->area_x, (WORD)(d->top_y + 24 + 3 * DD_ROW + 6 + i * 11), d->area_w, 11, lines[i],
                      UI_FONT_SMALL, UI_TEXT_WHITE, UI_ALIGN_CENTRE);
}

static int dd_input(Dialog *d, const FsInput *in, void *user)
{
    (void)user;
    if (in->kind == FS_IN_DOWN) {
        WORD ry = (WORD)(in->y - d->y - d->top_y - 24), rx = (WORD)(in->x - d->x - d->area_x);
        if (ry >= 0 && rx >= 0 && rx < d->area_w && ry < 3 * DD_ROW) {
            dd_sel = ry / DD_ROW - 1;
            return FS_DLG_REDRAW;
        }
    } else if (in->kind == FS_IN_RIGHT) {
        WORD ry = (WORD)(in->y - d->y - d->top_y - 24);
        if (ry >= 0 && ry < 3 * DD_ROW) {
            tip(campaign_difficulty_name(ry / DD_ROW - 1), campaign_difficulty_desc(ry / DD_ROW - 1));
            return FS_DLG_REDRAW;
        }
    }
    return FS_DLG_PASS;
}

static int difficulty_dialog(int d)
{
    static DlgSpec s;
    memset(&s, 0, sizeof s);
    s.top_h = 24 + 3 * DD_ROW + 6 + 6 * 11;
    s.buttons = DLG_OK;
    dd_sel = d;
    fs_dialog_ex(&s, CS_PHASE_DIFFICULTY, dd_picture, dd_input, NULL);
    return dd_sel;
}

void campaign_play_end_videos(const CampaignState *s, CampId id, CsVideoFn video, void *user)
{
    const CampScenario *sc = campaign_scenario(id);
    int i;
    (void)s;
    for (i = 0; sc && i < CAMP_VIDEOS; i++)
        if (sc->end_video[i])
            video(sc->end_video[i], user);
}

void campaign_play_start_videos(const CampaignState *s, CsVideoFn video, void *user)
{
    const CampScenario *sc = campaign_scenario(s->current);
    int i;
    for (i = 0; sc && i < CAMP_VIDEOS; i++)
        if (sc->start_video[i])
            video(sc->start_video[i], user);
}

static void after_video(void)
{
    music_restart(camp == CAMP_ARCHIBALD ? MUS_ARCHIBALD_CAMPAIGN_SCREEN : MUS_ROLAND_CAMPAIGN_SCREEN);
    fs_mark_all();
    fs_frame();
}

int campaign_screen(CampaignState *s, BOOL restart, CsVideoFn video, void *user)
{
    FsInput in;
    int result = -1, down = -1, i, sdown = -1;
    S = s;
    camp = s->current.campaign;
    SC = campaign_scenario(s->current);
    restart_mode = restart;
    C = fs_comp();
    B = fs_back();
    if (!SC)
        return CS_CANCEL;
    if (!restart && video) { /* playCurrentScenarioVideo */
        campaign_play_start_videos(s, video, user);
        fs_mark_all();
    }
    music_restart(camp == CAMP_ARCHIBALD ? MUS_ARCHIBALD_CAMPAIGN_SCREEN : MUS_ROLAND_CAMPAIGN_SCREEN);
    bg_bank = camp == CAMP_ROLAND ? "CAMPBKGG" : camp == CAMP_ARCHIBALD ? "CAMPBKGE" : "X_CMPBKG";
    bonus_sel = SC->nbonus ? 0 : -1;
    if (restart && s->bonus >= 0 && s->bonus < SC->nbonus)
        bonus_sel = s->bonus;
    cur_diff = s->difficulty;
    if (restart)
        selectable[0] = s->current, nselectable = 1;
    else if (campaign_starting_state(s))
        nselectable = campaign_starting(camp, selectable);
    else
        nselectable = campaign_after(s->finished[s->nfinished - 1], selectable);
    fs_set_phase(CS_PHASE_SCREEN);
    place_buttons();
    draw_screen();
    fs_flush_input();
    while (result < 0) {
        fs_frame();
        if (down >= 0)
            draw_btn(down, fs_lmb() && btn_hit(down, fs_mouse_x(), fs_mouse_y()));
        while (result < 0 && fs_pop(&in)) {
            int k = -1;
            if (in.kind == FS_IN_DOWN) {
                for (i = 0; i < B_COUNT; i++)
                    if (btn_hit(i, in.x, in.y))
                        down = i, draw_btn(i, TRUE);
                for (i = 0; i < SC->nbonus; i++) /* the choice: the text and the button */
                    if (in_box(in.x, in.y, 420, (WORD)(199 + 22 * i), 190, 22)) {
                        bonus_sel = i;
                        draw_choices();
                    }
                for (i = 0; i < nsel; i++) {
                    const SpriteRec *r = fs_sprite(sel_btn[i].bank, sel_btn[i].released);
                    if (r && in_box(in.x, in.y, sel_btn[i].x, sel_btn[i].y, (WORD)r->w, (WORD)r->h))
                        sdown = i;
                }
            } else if (in.kind == FS_IN_UP) {
                if (down >= 0) {
                    draw_btn(down, FALSE);
                    if (btn_hit(down, in.x, in.y))
                        k = down;
                    down = -1;
                }
                if (sdown >= 0) {
                    const SpriteRec *r = fs_sprite(sel_btn[sdown].bank, sel_btn[sdown].released);
                    if (r && in_box(in.x, in.y, sel_btn[sdown].x, sel_btn[sdown].y, (WORD)r->w, (WORD)r->h) &&
                        !camp_eq(sel_btn[sdown].id, s->current) && !restart) {
                        campaign_set_current(s, sel_btn[sdown].id, -1);
                        result = CS_RESELECT;
                    }
                    sdown = -1;
                }
            } else if (in.kind == FS_IN_RIGHT) {
                char t[400], nm[64];
                if (btn_hit(B_CANCEL, in.x, in.y))
                    tip("Cancel", "Exit this menu without doing anything.");
                else if (btn_hit(B_OK, in.x, in.y))
                    tip(restart ? "Restart" : "Okay", restart ? "Restart the current scenario." : "Start the selected scenario.");
                else if (btn_hit(B_VIEW, in.x, in.y))
                    tip("View Intro", "View the intro video for the current state of the campaign.");
                else if (btn_hit(B_DIFF, in.x, in.y))
                    tip("Campaign Difficulty", "Select the campaign difficulty. This can be changed at any point during the campaign. However, "
                                               "the final score will be calculated based solely on the lowest difficulty of a completed "
                                               "scenario during the campaign.");
                else if (in_box(in.x, in.y, 413, 27, 201, 25))
                    tip("Days spent", "The number of days spent on this campaign.");
                else if (in_box(in.x, in.y, 198, 84, 200, 25))
                    tip("Scenario Title", SC->name);
                else {
                    for (i = 0; i < SC->nbonus; i++)
                        if (in_box(in.x, in.y, 414, (WORD)(198 + 22 * i), 200, 22)) {
                            campaign_bonus_name(&SC->bonus[i], nm, sizeof nm);
                            campaign_bonus_desc(&SC->bonus[i], t, sizeof t);
                            tip(nm, t);
                        }
                    if (!campaign_is_betrayal(s->current)) {
                        CampAward a[CAMP_MAX_AWARDS + 1];
                        int n = campaign_obtained_awards(s, a, CAMP_MAX_AWARDS + 1);
                        WORD dy = (WORD)(n > 3 ? 16 : 22);
                        for (i = 0; i < n && i < 4; i++)
                            if (in_box(in.x, in.y, 414, (WORD)(100 - dy / 2 + dy * i), 200, dy)) {
                                campaign_award_name(&a[i], nm, sizeof nm);
                                campaign_award_desc(s, &a[i], t, sizeof t);
                                tip(nm, t);
                            }
                    }
                }
            } else if (in.kind == FS_IN_KEY) {
                for (i = 0; i < SC->nbonus; i++)
                    if (key_is(&in, (char)('1' + i))) {
                        bonus_sel = i;
                        draw_choices();
                    }
                if (key_code(&in, FS_K_ESC))
                    k = B_CANCEL;
                else if (key_code(&in, FS_K_RETURN) && !restart)
                    k = B_OK;
                else if (key_is(&in, 'r') && restart)
                    k = B_OK;
                else if (key_is(&in, 'v'))
                    k = B_VIEW;
                else if (key_is(&in, 'd'))
                    k = B_DIFF;
            }
            switch (k) {
            case B_CANCEL:
                result = CS_CANCEL;
                break;
            case B_VIEW:
                if (video) {
                    music_stop();
                    if (!campaign_starting_state(s))
                        campaign_play_end_videos(s, s->finished[s->nfinished - 1], video, user);
                    campaign_play_start_videos(s, video, user);
                    after_video();
                }
                break;
            case B_DIFF:
                cur_diff = difficulty_dialog(cur_diff);
                break;
            case B_OK:
                if ((!campaign_starting_state(s) || restart) && cur_diff != s->difficulty &&
                    message("Difficulty", "You have changed the campaign difficulty. The final high score will be calculated based solely on the "
                                          "lowest difficulty level for a completed scenario during the campaign. Do you want to proceed?",
                            DLG_YES_NO) != DLG_BUTTON_YES)
                    break;
                if (restart && message("Restart", "Are you sure you want to restart this scenario?", DLG_YES_NO) != DLG_BUTTON_YES)
                    break;
                s->bonus = (int8_t)bonus_sel;
                s->difficulty = (int8_t)cur_diff;
                result = CS_START;
                break;
            default:
                break;
            }
        }
    }
    fs_bank_drop(bg_bank); /* 340 KB each: only this screen shows them */
    if (track_bank)
        fs_bank_drop(track_bank);
    track_bank = NULL;
    return result;
}

BOOL campaign_pos(int what, int arg, WORD *x, WORD *y)
{
    WORD bx, by, bw, bh;
    const Dialog *d;
    switch (what) {
    case CP_OKAY:
    case CP_CANCEL:
    case CP_VIEW_INTRO:
    case CP_DIFFICULTY: {
        int i = what == CP_OKAY ? B_OK : what == CP_CANCEL ? B_CANCEL : what == CP_VIEW_INTRO ? B_VIEW : B_DIFF;
        if (!btn_box(i, &bx, &by, &bw, &bh))
            return FALSE;
        *x = (WORD)(bx + bw / 2), *y = (WORD)(by + bh / 2);
        return TRUE;
    }
    case CP_BONUS:
        *x = 596, *y = (WORD)(205 + 22 * arg);
        return arg >= 0 && SC && arg < SC->nbonus;
    case CP_SCENARIO:
        if (arg < 0 || arg >= nsel)
            return FALSE;
        *x = (WORD)(sel_btn[arg].x + 20), *y = (WORD)(sel_btn[arg].y + 20);
        return TRUE;
    case CP_DIFF_CHOICE:
        if (!(d = fs_dialog_open()))
            return FALSE;
        *x = (WORD)(d->x + d->area_x + d->area_w / 2), *y = (WORD)(d->y + d->top_y + 24 + (arg + 1) * DD_ROW + 8);
        return TRUE;
    case CP_DIFF_OK:
        return fs_dialog_button_pos(DLG_BUTTON_OK, x, y);
    case CP_EXPANSION:
        if (arg < 0 || arg > 3)
            return FALSE;
        *x = (WORD)(pol_area[arg][0] + pol_area[arg][2] / 2), *y = (WORD)(pol_area[arg][1] + pol_area[arg][3] / 2);
        return TRUE;
    }
    return FALSE;
}
