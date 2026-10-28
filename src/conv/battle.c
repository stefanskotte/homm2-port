/* The battle screen's graphics banks (formats: battledef.h).
 *
 * The monster animation tables are a port of fheroes2's Bin_Info::MonsterAnimInfo
 * (agg/bin_info.cpp: the FRM.BIN parser and its per-monster fixes) and of
 * AnimationReference (battle/battle_animation.cpp: how the BIN parts combine into the
 * sequences of each animation state). fheroes2 is GPL-2.0-or-later, as is this file.
 *
 * Not ported: the Iron/Steel Golem and Swordsman fixes that rely on extra frames fheroes2
 * paints itself (game_assets.cpp); the original data is used for those. */
#include "battle.h"

#include <math.h>
#include <string.h>

#include "battledef.h"
#include "icn.h"
#include "io.h"
#include "planar.h"

/* ---------------------------------------------------------------- H2OB banks */

/* Append a whole ICN as an H2OB bank (the format of banks.h) to o. */
static void put_obj(OutBuf *o, const uint8_t *d, size_t len, const Quant *q)
{
    int n = icn_count(d, len), i;
    OutBuf blob;
    ob_init(&blob);
    ob_bytes(o, "H2OB", 4);
    ob_be16(o, (unsigned)(n > 0 ? n : 0));
    ob_be16(o, 0);
    for (i = 0; i < n; i++) {
        Sprite s;
        uint32_t img = 0xFFFFFFFFu, mask = 0xFFFFFFFFu, shadow = 0xFFFFFFFFu;
        int frames = d[6 + i * 13 + 8] & 0x1F;
        if (icn_decode(d, len, i, &s) == 0) {
            size_t k, np = (size_t)s.w * s.h;
            int opaque = 0, shade = 0;
            uint8_t *pix = xmalloc(np ? np : 1), *keep = xmalloc(np ? np : 1);
            for (k = 0; k < np; k++) {
                opaque += s.kind[k] == PX_OPAQUE;
                shade += s.kind[k] == PX_SHADOW;
                pix[k] = s.kind[k] == PX_OPAQUE ? q->map[s.pix[k]] : s.pix[k];
                keep[k] = s.kind[k] == PX_OPAQUE;
            }
            if (conv_rtg) {
                if (opaque || shade) { /* no separate shadow: all in the runs; mask: their length */
                    img = chunky_put_sprite(&blob, pix, s.kind, s.w, s.h);
                    mask = (uint32_t)blob.len - img;
                }
            } else if (opaque) {
                img = planar_put_image(&blob, pix, keep, s.w, s.h);
                mask = planar_put_mask(&blob, s.kind, PX_OPAQUE, s.w, s.h, 0);
            }
            if (shade && !conv_rtg)
                shadow = planar_put_mask(&blob, s.kind, PX_SHADOW, s.w, s.h, 0);
            ob_be16(o, (unsigned)(uint16_t)s.ox);
            ob_be16(o, (unsigned)(uint16_t)s.oy);
            ob_be16(o, s.w);
            ob_be16(o, s.h);
            free(pix);
            free(keep);
            sprite_free(&s);
        } else {
            ob_be16(o, 0);
            ob_be16(o, 0);
            ob_be16(o, 0);
            ob_be16(o, 0);
        }
        ob_u8(o, (unsigned)frames);
        ob_u8(o, 0);
        ob_be16(o, 0);
        ob_be32(o, img);
        ob_be32(o, mask);
        ob_be32(o, shadow);
    }
    ob_be32(&blob, 0); /* a drawer may read one word past a sprite */
    ob_be32(o, (uint32_t)blob.len);
    ob_bytes(o, blob.buf, blob.len);
    ob_free(&blob);
}

unsigned long icn_write_obj(Agg *const *aggs, int naggs, const Quant *q, const char *base,
                            const char *(*outpath)(const char *name))
{
    char name[32];
    size_t len;
    uint8_t *d;
    OutBuf o;
    unsigned long n;
    snprintf(name, sizeof name, "%s.ICN", base);
    if (!(d = agg_load_any(aggs, naggs, name, &len))) {
        fprintf(stderr, "h2conv: warning: %s missing\n", name);
        return 0;
    }
    ob_init(&o);
    put_obj(&o, d, len, q);
    snprintf(name, sizeof name, "%s.obj", base);
    ob_save(&o, outpath(name));
    n = (unsigned long)o.len;
    ob_free(&o);
    free(d);
    return n;
}

/* ---------------------------------------------------------------- FRM.BIN (bin_info.cpp) */

/* Bin_Info::MonsterAnimInfo::ANIM_TYPE */
enum {
    A_MOVE_START, A_MOVE_TILE_START, A_MOVE_MAIN, A_MOVE_TILE_END, A_MOVE_STOP, A_MOVE_ONE, A_TEMPORARY, A_STATIC,
    A_IDLE1, A_IDLE2, A_IDLE3, A_IDLE4, A_IDLE5, A_DEATH, A_WINCE_UP, A_WINCE_END,
    A_ATTACK1, A_ATTACK1_END, A_DOUBLEHEX1, A_DOUBLEHEX1_END, A_ATTACK2, A_ATTACK2_END, A_DOUBLEHEX2, A_DOUBLEHEX2_END,
    A_ATTACK3, A_ATTACK3_END, A_DOUBLEHEX3, A_DOUBLEHEX3_END,
    A_SHOOT1, A_SHOOT1_END, A_SHOOT2, A_SHOOT2_END, A_SHOOT3, A_SHOOT3_END,
    A_COUNT
};

#define MAXF 32

typedef struct {
    int n;
    int v[MAXF];
} Vec;

typedef struct {
    int eye_x, eye_y;
    Vec xoff[7];
    unsigned idle_count;
    double idle_prio[5];
    unsigned idle_delay, move_speed, shoot_speed, flight_speed;
    int proj[3][2];
    int nangles;
    double angles[12];
    int tc_left, tc_right;
    Vec frames[A_COUNT];
} AnimInfo;

/* Monster ids used by the fixes (fheroes2 Monster::MonsterType). */
enum {
    M_ARCHER = 2, M_RANGER, M_SWORDSMAN = 6, M_MASTER_SWORDSMAN, M_PALADIN = 10, M_CRUSADER, M_GOBLIN, M_ORC,
    M_ORC_CHIEF, M_WOLF, M_OGRE, M_OGRE_LORD, M_TROLL, M_WAR_TROLL, M_DWARF = 22, M_BATTLE_DWARF, M_ELF,
    M_GRAND_ELF, M_DRUID, M_GREATER_DRUID, M_UNICORN, M_CENTAUR = 30, M_HALFLING = 39, M_BOAR, M_MAGE = 44,
    M_ARCHMAGE, M_GIANT, M_TITAN, M_LICH = 55, M_POWER_LICH, M_ROGUE = 58, M_NOMAD, M_MEDUSA = 62,
    M_EARTH_ELEMENT, M_AIR_ELEMENT, M_FIRE_ELEMENT, M_WATER_ELEMENT
};

/* Monster speeds (src/game/monster.c, fheroes2 monster_info.cpp), for the upgrade speed-ups. */
static const uint8_t speed_of[BATTLE_MONSTERS] = {
    2, 2, 2, 4, 4, 5, 4, 5, 6, 7, 5, 6, 4, 2, 3, 6, 2, 4, 4, 5, 5, 4, 2, 4, 4, 6, 5, 6, 5, 7, 4, 6, 4, 4,
    6, 2, 4, 5, 6, 3, 6, 2, 3, 4, 5, 6, 4, 6, 4, 2, 4, 4, 5, 4, 5, 5, 6, 4, 5, 6, 5, 6, 4, 3, 6, 5, 4,
};

static int s8(uint8_t v) { return v < 128 ? v : v - 256; }
static int le_s16(const uint8_t *p) { return (int16_t)rd_le16(p); }
static double le_float(const uint8_t *p)
{
    uint32_t u = rd_le32(p);
    float f;
    memcpy(&f, &u, 4);
    return f;
}

static void vec_add(Vec *v, int k)
{
    int i;
    for (i = 0; i < v->n; i++)
        v->v[i] += k;
}

static void vec_resize(Vec *v, int n)
{
    int i;
    if (n > MAXF)
        n = MAXF;
    for (i = v->n; i < n; i++)
        v->v[i] = 0;
    v->n = n;
}

static void vec_erase_first(Vec *v)
{
    int i;
    for (i = 1; i < v->n; i++)
        v->v[i - 1] = v->v[i];
    v->n--;
}

static int parse_bin(int id, const uint8_t *d, size_t len, AnimInfo *a)
{
    int i, f, speed_diff = 0;
    static const int plus3[] = { M_ORC, M_ORC_CHIEF, M_OGRE, M_OGRE_LORD, M_DWARF, M_BATTLE_DWARF, M_UNICORN,
                                 M_CENTAUR, M_BOAR, M_LICH, M_POWER_LICH, M_ROGUE };

    memset(a, 0, sizeof *a);
    if (len != 821)
        return -1;
    a->eye_x = le_s16(d + 1);
    a->eye_y = le_s16(d + 3);
    for (i = 0; i < 7; i++) {
        a->xoff[i].n = 16;
        for (f = 0; f < 16; f++)
            a->xoff[i].v[f] = s8(d[5 + i * 16 + f]);
    }
    a->idle_count = d[117] > 5 ? 5 : d[117];
    for (i = 0; i < (int)a->idle_count; i++)
        a->idle_prio[i] = le_float(d + 118 + i * 4);
    a->idle_delay = rd_le32(d + 158);
    a->move_speed = rd_le32(d + 162);
    a->shoot_speed = rd_le32(d + 166);
    a->flight_speed = rd_le32(d + 170);
    for (i = 0; i < 3; i++) {
        a->proj[i][0] = le_s16(d + 174 + i * 4);
        a->proj[i][1] = le_s16(d + 176 + i * 4);
    }
    switch (id) {
    case M_ARCHER: case M_RANGER:
        a->proj[0][0] -= 30, a->proj[0][1] += 5, a->proj[1][0] -= 46, a->proj[1][1] -= 5, a->proj[2][0] -= 30, a->proj[2][1] -= 40;
        break;
    case M_ORC: case M_ORC_CHIEF:
        for (i = 0; i < 3; i++)
            a->proj[i][0] -= 20, a->proj[i][1] = -36;
        break;
    case M_TROLL: case M_WAR_TROLL:
        a->proj[0][0] -= 30, a->proj[0][1] -= 5, a->proj[1][0] -= 14, a->proj[1][1]--, a->proj[2][0] -= 15, a->proj[2][1] -= 19;
        break;
    case M_ELF: case M_GRAND_ELF:
        a->proj[0][0] -= 19, a->proj[0][1] += 22, a->proj[1][0] -= 40, a->proj[1][1]--, a->proj[2][0] -= 19, a->proj[2][1] = -54;
        break;
    case M_DRUID: case M_GREATER_DRUID:
        a->proj[0][0] -= 12, a->proj[0][1] += 23, a->proj[1][0] -= 20, a->proj[2][0] -= 7, a->proj[2][1] -= 21;
        break;
    case M_CENTAUR:
        a->proj[0][0] -= 24, a->proj[0][1] += 31, a->proj[1][0] -= 32, a->proj[1][1] += 2, a->proj[2][0] -= 24, a->proj[2][1] -= 27;
        break;
    case M_HALFLING:
        a->proj[0][0] -= 7, a->proj[0][1] += 11, a->proj[1][0] -= 21, a->proj[1][1] += 10, a->proj[2][0] -= 9, a->proj[2][1] -= 14;
        break;
    case M_MAGE: case M_ARCHMAGE:
        a->proj[0][1] -= 2, a->proj[2][1] += 2;
        break;
    case M_TITAN:
        a->proj[0][0] -= 10, a->proj[0][1] += 22, a->proj[1][0] -= 20, a->proj[1][1] += 8, a->proj[2][0] -= 15, a->proj[2][1] -= 22;
        break;
    case M_LICH: case M_POWER_LICH:
        a->proj[0][0] -= 5, a->proj[0][1] += 6, a->proj[1][0] -= 16, a->proj[1][1] -= 9, a->proj[2][0] -= 9, a->proj[2][1] -= 7;
        break;
    default:
        break;
    }
    a->nangles = d[186] > 12 ? 12 : d[186];
    for (i = 0; i < a->nangles; i++)
        a->angles[i] = le_float(d + 187 + i * 4);
    a->tc_left = (int32_t)rd_le32(d + 235);
    a->tc_right = (int32_t)rd_le32(d + 239);
    for (i = 0; i < A_COUNT; i++) {
        int n = d[243 + i] > 16 ? 16 : d[243 + i];
        a->frames[i].n = n;
        for (f = 0; f < n; f++)
            a->frames[i].v[f] = d[277 + i * 16 + f];
    }

    if (id == M_WOLF) { /* incorrect frame in the lower attack */
        if (a->frames[A_ATTACK3].n == 3 && a->frames[A_ATTACK3].v[0] == 16)
            a->frames[A_ATTACK3].v[0] = 2;
        if (a->frames[A_ATTACK3_END].n == 3 && a->frames[A_ATTACK3_END].v[2] == 16)
            a->frames[A_ATTACK3_END].v[2] = 2;
    }
    if ((id == M_DWARF || id == M_BATTLE_DWARF) && a->frames[A_DEATH].n == 8) {
        a->frames[A_DEATH].n = 7;
        for (f = 0; f < 7; f++)
            a->frames[A_DEATH].v[f] = 49 + f;
    }

    /* Upgrades sharing the base unit's FRM file move (and shoot) faster. */
    switch (id) {
    case 3: case 5: case 7: case 9: case 11: case 14: case 17: case 19: case 23: case 25: case 27: case 34:
    case 42: case 45: case 50: case 52: case 54: case 56:
        speed_diff = speed_of[id] - speed_of[id - 1];
        break;
    case M_EARTH_ELEMENT: case M_AIR_ELEMENT: case M_WATER_ELEMENT:
        speed_diff = speed_of[id] - speed_of[M_FIRE_ELEMENT];
        break;
    default:
        break;
    }
    if (speed_diff) {
        a->move_speed = (unsigned)((1 - 0.12 * speed_diff) * a->move_speed);
        if (id == M_RANGER)
            a->shoot_speed = (unsigned)(a->shoot_speed * 0.78);
        else
            a->shoot_speed = (unsigned)((1 - 0.08 * speed_diff) * a->shoot_speed);
    }

    if (a->xoff[A_MOVE_STOP].v[0] == 0 && a->xoff[A_MOVE_TILE_END].v[0] != 0)
        a->xoff[A_MOVE_STOP].v[0] = a->xoff[A_MOVE_TILE_END].v[0];
    for (i = A_MOVE_START; i <= A_MOVE_ONE; i++)
        vec_resize(&a->xoff[i], a->frames[i].n);
    if (a->xoff[A_MOVE_STOP].n == 1 && a->xoff[A_MOVE_STOP].v[0] == 0) {
        if (a->xoff[A_MOVE_TILE_END].n == 1 && a->xoff[A_MOVE_TILE_END].v[0] != 0)
            a->xoff[A_MOVE_STOP].v[0] = a->xoff[A_MOVE_TILE_END].v[0];
        else if (a->xoff[A_MOVE_TILE_START].n == 1 && a->xoff[A_MOVE_TILE_START].v[0] != 0)
            a->xoff[A_MOVE_STOP].v[0] = BATTLE_CELL_W + a->xoff[A_MOVE_TILE_START].v[0];
        else if (a->xoff[A_MOVE_MAIN].n > 0)
            a->xoff[A_MOVE_STOP].v[0] = a->xoff[A_MOVE_MAIN].v[a->xoff[A_MOVE_MAIN].n - 1];
    }
    /* TODO: Iron/Steel Golem movement fix (needs fheroes2's painted frames 40..45). */
    if ((id == M_OGRE || id == M_OGRE_LORD) && a->xoff[A_MOVE_MAIN].n == 9 && a->frames[A_MOVE_MAIN].n == 9) {
        vec_erase_first(&a->frames[A_MOVE_MAIN]);
        vec_erase_first(&a->xoff[A_MOVE_MAIN]);
    }
    for (i = 0; i < (int)(sizeof plus3 / sizeof *plus3); i++)
        if (id == plus3[i]) {
            static const int t[] = { A_MOVE_START, A_MOVE_TILE_START, A_MOVE_MAIN, A_MOVE_TILE_END, A_MOVE_STOP, A_MOVE_ONE };
            for (f = 0; f < 6; f++)
                vec_add(&a->xoff[t[f]], 3);
        }
    if (id == M_ARCHER || id == M_RANGER) {
        vec_add(&a->xoff[A_MOVE_MAIN], 1);
        vec_add(&a->xoff[A_MOVE_ONE], 1);
    }
    if ((id == M_PALADIN || id == M_CRUSADER) && a->xoff[A_MOVE_MAIN].n == 8 && a->frames[A_MOVE_MAIN].n == 8 &&
        a->xoff[A_MOVE_ONE].n >= 8)
        for (i = A_MOVE_MAIN; i <= A_MOVE_ONE; i += A_MOVE_ONE - A_MOVE_MAIN) {
            vec_add(&a->xoff[i], -1);
            a->xoff[i].v[4] -= 2;
            a->xoff[i].v[7]--;
        }
    if (id == M_GOBLIN) {
        vec_add(&a->xoff[A_MOVE_TILE_START], 6);
        vec_add(&a->xoff[A_MOVE_MAIN], 6);
        vec_add(&a->xoff[A_MOVE_STOP], 6);
        vec_add(&a->xoff[A_MOVE_ONE], 6);
    }
    if ((id == M_TROLL || id == M_WAR_TROLL) && a->xoff[A_MOVE_MAIN].n == 14 && a->xoff[A_MOVE_ONE].n == 14)
        for (i = A_MOVE_MAIN; i <= A_MOVE_ONE; i += A_MOVE_ONE - A_MOVE_MAIN) {
            vec_add(&a->xoff[i], 2);
            a->xoff[i].v[6]++;
            a->xoff[i].v[13]++;
        }
    if ((id == M_GIANT || id == M_TITAN) && a->xoff[A_MOVE_MAIN].n == 7 && a->xoff[A_MOVE_ONE].n == 7)
        for (i = A_MOVE_MAIN; i <= A_MOVE_ONE; i += A_MOVE_ONE - A_MOVE_MAIN) {
            a->xoff[i].v[0] += 3, a->xoff[i].v[1] += 2, a->xoff[i].v[2] += 2, a->xoff[i].v[5]++, a->xoff[i].v[6]++;
        }
    if (id == M_NOMAD && a->xoff[A_MOVE_MAIN].n == 8 && a->xoff[A_MOVE_ONE].n == 8) {
        a->xoff[A_MOVE_MAIN].v[2] -= 2;
        a->xoff[A_MOVE_ONE].v[2] -= 2;
    }
    if (id == M_MEDUSA && a->xoff[A_MOVE_MAIN].n == 15 && a->xoff[A_MOVE_ONE].n == 15)
        for (i = A_MOVE_MAIN; i <= A_MOVE_ONE; i += A_MOVE_ONE - A_MOVE_MAIN) {
            int *v = a->xoff[i].v;
            v[3] += 2, v[4] += 2, v[5]++, v[9]++, v[10] += 2, v[11]++, v[14]++;
        }
    if (id >= M_EARTH_ELEMENT && id <= M_WATER_ELEMENT && a->xoff[A_MOVE_MAIN].n == 8 && a->xoff[A_MOVE_ONE].n == 8)
        for (i = A_MOVE_MAIN; i <= A_MOVE_ONE; i += A_MOVE_ONE - A_MOVE_MAIN) {
            int *v = a->xoff[i].v;
            v[0] += 3, v[1] += 3, v[2] += 5, v[3] += 3, v[5]--, v[6]++, v[7]--;
        }
    if ((id == M_SWORDSMAN || id == M_MASTER_SWORDSMAN) && a->xoff[A_MOVE_START].n == 2 && a->xoff[A_MOVE_STOP].n == 1) {
        a->xoff[A_MOVE_START].v[0] = 0;
        a->xoff[A_MOVE_START].v[1] = BATTLE_CELL_W / 8;
        vec_add(&a->xoff[A_MOVE_MAIN], BATTLE_CELL_W / 4 + 3);
        a->xoff[A_MOVE_STOP].v[0] = BATTLE_CELL_W;
        /* TODO: fheroes2 also inserts a painted frame (45) into MOVE_MAIN and MOVE_ONE. */
    }

    if (!a->frames[A_MOVE_MAIN].n || !a->frames[A_STATIC].n || !a->frames[A_DEATH].n || !a->frames[A_WINCE_UP].n ||
        !a->frames[A_ATTACK1].n || !a->frames[A_ATTACK2].n || !a->frames[A_ATTACK3].n)
        return -1;
    return 0;
}

/* ---------------------------------------------------------------- sequences (battle_animation.cpp) */

typedef struct {
    Vec seq[BSEQ_COUNT];
    Vec off[BSEQ_COUNT];
    int nidle;
} Seqs;

static void append(Vec *t, const AnimInfo *a, int anim)
{
    int i;
    for (i = 0; i < a->frames[anim].n && t->n < MAXF; i++)
        t->v[t->n++] = a->frames[anim].v[i];
}

/* getCurrentFrameXOffset: offsets of the subsequences, frame by frame, 0 past their end. */
static void offsets(Vec *o, const Vec *seq, const AnimInfo *a, int s0, int s1, int s2)
{
    Vec cat = { 0, { 0 } };
    int sub[3], k, i;
    sub[0] = s0, sub[1] = s1, sub[2] = s2;
    for (k = 0; k < 3; k++)
        for (i = 0; i < a->xoff[sub[k]].n && cat.n < MAXF; i++)
            cat.v[cat.n++] = a->xoff[sub[k]].v[i];
    o->n = seq->n;
    for (i = 0; i < seq->n; i++)
        o->v[i] = i < cat.n ? cat.v[i] : 0;
}

static void build_seqs(const AnimInfo *a, Seqs *s)
{
    int i, ranged;
    memset(s, 0, sizeof *s);
    append(&s->seq[BSEQ_STATIC], a, A_STATIC);
    if (!s->seq[BSEQ_STATIC].n)
        s->seq[BSEQ_STATIC].v[s->seq[BSEQ_STATIC].n++] = 1;
    append(&s->seq[BSEQ_WINCE], a, A_WINCE_UP);
    append(&s->seq[BSEQ_WINCE], a, A_WINCE_END);
    append(&s->seq[BSEQ_WINCE_UP], a, A_WINCE_UP);
    append(&s->seq[BSEQ_WINCE_DOWN], a, A_WINCE_END);
    append(&s->seq[BSEQ_DEATH], a, A_DEATH);
    for (i = 0; i < (int)a->idle_count; i++)
        if (a->frames[A_IDLE1 + i].n)
            append(&s->seq[BSEQ_IDLE1 + s->nidle++], a, A_IDLE1 + i);
    if (s->nidle != (int)a->idle_count) /* fheroes2 then never idles */
        s->nidle = 0;
    append(&s->seq[BSEQ_MOVING], a, A_MOVE_TILE_START);
    append(&s->seq[BSEQ_MOVING], a, A_MOVE_MAIN);
    append(&s->seq[BSEQ_MOVING], a, A_MOVE_TILE_END);
    if (a->frames[A_MOVE_ONE].n)
        append(&s->seq[BSEQ_MOVE_QUICK], a, A_MOVE_ONE);
    else {
        append(&s->seq[BSEQ_MOVE_QUICK], a, A_MOVE_START);
        append(&s->seq[BSEQ_MOVE_QUICK], a, A_MOVE_MAIN);
        append(&s->seq[BSEQ_MOVE_QUICK], a, A_MOVE_STOP);
    }
    append(&s->seq[BSEQ_MOVE_START], a, A_MOVE_START);
    append(&s->seq[BSEQ_MOVE_START], a, A_MOVE_MAIN);
    append(&s->seq[BSEQ_MOVE_START], a, A_MOVE_TILE_END);
    append(&s->seq[BSEQ_MOVE_END], a, A_MOVE_TILE_START);
    append(&s->seq[BSEQ_MOVE_END], a, A_MOVE_MAIN);
    append(&s->seq[BSEQ_MOVE_END], a, A_MOVE_STOP);
    append(&s->seq[BSEQ_FLY_UP], a, A_MOVE_START);
    append(&s->seq[BSEQ_FLY_LAND], a, A_MOVE_STOP);
    append(&s->seq[BSEQ_MELEE_TOP], a, A_ATTACK1);
    append(&s->seq[BSEQ_MELEE_TOP_END], a, A_ATTACK1_END);
    append(&s->seq[BSEQ_MELEE_FRONT], a, A_ATTACK2);
    append(&s->seq[BSEQ_MELEE_FRONT_END], a, A_ATTACK2_END);
    append(&s->seq[BSEQ_MELEE_BOT], a, A_ATTACK3);
    append(&s->seq[BSEQ_MELEE_BOT_END], a, A_ATTACK3_END);
    ranged = a->frames[A_SHOOT2].n ? A_SHOOT1 : a->frames[A_DOUBLEHEX2].n ? A_DOUBLEHEX1 : -1;
    if (ranged >= 0) {
        int step = ranged == A_SHOOT1 ? 2 : 4; /* SHOOT1, SHOOT2.. are 2 apart; DOUBLEHEX1, 2.. 4 apart */
        for (i = 0; i < 3; i++) {
            append(&s->seq[BSEQ_RANGED_TOP + 2 * i], a, ranged + step * i);
            append(&s->seq[BSEQ_RANGED_TOP + 2 * i + 1], a, ranged + step * i + 1);
        }
    }
    for (i = 0; i < BSEQ_COUNT; i++)
        s->off[i].n = s->seq[i].n;
    offsets(&s->off[BSEQ_MOVE_START], &s->seq[BSEQ_MOVE_START], a, A_MOVE_START, A_MOVE_MAIN, A_MOVE_TILE_END);
    offsets(&s->off[BSEQ_MOVING], &s->seq[BSEQ_MOVING], a, A_MOVE_TILE_START, A_MOVE_MAIN, A_MOVE_TILE_END);
    offsets(&s->off[BSEQ_MOVE_END], &s->seq[BSEQ_MOVE_END], a, A_MOVE_TILE_START, A_MOVE_MAIN, A_MOVE_STOP);
    offsets(&s->off[BSEQ_MOVE_QUICK], &s->seq[BSEQ_MOVE_QUICK], a, A_MOVE_START, A_MOVE_MAIN, A_MOVE_STOP);
}

/* ---------------------------------------------------------------- monster banks */

static unsigned long write_monster(Agg *const *aggs, int naggs, const Quant *q, unsigned id,
                                   const char *(*outpath)(const char *name), int *nframes_out)
{
    char name[32];
    size_t len, blen;
    uint8_t *d, *bin;
    AnimInfo a;
    Seqs s;
    OutBuf o;
    int i, k, total = 0, nicn;
    unsigned long n;

    snprintf(name, sizeof name, "%s.ICN", battle_monster_icn(id));
    d = agg_load_any(aggs, naggs, name, &len);
    bin = agg_load_any(aggs, naggs, battle_monster_bin(id), &blen);
    if (!d || !bin || parse_bin((int)id, bin, blen, &a) != 0) {
        fprintf(stderr, "h2conv: warning: no battle graphics for monster %u (%s)\n", id, name);
        free(d);
        free(bin);
        return 0;
    }
    build_seqs(&a, &s);
    nicn = icn_count(d, len);
    ob_init(&o);
    ob_bytes(&o, "H2MN", 4);
    ob_be16(&o, 1);
    ob_be16(&o, id);
    ob_be32(&o, 0); /* patched: offset of the H2OB bank */
    ob_be16(&o, (unsigned)(uint16_t)a.eye_x);
    ob_be16(&o, (unsigned)(uint16_t)a.eye_y);
    ob_be16(&o, a.move_speed);
    ob_be16(&o, a.shoot_speed);
    ob_be16(&o, a.flight_speed);
    ob_be16(&o, a.idle_delay);
    ob_be16(&o, (unsigned)(uint16_t)a.tc_left);
    ob_be16(&o, (unsigned)(uint16_t)a.tc_right);
    for (i = 0; i < 3; i++) {
        ob_be16(&o, (unsigned)(uint16_t)a.proj[i][0]);
        ob_be16(&o, (unsigned)(uint16_t)a.proj[i][1]);
    }
    ob_u8(&o, (unsigned)a.nangles);
    ob_u8(&o, (unsigned)s.nidle);
    for (i = 0; i < 12; i++)
        ob_be16(&o, (unsigned)(uint16_t)(int16_t)(i < a.nangles ? floor(a.angles[i] * 100 + 0.5) : 0));
    for (i = 0; i < 5; i++)
        ob_be16(&o, i < s.nidle ? (unsigned)(a.idle_prio[i] * 100) : 0);
    ob_be16(&o, BSEQ_COUNT);
    for (i = 0; i < BSEQ_COUNT; i++) {
        /* Frames the ICN lacks are dropped (fheroes2 would show an empty sprite). */
        int kept = 0;
        for (k = 0; k < s.seq[i].n; k++)
            if (s.seq[i].v[k] < nicn) {
                s.off[i].v[kept] = s.off[i].v[k];
                s.seq[i].v[kept++] = s.seq[i].v[k];
            }
        s.seq[i].n = s.off[i].n = kept;
        ob_be16(&o, (unsigned)total);
        ob_be16(&o, (unsigned)s.seq[i].n);
        total += s.seq[i].n;
    }
    ob_be16(&o, (unsigned)total);
    for (i = 0; i < BSEQ_COUNT; i++)
        for (k = 0; k < s.seq[i].n; k++)
            ob_u8(&o, (unsigned)s.seq[i].v[k]);
    ob_align(&o, 2);
    for (i = 0; i < BSEQ_COUNT; i++)
        for (k = 0; k < s.off[i].n; k++)
            ob_u8(&o, (unsigned)(uint8_t)(int8_t)s.off[i].v[k]);
    ob_align(&o, 2);
    ob_patch_be32(&o, 8, (uint32_t)o.len);
    put_obj(&o, d, len, q);
    snprintf(name, sizeof name, "%s.mon", battle_monster_icn(id));
    ob_save(&o, outpath(name));
    n = (unsigned long)o.len;
    ob_free(&o);
    free(d);
    free(bin);
    *nframes_out = nicn;
    return n;
}

void battle_write(Agg *const *aggs, int naggs, const Quant *q, const char *(*outpath)(const char *name))
{
    static const char *const misc[] = { "CMBTMISC", "TEXTBAR", "ARCH_MSL", "ORC__MSL", "TROLLMSL", "ELF__MSL",
                                        "DRUIDMSL", "HALFLMSL", "TITANMSL", "LICH_MSL" };
    unsigned long bg = 0, obj = 0, heroes = 0, mon = 0, biggest = 0, fx = 0;
    unsigned i, nmon = 0;
    char name[16];
    for (i = 0; i < BTERRAIN_COUNT; i++) {
        bg += icn_write_obj(aggs, naggs, q, battle_bg_icn(i), outpath);
        obj += icn_write_obj(aggs, naggs, q, battle_frng_icn(i), outpath);
    }
    obj += icn_write_obj(aggs, naggs, q, "FRNG0001", outpath);
    for (i = 1; i <= BATTLE_COVRS; i++) {
        snprintf(name, sizeof name, "COVR%04u", i);
        obj += icn_write_obj(aggs, naggs, q, name, outpath);
    }
    for (i = 0; i < 32; i++) {
        snprintf(name, sizeof name, "COBJ%04u", i);
        obj += icn_write_obj(aggs, naggs, q, name, outpath);
    }
    for (i = 0; i < sizeof misc / sizeof *misc; i++)
        obj += icn_write_obj(aggs, naggs, q, misc[i], outpath);
    for (i = 0; i < BATTLE_HERO_RACES; i++) {
        heroes += icn_write_obj(aggs, naggs, q, battle_hero_icn(i, 0), outpath);
        heroes += icn_write_obj(aggs, naggs, q, battle_hero_icn(i, 1), outpath);
    }
    for (i = 0; i < 7; i++)
        heroes += icn_write_obj(aggs, naggs, q, battle_flag_icn(i), outpath);
    for (i = 0; battle_fx_icn(i); i++)
        fx += icn_write_obj(aggs, naggs, q, battle_fx_icn(i), outpath);
    for (i = 1; i < BATTLE_MONSTERS; i++) {
        int nf = 0;
        unsigned long n = write_monster(aggs, naggs, q, i, outpath, &nf);
        if (n)
            nmon++;
        mon += n;
        if (n > biggest)
            biggest = n;
    }
    printf("  battle: %d backgrounds %lu KB, obstacles/bar/missiles %lu KB, heroes %lu KB, spells/dialogs %lu KB, "
           "%u monsters %lu KB (largest %lu KB)\n",
           BTERRAIN_COUNT, bg / 1024, obj / 1024, heroes / 1024, fx / 1024, nmon, mon / 1024, biggest / 1024);
}
