/* The end of the game (see gameover.h). */
#include "gameover.h"

#include "campaign.h"

#include <stdio.h>
#include <string.h>

#include "acttext.h"
#include "action.h"
#include "mapinfo.h"
#include "monster.h"
#include "objinfo.h"
#include "tilestate.h"
#include "townrules.h"

static const char *const colour_names[6] = { "Blue", "Green", "Red", "Yellow", "Orange", "Purple" };

static const GoHooks *g_hooks;

void gameover_set_hooks(const GoHooks *hk)
{
    g_hooks = hk;
}

const GoHooks *gameover_hooks(void)
{
    return g_hooks;
}

static unsigned le16(const uint8_t *p) { return (unsigned)p[0] | (unsigned)p[1] << 8; }

/* The kingdoms of the map (Game::GetKingdomColors): bit per colour. */
static uint8_t kingdom_colors(const World *w)
{
    uint8_t m = 0;
    int c;
    for (c = 0; c < 6; c++)
        if (w->kingdoms[c].control != CONTROL_NONE)
            m |= (uint8_t)(1u << c);
    return m;
}

int gameover_in_game(const World *w, int c)
{
    return c >= 0 && c < 6 && w->kingdoms[c].control != CONTROL_NONE && w->kingdoms[c].playing;
}

/* Game::GetActualKingdomColors: the kingdoms still in the game. */
static uint8_t actual_colors(const World *w)
{
    uint8_t m = 0;
    int c;
    for (c = 0; c < 6; c++)
        if (gameover_in_game(w, c))
            m |= (uint8_t)(1u << c);
    return m;
}

static int castles_of(const World *w, int c)
{
    int k, n = 0;
    for (k = 0; k < w->ncastles; k++)
        n += w->castles[k].color == c;
    return n;
}

/* The hero on tile (x, y) as the map placed it, -1 if none. */
static int hero_on(const World *w, unsigned x, unsigned y)
{
    if ((int)x >= w->map.w || (int)y >= w->map.h || !w->hero_at)
        return -1;
    return w->hero_at[world_index(w, (int)x, (int)y)] - 1;
}

/* World::GetHeroes(id): the hero of that id on the map (not gone), -1 if none (in the pool:
 * Heroes::isAvailableForHire). */
static int hero_by_id(const World *w, unsigned id)
{
    int i;
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].st.id == id)
            return i;
    return -1;
}

static const char *hero_name_of(const World *w, unsigned id)
{
    int i;
    for (i = 0; i < w->nheroes; i++) /* a custom name stays with the hero */
        if (w->heroes[i].st.id == id)
            return w->heroes[i].name;
    return hero_name(id);
}

/* World::getCastleEntrance: the castle whose entrance is (x, y), -1 if none. */
static int castle_at(const World *w, unsigned x, unsigned y)
{
    int k;
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].x == (int)x && w->castles[k].y == (int)y)
            return k;
    return -1;
}

/* FillUnions: each side's colours are friends of one another. */
static void fill_unions(GameCond *g, uint8_t side1, uint8_t side2)
{
    int c;
    for (c = 0; c < 6; c++) {
        if (side1 & (1u << c))
            g->friends[c] = side1;
        else if (side2 & (1u << c))
            g->friends[c] = side2;
    }
}

void gameover_init(World *w)
{
    const uint8_t *h = w->map.info;
    GameCond *g = &w->cond;
    uint8_t kingdoms = 0, humans = 0, comps = 0;
    int c, skip_unions = 0, i;
    memset(g, 0, sizeof *g);
    for (c = 0; c < 6; c++) {
        g->friends[c] = (uint8_t)(1u << c);
        if (h[8 + c])
            kingdoms |= (uint8_t)(1u << c);
        if (h[14 + c])
            humans |= (uint8_t)(1u << c);
        if (h[20 + c])
            comps |= (uint8_t)(1u << c);
    }
    g->victory = h[29] <= VIC_COLLECT_GOLD ? h[29] : VIC_DEFEAT_EVERYONE; /* fheroes2 asserts on others */
    g->comp_also_wins = h[30] != 0;
    g->allow_normal = h[31] != 0;
    g->vparam[0] = (uint16_t)le16(h + 32);
    g->loss = h[34] <= LOSS_OUT_OF_TIME ? h[34] : LOSS_EVERYTHING;
    g->lparam[0] = (uint16_t)le16(h + 35);
    g->vparam[1] = (uint16_t)le16(h + 44);
    g->lparam[1] = (uint16_t)le16(h + 46);
    /* readMP2Map: a hero to keep (LOSS_HERO) owned by a colour only the computer plays makes
     * that colour the human player's ally against the others. The colour comes from the hero
     * sprite on the map's tile. */
    if (g->loss == LOSS_HERO && g->victory == VIC_DEFEAT_EVERYONE && mapinfo_count(humans) == 1 && g->lparam[0] < w->map.w &&
        g->lparam[1] < w->map.h) {
        const MapTile *t = &w->map.tiles[world_index(w, g->lparam[0], g->lparam[1])];
        const MapPart *p = mp2_main_part(&w->map, t);
        if (p && p->icn_type == ICN_MINIHERO) {
            unsigned col = p->index / 7 < 6 ? p->index / 7 : C_PURPLE;
            if (!(humans & (1u << col))) {
                fill_unions(g, (uint8_t)(humans | (1u << col)), (uint8_t)(comps ^ (1u << col)));
                g->victory = VIC_DEFEAT_OTHER_SIDE;
                skip_unions = 1;
            }
        }
    }
    if (g->victory == VIC_DEFEAT_OTHER_SIDE && !skip_unions) {
        uint8_t side1 = 0, side2 = 0;
        int n = 0, n1 = g->vparam[0];
        for (c = 0; c < 6; c++)
            n += (kingdoms >> c) & 1;
        if (n1 <= 0 || n1 >= n)
            g->victory = VIC_DEFEAT_EVERYONE; /* fheroes2 refuses such a map */
        else {
            for (c = 0, i = 0; c < 6; c++)
                if (kingdoms & (1u << c)) {
                    if (i++ < n1)
                        side1 |= (uint8_t)(1u << c);
                    else
                        side2 |= (uint8_t)(1u << c);
                }
            fill_unions(g, side1, side2);
        }
    }
    /* setHeroIdsForMapConditions: the heroes standing at the positions now. */
    g->win_hero = g->loss_hero = HERO_UNKNOWN;
    if (gameover_wins(w) & GO_WINS_HERO) {
        int k = hero_on(w, g->vparam[0], g->vparam[1]);
        if (k >= 0)
            g->win_hero = w->heroes[k].st.id;
    }
    if (gameover_loss(w) & GO_LOSS_HERO) {
        int k = hero_on(w, g->lparam[0], g->lparam[1]);
        if (k >= 0)
            g->loss_hero = w->heroes[k].st.id;
    }
    g->colors = kingdom_colors(w);
    campaign_update_conditions(w); /* a campaign scenario's alliances */
}

void gameover_after_load(World *w)
{
    w->cond.colors = actual_colors(w);
}

uint32_t gameover_wins(const World *w)
{
    const GameCond *g = &w->cond;
    uint32_t all = g->allow_normal ? GO_WINS_ALL : 0;
    switch (g->victory) {
    case VIC_CAPTURE_TOWN: return GO_WINS_TOWN | all;
    case VIC_KILL_HERO: return GO_WINS_HERO | all;
    case VIC_OBTAIN_ARTIFACT: return GO_WINS_ARTIFACT | all;
    case VIC_DEFEAT_OTHER_SIDE: return GO_WINS_SIDE;
    case VIC_COLLECT_GOLD: return GO_WINS_GOLD | all;
    default: return GO_WINS_ALL;
    }
}

uint32_t gameover_loss(const World *w)
{
    switch (w->cond.loss) {
    case LOSS_TOWN: return GO_LOSS_TOWN;
    case LOSS_HERO: return GO_LOSS_HERO;
    case LOSS_OUT_OF_TIME: return GO_LOSS_TIME;
    default: return GO_LOSS_ALL;
    }
}

/* Maps::FileInfo::WinsCompAlsoWins */
static int comp_also_wins(const World *w)
{
    return w->cond.comp_also_wins && (gameover_wins(w) & (GO_WINS_TOWN | GO_WINS_GOLD));
}

int gameover_kingdom_is_loss(const World *w, int c)
{
    return gameover_in_game(w, c) && kingdom_hero_count(w, (uint8_t)c) == 0 && castles_of(w, c) == 0;
}

static void capture_none(World *w, int tile, const GoHooks *hk)
{
    static ActionResult r; /* 3.4 KB: not on the stack */
    r.nchanged = 0;
    action_capture(w, tile, C_NONE, &r);
    if (hk && hk->tiles && r.nchanged)
        hk->tiles(r.changed, r.nchanged, hk->user);
}

void gameover_kingdom_lost(World *w, int c, const GoHooks *hk)
{
    TileState *s = tilestate_of(w);
    int i;
    if (!gameover_in_game(w, c))
        return;
    w->kingdoms[c].playing = 0;
    /* Heroes::Dismiss for each hero: off the map, back in the pool */
    for (i = 0; i < w->nheroes; i++)
        if (!w->heroes[i].gone && w->heroes[i].color == c) {
            world_remove_hero(w, i);
            if (hk && hk->hero_removed)
                hk->hero_removed(i, hk->user);
        }
    for (i = 0; i < w->ncastles; i++)
        if (w->castles[i].color == c)
            capture_none(w, world_index(w, w->castles[i].x, w->castles[i].y), hk);
    /* World::ResetCapturedObjects */
    for (i = 0; s && i < s->n; i++)
        if (s->meta[i].color == c)
            capture_none(w, s->meta[i].tile, hk);
}

/* World::KingdomIsWins */
static int is_wins(const World *w, int c, uint32_t cond)
{
    const GameCond *g = &w->cond;
    const Kingdom *k = &w->kingdoms[c];
    int human = k->control == CONTROL_HUMAN, i; /* Kingdom::isControlHuman */
    switch (cond) {
    case GO_WINS_ALL: { /* the kingdoms not lost (Kingdoms::GetNotLossColors) are this one */
        uint8_t m = 0;
        int o;
        for (o = 0; o < 6; o++)
            if (w->kingdoms[o].control != CONTROL_NONE && (kingdom_hero_count(w, (uint8_t)o) || castles_of(w, o)))
                m |= (uint8_t)(1u << o);
        return m == (1u << c);
    }
    case GO_WINS_TOWN: {
        int t = castle_at(w, g->vparam[0], g->vparam[1]);
        return (human || comp_also_wins(w)) && t >= 0 && w->castles[t].color == c;
    }
    case GO_WINS_HERO: {
        int hi;
        if (g->win_hero == HERO_UNKNOWN)
            return 0;
        /* available for hire, or hired by a human player */
        hi = hero_by_id(w, g->win_hero);
        return hi < 0 || (w->heroes[hi].color < 6 && w->kingdoms[w->heroes[hi].color].control == CONTROL_HUMAN);
    }
    case GO_WINS_ARTIFACT:
        for (i = 0; i < w->nheroes; i++) {
            const HeroStats *st = &w->heroes[i].st;
            if (w->heroes[i].gone || w->heroes[i].color != c)
                continue;
            if (g->vparam[0] == 0) { /* the Ultimate Artifact (Artifact::isUltimate) */
                unsigned a;
                for (a = ART_ULTIMATE_BOOK; a <= ART_GOLDEN_GOOSE; a++)
                    if (herostats_has_artifact(st, a))
                        return 1;
            } else if (herostats_has_artifact(st, g->vparam[0]))
                return 1;
        }
        return 0;
    case GO_WINS_SIDE:
        return (actual_colors(w) & (uint8_t)~g->friends[c]) == 0;
    case GO_WINS_GOLD:
        return (human || comp_also_wins(w)) && k->res[RS_GOLD] > 0 && (uint32_t)k->res[RS_GOLD] >= (uint32_t)g->vparam[0] * 1000u;
    default:
        return 0;
    }
}

/* World::KingdomIsLoss */
static int is_loss(const World *w, int c, uint32_t cond)
{
    const GameCond *g = &w->cond;
    switch (cond) {
    case GO_LOSS_ALL:
        return kingdom_hero_count(w, (uint8_t)c) == 0 && castles_of(w, c) == 0;
    case GO_LOSS_TOWN: {
        int t = castle_at(w, g->lparam[0], g->lparam[1]);
        return t >= 0 && w->castles[t].color != c;
    }
    case GO_LOSS_HERO: {
        int hi;
        if (g->loss_hero == HERO_UNKNOWN)
            return 0;
        /* available for hire, or hired by a computer player. fheroes2 keeps the exception for
         * an allied computer player to its campaigns; here it holds for the scenarios too
         * (RdHome's hero belongs to the human player's computer ally from the start). */
        hi = hero_by_id(w, g->loss_hero);
        return hi < 0 || (w->heroes[hi].color < 6 && w->kingdoms[w->heroes[hi].color].control == CONTROL_AI &&
                          !(g->friends[c] & (1u << w->heroes[hi].color)));
    }
    case GO_LOSS_TIME:
        return w->day > g->lparam[0];
    default:
        return 0;
    }
}

uint32_t gameover_kingdom_wins(const World *w, int c)
{
    static const uint32_t order[6] = { GO_WINS_ALL, GO_WINS_TOWN, GO_WINS_HERO, GO_WINS_ARTIFACT, GO_WINS_SIDE, GO_WINS_GOLD };
    uint32_t wins = gameover_wins(w), cc;
    int i;
    if (campaign_kingdom_wins(w, c, &cc)) /* the Dragon City scenario's own condition */
        return cc;
    for (i = 0; i < 6; i++)
        if ((wins & order[i]) == order[i] && is_wins(w, c, order[i]))
            return order[i];
    return GO_NONE;
}

uint32_t gameover_kingdom_loss(const World *w, int c)
{
    static const uint32_t enemy[3][2] = { { GO_WINS_TOWN, GO_LOSS_ENEMY_WINS_TOWN },
                                          { GO_WINS_ARTIFACT, GO_LOSS_ENEMY_WINS_ARTIFACT },
                                          { GO_WINS_GOLD, GO_LOSS_ENEMY_WINS_GOLD } };
    static const uint32_t order[4] = { GO_LOSS_ALL, GO_LOSS_TOWN, GO_LOSS_HERO, GO_LOSS_TIME };
    uint32_t wins = gameover_wins(w), loss = gameover_loss(w);
    int i, o;
    /* first: has another player met the victory condition (Kingdoms::FindWins) */
    for (i = 0; i < 3; i++) {
        if (!(wins & enemy[i][0]))
            continue;
        for (o = 0; o < 6; o++)
            if (w->kingdoms[o].control != CONTROL_NONE && is_wins(w, o, enemy[i][0])) {
                if (o != c)
                    return enemy[i][1];
                break;
            }
    }
    if (campaign_kingdom_loss(w, c) != GO_NONE) /* the sorceress villages lost */
        return GO_LOSS_ALL;
    for (i = 0; i < 4; i++)
        if ((loss & order[i]) == order[i] && is_loss(w, c, order[i]))
            return order[i];
    return GO_NONE;
}

/* The lost kingdoms out of the game (Kingdom::RemoveHero / RemoveCastle: a kingdom left with
 * nothing is out at once), then the colours no longer in the game since the last check: the
 * ones to announce (not those in skip) into *van. Returns the human colours still in the game. */
static uint8_t check_colors(World *w, uint8_t skip, uint8_t *van, const GoHooks *hk)
{
    uint8_t humans = world_human_colors(w), active = 0;
    int c;
    *van = 0;
    for (c = 0; c < 6; c++)
        if (gameover_kingdom_is_loss(w, c))
            gameover_kingdom_lost(w, c, hk);
    for (c = 0; c < 6; c++)
        if (w->cond.colors & (1u << c)) {
            if (!gameover_in_game(w, c)) {
                if (!(skip & (1u << c)))
                    *van |= (uint8_t)(1u << c);
                w->cond.colors &= (uint8_t)~(1u << c);
            } else if (humans & (1u << c))
                active |= (uint8_t)(1u << c);
        }
    return active;
}

uint32_t gameover_check(World *w, uint8_t *vanquished, const GoHooks *hk)
{
    uint8_t van;
    uint32_t res = GO_NONE;
    int h = w->human;
    check_colors(w, h < 6 ? (uint8_t)(1u << h) : 0, &van, hk);
    if (vanquished)
        *vanquished = van;
    if (h < 6 && w->kingdoms[h].control != CONTROL_NONE) {
        res = !gameover_in_game(w, h) ? (uint32_t)GO_LOSS_ALL : gameover_kingdom_loss(w, h);
        if (res == GO_NONE)
            res = gameover_kingdom_wins(w, h);
    }
    return res;
}

void gameover_check_hot_seat(World *w, int current, GoCheck *out, const GoHooks *hk)
{
    uint8_t active;
    int was_active = current >= 0 && current < 6 && (w->cond.colors & (1u << current));
    uint32_t res = GO_NONE;
    memset(out, 0, sizeof *out);
    /* human players other than the one whose turn it is are announced like computer players;
     * the current one gets the loss dialog instead */
    active = check_colors(w, current >= 0 && current < 6 ? (uint8_t)(1u << current) : 0, &out->vanquished, hk);
    if (!active)
        res = GO_LOSS_ALL; /* every human player is vanquished: the game is over */
    else if (current >= 0 && current < 6 && w->kingdoms[current].control == CONTROL_HUMAN) {
        /* the win and loss conditions of the current player only, wins first */
        if (!gameover_in_game(w, current))
            res = GO_LOSS_ALL;
        else if ((res = gameover_kingdom_wins(w, current)) == GO_NONE) {
            res = gameover_kingdom_loss(w, current);
            /* LOSS_TOWN is not supported in multiplayer (fheroes2) */
            if (res != GO_LOSS_HERO && res != GO_LOSS_TIME && !(res & (GO_LOSS_ENEMY_WINS_TOWN | GO_LOSS_ENEMY_WINS_ARTIFACT |
                                                                       GO_LOSS_ENEMY_WINS_GOLD)))
                res = GO_NONE;
        }
    }
    out->cond = res;
    if (res & GO_LOSS) {
        /* LOSS_ALL by itself ends the game only when no human player is left */
        out->end = res != GO_LOSS_ALL || !active;
        out->dialog = current >= 0 && current < 6 && w->kingdoms[current].control == CONTROL_HUMAN && was_active &&
                      (res != GO_LOSS_ALL || castles_of(w, current) > 0 || w->kingdoms[current].lost_town_days != 0);
    } else if (res & GO_WINS)
        out->end = out->dialog = 1;
}

int gameover_show_loss_dialog(const World *w, uint32_t cond)
{
    int h = w->human;
    return cond != GO_LOSS_ALL || h >= 6 || castles_of(w, h) > 0 || w->kingdoms[h].lost_town_days != 0;
}

/* ---------------------------------------------------------------- texts */

/* s with the first "%s" replaced by a, into out. */
static void put1(char *out, size_t n, const char *s, const char *a)
{
    snprintf(out, n, s, a);
}

const char *gameover_condition_name(uint32_t cond)
{
    switch (cond) {
    case GO_WINS_ALL: return "Defeat all enemy heroes and capture all enemy towns and castles.";
    case GO_WINS_TOWN: return "Capture a specific town.";
    case GO_WINS_HERO: return "Defeat a specific hero.";
    case GO_WINS_ARTIFACT: return "Find a specific artifact.";
    case GO_WINS_SIDE: return "Your side defeats the opposing side.";
    case GO_WINS_GOLD: return "Accumulate a large amount of gold.";
    case GO_LOSS_ALL: return "Lose all your heroes and towns.";
    case GO_LOSS_TOWN: return "Lose a specific town.";
    case GO_LOSS_HERO: return "Lose a specific hero.";
    case GO_LOSS_TIME: return "Run out of time. (Fail to win by a certain point.)";
    default: return "None";
    }
}

static const char *artifact_name(unsigned a)
{
    return a < ACTTEXT_ARTIFACTS && acttext_artifact[a] ? acttext_artifact[a] : "Unknown";
}

/* "Blue, Red": the colours in mask; their count in *count. */
static void player_list(uint8_t mask, char *out, size_t n, int *count)
{
    int c;
    *count = 0;
    out[0] = 0;
    for (c = 0; c < 6; c++)
        if (mask & (1u << c)) {
            size_t l = strlen(out);
            snprintf(out + l, n - l, "%s%s", *count ? ", " : "", colour_names[c]);
            ++*count;
        }
}

void gameover_victory_text(const World *w, char *out, size_t n)
{
    const GameCond *g = &w->cond;
    uint32_t cond = gameover_wins(w);
    char tmp[200];
    int t;
    out[0] = 0;
    if (cond == GO_WINS_ALL)
        snprintf(out, n, "%s", gameover_condition_name(GO_WINS_ALL));
    else if (cond == GO_WINS_SIDE) {
        char allies[64], enemies[64];
        int na = 0, ne = 0, h = w->human < 6 ? w->human : 0;
        player_list((uint8_t)(g->friends[h] & ~(1u << h)), allies, sizeof allies, &na);
        player_list((uint8_t)(kingdom_colors(w) & ~g->friends[h]), enemies, sizeof enemies, &ne);
        if (!na)
            snprintf(out, n, ne == 1 ? "You must defeat the enemy %s." : "You must defeat the enemy alliance of %s.", enemies);
        else
            snprintf(out, n,
                     ne == 1 ? "The alliance consisting of %s and you must defeat the enemy %s."
                             : "The alliance consisting of %s and you must defeat the enemy alliance of %s.",
                     allies, enemies);
    } else if (cond & GO_WINS_TOWN) {
        if ((t = castle_at(w, g->vparam[0], g->vparam[1])) >= 0)
            put1(out, n, castle_is_castle(&w->castles[t]) ? "Capture the castle '%s'." : "Capture the town '%s'.", w->castles[t].name);
    } else if (cond & GO_WINS_HERO) {
        if (g->win_hero != HERO_UNKNOWN)
            put1(out, n, "Defeat the hero '%s'.", hero_name_of(w, g->win_hero));
    } else if (cond & GO_WINS_ARTIFACT) {
        if (g->vparam[0] == 0)
            snprintf(out, n, "Find the ultimate artifact.");
        else
            put1(out, n, "Find the '%s' artifact.", artifact_name(g->vparam[0]));
    } else if (cond & GO_WINS_GOLD)
        snprintf(out, n, "Accumulate %lu gold.", (unsigned long)g->vparam[0] * 1000ul);
    if (cond != GO_WINS_ALL && (cond & GO_WINS_ALL)) {
        size_t l = strlen(out);
        if (l && out[l - 1] == '.') /* fheroes2 appends to the full stop: "artifact., or" */
            out[l - 1] = 0;
        snprintf(tmp, sizeof tmp, "%s", out);
        snprintf(out, n, "%s, or you may win by defeating all enemy heroes and capturing all enemy towns and castles.", tmp);
    }
}

void gameover_defeat_text(const World *w, char *out, size_t n)
{
    const GameCond *g = &w->cond;
    uint32_t cond = gameover_loss(w);
    int t;
    out[0] = 0;
    if (cond == GO_LOSS_ALL)
        snprintf(out, n, "%s", gameover_condition_name(GO_LOSS_ALL));
    else if (cond & GO_LOSS_TOWN) {
        if ((t = castle_at(w, g->lparam[0], g->lparam[1])) >= 0)
            put1(out, n, castle_is_castle(&w->castles[t]) ? "Lose the castle '%s'." : "Lose the town '%s'.", w->castles[t].name);
    } else if (cond & GO_LOSS_HERO) {
        if (g->loss_hero != HERO_UNKNOWN)
            put1(out, n, "Lose the hero: %s.", hero_name_of(w, g->loss_hero));
    } else if (cond & GO_LOSS_TIME) {
        unsigned days = g->lparam[0] ? g->lparam[0] - 1u : 0u, month = days / 28, week = (days - month * 28) / 7, day = days % 7;
        snprintf(out, n, "Fail to win by the end of month %u, week %u, day %u.", month + 1, week + 1, day + 1);
    }
}

void gameover_win_message(const World *w, uint32_t cond, char *out, size_t n)
{
    const GameCond *g = &w->cond;
    int t;
    const CampScenario *cs = campaign_current();
    out[0] = 0;
    if (cs && cs->victory == CV_CAPTURE_DRAGON_CITY) {
        snprintf(out, n, "Dragon city has fallen! You are now the Master of the Dragons.");
        return;
    }
    switch (cond) {
    case GO_WINS_TOWN:
        if ((t = castle_at(w, g->vparam[0], g->vparam[1])) >= 0)
            put1(out, n, "You captured %s!\nYou are victorious.", w->castles[t].name);
        break;
    case GO_WINS_HERO:
        if (g->win_hero != HERO_UNKNOWN)
            put1(out, n, "You have captured the enemy hero %s!\nYour quest is complete.", hero_name_of(w, g->win_hero));
        break;
    case GO_WINS_ARTIFACT:
        put1(out, n, "You have found the %s.\nYour quest is complete.", g->vparam[0] == 0 ? "Ultimate Artifact" : artifact_name(g->vparam[0]));
        break;
    case GO_WINS_SIDE:
        snprintf(out, n, "The enemy is beaten.\nYour side has triumphed!");
        break;
    case GO_WINS_GOLD:
        snprintf(out, n, "You have built up over %lu gold in your treasury.\nAll enemies bow before your wealth and power.",
                 (unsigned long)g->vparam[0] * 1000ul);
        break;
    default: /* WINS_ALL: no dialog */
        break;
    }
}

void gameover_loss_message(const World *w, uint32_t cond, char *out, size_t n)
{
    const GameCond *g = &w->cond;
    int t;
    out[0] = 0;
    switch (cond) {
    case GO_LOSS_ENEMY_WINS_TOWN:
        if ((t = castle_at(w, g->vparam[0], g->vparam[1])) >= 0)
            put1(out, n, "The enemy has captured %s!\nThey are triumphant.", w->castles[t].name);
        break;
    case GO_LOSS_ENEMY_WINS_ARTIFACT:
        put1(out, n, "The enemy has found the %s.\nYour quest is a failure.", g->vparam[0] == 0 ? "Ultimate Artifact" : artifact_name(g->vparam[0]));
        break;
    case GO_LOSS_ENEMY_WINS_GOLD: /* sic */
        snprintf(out, n, "The enemy has built up over %lu gold in his treasury.\nYou must bow done in defeat before his wealth and power.",
                 (unsigned long)g->vparam[0] * 1000ul);
        break;
    case GO_LOSS_ALL:
        snprintf(out, n, "You have been eliminated from the game!!!");
        break;
    case GO_LOSS_TOWN:
        if ((t = castle_at(w, g->lparam[0], g->lparam[1])) >= 0)
            put1(out, n, "The enemy has captured %s!\nThey are triumphant.", w->castles[t].name);
        break;
    case GO_LOSS_HERO:
        if (g->loss_hero != HERO_UNKNOWN)
            put1(out, n, "You have lost the hero %s.\nYour quest is over.", hero_name_of(w, g->loss_hero));
        break;
    case GO_LOSS_TIME:
        snprintf(out, n, "You have failed to complete your quest in time.\nAll is lost.");
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------- the score */

unsigned gameover_rating(const World *w)
{
    static const uint8_t map_r[4] = { 0, 20, 40, 80 }, game_r[5] = { 0, 30, 50, 70, 90 };
    unsigned md = le16(w->map.info + 4);
    return 50u + (md < 4 ? map_r[md] : 80u) + (w->difficulty < 5 ? game_r[w->difficulty] : 0u);
}

unsigned gameover_score_factor(const World *w)
{
    unsigned size = w->map.w == 36 ? 140 : w->map.w == 72 ? 100 : w->map.w == 108 ? 80 : w->map.w == 144 ? 60 : 0;
    unsigned f = w->day * size / 100, s;
    if (f <= 60)
        s = f;
    else if (f <= 120)
        s = f / 2 + 30;
    else if (f <= 360)
        s = f / 4 + 60;
    else if (f <= 600)
        s = f / 8 + 105;
    else
        s = 180;
    return 200 - s;
}

unsigned gameover_score(const World *w)
{
    return gameover_rating(w) * gameover_score_factor(w) / 100;
}

unsigned gameover_score_monster(unsigned score)
{
    static const uint8_t ranking[66] = {
        MON_PEASANT, MON_GOBLIN, MON_SPRITE, MON_HALFLING, MON_CENTAUR, MON_ROGUE, MON_SKELETON, MON_ORC, MON_ZOMBIE,
        MON_ARCHER, MON_RANGER, MON_BOAR, MON_DWARF, MON_MUTANT_ZOMBIE, MON_ORC_CHIEF, MON_ELF, MON_GARGOYLE,
        MON_PIKEMAN, MON_GRAND_ELF, MON_BATTLE_DWARF, MON_NOMAD, MON_VETERAN_PIKEMAN, MON_WOLF, MON_MUMMY,
        MON_IRON_GOLEM, MON_ROYAL_MUMMY, MON_OGRE, MON_GRIFFIN, MON_SWORDSMAN, MON_DRUID, MON_STEEL_GOLEM,
        MON_MASTER_SWORDSMAN, MON_AIR_ELEMENT, MON_GREATER_DRUID, MON_FIRE_ELEMENT, MON_GHOST, MON_VAMPIRE,
        MON_WATER_ELEMENT, MON_EARTH_ELEMENT, MON_ROC, MON_MINOTAUR, MON_CAVALRY, MON_TROLL, MON_MAGE, MON_MEDUSA,
        MON_LICH, MON_OGRE_LORD, MON_MINOTAUR_KING, MON_CHAMPION, MON_WAR_TROLL, MON_VAMPIRE_LORD, MON_ARCHMAGE,
        MON_POWER_LICH, MON_UNICORN, MON_HYDRA, MON_PALADIN, MON_GENIE, MON_CRUSADER, MON_CYCLOPS, MON_GIANT,
        MON_PHOENIX, MON_BONE_DRAGON, MON_GREEN_DRAGON, MON_RED_DRAGON, MON_TITAN, MON_BLACK_DRAGON
    };
    unsigned threshold = 0, step = 0;
    int i;
    for (i = 0; i < 66; i++) {
        /* 0..3 peasants, then 4 per monster up to 131, 3 up to 227, black dragons from 228 */
        if (ranking[i] == MON_PEASANT)
            step = 3;
        else if (ranking[i] == MON_GOBLIN)
            step = 4;
        else if (ranking[i] == MON_GREATER_DRUID)
            step = 3;
        else if (ranking[i] == MON_BLACK_DRAGON)
            step = 1;
        threshold += step;
        if (score <= threshold || i == 65)
            return ranking[i];
    }
    return MON_BLACK_DRAGON;
}

const char *gameover_score_monster_name(unsigned score)
{
    return monster_info(gameover_score_monster(score))->name;
}
