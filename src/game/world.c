#include "world.h"

#include <stdlib.h>
#include <string.h>

#include "ground.h"
#include "objinfo.h"
#include "pass.h"
#include "action.h"
#include "advmap.h"
#include "advspell.h"
#include "randobj.h"
#include "tilestate.h"
#include "mageguild.h"
#include "rnd.h"
#include "townrules.h"
#include "gameover.h"
#include "campaign.h"

#define OBJ_HERO_TILE (55 + 128) /* MP2 OBJ_HERO */
#define HERO_BLOCK_SIZE 76
#define MAX_JAILS 64

/* The random objects' results of the last load (the artifacts already given out). */
static RandObjInfo randinfo;
static RandObjInfo *world_randinfo(void)
{
    return &randinfo;
}

/* The race of a player's kingdom (info bytes 38..43, random ones decided by setup_kingdoms);
 * knights for the neutral colour. */
static uint8_t kingdom_race(const World *w, uint8_t color)
{
    return color < 6 ? w->race[color] : R_KNIGHT;
}

/* The players: map info bytes 8..13 kingdoms present, 14..19 humans allowed, 38..43 races
 * (6 multiple, 7 random). Without a setup the first colour humans may play is the human and
 * random races are drawn here; with one (the game setup screen) its human colour, races and
 * difficulty, or for a hot seat game its human colours (the map's human colours among them;
 * World.human the first). The random draws happen in the same order either way for colours
 * left random. */
static void setup_kingdoms(World *w, const WorldSetup *setup)
{
    uint8_t humans = 0;
    int c;
    w->human = C_NONE;
    w->difficulty = setup && setup->difficulty <= DIFF_IMPOSSIBLE ? setup->difficulty : DIFF_NORMAL;
    if (setup && setup->humans) {
        for (c = 0; c < 6; c++)
            if ((setup->humans & (1u << c)) && w->map.info[14 + c] && w->map.info[8 + c])
                humans |= (uint8_t)(1u << c);
        for (c = 5; c >= 0; c--)
            if (humans & (1u << c))
                w->human = (uint8_t)c;
    } else if (setup && setup->human < 6 && w->map.info[14 + setup->human])
        w->human = setup->human;
    for (c = 0; c < 6; c++) {
        uint8_t r = w->map.info[38 + c];
        if (setup && (setup->force_race & (1u << c)) && setup->race[c] < 6)
            w->race[c] = setup->race[c]; /* a campaign's starting race */
        else if (r == 7 && setup && setup->race[c] < 6)
            w->race[c] = setup->race[c]; /* chosen at setup (fheroes2 AllowChangeRace) */
        else
            w->race[c] = (uint8_t)(r < 6 ? r : rnd_range(&w->seed, 0, 5));
        if (w->human == C_NONE && w->map.info[14 + c])
            w->human = (uint8_t)c;
    }
    if (!humans && w->human < 6)
        humans = (uint8_t)(1u << w->human);
    for (c = 0; c < 6; c++) {
        Kingdom *k = &w->kingdoms[c];
        int present = w->map.info[8 + c] != 0, human = (humans >> c) & 1;
        kingdom_init(k, c, w->race[c], !present ? CONTROL_NONE : human ? CONTROL_HUMAN : CONTROL_AI);
        k->playing = (uint8_t)present; /* Players::GetPlayerInGame: the map's players only */
        if (human && setup && setup->handicap[c] <= HANDICAP_SEVERE)
            k->handicap = setup->handicap[c];
        if (present)
            kingdom_start_resources(k, w->difficulty, !human);
    }
}

/* A hero standing on the map: fheroes2 Heroes::LoadFromMP2, so far the position, owner,
 * race, portrait and name. Armies, artifacts, skills and experience follow with the rules
 * that use them. */
static void place_hero(World *w, int index, unsigned sprite_index)
{
    Hero *h;
    const MapTile *t = &w->map.tiles[index];
    unsigned q = t->quantity;

    if (w->nheroes >= MAX_HEROES)
        return;
    h = &w->heroes[w->nheroes];
    memset(h, 0, sizeof *h);
    h->x = (int16_t)(index % w->map.w);
    h->y = (int16_t)(index / w->map.w);
    h->color = (uint8_t)(sprite_index / 7 < 6 ? sprite_index / 7 : C_PURPLE);
    h->race = (uint8_t)(sprite_index % 7);
    if (h->race == R_RANDOM)
        h->race = kingdom_race(w, h->color);
    h->dir = D_RIGHT;
    h->sprite = 18;
    h->path.dest = -1;
    if (q >= 1 && (int)q <= w->map.num_blocks && w->map.blocks[q - 1].size == HERO_BLOCK_SIZE) {
        const uint8_t *b = w->map.blob + w->map.blocks[q - 1].offset;
        int id = heropool_pick_mp2(w->taken, b, h->race, &w->seed);
        if (id < 0)
            return; /* no free hero of that race: fheroes2 leaves the tile empty too */
        w->taken[id] |= HP_TAKEN;
        herostats_new(&h->st, (unsigned)id, &w->seed);
        herostats_from_mp2(&h->st, b, h->race, 0, &w->seed);
        if (h->st.modes & HM_CUSTOM)
            w->taken[h->st.portrait] |= HP_PORTRAIT_SHOWN;
    } else {
        int id = heropool_pick(w->taken, h->race, &w->seed);
        if (id < 0)
            return;
        w->taken[id] |= HP_TAKEN;
        herostats_new(&h->st, (unsigned)id, &w->seed);
    }
    h->portrait = h->st.portrait;
    memcpy(h->name, h->st.name, sizeof h->name);
    w->hero_at[index] = (int16_t)(++w->nheroes);
}

/* A jailed hero (World::LoadMapMP2, OBJ_JAIL): the hero the jail's block names (its custom
 * portrait) or one of its race from the pool, taken out of it until a hero frees him
 * (action.c: his stats are made then, from the same block). Returns the hero id, -1 if none. */
static int jail_pick(World *w, int index)
{
    unsigned q = w->map.tiles[index].quantity;
    const uint8_t *b;
    int id;
    if (q < 1 || (int)q > w->map.num_blocks || w->map.blocks[q - 1].size != HERO_BLOCK_SIZE)
        return -1;
    b = w->map.blob + w->map.blocks[q - 1].offset;
    id = heropool_pick_mp2(w->taken, b, hero_mp2_jail_race(b), &w->seed);
    if (id >= 0)
        w->taken[id] |= HP_TAKEN;
    return id;
}

/* The mage guilds (Castle::_postLoad's MageGuild::initialize), once every race is known. Each
 * castle draws from a seed of its own derived from the world seed: the game's sequence stays
 * as it was and loading the map again gives the same guilds. */
static void init_guilds(World *w)
{
    int k;
    for (k = 0; k < w->ncastles; k++) {
        Castle *c = &w->castles[k];
        uint32_t seed = w->world_seed ^ (0x9E3779B9u * (uint32_t)(k + 1)), j;
        for (j = 0; j < 4; j++) /* xorshift's first draws from close seeds are alike */
            rnd_next(&seed);
        if (c->race <= R_NECROMANCER)
            mageguild_init(c->guild, c->race, castle_has_library_capability(c), &seed);
    }
}

/* The map's rumours (World::LoadMapMP2): info blocks no object refers to that start with 0, are
 * not a daily event, and hold a non-empty text from byte 8. */
static void find_rumours(World *w)
{
    const Map *m = &w->map;
    uint8_t *used;
    int i, b;
    w->nrumours = 0;
    if (m->num_blocks <= 0 || !(used = calloc((size_t)m->num_blocks, 1)))
        return;
    for (i = 0; i < m->w * m->h; i++) {
        const MapTile *t = &m->tiles[i];
        const MapPart *mp;
        if (t->quantity < 1 || t->quantity > (unsigned)m->num_blocks || !obj_need_ext_metadata(t->object_type))
            continue;
        mp = mp2_main_part(m, t);
        if (mp && (mp->layer & 3) == L_OBJECT)
            used[t->quantity - 1] = 1;
    }
    for (b = 0; b < m->num_blocks && w->nrumours < 16; b++) {
        const uint8_t *p = m->blob + m->blocks[b].offset;
        unsigned size = m->blocks[b].size;
        if (used[b] || size < 9 || p[0] != 0 || (size >= 50 && p[42] == 1) || !p[8])
            continue;
        w->rumour[w->nrumours++] = (uint16_t)b;
    }
    free(used);
}

/* Kingdom::ApplyPlayWithStartingHero for every kingdom in the game with castles: a hero the
 * map has on the tile below one of its castles' entrance goes into that castle; a kingdom with
 * no such hero gets one for hire in its first castle (else its first town) when the map says
 * the game starts with a hero (header byte 37 = 0), as Heroes::Recruit( castle ) places it. */
static void start_heroes(World *w)
{
    int c, k, i;
    for (c = 0; c < 6; c++) {
        int found = 0, first = -1, mine = 0, id;
        Hero *h;
        if (!w->kingdoms[c].playing)
            continue;
        for (k = 0; k < w->ncastles; k++) {
            const Castle *cs = &w->castles[k];
            int below, at;
            if (cs->color != c)
                continue;
            if (first < 0 || (!castle_is_castle(&w->castles[first]) && castle_is_castle(cs)))
                first = k; /* AllCastles::GetFirstCastle, else the first town */
            if (cs->y + 1 >= w->map.h)
                continue;
            below = world_index(w, cs->x, cs->y + 1);
            at = world_index(w, cs->x, cs->y);
            i = w->hero_at[below] - 1;
            if (i < 0 || w->heroes[i].gone || w->heroes[i].color != c)
                continue;
            if (!w->hero_at[at]) { /* Move2Dest into the castle */
                h = &w->heroes[i];
                w->hero_at[below] = 0;
                w->types[below] = h->under;
                h->under = w->types[at];
                w->types[at] = OBJ_HERO;
                w->hero_at[at] = (int16_t)(i + 1);
                h->y = cs->y;
                castle_train_hero(&w->castles[k], &h->st);
            }
            found = 1;
        }
        if (found || first < 0 || w->map.info[37] != 0)
            continue;
        for (i = 0; i < w->nheroes; i++)
            mine += !w->heroes[i].gone && w->heroes[i].color == c;
        if (mine >= KINGDOM_HEROES_MAX || w->nheroes >= MAX_HEROES ||
            w->hero_at[world_index(w, w->castles[first].x, w->castles[first].y)])
            continue;
        id = heropool_pick(w->taken, w->castles[first].race, &w->seed); /* World::GetHeroForHire */
        if (id < 0)
            continue;
        h = &w->heroes[w->nheroes];
        memset(h, 0, sizeof *h);
        herostats_new(&h->st, (unsigned)id, &w->seed);
        if (army_is_empty(&h->st.army))
            army_hero_minimal(&h->st.army, h->st.race);
        w->taken[id] |= HP_TAKEN;
        h->x = w->castles[first].x;
        h->y = w->castles[first].y;
        h->color = (uint8_t)c;
        h->race = h->st.race;
        h->portrait = h->st.portrait;
        h->dir = D_RIGHT;
        h->sprite = 18;
        h->path.dest = -1;
        memcpy(h->name, h->st.name, sizeof h->name);
        k = world_index(w, h->x, h->y);
        h->under = w->types[k];
        w->types[k] = OBJ_HERO;
        w->hero_at[k] = (int16_t)(++w->nheroes);
        castle_train_hero(&w->castles[first], &h->st);
        h->move_points = world_max_move_points(w, h);
    }
}

void world_ultimate(const World *w, int *tile, unsigned *artifact)
{
    const AdvState *a = advmap_of(w);
    *tile = a ? a->ultimate_tile : -1;
    *artifact = a ? a->ultimate_art : 0;
}

uint32_t world_max_move_points(const World *w, const Hero *h)
{
    return herostats_max_move_points_ex(&h->st, tile_is_water(&w->map, world_index(w, h->x, h->y)),
                                        action_lighthouses_owned(w, h->color));
}

int world_load(World *w, const uint8_t *mp2, size_t len, int expansion, uint32_t seed)
{
    return world_load_setup(w, mp2, len, expansion, seed, NULL);
}

int world_load_setup(World *w, const uint8_t *mp2, size_t len, int expansion, uint32_t seed, const WorldSetup *setup)
{
    int i, n, njails = 0;
    static int32_t jail_tile[MAX_JAILS];
    static int16_t jail_id[MAX_JAILS];

    memset(w, 0, sizeof *w);
    w->seed = seed ? seed : 1;
    if (!expansion)
        memset(w->taken + HERO_SOLMYR, HP_TAKEN, HERO_JARKONAS - HERO_SOLMYR + 1);
    if (mp2_load(mp2, len, &w->map) != 0)
        return -1;
    w->world_seed = rnd_next(&w->seed);
    w->day = 1;
    setup_kingdoms(w, setup);
    w->ncastles = castles_load(&w->map, w->castles, 72, w->difficulty, expansion, &w->seed);
    {
        RandObjInfo *ip = world_randinfo();
        int k, slot;
        randobj_resolve_ex(&w->map, w->race, expansion, &w->seed, ip);
        /* Random castles take the race their new sprites show. */
        for (k = 0; k < w->ncastles; k++) {
            Castle *c = &w->castles[k];
            if (!(c->flags & CF_PENDING))
                continue;
            for (slot = 0; slot < 72; slot++)
                if (w->map.castles[slot].x == c->x && w->map.castles[slot].y == c->y)
                    break;
            castle_set_race(c, slot < 72 && ip->castle_race[slot] < 6 ? ip->castle_race[slot]
                                                                          : castle_random_race(c, kingdom_race(w, c->color), &w->seed),
                            &w->seed);
        }
        castles_assign_names(w->castles, w->ncastles, &w->seed);
    }
    init_guilds(w);
    find_rumours(w);
    week_pick(&w->week, w->world_seed, 1);
    n = w->map.w * w->map.h;
    w->hero_at = calloc((size_t)n, sizeof(int16_t));
    w->pass = calloc((size_t)n, sizeof(uint16_t));
    w->types = calloc((size_t)n, sizeof(uint16_t));
    if (!w->hero_at || !w->pass || !w->types) {
        world_free(w);
        return -1;
    }
    for (i = 0; i < n; i++) {
        const MapTile *t = &w->map.tiles[i];
        const MapPart *p;
        if (t->object_type == OBJ_JAIL && njails < MAX_JAILS) {
            int id = jail_pick(w, i);
            if (id >= 0)
                jail_tile[njails] = i, jail_id[njails++] = (int16_t)id;
            continue;
        }
        if (t->object_type != OBJ_HERO_TILE)
            continue; /* (the main part only for hero tiles) */
        p = mp2_main_part(&w->map, t);
        if (p && p->icn_type == ICN_MINIHERO)
            place_hero(w, i, p->index);
    }
    /* On the unchanged map: it takes the heroes' marker parts out itself. */
    pass_compute_ex(&w->map, w->pass, w->types);
    for (i = 0; i < w->nheroes; i++) {
        int at = world_index(w, w->heroes[i].x, w->heroes[i].y);
        w->heroes[i].under = w->types[at];
        w->types[at] = OBJ_HERO;
    }
    {
        if (!tilestate_init(w, expansion, world_randinfo()->art_status, mp2, len)) {
            world_free(w);
            return -1;
        }
        advmap_init(w, randinfo.ultimate_tile, randinfo.ultimate_radius, campaign_ultimate_artifact(randinfo.ultimate_artifact));
    }
    for (i = 0; i < njails; i++) { /* the prisoner: hero id + 1 */
        TileMeta *m = tilestate_get(w, jail_tile[i]);
        if (m)
            m->m0 = (uint32_t)jail_id[i] + 1;
        else
            w->taken[jail_id[i]] &= (uint8_t)~HP_TAKEN;
    }
    for (i = 0; i < w->nheroes; i++)
        w->heroes[i].move_points = world_max_move_points(w, &w->heroes[i]);
    /* _trainGuestHeroAndCaptainInMageGuild: heroes that start in their own castle */
    for (i = 0; i < w->ncastles; i++) {
        int g = castle_guest_hero(w, i);
        if (g >= 0 && w->heroes[g].color == w->castles[i].color)
            castle_train_hero(&w->castles[i], &w->heroes[g].st);
    }
    gameover_init(w); /* the conditions' heroes, before anyone moves */
    start_heroes(w);  /* after setHeroIdsForMapConditions, as fheroes2 */
    return 0;
}

void world_free(World *w)
{
    tilestate_free(w);
    mp2_free(&w->map);
    free(w->hero_at);
    free(w->pass);
    free(w->types);
    memset(w, 0, sizeof *w);
}

void world_count_castles(const World *w, uint8_t color, int *castles, int *towns)
{
    int k;
    *castles = *towns = 0;
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].color == color) {
            if (w->castles[k].buildings & BUILD_CASTLE)
                ++*castles;
            else
                ++*towns;
        }
}

void world_kingdom_income(const World *w, uint8_t color, int32_t out[RS_COUNT])
{
    uint8_t mines[RS_COUNT];
    memset(out, 0, RS_COUNT * sizeof *out);
    if (color >= 6)
        return;
    action_mines_owned(w, color, mines);
    kingdom_income(&w->kingdoms[color], w->castles, w->ncastles, mines, 0, out);
    campaign_income(w, color, out);
}

static int32_t le32(const uint8_t *p) { return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24); }

int world_day_events(World *w, uint8_t color, int computer, DayEventFn fn, void *user)
{
    Kingdom *k = &w->kingdoms[color < 6 ? color : 0];
    int b, rs, n = 0;
    if (color >= 6 || !k->playing)
        return 0;
    for (b = 0; b < w->map.num_blocks; b++) {
        const uint8_t *p = w->map.blob + w->map.blocks[b].offset;
        int32_t delta[RS_COUNT];
        unsigned first, period;
        if (w->map.blocks[b].size < EVENT_BLOCK_MIN || p[0] != 0 || p[42] != 1 || !p[43 + color])
            continue;
        if (computer && !(p[31] | p[32])) /* isApplicableForAIPlayers */
            continue;
        first = p[33] | (unsigned)p[34] << 8, period = p[35] | (unsigned)p[36] << 8;
        /* EventDate::isAllow */
        if (first > w->day || (first != w->day && (!period || (w->day - first) % period)))
            continue;
        for (rs = 0; rs < RS_COUNT; rs++) { /* Resource::CalculateEventResourceUpdate: never below 0 */
            int32_t now = k->res[rs], then = now + le32(p + 1 + 4 * rs);
            delta[rs] = (then < 0 ? 0 : then) - now;
            k->res[rs] += delta[rs];
        }
        n++;
        if (fn)
            fn(memchr(p + 49, 0, w->map.blocks[b].size - 49) ? (const char *)p + 49 : "", delta, user);
    }
    return n;
}

void world_new_day(World *w)
{
    int k, c, i;
    w->day++;
    if (date_begin_week(w->day)) {
        week_pick(&w->week, w->world_seed, date_week_count(w->day));
        world_reset_recruits(w); /* World::NewWeek; the kingdoms choose again when asked */
        for (k = 0; k < w->ncastles; k++)
            castle_new_week(&w->castles[k], w->day, &w->week, &w->seed);
    }
    for (k = 0; k < w->ncastles; k++)
        castle_new_day(&w->castles[k]);
    if (date_begin_week(w->day))
        action_new_week(w); /* before the heroes' points: it ends the Stables bonus */
    action_new_day(w);
    for (c = 0; c < 6; c++) {
        Kingdom *kd = &w->kingdoms[c];
        uint8_t mines[RS_COUNT];
        int32_t income[RS_COUNT];
        int nc, nt;
        if (!kd->playing)
            continue;
        action_mines_owned(w, (uint8_t)c, mines);
        kingdom_income(kd, w->castles, w->ncastles, mines, 0, income);
        campaign_income(w, c, income);
        kingdom_new_day(kd, income, w->day);
        world_count_castles(w, (uint8_t)c, &nc, &nt);
        /* Kingdom::ActionNewDay: seven days without a town (or nothing left) and it is out */
        if (kingdom_lost_town_tick(kd, w->day, nc + nt) || gameover_kingdom_is_loss(w, c))
            gameover_kingdom_lost(w, c, gameover_hooks());
    }
    advspell_new_day(w); /* Identify Hero ends, spell points come back */
    for (i = 0; i < w->nheroes; i++) {
        Hero *h = &w->heroes[i];
        if (h->gone)
            continue;
        h->move_points = world_max_move_points(w, h);
        h->moving = 0;
    }
}

int world_next_human(const World *w, int after)
{
    int c;
    for (c = after < 6 ? after + 1 : 0; c < 6; c++)
        if (w->kingdoms[c].control == CONTROL_HUMAN && w->kingdoms[c].playing)
            return c;
    return C_NONE;
}

void world_remove_hero(World *w, int i)
{
    Hero *h = &w->heroes[i];
    int at = world_index(w, h->x, h->y);
    if (h->gone)
        return;
    if (w->hero_at[at] == i + 1) {
        w->hero_at[at] = 0;
        w->types[at] = h->under;
    }
    w->taken[h->st.id] &= (uint8_t)~HP_TAKEN; /* fheroes2: a defeated hero can be hired again */
    h->gone = 1;
    h->moving = 0;
    h->color = C_NONE;
    h->path.len = h->path.done = 0;
    h->path.dest = -1;
}
