/* The spell, morale and luck animations of the battle screen. Ported from fheroes2
 * (GPL-2.0-or-later) battle/battle_interface.cpp: redrawActionSpellCastStatus,
 * redrawActionSpellCastPart1 / Part2, RedrawActionMonsterSpellCastStatus,
 * RedrawActionResistSpell, RedrawTargetsWithFrameAnimation, RedrawTroopWithFrameAnimation,
 * _redrawActionWincesKills (the Lich cloud), the per-spell _redrawAction*Spell functions,
 * RedrawActionLuck and RedrawActionMorale; battle/battle_action.cpp for the order (status,
 * part 1, resisting targets, the spell applied, part 2).
 *
 * The rules have applied the spell when its events arrive; bs_vis still shows the state
 * before it and is brought up to date as the animation goes. Timings: fheroes2's delays at
 * the default battle speed (spell 75 ms, disrupting 25 ms, missile 40 ms, frame 120 ms) on
 * the battle clock; frames that come late skip steps, so the durations stay. */
#include <exec/memory.h>
#include <proto/exec.h>
#include <string.h>

#include "../game/monster.h"
#include "audio.h"
#include "battlegfx.h"
#include "bscreen_int.h"

#define D_SPELL 75
#define D_DISRUPT 25
#define D_MISSILE 40
#define D_FRAME 120
#define MAX_FRAMES 2000 /* frames: give up waiting */

enum { A_NONE, A_WINCE, A_RESURRECT };

typedef struct {
    BYTE unit;
    UBYTE resist, died;
    ULONG damage, killed, raised;
} Tgt;

static Tgt tg[BATTLE_MAX_UNITS];
static int ntg;

/* ---------------------------------------------------------------- helpers */

static const SpellInfo *si(int spell) { return spell_info((unsigned)spell); }

/* Steps of delay ms due since t0 (the first at t0). */
static int due(ULONG t0, ULONG delay) { return (int)((bgfx_time() - t0) / delay); }

static void wait_until(ULONG t)
{
    int n = 0;
    while (bgfx_time() < t && n++ < MAX_FRAMES)
        bs_frames(1);
}

/* the sound must be over too (fheroes2 waits for Mixer::isPlaying) */
static void wait_sound(ULONG h, int max_frames)
{
    while (h && sfx_playing(h) && max_frames-- > 0)
        bs_frames(1);
}

static void wait_hero(int side)
{
    int n = 0;
    while (bgfx_hero_busy(side) && n++ < 200)
        bs_frames(1);
}

static BOOL alive_now(int u) { return u >= 0 && u < bs_bt->nunits && bs_bt->u[u].count > 0; }

static void cell_centre(int cell, WORD *x, WORD *y)
{
    bgfx_cell_pos(cell, x, y);
    *x = (WORD)(*x + BATTLE_CELL_W / 2);
    *y = (WORD)(*y + BATTLE_CELL_H / 2);
}

/* Unit's count as the screen shows it, after damage. */
static void vis_damage(const Tgt *t)
{
    int u = t->unit;
    if (u < 0 || u >= bs_nvis)
        return;
    bs_vis[u].count = bs_vis[u].count > t->killed ? bs_vis[u].count - t->killed : 0;
    if (t->died) {
        bs_vis[u].count = 0;
        bs_vis[u].dead = 1;
    }
    bgfx_unit_count(u, bs_vis[u].count);
}

/* The spell's picture for spell ICNs that are drawn on a unit (CalculateSpellPosition). */
static int spos_kind(const char *icn)
{
    if (!strcmp(icn, "SHIELD"))
        return BGFX_SPOS_SHIELD;
    if (!strcmp(icn, "BLIND"))
        return BGFX_SPOS_BLIND;
    if (!strcmp(icn, "STONSKIN") || !strcmp(icn, "STELSKIN"))
        return BGFX_SPOS_SKIN;
    if (!strcmp(icn, "REDDEATH"))
        return BGFX_SPOS_REDDEATH;
    if (!strcmp(icn, "MAGIC08"))
        return BGFX_SPOS_MAGIC08;
    return BGFX_SPOS_CENTRE;
}

/* For certain spells the picture is mirrored with the creature. */
static BOOL reflect_icn(const char *icn)
{
    return !strcmp(icn, "SHIELD") || !strcmp(icn, "REDDEATH") || !strcmp(icn, "MAGIC08");
}

/* ---------------------------------------------------------------- generic animations */

/* RedrawTroopWithFrameAnimation */
static void troop_frames(int u, const char *icn, int m82, int anim)
{
    int n, k = -1, kind = spos_kind(icn);
    BOOL flip = !strcmp(icn, "SHIELD") && bgfx_unit_reflected(u);
    ULONG t0;
    if (anim == A_WINCE)
        bgfx_unit_wince(u);
    else if (anim == A_RESURRECT)
        bgfx_unit_anim_back(u, BSEQ_DEATH);
    if (!bgfx_fx_load(0, icn) || !(n = bgfx_fx_count(0))) {
        bs_snd(m82, SFX_PRI_HIGH);
        bs_wait_idle();
        return;
    }
    bs_snd(m82, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (k < n - 1) {
        int f = due(t0, D_SPELL);
        if (f > n - 1)
            f = n - 1;
        if (f != k) {
            WORD x, y;
            k = f;
            bgfx_spell_pos(u, kind, 0, k, &x, &y);
            bgfx_fx_sprite(0, 0, k, x, y, flip);
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)n * D_SPELL);
    bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
    if (anim != A_NONE)
        bs_wait_idle();
}

/* RedrawTargetsWithFrameAnimation(targets, icn, m82, wnce): the picture on every target. */
static void targets_frames(const char *icn, int m82, BOOL wnce)
{
    int n, k = -1, i, kind = spos_kind(icn);
    BOOL refl = reflect_icn(icn);
    ULONG t0;
    if (wnce) {
        for (i = 0; i < ntg; i++) {
            int u = tg[i].unit;
            if (tg[i].resist || u < 0)
                continue;
            if (tg[i].died) {
                bs_blow_add(bs_mon_sound(u, BS_SND_KILL));
                bgfx_unit_kill(u);
            } else if (tg[i].damage) {
                bs_blow_add(bs_mon_sound(u, BS_SND_WNCE));
                bgfx_unit_wince(u);
            }
        }
        bs_blow_play();
    }
    if (bgfx_fx_load(0, icn) && (n = bgfx_fx_count(0)) > 0) {
        bs_snd(m82, SFX_PRI_HIGH);
        t0 = bgfx_time();
        while (k < n - 1) {
            int f = due(t0, D_SPELL);
            if (f > n - 1)
                f = n - 1;
            if (f != k) {
                k = f;
                for (i = 0; i < ntg && i < BGFX_FX_SPRITES; i++) {
                    WORD x, y;
                    if (tg[i].resist)
                        continue;
                    bgfx_spell_pos(tg[i].unit, kind, 0, k, &x, &y);
                    bgfx_fx_sprite(i, 0, k, x, y, refl && bgfx_unit_reflected(tg[i].unit));
                }
            }
            bs_frames(1);
        }
        wait_until(t0 + (ULONG)n * D_SPELL);
        bgfx_fx_clear();
    } else
        bs_snd(m82, SFX_PRI_HIGH);
    bs_wait_idle();
}

/* RedrawTargetsWithFrameAnimation(dst, targets, icn, m82, repeat): the picture on the cell,
 * the damaged targets wince meanwhile. */
static void cell_frames(int dst, const char *icn, int m82, int repeat)
{
    int n, k = -1, i, total;
    WORD cx, cy;
    ULONG t0;
    for (i = 0; i < ntg; i++)
        if (!tg[i].resist && tg[i].damage)
            bgfx_unit_wince(tg[i].unit);
    bs_snd(m82, SFX_PRI_HIGH);
    if (!bgfx_fx_load(0, icn) || !(n = bgfx_fx_count(0)) || dst < 0)
        return;
    cell_centre(dst, &cx, &cy);
    total = n * (repeat + 1);
    t0 = bgfx_time();
    while (k < total - 1) {
        int f = due(t0, D_SPELL);
        if (f > total - 1)
            f = total - 1;
        if (f != k) {
            WORD ox, oy;
            k = f;
            bgfx_fx_info(0, k % n, &ox, &oy, NULL, NULL);
            bgfx_fx_sprite(0, 0, k % n, (WORD)(cx + ox), (WORD)(cy + oy), FALSE);
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)total * D_SPELL);
    bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
}

/* _redrawActionWincesKills: the dead die, the damaged wince, the immune are mentioned. */
static void winces_kills(void)
{
    int i;
    for (i = 0; i < ntg; i++) {
        int u = tg[i].unit;
        if (tg[i].resist || u < 0)
            continue;
        if (tg[i].died) {
            bgfx_unit_kill(u);
            bs_blow_add(bs_mon_sound(u, BS_SND_KILL));
        } else if (tg[i].damage) {
            bgfx_unit_wince(u);
            bs_blow_add(bs_mon_sound(u, BS_SND_WNCE));
        }
    }
    bs_blow_play();
    bs_wait_idle();
}

/* ---------------------------------------------------------------- the spells */

/* _redrawActionColdRingSpell: two mirrored halves around the cell */
static void cold_ring(int dst)
{
    int n, k = -1, i;
    WORD cx, cy;
    ULONG t0;
    for (i = 0; i < ntg; i++)
        if (!tg[i].resist && tg[i].damage)
            bgfx_unit_wince(tg[i].unit);
    bs_snd(bs_spell_sound(SPELL_COLDRING), SFX_PRI_HIGH);
    if (!bgfx_fx_load(0, "COLDRING") || !(n = bgfx_fx_count(0)) || dst < 0)
        return;
    cell_centre(dst, &cx, &cy);
    t0 = bgfx_time();
    while (k < n - 1) {
        int f = due(t0, D_SPELL);
        if (f > n - 1)
            f = n - 1;
        if (f != k) {
            WORD ox, oy;
            UWORD w;
            k = f;
            bgfx_fx_info(0, k, &ox, &oy, &w, NULL);
            bgfx_fx_sprite(0, 0, k, (WORD)(cx + ox), (WORD)(cy + oy), FALSE);
            bgfx_fx_sprite(1, 0, k, (WORD)(cx - (WORD)w - ox), (WORD)(cy + oy), TRUE);
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)n * D_SPELL);
    bgfx_fx_clear();
}

/* _redrawActionElementalStormSpell: the storm tiles over the whole battlefield */
static void elemental_storm(void)
{
    int n, k = -1, i;
    ULONG t0;
    for (i = 0; i < ntg; i++)
        if (!tg[i].resist && tg[i].damage)
            bgfx_unit_wince(tg[i].unit);
    bs_snd(bs_spell_sound(SPELL_ELEMENTALSTORM), SFX_PRI_HIGH);
    if (!bgfx_fx_load(0, "STORM") || !(n = bgfx_fx_count(0)))
        return;
    t0 = bgfx_time();
    while (k < 59) {
        int f = due(t0, D_SPELL), x, y, s = 0;
        if (f > 59)
            f = 59;
        if (f != k) {
            k = f;
            for (x = 0; x * 54 < BGFX_W; x++)
                for (y = 0; y * 54 < BGFX_FIELD_H && s < BGFX_FX_SPRITES; y++) {
                    int id = (k + x * 3 + y) % n;
                    WORD ox, oy;
                    bgfx_fx_info(0, id, &ox, &oy, NULL, NULL);
                    bgfx_fx_sprite(s++, 0, id, (WORD)(x * 54 + ox), (WORD)(y * 54 + oy), FALSE);
                }
        }
        bs_frames(1);
    }
    wait_until(t0 + 60UL * D_SPELL);
    bgfx_fx_clear();
}

/* _redrawActionDeathWaveSpell: the battlefield heaves from left to right */
static void death_wave(int strength)
{
    int pos = -1;
    ULONG t0, h = bs_snd(M82_MNRDEATH, SFX_PRI_HIGH);
    (void)h;
    t0 = bgfx_time();
    while (pos < BGFX_W + 38) {
        int p = 5 + 5 * due(t0, D_DISRUPT);
        if (p != pos) {
            pos = p;
            bgfx_wave(pos < BGFX_W + 38 ? pos : 0, pos < BGFX_W + 38 ? strength : 0);
        }
        bs_frames(1);
    }
    bgfx_wave(0, 0);
    bs_frames(1);
}

/* _redrawActionHolyShoutSpell: the battlefield turns dark red and back (fheroes2 blurs it too) */
static void holy_shout(int strength)
{
    int k = -1;
    ULONG t0;
    (void)strength;
    bs_snd(M82_MASSCURS, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (k < 19) {
        int f = due(t0, 150);
        if (f > 19)
            f = 19;
        if (f != k) {
            int e;
            k = f;
            if (k != 10) {
                e = k < 10 ? k : 19 - k;
                bgfx_palette_fx(BGFX_PAL_DARKRED, e < 9 ? 30 + 25 * e : 255);
            }
        }
        bs_frames(1);
    }
    wait_until(t0 + 20UL * 150);
    bgfx_palette_fx(BGFX_PAL_NONE, 0);
}

/* _redrawActionArmageddonSpell: whiter and whiter, then red, and the ground shakes */
static void armageddon(void)
{
    int k = 0, n = 0;
    ULONG t0, h = bs_snd(M82_ARMGEDN, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (k < 9) {
        int f = due(t0, D_SPELL) + 1;
        if (f > 9)
            f = 9;
        if (f != k) {
            k = f;
            bgfx_palette_fx(BGFX_PAL_WHITEN, k);
        }
        bs_frames(1);
    }
    bgfx_palette_fx(BGFX_PAL_RED, 0);
    t0 = bgfx_time();
    k = -1;
    /* while the sound lasts (2 s without sound) */
    while ((h ? sfx_playing(h) : bgfx_time() < t0 + 2000) && n++ < 400) {
        int f = due(t0, D_SPELL);
        if (f != k) {
            k = f;
            bgfx_shake((WORD)(bgfx_random(0, 28) - 14), (WORD)(bgfx_random(0, 22) - 11));
        }
        bs_frames(1);
    }
    bgfx_shake(0, 0);
    bgfx_palette_fx(BGFX_PAL_NONE, 0);
    bs_frames(1);
}

/* the castle pieces as an event leaves them */
static void siege_apply(const BattleEvent *e)
{
    if (e->type == BE_DESTROYED) {
        bs_siege_destroyed(e->a);
        return;
    }
    if (e->a > 0 && e->a < BGFX_SIEGE_PARTS)
        bs_vsiege.cond[e->a] = (UBYTE)e->value2;
    if (e->flags & BEF_DESTROYED)
        bs_siege_destroyed(e->a);
    else
        bgfx_siege(&bs_vsiege);
}

/* redrawActionEarthquakeSpellPart1/2: the ground shakes, the hit pieces vanish in clouds */
static void earthquake(const BattleEvent *const *ev, int n)
{
    int f = -1, i, cnt, half;
    ULONG t0;
    bs_snd(M82_ERTHQUAK, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (f < 17) {
        int s = due(t0, D_SPELL);
        if (s > 17)
            s = 17;
        if (s != f) {
            f = s;
            bgfx_shake((WORD)(bgfx_random(0, 28) - 14), (WORD)(bgfx_random(0, 22) - 11));
        }
        bs_frames(1);
    }
    bgfx_shake(0, 0);
    if (!bgfx_fx_load(0, "LICHCLOD") || !(cnt = bgfx_fx_count(0))) {
        for (i = 0; i < n; i++)
            siege_apply(ev[i]);
        return;
    }
    half = cnt / 2;
    bs_snd(M82_CATSND02, SFX_PRI_HIGH);
    f = -1;
    t0 = bgfx_time();
    while (f < cnt - 1) {
        int s = due(t0, D_SPELL);
        if (s > cnt - 1)
            s = cnt - 1;
        if (s != f) {
            int k = 0;
            if (f < half && s >= half) /* the pieces change at the biggest cloud */
                for (i = 0; i < n; i++)
                    siege_apply(ev[i]);
            f = s;
            for (i = 0; i < n && k + 1 < BGFX_FX_SPRITES; i++) {
                int x, y;
                WORD ox, oy;
                if (ev[i]->type != BE_EARTHQUAKE)
                    continue;
                battle_siege_target_point((unsigned)ev[i]->a, 1, &x, &y);
                bgfx_fx_info(0, f, &ox, &oy, NULL, NULL);
                bgfx_fx_sprite(k++, 0, f, (WORD)(x + ox), (WORD)(y + oy), FALSE);
                if (ev[i]->a == BS_BRIDGE && f >= 2) {
                    bgfx_fx_info(0, f - 2, &ox, &oy, NULL, NULL);
                    bgfx_fx_sprite(k++, 0, f - 2, (WORD)(x - 45 + ox), (WORD)(y + 65 + oy), FALSE);
                }
            }
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)cnt * D_SPELL);
    bgfx_fx_clear();
}

/* the end of a bolt on the unit: the middle of its rectangle's top */
static void bolt_target(int u, WORD *x, WORD *y)
{
    WORD rx, ry, rw;
    bgfx_unit_rect(u, &rx, &ry, &rw, NULL);
    *x = (WORD)(rx + rw / 2);
    *y = ry;
}

/* _redrawLightningOnTargets: bolt by bolt, each growing across the battlefield with the
 * screen lit up, then the sparks on every target. */
static void lightning(int side, const int *units, int nu)
{
    WORD px[BATTLE_MAX_UNITS + 1][2];
    int np = 0, i, n, k;
    ULONG t0;
    if (!bgfx_cast_pos(side, &px[0][0], &px[0][1]))
        return;
    np = 1;
    for (i = 0; i < nu && np <= BATTLE_MAX_UNITS; i++)
        bolt_target(units[i], &px[np][0], &px[np][1]), np++;
    if (np < 2)
        return;
    bs_snd(np > 2 ? M82_CHAINLTE : M82_LIGHTBLT, SFX_PRI_HIGH);
    for (i = 1; i < np; i++) {
        WORD sx = px[i - 1][0], sy = px[i - 1][1], ex = px[i][0], ey = px[i][1];
        BOOL horiz = (sx > ex ? sx - ex : ex - sx) > (sy > ey ? sy - ey : ey - sy);
        BOOL fwd = horiz ? ex > sx : ey > sy;
        LONG rx = 0, ry = 0, rw = BGFX_W, rh = BGFX_FIELD_H;
        int last = -1;
        if (horiz) {
            if (fwd)
                rw = sx;
            else
                rx = sx, rw = BGFX_W - sx;
        } else {
            if (fwd)
                rh = sy;
            else
                ry = sy, rh = BGFX_FIELD_H - sy;
        }
        bgfx_bolt(sx, sy, ex, ey);
        t0 = bgfx_time();
        while ((horiz && rw < BGFX_W) || (!horiz && rh < BGFX_FIELD_H)) {
            int s = due(t0, D_DISRUPT);
            while (last < s && ((horiz && rw < BGFX_W) || (!horiz && rh < BGFX_FIELD_H))) {
                last++;
                if (horiz) {
                    rw += 100;
                    if (!fwd)
                        rx -= 100;
                    if (rx < 0)
                        rx = 0;
                    if (rw > BGFX_W)
                        rw = BGFX_W;
                } else {
                    rh += 100;
                    if (!fwd)
                        ry -= 100;
                    if (ry < 0)
                        ry = 0;
                    if (rh > BGFX_FIELD_H)
                        rh = BGFX_FIELD_H;
                }
            }
            bgfx_bolt_roi((WORD)rx, (WORD)ry, (WORD)(rx + rw), (WORD)(ry + rh));
            bgfx_palette_fx(BGFX_PAL_FLASH, 0);
            bs_frames(1);
        }
        /* the last step drawn in full */
        bgfx_bolt_roi(0, 0, BGFX_W, BGFX_FIELD_H);
        bs_frames(1);
    }
    /* a moment to see the whole bolt */
    wait_until(bgfx_time() + 100);
    bgfx_bolt_off();
    bgfx_palette_fx(BGFX_PAL_NONE, 0);
    if (bgfx_fx_load(1, "SPARKS") && (n = bgfx_fx_count(1)) > 0) {
        k = -1;
        t0 = bgfx_time();
        while (k < n - 1) {
            int f = due(t0, D_DISRUPT);
            if (f > n - 1)
                f = n - 1;
            if (f != k) {
                UWORD w;
                k = f;
                bgfx_fx_info(1, k, NULL, NULL, &w, NULL);
                for (i = 1; i < np && i < BGFX_FX_SPRITES; i++)
                    bgfx_fx_sprite(i, 1, k, (WORD)(px[i][0] - w / 2), px[i][1], FALSE);
            }
            bs_frames(1);
        }
        wait_until(t0 + (ULONG)n * D_DISRUPT);
    }
    bgfx_fx_clear();
}

/* _redrawRaySpell: the ray's pictures along the line from the hero, left on the way */
static void ray(int side, int u, const char *icn, int m82, int size)
{
    static WORD path[96][2];
    WORD sx, sy, tx, ty;
    int n, np, i = 0, k;
    ULONG t0;
    if (!bgfx_cast_pos(side, &sx, &sy) || !bgfx_fx_load(0, icn) || !(n = bgfx_fx_count(0)))
        return;
    bgfx_unit_centre(u, &tx, &ty);
    np = bgfx_line_points(sx, sy, tx, ty, (UWORD)size, path, 96);
    bs_snd(m82, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (i < np) {
        int s = due(t0, D_DISRUPT) + 1;
        while (i < s && i < np) {
            UWORD w, h;
            k = i * n / np;
            if (bgfx_fx_info(0, k, NULL, NULL, &w, &h) && i < BGFX_FX_SPRITES)
                bgfx_fx_sprite(i, 0, k, (WORD)(path[i][0] - w / 2), (WORD)(path[i][1] - h / 2), FALSE);
            i++;
        }
        bs_frames(1);
    }
    bgfx_fx_clear();
}

/* _redrawActionDisruptingRaySpell part 2: the target ripples */
static void ripple_unit(int u)
{
    int f = 0;
    ULONG t0 = bgfx_time();
    bgfx_unit_hide_count(u, TRUE);
    while (f < 60) {
        int amp;
        f = 1 + due(t0, D_DISRUPT);
        if (f >= 60)
            break;
        amp = (f < 60 - f ? f : 60 - f) / 3;
        if (amp > 3)
            amp = 3;
        bgfx_unit_ripple(u, amp, -(f * 163) / 10, 0);
        bs_frames(1);
    }
    bgfx_unit_fx_off(u);
    bgfx_unit_hide_count(u, FALSE);
}

/* _redrawActionTeleportSpell: ripples away from the top, appears at dst from the bottom */
static void teleport(int u, int dst)
{
    int f = 0, phase;
    ULONG t0, h;
    bgfx_unit_hide_count(u, TRUE);
    h = bs_snd(M82_TELPTOUT, SFX_PRI_HIGH);
    t0 = bgfx_time();
    for (phase = 0; phase < 2; phase++) {
        f = 0;
        while (f < 25 || (h && sfx_playing(h) && f < 80)) {
            int amp, cut = 0;
            f = 1 + due(t0, D_DISRUPT);
            if (f < 25) {
                if (!phase) {
                    amp = f / 2 < 3 ? f / 2 : 3;
                    if (f > 25 - 7)
                        cut = 256 * (f - 25 + 7) / 7;
                    bgfx_unit_ripple(u, amp, -(f * 2445) / 100, cut);
                } else {
                    amp = (25 - f) / 2 < 3 ? (25 - f) / 2 : 3;
                    if (f < 7)
                        cut = 256 * (7 - f) / 7;
                    bgfx_unit_ripple(u, amp, ((f + 25) * 2445) / 100, cut);
                }
            } else if (!phase)
                bgfx_unit_ripple(u, 0, 0, 256); /* gone */
            else
                bgfx_unit_fx_off(u);
            bs_frames(1);
        }
        if (!phase) {
            bgfx_unit_fx_off(u);
            bgfx_unit_place(u, dst, bs_bt->u[u].reflect);
            bs_vis[u].head = (BYTE)dst;
            bs_vis[u].reflect = bs_bt->u[u].reflect;
            bgfx_unit_ripple(u, 3, 0, 256); /* not seen yet */
            h = bs_snd(M82_TELPTIN, SFX_PRI_HIGH);
            t0 = bgfx_time();
        }
    }
    bgfx_unit_fx_off(u);
    bgfx_unit_hide_count(u, FALSE);
}

/* _redrawActionSummonElementalSpell: the elemental fades in */
static void summon(int u)
{
    int a = 0;
    ULONG t0;
    bs_snd(M82_SUMNELM, SFX_PRI_HIGH);
    bgfx_unit_fade(u, 0);
    t0 = bgfx_time();
    while (a <= 255 - 20) {
        a = 20 * (1 + due(t0, D_SPELL));
        bgfx_unit_fade(u, a * 16 / 255);
        bs_frames(1);
    }
    bgfx_unit_fx_off(u);
}

/* redrawActionMirrorImageSpell: the image (unseen until now) slides out of the original to its
 * place, 5 pixels per BATTLE_SPELL_DELAY */
static void mirror_image(int owner, int image)
{
    WORD ox, oy, ix, iy;
    LONG dx, dy, d2, len = 0, steps, k = 0;
    ULONG t0;
    bgfx_cell_pos(bs_bt->u[owner].head, &ox, &oy);
    bgfx_cell_pos(bs_bt->u[image].head, &ix, &iy);
    dx = ox - ix;
    dy = oy - iy;
    d2 = dx * dx + dy * dy;
    while ((len + 1) * (len + 1) <= d2)
        len++;
    steps = len / 5 > 0 ? len / 5 : 1;
    bgfx_unit_hide_count(image, TRUE);
    bgfx_unit_shift(image, (int)dx, (int)dy);
    bgfx_unit_fx_off(image); /* SetCustomAlpha( 255 ) */
    bs_snd(M82_MIRRORIM, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (k < steps) {
        k = due(t0, D_SPELL);
        if (k > steps)
            k = steps;
        bgfx_unit_shift(image, (int)(dx * (steps - k) / steps), (int)(dy * (steps - k) / steps));
        bs_frames(1);
    }
    bgfx_unit_shift(image, 0, 0);
    bgfx_unit_hide_count(image, FALSE);
    bs_status_top("The mirror image is created.");
}

/* _redrawActionBloodLustSpell: red flushes over the unit and away */
static void bloodlust(int u)
{
    int f = 0;
    ULONG t0, h = bs_snd(M82_BLOODLUS, SFX_PRI_HIGH);
    t0 = bgfx_time();
    bgfx_unit_hide_count(u, TRUE);
    while (f < 20) {
        f = due(t0, 1800 / 20);
        if (f >= 20)
            break;
        bgfx_unit_tint(u, BGFX_TINT_RED, (f <= 10 ? 20 * f : 400 - 20 * f) * 16 / 255);
        bs_frames(1);
    }
    bgfx_unit_fx_off(u);
    bgfx_unit_hide_count(u, FALSE);
    wait_sound(h, 50);
}

/* _redrawActionStoneSpell (the Medusa's gaze): the unit greys */
static void petrify(int u)
{
    int f = 0;
    ULONG t0, h = bs_snd(M82_PARALIZE, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (f < 25) {
        f = due(t0, D_SPELL);
        if (f >= 25)
            break;
        bgfx_unit_tint(u, BGFX_TINT_GRAY, 10 * f * 16 / 255);
        bs_frames(1);
    }
    bgfx_unit_fx_off(u);
    bgfx_unit_stone(u, TRUE);
    wait_sound(h, 50);
}

/* RedrawMissileAnimation from (sx, sy) to unit u with the missile ICN (its pictures by angle,
 * from 90 down to -90 degrees) */
static void missile(const char *icn, WORD sx, WORD sy, int u)
{
    static WORD pts[96][2];
    WORD tx, ty, ox, oy, dx, dy;
    UWORD w, h;
    LONG ang;
    int id, n, i = -1, first, cnt;
    BOOL rev;
    ULONG t0;
    if (!bgfx_fx_load(2, icn) || !(cnt = bgfx_fx_count(2)))
        return;
    bgfx_unit_centre(u, &tx, &ty);
    ang = bgfx_angle(sx, sy, tx, ty);
    id = cnt > 1 ? (int)(((9000 - ang) * (cnt - 1) + 9000) / 18000) : 0;
    if (id < 0)
        id = 0;
    if (id >= cnt)
        id = cnt - 1;
    bgfx_fx_info(2, id, &ox, &oy, &w, &h);
    rev = sx > tx;
    dx = (WORD)(rev ? w / 2 : -(w / 2));
    dy = (WORD)(sy > ty ? h / 2 : -(h / 2));
    n = bgfx_line_points(sx, sy, (WORD)(tx + dx), (WORD)(ty + dy), (UWORD)(w > 25 ? w : 25), pts, 96);
    first = 1; /* the first position is not shown */
    ox = (WORD)(rev ? -(WORD)w - ox : ox);
    oy = (WORD)(ang > 0 ? -(WORD)h - oy : oy);
    t0 = bgfx_time();
    while (first + i < n - 1) {
        int f = due(t0, D_MISSILE);
        if (first + f > n - 1)
            f = n - 1 - first;
        if (f != i) {
            i = f;
            bgfx_fx_sprite(0, 2, id, (WORD)(pts[first + i][0] + ox), (WORD)(pts[first + i][1] + oy), rev);
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)(n - first) * D_MISSILE);
    bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
}

/* _redrawActionArrowSpell: the archer's arrow from the hero */
static void magic_arrow(int side, int u)
{
    WORD sx, sy;
    bs_snd(M82_MAGCAROW, SFX_PRI_HIGH);
    if (bgfx_cast_pos(side, &sx, &sy))
        missile("ARCH_MSL", sx, sy, u);
}

/* _redrawActionResurrectSpell: a dead unit rises (its death backwards), the yin-yang */
static void resurrect(int u, int spell)
{
    BOOL was_dead = u < bs_nvis && bs_vis[u].dead;
    if (u >= bs_nvis)
        return;
    if (was_dead) {
        bgfx_unit_place(u, bs_bt->u[u].head, bs_bt->u[u].reflect);
        bgfx_unit_count(u, bs_bt->u[u].count);
        bs_vis_set(u);
        bgfx_unit_anim_back(u, BSEQ_DEATH);
        bs_wait_idle();
    }
    bs_snd(bs_spell_sound(spell), SFX_PRI_HIGH);
    troop_frames(u, "YINYANG", -1, A_NONE);
    bgfx_unit_count(u, bs_bt->u[u].count);
    bs_vis_set(u);
}

/* ---------------------------------------------------------------- the cast */

static const char *single_icn(int spell)
{
    switch (spell) {
    case SPELL_BLESS: return "BLESS";
    case SPELL_BLIND: return "BLIND";
    case SPELL_CURE: return "MAGIC01";
    case SPELL_SLOW: return "MAGIC02";
    case SPELL_SHIELD: return "SHIELD";
    case SPELL_HASTE: return "HASTE";
    case SPELL_CURSE: return "CURSE";
    case SPELL_ANTIMAGIC: return "MAGIC06";
    case SPELL_DISPEL: return "MAGIC07";
    case SPELL_STONESKIN: return "STONSKIN";
    case SPELL_STEELSKIN: return "STELSKIN";
    case SPELL_PARALYZE: return "PARALYZE";
    case SPELL_HYPNOTIZE: return "HYPNOTIZ";
    case SPELL_DRAGONSLAYER: return "DRAGSLAY";
    case SPELL_BERSERKER: return "BERZERK";
    default: return NULL;
    }
}

static const char *mass_icn(int spell)
{
    switch (spell) {
    case SPELL_MASSSHIELD: return "SHIELD";
    case SPELL_MASSCURE: return "MAGIC01";
    case SPELL_MASSHASTE: return "HASTE";
    case SPELL_MASSSLOW: return "MAGIC02";
    case SPELL_MASSBLESS: return "BLESS";
    case SPELL_MASSCURSE: return "CURSE";
    case SPELL_MASSDISPEL: return "MAGIC07";
    default: return NULL;
    }
}

/* isHeroCastDown: below the second row and close to the hero's side */
static BOOL cast_down(int cell, int side)
{
    if (cell < 0)
        return FALSE;
    return side == 0 ? (cell % 11) < cell / 11 - 2 : (10 - cell % 11) < cell / 11 - 2;
}

/* RedrawActionMonsterSpellCastStatus */
static void monster_status(int spell, int a, int t)
{
    char msg[128];
    ULONG ac = bs_vis[a].count ? bs_vis[a].count : bs_bt->u[a].count, tc = bs_vis[t].count ? bs_vis[t].count : 1;
    const char *an = bs_mname(a, ac), *tn = bs_mname(t, tc);
    switch (spell) {
    case SPELL_BLIND:
        bs_fmt(msg, sizeof msg, ac == 1 ? "The %s's attack blinds the %s!" : "The %s' attack blinds the %s!", (ULONG)an, (ULONG)tn);
        break;
    case SPELL_PETRIFY:
        bs_fmt(msg, sizeof msg, ac == 1 ? "The %s's gaze turns the %s to stone!" : "The %s' gaze turns the %s to stone!", (ULONG)an,
               (ULONG)tn);
        break;
    case SPELL_CURSE:
        bs_fmt(msg, sizeof msg, ac == 1 ? "The %s's curse falls upon the %s!" : "The %s' curse falls upon the %s!", (ULONG)an,
               (ULONG)tn);
        break;
    case SPELL_PARALYZE:
        bs_fmt(msg, sizeof msg, tc == 1 ? "The %s is paralyzed by the %s!" : "The %s are paralyzed by the %s!", (ULONG)tn, (ULONG)an);
        break;
    case SPELL_DISPEL:
        bs_fmt(msg, sizeof msg, ac == 1 ? "The %s dispels all good spells on your %s!" : "The %s dispel all good spells on your %s!",
               (ULONG)an, (ULONG)tn);
        break;
    default:
        bs_fmt(msg, sizeof msg, ac == 1 ? "The %s casts %s on the %s!" : "The %s cast %s on the %s!", (ULONG)an, (ULONG)si(spell)->name,
               (ULONG)tn);
        break;
    }
    bs_status_top(msg);
}

/* redrawActionSpellCastPart2's texts */
static void damage_status(int spell)
{
    ULONG killed = 0, total = 0, maxd = 0, n = 0;
    int i;
    char msg[128];
    const char *name = si(spell)->name;
    for (i = 0; i < ntg; i++)
        if (!tg[i].resist && tg[i].damage) {
            killed += tg[i].killed;
            total += tg[i].damage;
            if (tg[i].damage > maxd)
                maxd = tg[i].damage;
            n++;
        }
    if (!total)
        return;
    if (si(spell)->flags & (SPF_UNDEAD | SPF_ALIVE)) {
        const char *what = (si(spell)->flags & SPF_UNDEAD) ? "undead" : "living";
        if (n == 1) {
            bs_fmt(msg, sizeof msg, "The %s does %ld damage to one %s creature.", (ULONG)name, total, (ULONG)what);
            bs_status_top(msg);
            if (killed) {
                bs_fmt(msg, sizeof msg, killed == 1 ? "1 creature perishes." : "%ld creatures perish.", killed);
                bs_status_top(msg);
            }
        } else {
            bs_fmt(msg, sizeof msg, "The %s does %ld damage to all %s creatures.", (ULONG)name, maxd, (ULONG)what);
            bs_status_top(msg);
            if (killed)
                bs_fmt(msg, sizeof msg, "The %s does %ld damage, %ld creatures perish.", (ULONG)name, total, killed);
            else
                bs_fmt(msg, sizeof msg, "The %s does %ld damage.", (ULONG)name, total);
            bs_status_top(msg);
        }
        return;
    }
    if (killed)
        bs_fmt(msg, sizeof msg, killed == 1 ? "The %s does %ld damage. 1 creature perishes." : "The %s does %ld damage. %ld creatures perish.",
               (ULONG)name, total, killed);
    else
        bs_fmt(msg, sizeof msg, "The %s does %ld damage.", (ULONG)name, total);
    bs_status_top(msg);
}

int bs_animate_spell(const BattleEvents *ev, int i)
{
    const BattleEvent *e = &ev->ev[i];
    int spell = e->a, dst = e->b, side = e->side, caster = e->unit, j, last = i, first = -1, nv = 0;
    int victims[BATTLE_MAX_UNITS], tele_to = -1, summoned = -1, nquake = 0, mirrored = -1;
    const BattleEvent *quake[BGFX_SIEGE_PARTS];
    BOOL hero = caster < 0, mass = (si(spell)->flags & SPF_NOFOCUS) != 0, down = FALSE;
    const char *icn;
    char msg[128];

    bs_anim_begin(si(spell)->name);
    /* the spell's events */
    ntg = 0;
    for (j = i + 1; j < ev->n; j++) {
        const BattleEvent *f = &ev->ev[j];
        Tgt *t = NULL;
        int k;
        if (f->type == BE_EARTHQUAKE || f->type == BE_DESTROYED) {
            if (nquake < BGFX_SIEGE_PARTS)
                quake[nquake++] = f;
            last = j;
            continue;
        } else if (f->type == BE_TELEPORT) {
            tele_to = f->a;
        } else if (f->type == BE_SUMMON) {
            summoned = f->unit;
            mirrored = f->target; /* Mirror Image: the original */
        } else if (!(f->type == BE_RESIST || f->type == BE_SPELL_APPLY || (f->type == BE_DAMAGE && f->target < 0)))
            break;
        last = j;
        if (f->unit < 0 || f->type == BE_SUMMON)
            continue;
        for (k = 0; k < ntg; k++)
            if (tg[k].unit == f->unit)
                t = &tg[k];
        if (!t && ntg < BATTLE_MAX_UNITS) {
            t = &tg[ntg++];
            memset(t, 0, sizeof *t);
            t->unit = f->unit;
        }
        if (!t)
            continue;
        if (f->type == BE_RESIST)
            t->resist = 1;
        else if (f->type == BE_DAMAGE) {
            t->damage += f->value;
            t->killed += f->value2;
            if (f->flags & BEF_DIED)
                t->died = 1;
        } else if (f->type == BE_SPELL_APPLY)
            t->raised = f->value2;
    }
    for (j = 0; j < ntg; j++)
        if (!tg[j].resist) {
            if (first < 0)
                first = tg[j].unit;
            victims[nv++] = tg[j].unit;
        }

    /* the status line */
    if (hero) {
        int t = ntg ? tg[0].unit : -1;
        if (t >= 0 && dst >= 0 && (bs_bt->u[t].head == dst || bs_bt->u[t].tail == dst || bs_vis[t].head == dst))
            bs_fmt(msg, sizeof msg, "%s casts %s on the %s.", (ULONG)bs_force_name(side), (ULONG)si(spell)->name,
                   (ULONG)bs_mname(t, bs_vis[t].count ? bs_vis[t].count : 2));
        else
            bs_fmt(msg, sizeof msg, "%s casts %s.", (ULONG)bs_force_name(side), (ULONG)si(spell)->name);
        bs_status_top(msg);
    } else if (e->target >= 0)
        monster_status(spell, caster, e->target);

    if (summoned >= 0 && summoned < BATTLE_MAX_UNITS) {
        /* the elemental is there from the start, unseen */
        BgfxUnitDesc d;
        bs_unit_desc(summoned, &d);
        if (bgfx_unit_add(summoned, &d)) {
            bs_vis_set(summoned);
            if (summoned >= bs_nvis)
                bs_nvis = summoned + 1;
            bgfx_unit_fade(summoned, 0);
            first = summoned;
        }
    }

    /* redrawActionSpellCastPart1: the hero raises its hands */
    if (hero) {
        if (mass)
            bgfx_hero_anim(side, BGFX_HERO_CAST_MASS);
        else
            bgfx_hero_anim(side, (down = cast_down(dst, side)) ? BGFX_HERO_CAST_DOWN : BGFX_HERO_CAST_UP);
        wait_hero(side);
    }
    switch (spell) {
    case SPELL_FIREBALL: cell_frames(dst, "FIREBALL", bs_spell_sound(spell), 0); break;
    case SPELL_FIREBLAST: cell_frames(dst, "FIREBAL2", bs_spell_sound(spell), 0); break;
    case SPELL_METEORSHOWER: cell_frames(dst, "METEOR", bs_spell_sound(spell), 1); break;
    case SPELL_COLDRING: cold_ring(dst); break;
    case SPELL_DEATHRIPPLE: death_wave(7); break;
    case SPELL_DEATHWAVE: death_wave(14); break;
    case SPELL_HOLYWORD: holy_shout(16); break;
    case SPELL_HOLYSHOUT: holy_shout(24); break;
    case SPELL_ELEMENTALSTORM: elemental_storm(); break;
    case SPELL_ARMAGEDDON: armageddon(); break;
    case SPELL_EARTHQUAKE: earthquake(quake, nquake); break;
    default:
        if ((icn = mass_icn(spell)))
            targets_frames(icn, bs_spell_sound(spell), FALSE);
        break;
    }
    if (first >= 0 && !mass_icn(spell)) {
        if (si(spell)->flags & SPF_RESURRECT)
            resurrect(first, spell);
        else if ((icn = single_icn(spell)))
            troop_frames(first, icn, bs_spell_sound(spell), A_NONE);
        else
            switch (spell) {
            case SPELL_ARROW: magic_arrow(side, first); break;
            case SPELL_BLOODLUST: bloodlust(first); break;
            case SPELL_CHAINLIGHTNING: lightning(side, victims, nv); break;
            case SPELL_LIGHTNINGBOLT: lightning(side, &first, 1); break;
            case SPELL_COLDRAY:
                ray(side, first, "COLDRAY", M82_COLDRAY, 18);
                troop_frames(first, "ICECLOUD", -1, A_NONE);
                break;
            case SPELL_DISRUPTINGRAY:
                ray(side, first, "DISRRAY", M82_DISRUPTR, 24);
                ripple_unit(first);
                break;
            case SPELL_PETRIFY: petrify(first); break;
            case SPELL_SUMMONEELEMENT: case SPELL_SUMMONAELEMENT: case SPELL_SUMMONFELEMENT: case SPELL_SUMMONWELEMENT:
                summon(first);
                break;
            case SPELL_MIRRORIMAGE:
                if (summoned >= 0 && mirrored >= 0)
                    mirror_image(mirrored, summoned);
                break;
            case SPELL_TELEPORT:
                if (tele_to >= 0)
                    teleport(first, tele_to);
                break;
            default:
                bs_snd(bs_spell_sound(spell), SFX_PRI_HIGH);
                break;
            }
    } else if (first < 0 && !mass && spell != SPELL_FIREBALL && spell != SPELL_FIREBLAST && spell != SPELL_METEORSHOWER &&
               spell != SPELL_COLDRING)
        bs_snd(bs_spell_sound(spell), SFX_PRI_HIGH); /* nobody to show it on: the sound only */
    if (spell == SPELL_MIRRORIMAGE && summoned < 0)
        bs_status_top("Spell failed!"); /* no room for the image */
    if (hero) {
        bgfx_hero_anim(side, mass ? BGFX_HERO_CAST_MASS_RETURN : down ? BGFX_HERO_CAST_DOWN_RETURN : BGFX_HERO_CAST_UP_RETURN);
        wait_hero(side);
        bgfx_hero_anim(side, BGFX_HERO_STATIC);
    }

    /* RedrawActionResistSpell */
    for (j = 0; j < ntg; j++)
        if (tg[j].resist) {
            int u = tg[j].unit;
            ULONG c = bs_vis[u].count ? bs_vis[u].count : 1;
            bs_snd(M82_RSBRYFZL, SFX_PRI_HIGH);
            bs_fmt(msg, sizeof msg, c == 1 ? "The %s resists the spell!" : "The %s resist the spell!", (ULONG)bs_mname(u, c));
            bs_status_top(msg);
        }

    /* redrawActionSpellCastPart2: the damage */
    if (si(spell)->flags & SPF_DAMAGE) {
        if (spell == SPELL_DEATHRIPPLE || spell == SPELL_DEATHWAVE)
            targets_frames("REDDEATH", -1, TRUE);
        else if (spell == SPELL_HOLYWORD || spell == SPELL_HOLYSHOUT)
            targets_frames("MAGIC08", -1, TRUE);
        else
            winces_kills();
        for (j = 0; j < ntg; j++)
            if (!tg[j].resist)
                vis_damage(&tg[j]);
        damage_status(spell);
    }
    /* raised creatures counted, the rest in step with the rules */
    for (j = 0; j < ntg; j++) {
        int u = tg[j].unit;
        if (u >= 0 && u < bs_nvis && !tg[j].resist && alive_now(u) && !(si(spell)->flags & SPF_DAMAGE)) {
            bgfx_unit_count(u, bs_bt->u[u].count);
            bs_vis[u].count = bs_bt->u[u].count;
        }
    }
    bs_update_magic();
    bgfx_fx_clear();
    bgfx_fx_free(-1); /* the effect banks are loaded again for the next spell */
    bs_anim_end();
    return last;
}

/* ---------------------------------------------------------------- morale, luck, the Lich */

void bs_animate_morale(int u, BOOL good)
{
    char msg[96];
    ULONG c = bs_vis[u].count ? bs_vis[u].count : bs_bt->u[u].count;
    if (good)
        bs_fmt(msg, sizeof msg, "High morale enables the %s to attack again.", (ULONG)bs_mname(u, c));
    else
        bs_fmt(msg, sizeof msg, "Low morale causes the %s to freeze in panic.", (ULONG)bs_mname(u, c));
    bs_status_top(msg);
    bs_anim_begin(good ? "morale+" : "morale-");
    troop_frames(u, good ? "MORALEG" : "MORALEB", good ? M82_GOODMRLE : M82_BADMRLE, good ? A_NONE : A_WINCE);
    bgfx_fx_free(-1);
    bs_anim_end();
}

void bs_animate_luck(int u, BOOL good)
{
    char msg[96];
    ULONG c = bs_vis[u].count ? bs_vis[u].count : bs_bt->u[u].count, t0, h;
    int len, step = -1, n = 0;
    bs_fmt(msg, sizeof msg, good ? "Good luck shines on the %s." : "Bad luck descends on the %s.", (ULONG)bs_mname(u, c));
    bs_status_top(msg);
    bs_anim_begin(good ? "luck+" : "luck-");
    if (good) {
        /* the rainbow grows in 30 steps, then stays while the sound plays */
        len = bgfx_rainbow(u, bs_bt->u[u].side == 1);
        h = bs_snd(M82_GOODLUCK, SFX_PRI_HIGH);
        t0 = bgfx_time();
        while (n++ < 300) {
            int s = due(t0, D_MISSILE);
            if (s != step) {
                step = s;
                if (len)
                    bgfx_rainbow_show(0, (int)((LONG)len * (s + 1 < 30 ? s + 1 : 30) / 30));
            }
            if (s >= 30 && (h ? !sfx_playing(h) : s >= 60))
                break;
            bs_frames(1);
        }
        bgfx_rainbow_show(0, 0);
    } else {
        /* the cloud: 8 pictures over 2.2 s (the sound's length) */
        WORD rx, ry, rw, top = 0;
        int k = -1, i;
        h = bs_snd(M82_BADLUCK, SFX_PRI_HIGH);
        if (bgfx_fx_load(0, "CLOUDLUK")) {
            for (i = 0; i < bgfx_fx_count(0); i++) {
                WORD oy;
                if (bgfx_fx_info(0, i, NULL, &oy, NULL, NULL) && -oy > top)
                    top = (WORD)-oy;
            }
            bgfx_unit_rect(u, &rx, &ry, &rw, NULL);
            t0 = bgfx_time();
            while (k < 7 || (h && sfx_playing(h) && n < 150)) {
                int f = due(t0, 2200 / 8);
                n++;
                if (f > 7)
                    f = 7;
                if (f != k && f < bgfx_fx_count(0)) {
                    WORD ox, oy, y0 = (WORD)(ry + BATTLE_CELL_H + BATTLE_CELL_Y_OFFSET);
                    k = f;
                    bgfx_fx_info(0, k, &ox, &oy, NULL, NULL);
                    if (y0 < top)
                        y0 = top;
                    bgfx_fx_sprite(0, 0, k, (WORD)(rx + rw / 2 + ox), (WORD)(y0 + oy), FALSE);
                } else if (f != k)
                    k = f;
                bs_frames(1);
            }
            bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
        }
    }
    bgfx_fx_clear();
    bgfx_fx_free(-1);
    bs_anim_end();
}

void bs_lich_cloud(int target)
{
    int n, k = -1;
    ULONG t0;
    if (!bgfx_fx_load(0, "LICHCLOD") || !(n = bgfx_fx_count(0)))
        return;
    bs_anim_begin("lichcloud");
    t0 = bgfx_time();
    while (k < n - 1) {
        int f = due(t0, D_FRAME);
        if (f > n - 1)
            f = n - 1;
        if (f != k) {
            WORD x, y;
            k = f;
            bgfx_spell_pos(target, BGFX_SPOS_CENTRE, 0, k, &x, &y);
            bgfx_fx_sprite(0, 0, k, x, y, FALSE);
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)n * D_FRAME);
    bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
    bgfx_fx_free(0);
    bs_anim_end();
}

void bs_update_magic(void)
{
    int i;
    for (i = 0; i < bs_nvis && i < bs_bt->nunits; i++) {
        ULONG m = bs_bt->u[i].modes;
        int good = (m & (BU_GOOD_MAGIC | BU_ANTIMAGIC)) != 0, bad = (m & BU_BAD_MAGIC) != 0;
        bgfx_unit_magic(i, good && bad ? 3 : good ? 1 : bad ? 2 : 0);
        bgfx_unit_stone(i, (m & BU_STONE) && bs_bt->u[i].count);
    }
}

void bs_spell_end(void)
{
    bgfx_fx_clear();
    bgfx_fx_free(-1);
}

/* ---------------------------------------------------------------- sieges */

#define D_CATAPULT 90
#define D_BOULDER 40
#define D_CLOUD 40
#define D_BRIDGE 90

/* a smoke cloud (and the falling bridge's second one) at (x, y), pictures f0 .. f1 - 1 */
static void cloud(const char *icn, int x, int y, int f0, int f1, BOOL bridge)
{
    int f = f0 - 1, cnt;
    ULONG t0;
    if (!bgfx_fx_load(1, icn) || !(cnt = bgfx_fx_count(1)))
        return;
    t0 = bgfx_time();
    while (f < f1 - 1) {
        int s = f0 + due(t0, D_CLOUD);
        if (s > f1 - 1)
            s = f1 - 1;
        if (s != f) {
            WORD ox, oy;
            f = s;
            if (f < cnt && bgfx_fx_info(1, f, &ox, &oy, NULL, NULL))
                bgfx_fx_sprite(0, 1, f, (WORD)(x + ox), (WORD)(y + oy), FALSE);
            else
                bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
            if (bridge && f >= 2 && f - 2 < cnt && bgfx_fx_info(1, f - 2, &ox, &oy, NULL, NULL))
                bgfx_fx_sprite(1, 1, f - 2, (WORD)(x - 45 + ox), (WORD)(y + 65 + oy), FALSE);
        }
        bs_frames(1);
    }
    wait_until(t0 + (ULONG)(f1 - f0) * D_CLOUD);
    bgfx_fx_sprite(0, -1, -1, 0, 0, FALSE);
    bgfx_fx_sprite(1, -1, -1, 0, 0, FALSE);
}

void bs_animate_catapult(const BattleEvent *e)
{
    static const short arc_h[BS_COUNT] = { 0, 220, 216, 204, 208, 206, 206, 216, 290, 0, 0 };
    int target = e->a, hit = e->b != 0, f = -1, n, tx, ty, i, k, cnt, step;
    LONG dx, dy, h;
    ULONG t0;
    bs_anim_begin("catapult");
    /* the catapult swings */
    bs_snd(M82_CATSND00, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (f < 4) {
        int s = due(t0, D_CATAPULT) + 1;
        if (s > 5)
            s = 5;
        if (s != f) {
            f = s;
            bgfx_catapult_frame(f);
        }
        if (f >= 5)
            break;
        bs_frames(1);
    }
    /* the boulder's arc (GetArcPoints) */
    battle_siege_target_point((unsigned)target, hit, &tx, &ty);
    dx = tx - 30;
    dy = ty - 290;
    step = (int)(dx / 30);
    if (step < 1)
        step = 1;
    h = target > 0 && target < BS_COUNT && arc_h[target] ? arc_h[target] : 0;
    if (!h) {
        LONG d2 = dx * dx + dy * dy, r = 0;
        while ((r + 1) * (r + 1) <= d2)
            r++;
        h = r * 55 / 100;
    }
    n = (int)(dx / step) + 1;
    if (bgfx_fx_load(2, "BOULDER") && (cnt = bgfx_fx_count(2)) > 0 && dx > 0) {
        k = -1;
        t0 = bgfx_time();
        while (k < n - 1) {
            int s = due(t0, D_BOULDER);
            if (s > n - 1)
                s = n - 1;
            if (s != k) {
                LONG t;
                WORD x, y;
                for (i = k + 1; i <= s; i++)
                    if (f < 9)
                        bgfx_catapult_frame(++f);
                k = s;
                t = (LONG)k * step;
                x = (WORD)(30 + t);
                y = (WORD)(290 + (dy * t + (dy >= 0 ? dx / 2 : -dx / 2)) / dx - (4 * h * t * (dx - t) + dx * dx / 2) / (dx * dx));
                bgfx_fx_sprite(2, 2, k % cnt, x, y, FALSE);
            }
            bs_frames(1);
        }
        bgfx_fx_sprite(2, -1, -1, 0, 0, FALSE);
    }
    /* the cloud, the piece hit changes at its biggest */
    bs_snd(M82_CATSND02, SFX_PRI_HIGH);
    if (hit) {
        BOOL bridge = target == BS_BRIDGE && (e->flags & BEF_DESTROYED);
        cloud("LICHCLOD", tx, ty, 0, bridge ? 6 : 5, bridge);
        siege_apply(e);
        cloud("LICHCLOD", tx, ty, bridge ? 6 : 5, bgfx_fx_count(1) + (bridge ? 2 : 0), bridge);
    } else
        cloud("SMALCLOD", tx, ty, 0, bgfx_fx_load(1, "SMALCLOD") ? bgfx_fx_count(1) : 0, FALSE);
    bgfx_catapult_frame(0);
    bgfx_fx_free(-1);
    bs_anim_end();
}

void bs_animate_tower(const BattleEvent *e)
{
    static const char *const names[3] = { "Left Turret", "Ballista", "Right Turret" };
    int u = e->unit, x, y;
    char msg[128];
    const char *name = e->a >= 0 && e->a < 3 ? names[e->a] : "Ballista";
    if (u < 0 || u >= bs_nvis)
        return;
    bs_anim_begin("tower");
    battle_tower_port((unsigned)e->a, &x, &y);
    bs_snd(M82_KEEPSHOT, SFX_PRI_HIGH);
    missile("ORC__MSL", (WORD)x, (WORD)y, u); /* the keep's missile is the orc's */
    /* RedrawActionTowerPart2 */
    ntg = 1;
    memset(&tg[0], 0, sizeof tg[0]);
    tg[0].unit = (BYTE)u;
    tg[0].damage = e->value;
    tg[0].killed = e->value2;
    tg[0].died = (e->flags & BEF_DIED) != 0;
    if (!e->value)
        bs_snd(M82_RSBRYFZL, SFX_PRI_HIGH);
    winces_kills();
    vis_damage(&tg[0]);
    bs_fmt(msg, sizeof msg, "%s does %ld damage.", (ULONG)name, e->value);
    if (e->value2) {
        char more[64];
        bs_fmt(more, sizeof more, e->value2 == 1 ? " 1 %s perishes." : " %ld %s perish.", (ULONG)e->value2,
               (ULONG)bs_mname(u, e->value2));
        if (e->value2 == 1)
            bs_fmt(more, sizeof more, " 1 %s perishes.", (ULONG)bs_mname(u, 1));
        strncat(msg, more, sizeof msg - strlen(msg) - 1);
    }
    bs_status_top(msg);
    bgfx_fx_free(-1);
    bs_anim_end();
}

void bs_animate_bridge(BOOL down)
{
    int f = -1;
    ULONG t0;
    if (bs_vsiege.bridge == BRIDGE_DESTROYED)
        return;
    bs_anim_begin(down ? "bridge-down" : "bridge-up");
    if (down)
        bs_snd(M82_DRAWBRG, SFX_PRI_HIGH);
    t0 = bgfx_time();
    while (f < 2) {
        int s = due(t0, D_BRIDGE);
        if (s > 2)
            s = 2;
        if (s != f) {
            f = s;
            bgfx_bridge_frame(down ? 23 - f : 21 + f);
        }
        bs_frames(1);
    }
    wait_until(t0 + 3UL * D_BRIDGE);
    bs_vsiege.bridge = (UBYTE)(down ? BRIDGE_DOWN : BRIDGE_UP);
    bgfx_siege(&bs_vsiege);
    bgfx_bridge_frame(-1);
    if (!down)
        bs_snd(M82_DRAWBRG, SFX_PRI_HIGH);
    bs_anim_end();
}
