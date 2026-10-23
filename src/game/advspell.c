/* The adventure map spells: see advspell.h. Function names in comments are fheroes2's. */
#include "advspell.h"

#include <stdio.h>
#include <string.h>

#include "advmap.h"
#include "battle.h"
#include "fog.h"
#include "gameover.h"
#include "heroinfo.h"
#include "mageguild.h"
#include "monster.h"
#include "objinfo.h"
#include "pass.h"
#include "tilestate.h"
#include "townrules.h"

unsigned advspell_move_cost(unsigned spell)
{
    return spell == SPELL_DIMENSIONDOOR || spell == SPELL_TOWNGATE || spell == SPELL_TOWNPORTAL ? 225 : 0;
}

unsigned advspell_min_move(unsigned spell)
{
    return spell == SPELL_DIMENSIONDOOR || spell == SPELL_TOWNGATE || spell == SPELL_TOWNPORTAL ? 69 : 0;
}

int advspell_is_adventure(unsigned spell)
{
    return spell >= SPELL_VIEWMINES && spell <= SPELL_SETWGUARDIAN;
}

static void put(char *why, int n, const char *text)
{
    if (why && n > 0)
        snprintf(why, (size_t)n, "%s", text);
}

/* StringReplace of one key, in place. */
static void subst(char *d, int n, const char *key, const char *val)
{
    char tmp[400];
    const char *p = strstr(d, key);
    if (!p || n <= 0)
        return;
    snprintf(tmp, sizeof tmp, "%.*s%s%s", (int)(p - d), d, val, p + strlen(key));
    snprintf(d, (size_t)n, "%s", tmp);
}

static int square_dist(const World *w, int a, int b)
{
    int dx = a % w->map.w - b % w->map.w, dy = a / w->map.w - b / w->map.w;
    return dx * dx + dy * dy;
}

/* ---------------------------------------------------------------- the helpers of spell_info.cpp */

int advspell_town_gate(const World *w, int hero)
{
    const Hero *h = &w->heroes[hero];
    int c, best = -1, bd = -1, ht = world_index(w, h->x, h->y);
    for (c = 0; c < w->ncastles; c++) {
        int d;
        if (w->castles[c].color != h->color)
            continue;
        d = square_dist(w, ht, world_index(w, w->castles[c].x, w->castles[c].y));
        if (bd < 0 || d < bd)
            bd = d, best = c;
    }
    return best;
}

int advspell_portal_ok(const World *w, int hero, int castle)
{
    return castle >= 0 && castle < w->ncastles && w->castles[castle].color == w->heroes[hero].color && castle_guest_hero(w, castle) < 0;
}

int advspell_boat_position(const World *w, int hero)
{
    const Hero *h = &w->heroes[hero];
    int ht = world_index(w, h->x, h->y), dy, dx, best = -1, bd = 0;
    if (h->color >= 6) /* MayCastAdventureSpells */
        return -1;
    /* getAroundIndexes, row by row; the nearest (a straight neighbour) first */
    for (dy = -1; dy <= 1; dy++)
        for (dx = -1; dx <= 1; dx++) {
            int x = h->x + dx, y = h->y + dy, t;
            unsigned d = dy < 0 ? (dx < 0 ? D_TOP_LEFT : dx > 0 ? D_TOP_RIGHT : D_TOP)
                       : dy > 0 ? (dx < 0 ? D_BOTTOM_LEFT : dx > 0 ? D_BOTTOM_RIGHT : D_BOTTOM)
                                : (dx < 0 ? D_LEFT : D_RIGHT);
            if ((!dx && !dy) || x < 0 || y < 0 || x >= w->map.w || y >= w->map.h || !(w->pass[ht] & d))
                continue;
            t = world_index(w, x, y);
            /* Tile::isSuitableForSummoningBoat */
            if (!(w->pass[t] & PF_WATER) || w->types[t] == OBJ_HERO || w->types[t] == OBJ_EVENT || !(w->pass[t] & PF_SUMMON_PARTS))
                continue;
            if (best < 0 || dx * dx + dy * dy < bd)
                best = t, bd = dx * dx + dy * dy;
        }
    return best;
}

int advspell_summonable_boat(const World *w, int hero)
{
    const Hero *h = &w->heroes[hero];
    const uint16_t *types = w->types;
    int n = w->map.w * w->map.h, ht = world_index(w, h->x, h->y), t, best = -1, bd = 0;
    /* GetObjectPositions(centre, OBJ_BOAT) by distance, the first one not next to the hero */
    for (t = 0; t < n; t++) {
        uint8_t c;
        int d;
        if (types[t] != OBJ_BOAT) {
            /* a short loop to the next boat (the whole map is searched for each search) */
            while (++t < n && types[t] != OBJ_BOAT)
                ;
            if (t >= n)
                break;
        }
        c = advmap_boat_color(w, t);
        /* other kingdoms' boats never; on the original maps the AI may not take neutral ones */
        if (c != h->color && (c != C_NONE || w->kingdoms[h->color < 6 ? h->color : 0].control != CONTROL_HUMAN))
            continue;
        d = square_dist(w, t, ht);
        if (d <= 2) /* GetStraightLineDistance > 1: hypot truncated */
            continue;
        if (best < 0 || d < bd)
            best = t, bd = d;
    }
    return best;
}

int advspell_dd_ok(const World *w, int hero, int tile)
{
    const Hero *h = &w->heroes[hero];
    int dx = tile % w->map.w - h->x, dy = tile / w->map.w - h->y;
    if (tile < 0 || tile >= w->map.w * w->map.h || dx < -DD_DISTANCE / 2 || dx > DD_DISTANCE / 2 || dy < -DD_DISTANCE / 2 ||
        dy > DD_DISTANCE / 2)
        return 0;
    /* Maps::isValidForDimensionDoor */
    return (w->pass[tile] & D_CENTER) && ((w->pass[tile] & PF_WATER) != 0) == hero_on_boat(w, h) &&
           !obj_is_ingame_action(w->types[tile], 0);
}

int advspell_visions(const World *w, const Fog *fog, int hero, int32_t *out, int max)
{
    const Hero *h = &w->heroes[hero];
    int x, y, n = 0, i, r = VISIONS_DISTANCE;
    for (y = h->y - r; y <= h->y + r; y++)
        for (x = h->x - r; x <= h->x + r; x++) {
            int t;
            if (x < 0 || y < 0 || x >= w->map.w || y >= w->map.h || (x == h->x && y == h->y))
                continue;
            t = world_index(w, x, y);
            if (w->types[t] != OBJ_MONSTER || (fog && fog->bits && fog_is(fog, t, h->color)))
                continue;
            if (n < max)
                out[n++] = t;
        }
    /* ComparisonDistance, nearest first (stable for ties: the scan order) */
    for (i = 1; i < n; i++) {
        int32_t v = out[i];
        int k = i, d = square_dist(w, v, world_index(w, h->x, h->y));
        while (k > 0 && square_dist(w, out[k - 1], world_index(w, h->x, h->y)) > d) {
            out[k] = out[k - 1];
            k--;
        }
        out[k] = v;
    }
    return n;
}

int advspell_visions_mark(World *w, const Fog *fog, int hero)
{
    int32_t t[ADV_VISION];
    int n = advspell_visions(w, fog, hero, t, ADV_VISION), i;
    for (i = 0; i < n; i++)
        advmap_vision_add(w, w->heroes[hero].color, t[i]);
    return n;
}

void advspell_vision_message(const World *w, int hero, int tile, ActMessage *m)
{
    const TileMeta *t = tilestate_get(w, tile);
    unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
    uint32_t count = t ? t->m0 : 0, join = 0, gold = 0;
    int how = action_join_solution(w, hero, tile, &join, &gold);
    const MonsterInfo *mi = monster_info(mon);
    memset(m, 0, sizeof *m);
    m->object = OBJ_MONSTER;
    /* hdr: "%{count} " + troop.GetPluralName( join.monsterCount ) */
    snprintf(m->title, sizeof m->title, "%lu %s", (unsigned long)count, (how == AJ_FREE || how == AJ_ALLIANCE || how == AJ_BANE ? count : join) == 1 ? mi->name : mi->plural);
    switch (how) {
    case AJ_FREE:
    case AJ_ALLIANCE:
        snprintf(m->text, sizeof m->text, "The creatures are willing to join us!");
        break;
    case AJ_MONEY:
        if (join == count)
            snprintf(m->text, sizeof m->text, "All the creatures will join us...");
        else if (join == 1)
            snprintf(m->text, sizeof m->text, "The creature will join us...");
        else
            snprintf(m->text, sizeof m->text, "%lu of the creatures will join us...", (unsigned long)join);
        snprintf(m->text + strlen(m->text), sizeof m->text - strlen(m->text), "\n\n for a fee of %lu gold.",
                 (unsigned long)(mi->gold * count));
        break;
    case AJ_FLEE:
    case AJ_BANE:
        snprintf(m->text, sizeof m->text, "These weak creatures will surely flee before us.");
        break;
    default:
        snprintf(m->text, sizeof m->text, "I fear these creatures are in the mood for a fight.");
        break;
    }
    m->nrewards = 1;
    m->rewards[0].kind = AR_MONSTER;
    m->rewards[0].id = (uint8_t)mon;
    m->rewards[0].value = (int32_t)count;
}

unsigned advspell_guardians(const World *w, int hero, unsigned spell)
{
    int p = herostats_power(&w->heroes[hero].st);
    return spell_info(spell)->extra * (unsigned)(p > 0 ? p : 1);
}

/* Kingdom::opponentsHaveHeroes / opponentsCanRecruitMoreHeroes over Players::getInPlayOpponents */
static void opponents(const World *w, uint8_t color, int *have_heroes, int *can_recruit)
{
    int c, i;
    *have_heroes = *can_recruit = 0;
    for (c = 0; c < 6; c++) {
        if (c == color || !gameover_in_game(w, c) || (color < 6 && (w->cond.friends[color] >> c & 1)))
            continue;
        for (i = 0; i < w->nheroes; i++)
            if (!w->heroes[i].gone && w->heroes[i].color == c)
                *have_heroes = 1;
        for (i = 0; i < w->ncastles; i++) /* canRecruitHeroes: a castle, or a town that may become one */
            if (w->castles[i].color == c && (castle_is_castle(&w->castles[i]) || !(w->castles[i].disabled & BUILD_CASTLE)))
                *can_recruit = 1;
    }
}

/* ---------------------------------------------------------------- CanCastSpell */

int advspell_can_cast(const World *w, const Fog *fog, int hero, unsigned spell, char *why, int n)
{
    const Hero *h = &w->heroes[hero];
    const AdvState *a = advmap_of(w);
    unsigned cost = spell_cost(spell, &h->st);
    char text[400];
    int ht = world_index(w, h->x, h->y);

    put(why, n, "");
    if (!herostats_has_spell_book(&h->st)) {
        put(why, n, "No spell book is present.");
        return 0;
    }
    if (h->st.spell_points < cost) {
        snprintf(text, sizeof text,
                 h->st.spell_points == 0 ? "This spell costs %u spell points. You have no spell points, so you cannot cast it."
                                         : "This spell costs %u spell points. You only have %u spell points, so you cannot cast it.",
                 cost, (unsigned)h->st.spell_points);
        put(why, n, text);
        return 0;
    }
    if (!herostats_knows_spell(&h->st, spell)) {
        put(why, n, "The spell was not found.");
        return 0;
    }
    if (!advspell_is_adventure(spell))
        return 1;
    if (h->color >= 6) {
        put(why, n, "This hero is not able to cast adventure spells.");
        return 0;
    }
    if ((spell == SPELL_SUMMONBOAT || spell == SPELL_TOWNGATE || spell == SPELL_TOWNPORTAL) && hero_on_boat(w, h)) {
        put(why, n, "This spell cannot be cast on a boat.");
        return 0;
    }
    if (h->move_points < advspell_min_move(spell)) {
        put(why, n, "Your hero is too tired to cast this spell today. Try again tomorrow.");
        return 0;
    }
    switch (spell) {
    case SPELL_SUMMONBOAT: {
        int k, near_water = 0, src, dst;
        for (k = 0; k < 9; k++) { /* isHeroNearWater */
            int x = h->x + k % 3 - 1, y = h->y + k / 3 - 1;
            if (k != 4 && x >= 0 && y >= 0 && x < w->map.w && y < w->map.h && tile_is_water(&w->map, world_index(w, x, y)))
                near_water = 1;
        }
        if (!near_water) {
            put(why, n, "This spell can only be cast near an ocean.");
            return 0;
        }
        src = advspell_summonable_boat(w, hero);
        dst = advspell_boat_position(w, hero);
        if (src < 0 && dst < 0) {
            put(why, n, "There are no boats available and no ocean adjacent to the hero where this spell will work.");
            return 0;
        }
        if (src < 0) {
            put(why, n, "There are no boats available for this spell.");
            return 0;
        }
        if (dst < 0) {
            put(why, n, "There is no ocean adjacent to the hero where this spell will work.");
            return 0;
        }
        break;
    }
    case SPELL_TOWNGATE: {
        int c = advspell_town_gate(w, hero), g;
        if (c < 0) {
            put(why, n, "You do not own any town or castle that is not currently occupied by a hero. This spell will have no effect.");
            return 0;
        }
        if (world_index(w, w->castles[c].x, w->castles[c].y) == ht) {
            put(why, n, "This hero is already in a town, so this spell will have no effect.");
            return 0;
        }
        if ((g = castle_guest_hero(w, c)) >= 0) {
            snprintf(text, sizeof text, "The nearest town is %%{town}.\n\nThis town is occupied by your hero %%{hero}.");
            subst(text, sizeof text, "%{town}", w->castles[c].name);
            subst(text, sizeof text, "%{hero}", w->heroes[g].name);
            put(why, n, text);
            return 0;
        }
        break;
    }
    case SPELL_TOWNPORTAL: {
        int c, any = 0;
        for (c = 0; c < w->ncastles; c++)
            any |= advspell_portal_ok(w, hero, c);
        if (!any) {
            put(why, n, "You do not own any town or castle that is not currently occupied by a hero. This spell will have no effect.");
            return 0;
        }
        break;
    }
    case SPELL_IDENTIFYHERO: {
        int have, can;
        if (a && (a->modes[h->color] & KM_IDENTIFYHERO)) {
            put(why, n, "This spell is already in effect.");
            return 0;
        }
        opponents(w, h->color, &have, &can);
        if (!have && !can) {
            put(why, n, "No opponent neither has nor can have any hero under their command anymore. Casting this spell will have no effect.");
            return 0;
        }
        if (!have) {
            put(why, n, "No opponent has a hero under their command at this time. Casting this spell will have no effect.");
            return 0;
        }
        break;
    }
    case SPELL_VISIONS:
        {
            int32_t m[1];
            if (!advspell_visions(w, fog, hero, m, 1)) {
                snprintf(text, sizeof text, "You must be within %u spaces of a monster for the Visions spell to work.", VISIONS_DISTANCE);
                put(why, n, text);
                return 0;
            }
        }
        break;
    case SPELL_HAUNT:
    case SPELL_SETEGUARDIAN:
    case SPELL_SETAGUARDIAN:
    case SPELL_SETFGUARDIAN:
    case SPELL_SETWGUARDIAN: {
        const AdvGuard *g;
        if (h->under != OBJ_MINE) {
            put(why, n, "You must be standing on the entrance to a mine (sawmills and alchemist labs do not count) to cast this spell.");
            return 0;
        }
        g = advmap_guard(w, ht);
        if (g && g->count && advmap_guard_monster(g->spell) == MON_GHOST) {
            put(why, n, "You must first defeat the ghosts guarding the mine to cast this spell.");
            return 0;
        }
        if (spell != SPELL_HAUNT && advspell_guardians(w, hero, spell) <= (g ? g->count : 0u)) {
            put(why, n, "There are already at least as many elementals guarding the mine as this hero can generate. Casting this spell will have no effect.");
            return 0;
        }
        break;
    }
    default:
        break;
    }
    return 1;
}

/* ---------------------------------------------------------------- ActionSpellCast */

static ActMessage *say(ActionResult *r, const char *title, const char *text)
{
    ActMessage *m = &r->msg[r->nmsg < ACT_MESSAGES ? r->nmsg++ : ACT_MESSAGES - 1];
    memset(m, 0, sizeof *m);
    snprintf(m->title, sizeof m->title, "%s", title);
    snprintf(m->text, sizeof m->text, "%s", text);
    return m;
}

static void note(ActionResult *r, int tile)
{
    int k;
    for (k = 0; k < r->nchanged; k++)
        if (r->changed[k] == tile)
            return;
    if (r->nchanged < ACT_CHANGED)
        r->changed[r->nchanged++] = tile;
}

/* SpellCasted */
static void spell_casted(Hero *h, unsigned spell)
{
    unsigned sp = spell_cost(spell, &h->st), mp = advspell_move_cost(spell);
    h->st.spell_points = (uint16_t)(h->st.spell_points - (sp < h->st.spell_points ? sp : h->st.spell_points));
    h->move_points -= mp < h->move_points ? mp : h->move_points;
}

/* Move2Dest of a spell: the hero's route goes, the caller scouts and redraws. */
static void teleport(World *w, int hero, int tile, ActionResult *r)
{
    Hero *h = &w->heroes[hero];
    r->event = AE_HERO_MOVED;
    r->event_arg = world_index(w, h->x, h->y);
    advmap_move_hero(w, hero, tile);
    h->path.len = h->path.done = 0;
    h->path.dest = -1;
    h->moving = 0;
    r->hero_changed = 1;
    r->sound = ASND_KILLFADE;
}

/* HeroesTownGate */
static void town_gate(World *w, int hero, int castle, ActionResult *r)
{
    Castle *c = &w->castles[castle];
    teleport(w, hero, world_index(w, c->x, c->y), r);
    castle_train_hero(c, &w->heroes[hero].st); /* trainHeroInMageGuild */
}

int advspell_cast(World *w, int hero, unsigned spell, int32_t target, ActionResult *r)
{
    Hero *h = &w->heroes[hero];
    AdvState *a = advmap_of(w);
    int ht = world_index(w, h->x, h->y);

    memset(r, 0, sizeof *r);
    r->hero = (int16_t)hero;
    r->tile = ht;
    switch (spell) {
    case SPELL_VIEWMINES: r->event = AE_VIEW_WORLD, r->event_arg = VW_MINES; break;
    case SPELL_VIEWRESOURCES: r->event = AE_VIEW_WORLD, r->event_arg = VW_RESOURCES; break;
    case SPELL_VIEWARTIFACTS: r->event = AE_VIEW_WORLD, r->event_arg = VW_ARTIFACTS; break;
    case SPELL_VIEWTOWNS: r->event = AE_VIEW_WORLD, r->event_arg = VW_TOWNS; break;
    case SPELL_VIEWHEROES: r->event = AE_VIEW_WORLD, r->event_arg = VW_HEROES; break;
    case SPELL_VIEWALL: r->event = AE_VIEW_WORLD, r->event_arg = VW_ALL; break;
    case SPELL_IDENTIFYHERO:
        if (a && h->color < 6)
            a->modes[h->color] |= KM_IDENTIFYHERO;
        say(r, "Identify Hero", "Enemy heroes are now fully identifiable.");
        break;
    case SPELL_SUMMONBOAT: {
        int src = advspell_summonable_boat(w, hero), dst = advspell_boat_position(w, hero);
        if (src < 0 || dst < 0)
            return 0;
        advmap_take_boat(w, src, r->changed, &r->nchanged, ACT_CHANGED); /* the fade-out removes it */
        advmap_put_boat(w, dst, D_RIGHT, h->color, r->changed, &r->nchanged, ACT_CHANGED);
        break; /* the fades have no sound */
    }
    case SPELL_DIMENSIONDOOR:
        if (!advspell_dd_ok(w, hero, target))
            return 0;
        teleport(w, hero, target, r);
        break; /* TODO: ActionNewPosition (monsters next to the arrival attack) */
    case SPELL_TOWNGATE: {
        int c = advspell_town_gate(w, hero);
        if (c < 0 || castle_guest_hero(w, c) >= 0)
            return 0;
        town_gate(w, hero, c, r);
        break;
    }
    case SPELL_TOWNPORTAL:
        if (!advspell_portal_ok(w, hero, target))
            return 0;
        town_gate(w, hero, target, r);
        break;
    case SPELL_VISIONS:
        break; /* the dialogs are the caller's (advspell_visions); fheroes2 sets Heroes::VISIONS */
    case SPELL_HAUNT:
    case SPELL_SETEGUARDIAN:
    case SPELL_SETAGUARDIAN:
    case SPELL_SETFGUARDIAN:
    case SPELL_SETWGUARDIAN: {
        unsigned count = advspell_guardians(w, hero, spell);
        if (!count || h->under != OBJ_MINE)
            return 0;
        if (!advmap_set_guard(w, ht, spell, count))
            return 0;
        if (spell == SPELL_HAUNT && w->kingdoms[h->color < 6 ? h->color : 0].control == CONTROL_HUMAN)
            action_capture(w, ht, C_NONE, r); /* the mine is nobody's now */
        note(r, ht);
        break;
    }
    default:
        return 0;
    }
    spell_casted(h, spell);
    r->hero_changed = 1;
    return 1;
}

int advspell_summon_boat_to(World *w, int hero, int dst, ActionResult *r)
{
    Hero *h = &w->heroes[hero];
    int src = advspell_summonable_boat(w, hero);
    memset(r, 0, sizeof *r);
    r->hero = (int16_t)hero;
    r->tile = dst;
    if (src < 0 || dst < 0 || !tile_is_water(&w->map, dst))
        return 0;
    advmap_take_boat(w, src, r->changed, &r->nchanged, ACT_CHANGED);
    advmap_put_boat(w, dst, D_RIGHT, h->color, r->changed, &r->nchanged, ACT_CHANGED);
    spell_casted(h, SPELL_SUMMONBOAT);
    r->hero_changed = 1;
    return 1;
}

/* ---------------------------------------------------------------- the day */

void advspell_new_day(World *w)
{
    AdvState *a = advmap_of(w);
    int c, i;
    for (c = 0; a && c < 6; c++) { /* Kingdom::ActionNewDay */
        a->modes[c] &= (uint8_t)~KM_IDENTIFYHERO;
        a->nvision[c] = 0; /* _monstersUnderVision */
    }
    for (i = 0; i < w->nheroes; i++) { /* Heroes::ActionNewDay: _replenishSpellPoints */
        Hero *h = &w->heroes[i];
        unsigned max = herostats_max_spell_points(&h->st), cur = h->st.spell_points;
        int c = hero_in_castle(w, i);
        if (h->gone || cur >= max) /* doubled at an Artesian Spring: left as they are */
            continue;
        if (c >= 0 && castle_mage_guild_level(&w->castles[c]) > 0)
            cur = max;
        else /* getDailyRestoredSpellPoints: 1, the Power Ring's 2, Mysticism */
            cur += 1 + (herostats_has_artifact(&h->st, ART_POWER_RING) ? 2u : 0u) + herostats_skill_value(&h->st, SK_MYSTICISM);
        h->st.spell_points = (uint16_t)(cur < max ? cur : max);
    }
}
