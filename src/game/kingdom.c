#include "kingdom.h"

#include <string.h>

void kingdom_init(Kingdom *k, int color, int race, int control)
{
    memset(k, 0, sizeof *k);
    k->color = (uint8_t)color;
    k->race = (uint8_t)race;
    k->control = (uint8_t)control;
    k->difficulty = DIFF_NORMAL;
    k->playing = color != C_NONE;
    k->lost_town_days = KINGDOM_LOST_TOWN_DAYS + 1;
}

/* Starting funds per difficulty as fheroes2 Cost {gold, wood, mercury, ore, sulfur, crystal,
 * gems}: one row per distinct set. */
static const uint16_t start_sets[5][7] = {
    { 10000, 30, 10, 30, 10, 10, 10 },
    { 7500, 20, 5, 20, 5, 5, 5 },
    { 5000, 10, 2, 10, 2, 2, 2 },
    { 2500, 5, 0, 5, 0, 0, 0 },
    { 0, 0, 0, 0, 0, 0, 0 }
};

void kingdom_start_resources(Kingdom *k, int difficulty, int is_ai)
{
    static const uint8_t human[5] = { 0, 1, 2, 3, 4 }, ai[5] = { 1, 1, 0, 0, 0 };
    const uint16_t *s;
    int i;

    if (difficulty < DIFF_EASY || difficulty > DIFF_IMPOSSIBLE)
        difficulty = DIFF_NORMAL;
    k->difficulty = (uint8_t)difficulty;
    k->control = is_ai ? CONTROL_AI : CONTROL_HUMAN;
    s = start_sets[is_ai ? ai[difficulty] : human[difficulty]];
    for (i = 0; i < 6; i++)
        k->res[i] = s[i + 1]; /* Cost order after gold = RS order */
    k->res[RS_GOLD] = s[0];
    kingdom_handicap(k->handicap, k->res);
}

void kingdom_handicap(int handicap, int32_t res[RS_COUNT])
{
    int32_t pct = handicap == HANDICAP_MILD ? 85 : handicap == HANDICAP_SEVERE ? 70 : 100;
    int i;

    for (i = 0; pct < 100 && i < RS_COUNT; i++) {
        int32_t v = (res[i] * pct + 99) / 100;
        if (v < res[i])
            res[i] = v;
    }
}

int32_t mine_income(int rs)
{
    switch (rs) {
    case RS_WOOD: case RS_ORE: return 2;
    case RS_MERCURY: case RS_SULFUR: case RS_CRYSTAL: case RS_GEMS: return 1;
    case RS_GOLD: return 1000;
    default: return 0;
    }
}

/* getResourceIncomeBonusForAI's getBonusForCastles. */
static void ai_castle_bonus(const Kingdom *k, const Castle *cs, int n, const uint8_t mines[RS_COUNT],
                            int32_t out[RS_COUNT])
{
    int i, market = 0;

    memset(out, 0, RS_COUNT * sizeof out[0]);
    for (i = 0; i < n; i++)
        if (cs[i].color == k->color && (cs[i].buildings & BUILD_MARKETPLACE))
            market = 1;
    for (i = 0; i < n; i++) {
        const Castle *c = &cs[i];
        int rare = -1;
        if (c->color != k->color)
            continue;
        out[RS_GOLD] += mine_income(RS_GOLD);
        if (!(c->buildings & DWELLING_MONSTER6) || !(c->buildings & BUILD_WELL))
            continue;
        switch (c->race) {
        case R_BARBARIAN: rare = RS_CRYSTAL; break;
        case R_SORCERESS: rare = RS_MERCURY; break;
        case R_WARLOCK:
            rare = RS_SULFUR;
            /* Black / Red / Green Dragons: 3 / 2 / 1 times the statue's 250 gold. */
            out[RS_GOLD] += building_profit(BUILD_STATUE, c->race) *
                            (c->buildings & DWELLING_UPGRADE7 ? 3 : c->buildings & DWELLING_UPGRADE6 ? 2 : 1);
            break;
        case R_WIZARD:
            rare = RS_GEMS;
            out[RS_GOLD] += building_profit(BUILD_STATUE, c->race) * (c->buildings & DWELLING_UPGRADE6 ? 3 : 1);
            break;
        default: break; /* knights and necromancers need no rare resources */
        }
        if (rare >= 0 && (market || mines[rare] > 0))
            out[rare] += mine_income(rare);
    }
}

void kingdom_income(const Kingdom *k, const Castle *cs, int n, const uint8_t mines[RS_COUNT],
                    int32_t extra_gold, int32_t out[RS_COUNT])
{
    int i;

    for (i = 0; i < RS_COUNT; i++)
        out[i] = mine_income(i) * (mines ? mines[i] : 0);
    for (i = 0; i < n; i++) {
        const Castle *c = &cs[i];
        if (c->color != k->color)
            continue;
        out[RS_GOLD] += building_profit(castle_is_castle(c) ? BUILD_CASTLE : BUILD_TENT, 0);
        if (c->buildings & BUILD_STATUE)
            out[RS_GOLD] += building_profit(BUILD_STATUE, 0);
        if ((c->buildings & BUILD_SPEC) && c->race == R_WARLOCK)
            out[RS_GOLD] += building_profit(BUILD_SPEC, R_WARLOCK);
    }
    out[RS_GOLD] += extra_gold;
    if (k->control == CONTROL_AI) {
        int32_t bonus[RS_COUNT];
        uint8_t none[RS_COUNT] = { 0 };
        memset(bonus, 0, sizeof bonus);
        switch (k->difficulty) {
        case DIFF_HARD:
            bonus[RS_GOLD] = mine_income(RS_GOLD) / 2;
            break;
        case DIFF_EXPERT:
            ai_castle_bonus(k, cs, n, mines ? mines : none, bonus);
            for (i = 0; i < RS_COUNT; i++)
                bonus[i] /= 2;
            bonus[RS_GOLD] += mine_income(RS_GOLD);
            break;
        case DIFF_IMPOSSIBLE:
            ai_castle_bonus(k, cs, n, mines ? mines : none, bonus);
            bonus[RS_GOLD] += mine_income(RS_GOLD) * 3 / 2;
            break;
        default:
            break;
        }
        for (i = 0; i < RS_COUNT; i++)
            out[i] += bonus[i];
        /* static_cast<int32_t>(gold * -0.25): truncation towards zero = -(gold / 4) in C99. */
        if (k->difficulty == DIFF_EASY)
            out[RS_GOLD] += -(out[RS_GOLD] / 4);
    }
    kingdom_handicap(k->handicap, out);
}

int kingdom_can_pay(const Kingdom *k, const int32_t cost[RS_COUNT])
{
    int i;
    for (i = 0; i < RS_COUNT; i++)
        if (cost[i] && k->res[i] < cost[i]) /* AllowPayment */
            return 0;
    return 1;
}

void kingdom_pay(Kingdom *k, const int32_t cost[RS_COUNT])
{
    int i;
    for (i = 0; i < RS_COUNT; i++) {
        k->res[i] -= cost[i];
        if (k->res[i] < 0) /* OddFundsResource trims */
            k->res[i] = 0;
    }
}

void kingdom_add(Kingdom *k, const int32_t funds[RS_COUNT])
{
    int i;
    for (i = 0; i < RS_COUNT; i++) {
        k->res[i] += funds[i];
        if (k->res[i] < 0) /* AddFundsResource trims */
            k->res[i] = 0;
    }
}

int32_t funds_quotient(const int32_t f[RS_COUNT], const int32_t d[RS_COUNT])
{
    int32_t r = d[RS_GOLD] ? f[RS_GOLD] / d[RS_GOLD] : f[RS_GOLD];
    int i;
    for (i = 0; i < RS_GOLD; i++)
        if (d[i] > 0 && f[i] / d[i] < r)
            r = f[i] / d[i];
    return r;
}
