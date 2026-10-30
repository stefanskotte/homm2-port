/* actiontest: adventure map object actions on an original map (host test tool).
 *
 *   actiontest [-a] MAPFILE... [-s seed]
 *
 * Loads each map (world_load + tilestate_init), then for a list of object types takes the
 * first two tiles of each type, teleports the first hero onto the tile (or next to it for the
 * objects a hero acts on from the front) and runs action_visit. Every message, question,
 * battle request and event is printed; questions are answered "yes" / the first choice /
 * the most possible, battles are won, until the visit is over. Then the funds change, the
 * changed tiles and the tile's type and passability before and after are printed.
 * -a: visit every action object type found on the map, not only the list.
 *
 * Self-checks: after all visits World.pass / World.types equal a full pass_compute_ex() of the
 * modified map (the incremental window recomputation of mapedit.c is exact), mines owned per
 * resource, and one new week (windmills, dwellings, monster growth).
 *
 * Sounds: every message prints its ASND_* sound and MUS_* theme, and is checked against the
 * table of fheroes2's PlaySound / MusicalEffectPlayer calls below (sound_table); the pickup /
 * fade sound of ActionResult.sound is checked for the objects that vanish. A mismatch is
 * reported as "SOUND MISMATCH" and makes the exit code non-zero.
 *
 * Build (from the project root):
 *   cc -std=c99 -Wall -Wextra -o build/host/actiontest src/game/tools/actiontest.c \
 *      src/game/ *.c src/conv/mp2.c src/conv/io.c */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/mus.h"
#include "../../conv/io.h"
#include "../action.h"
#include "../acttext.h"
#include "../mapedit.h"
#include "../monster.h"
#include "../objinfo.h"
#include "../pass.h"
#include "../tilestate.h"
#include "../world.h"

static const char *const res_names[RS_COUNT] = { "wood", "mercury", "ore", "sulfur", "crystal", "gems", "gold" };

static const uint16_t test_types[] = {
    OBJ_RESOURCE, OBJ_CAMPFIRE, OBJ_TREASURE_CHEST, OBJ_SEA_CHEST, OBJ_ARTIFACT, OBJ_MINE, OBJ_SAWMILL, OBJ_ALCHEMIST_LAB,
    OBJ_LIGHTHOUSE, OBJ_WINDMILL, OBJ_WATER_WHEEL, OBJ_MAGIC_GARDEN, OBJ_LEAN_TO, OBJ_MAGIC_WELL, OBJ_ARTESIAN_SPRING,
    OBJ_FOUNTAIN, OBJ_FAERIE_RING, OBJ_IDOL, OBJ_MERMAID, OBJ_OASIS, OBJ_TEMPLE, OBJ_WATERING_HOLE, OBJ_BUOY,
    OBJ_SHRINE_FIRST_CIRCLE, OBJ_SHRINE_SECOND_CIRCLE, OBJ_SHRINE_THIRD_CIRCLE, OBJ_WITCHS_HUT, OBJ_TREE_OF_KNOWLEDGE,
    OBJ_FORT, OBJ_MERCENARY_CAMP, OBJ_WITCH_DOCTORS_HUT, OBJ_STANDING_STONES, OBJ_GAZEBO, OBJ_ARENA, OBJ_XANADU, OBJ_STABLES,
    OBJ_HILL_FORT, OBJ_FREEMANS_FOUNDRY, OBJ_SIGN, OBJ_BOTTLE, OBJ_SKELETON, OBJ_WAGON, OBJ_FLOTSAM, OBJ_SHIPWRECK_SURVIVOR,
    OBJ_GRAVEYARD, OBJ_SHIPWRECK, OBJ_DERELICT_SHIP, OBJ_PYRAMID, OBJ_GENIE_LAMP, OBJ_ABANDONED_MINE, OBJ_OBELISK,
    OBJ_OBSERVATION_TOWER, OBJ_ORACLE, OBJ_TRADING_POST, OBJ_PEASANT_HUT, OBJ_ARCHER_HOUSE, OBJ_GOBLIN_HUT, OBJ_DWARF_COTTAGE,
    OBJ_HALFLING_HOLE, OBJ_TREE_HOUSE, OBJ_WATCH_TOWER, OBJ_EXCAVATION, OBJ_CAVE, OBJ_RUINS, OBJ_TREE_CITY, OBJ_WAGON_CAMP,
    OBJ_DESERT_TENT, OBJ_TROLL_BRIDGE, OBJ_CITY_OF_DEAD, OBJ_DRAGON_CITY, OBJ_MONSTER, OBJ_CASTLE,
    OBJ_EVENT, OBJ_STONE_LITHS, OBJ_WHIRLPOOL, OBJ_DAEMON_CAVE, OBJ_SPHINX, OBJ_ALCHEMIST_TOWER, OBJ_SIRENS, OBJ_JAIL,
    OBJ_TRAVELLER_TENT, OBJ_BARRIER
};

static int is_pol(const char *path)
{
    size_t n = strlen(path);
    return n >= 4 && toupper((unsigned char)path[n - 2]) == 'X';
}

static void move_hero(World *w, int hero, int tile)
{
    Hero *h = &w->heroes[hero];
    int old = world_index(w, h->x, h->y);
    w->types[old] = h->under;
    w->hero_at[old] = 0;
    h->x = (int16_t)(tile % w->map.w);
    h->y = (int16_t)(tile / w->map.w);
    h->under = w->types[tile];
    w->types[tile] = OBJ_HERO;
    w->hero_at[tile] = (int16_t)(hero + 1);
}

/* A free neighbour of tile from which the hero could step onto it. */
static int front_tile(const World *w, int tile)
{
    unsigned k;
    for (k = 0; k < 8; k++) {
        int j = dir_neighbour(&w->map, tile, pass_dirs[k]);
        if (j >= 0 && !w->hero_at[j] && PASS_DIRS(w->pass[j]) && !obj_is_action(w->types[j]))
            return j;
    }
    for (k = 0; k < 8; k++) {
        int j = dir_neighbour(&w->map, tile, pass_dirs[k]);
        if (j >= 0 && !w->hero_at[j] && !obj_is_action(w->types[j]))
            return j;
    }
    return -1;
}

static const char *const snd_names[ASND_COUNT] = { "none", "pickup", "treasure", "experience", "goodluck", "badluck", "goodmorale",
                                                   "badmorale", "killfade", "teleport" };
static const char *const mus_names[] = {
#define MUS_STR(n) #n,
    MUS_LIST(MUS_STR)
#undef MUS_STR
    "?"
};

/* heroes_action.cpp: (object, message variant) -> M82 sound / MUS theme. Messages not listed
 * must have neither (when listed as "silent"), the rest are not checked. */
static const struct {
    uint16_t object;
    uint8_t variant, sound, theme;
} sound_table[] = {
    { OBJ_SKELETON, 0, ASND_TREASURE, 0 }, { OBJ_SKELETON, 1, ASND_EXPERIENCE, 0 }, { OBJ_SKELETON, 2, 0, 0 },
    { OBJ_WAGON, 0, ASND_TREASURE, 0 }, { OBJ_WAGON, 1, ASND_EXPERIENCE, 0 }, { OBJ_WAGON, 2, 0, 0 },
    { OBJ_WINDMILL, 0, ASND_TREASURE, 0 }, { OBJ_WINDMILL, 1, 0, 0 }, { OBJ_WATER_WHEEL, 0, ASND_TREASURE, 0 },
    { OBJ_LEAN_TO, 0, ASND_EXPERIENCE, 0 }, { OBJ_LEAN_TO, 1, 0, 0 }, { OBJ_MAGIC_GARDEN, 0, ASND_TREASURE, MUS_TREEHOUSE },
    { OBJ_MAGIC_GARDEN, 1, 0, 0 }, { OBJ_CAMPFIRE, 0, 0, 0 }, { OBJ_RESOURCE, 0, 0, 0 }, { OBJ_FLOTSAM, 0, 0, 0 },
    { OBJ_SHRINE_FIRST_CIRCLE, 0, ASND_TREASURE, 0 }, { OBJ_SHRINE_FIRST_CIRCLE, 2, 0, 0 },
    { OBJ_SHRINE_THIRD_CIRCLE, 0, ASND_TREASURE, 0 }, { OBJ_SHRINE_THIRD_CIRCLE, 1, 0, 0 },
    { OBJ_WITCHS_HUT, 0, 0, MUS_EXPERIENCE }, { OBJ_WITCHS_HUT, 2, 0, 0 },
    { OBJ_FOUNTAIN, 0, ASND_GOODLUCK, 0 }, { OBJ_FOUNTAIN, 1, 0, 0 }, { OBJ_FAERIE_RING, 0, ASND_GOODLUCK, 0 },
    { OBJ_IDOL, 0, ASND_GOODLUCK, 0 }, { OBJ_MERMAID, 0, ASND_GOODLUCK, 0 },
    { OBJ_OASIS, 0, ASND_GOODMORALE, 0 }, { OBJ_OASIS, 1, 0, 0 }, { OBJ_TEMPLE, 0, ASND_GOODMORALE, 0 },
    { OBJ_WATERING_HOLE, 0, ASND_GOODMORALE, 0 }, { OBJ_BUOY, 0, ASND_GOODMORALE, 0 },
    { OBJ_FORT, 0, 0, MUS_SKILL }, { OBJ_FORT, 1, 0, 0 }, { OBJ_MERCENARY_CAMP, 0, 0, MUS_SKILL },
    { OBJ_WITCH_DOCTORS_HUT, 0, 0, MUS_SKILL }, { OBJ_STANDING_STONES, 0, 0, MUS_SKILL },
    { OBJ_GAZEBO, 0, ASND_EXPERIENCE, MUS_EXPERIENCE }, { OBJ_GAZEBO, 1, 0, 0 },
    { OBJ_SHIPWRECK_SURVIVOR, 0, ASND_TREASURE, 0 }, { OBJ_SHIPWRECK_SURVIVOR, 1, 0, 0 },
    { OBJ_ARTIFACT, 0, ASND_TREASURE, 0 }, { OBJ_ARTIFACT, 1, 0, 0 }, { OBJ_ARTIFACT, 2, 0, 0 }, { OBJ_ARTIFACT, 3, 0, 0 },
    { OBJ_ARTIFACT, 4, 0, 0 }, { OBJ_ARTIFACT, 5, 0, 0 }, { OBJ_ARTIFACT, 6, 0, 0 }, { OBJ_ARTIFACT, 7, 0, 0 },
    { OBJ_ARTIFACT, 8, ASND_TREASURE, 0 }, { OBJ_ARTIFACT, 9, 0, 0 }, { OBJ_ARTIFACT, 10, ASND_EXPERIENCE, 0 },
    { OBJ_ARTIFACT, 11, 0, 0 },
    { OBJ_TREASURE_CHEST, 0, ASND_TREASURE, 0 }, { OBJ_TREASURE_CHEST, 1, 0, 0 }, { OBJ_SEA_CHEST, 2, 0, 0 },
    { OBJ_SEA_CHEST, 3, 0, 0 }, { OBJ_SEA_CHEST, 4, 0, 0 },
    { OBJ_GENIE_LAMP, 0, 0, MUS_ARABIAN }, { OBJ_LIGHTHOUSE, 0, 0, MUS_XANADU }, { OBJ_MINE, 0, 0, 0 }, { OBJ_SAWMILL, 0, 0, 0 },
    { OBJ_ABANDONED_MINE, 0, 0, MUS_WATCHTOWER }, { OBJ_ABANDONED_MINE, 1, 0, 0 },
    { OBJ_TREE_HOUSE, 0, ASND_EXPERIENCE, MUS_TREEHOUSE }, { OBJ_PEASANT_HUT, 0, ASND_EXPERIENCE, 0 },
    { OBJ_PEASANT_HUT, 1, 0, 0 }, { OBJ_TREE_CITY, 0, ASND_EXPERIENCE, MUS_TREEHOUSE },
    { OBJ_WAGON_CAMP, 0, ASND_EXPERIENCE, MUS_TREEHOUSE }, { OBJ_DESERT_TENT, 0, ASND_EXPERIENCE, MUS_ARABIAN },
    { OBJ_RUINS, 0, ASND_EXPERIENCE, 0 }, { OBJ_RUINS, 1, 0, 0 },
    { OBJ_CITY_OF_DEAD, 0, 0, 0 }, { OBJ_CITY_OF_DEAD, 1, 0, MUS_DUNGEON }, { OBJ_CITY_OF_DEAD, 2, 0, MUS_DUNGEON },
    { OBJ_CITY_OF_DEAD, 3, 0, 0 }, { OBJ_TROLL_BRIDGE, 2, 0, MUS_DUNGEON }, { OBJ_DRAGON_CITY, 1, 0, MUS_DUNGEON },
    { OBJ_GRAVEYARD, 0, 0, MUS_WATCHTOWER }, { OBJ_GRAVEYARD, 1, ASND_BADMORALE, 0 }, { OBJ_GRAVEYARD, 2, 0, 0 },
    { OBJ_SHIPWRECK, 0, 0, MUS_WATCHTOWER }, { OBJ_DERELICT_SHIP, 0, 0, MUS_WATCHTOWER },
    { OBJ_PYRAMID, 0, 0, MUS_DUNGEON }, { OBJ_PYRAMID, 1, 0, 0 }, { OBJ_PYRAMID, 4, ASND_BADLUCK, 0 },
    { OBJ_MAGIC_WELL, 0, 0, MUS_WATERSPRING }, { OBJ_MAGIC_WELL, 1, 0, 0 }, { OBJ_MAGIC_WELL, 2, 0, MUS_WATERSPRING },
    { OBJ_ARTESIAN_SPRING, 0, 0, MUS_WATERSPRING }, { OBJ_ARTESIAN_SPRING, 1, 0, MUS_WATERSPRING }, { OBJ_ARTESIAN_SPRING, 2, 0, 0 },
    { OBJ_XANADU, 0, 0, MUS_XANADU }, { OBJ_XANADU, 1, 0, 0 }, { OBJ_XANADU, 2, 0, 0 },
    { OBJ_HILL_FORT, 0, 0, MUS_HILLFORT }, { OBJ_HILL_FORT, 1, 0, 0 }, { OBJ_FREEMANS_FOUNDRY, 0, 0, 0 },
    { OBJ_TREE_OF_KNOWLEDGE, 0, 0, MUS_EXPERIENCE }, { OBJ_TREE_OF_KNOWLEDGE, 1, 0, MUS_EXPERIENCE },
    { OBJ_TREE_OF_KNOWLEDGE, 2, 0, MUS_EXPERIENCE }, { OBJ_TREE_OF_KNOWLEDGE, 3, 0, 0 },
    { OBJ_ARENA, 0, ASND_EXPERIENCE, 0 }, { OBJ_ARENA, 1, 0, 0 },
    { OBJ_OBELISK, 0, ASND_EXPERIENCE, 0 }, { OBJ_OBELISK, 1, 0, 0 },
    { OBJ_OBSERVATION_TOWER, 0, 0, MUS_WATCHTOWER }, { OBJ_ORACLE, 0, 0, MUS_WATERSPRING },
    { OBJ_SIGN, 0, 0, 0 }, { OBJ_BOTTLE, 0, 0, 0 },
    { OBJ_WHIRLPOOL, 0, 0, 0 },
    { OBJ_DAEMON_CAVE, 0, 0, MUS_DEMONCAVE }, { OBJ_DAEMON_CAVE, 1, 0, MUS_DEMONCAVE }, { OBJ_DAEMON_CAVE, 2, 0, MUS_DEMONCAVE },
    { OBJ_DAEMON_CAVE, 3, 0, MUS_DEMONCAVE }, { OBJ_DAEMON_CAVE, 4, 0, MUS_DEMONCAVE }, { OBJ_DAEMON_CAVE, 5, 0, MUS_DEMONCAVE },
    { OBJ_DAEMON_CAVE, 6, 0, MUS_DEMONCAVE }, { OBJ_DAEMON_CAVE, 7, 0, MUS_DEMONCAVE }, { OBJ_DAEMON_CAVE, 8, 0, 0 },
    { OBJ_SPHINX, 0, 0, MUS_ARABIAN }, { OBJ_SPHINX, 1, 0, MUS_ARABIAN }, { OBJ_SPHINX, 2, 0, MUS_ARABIAN },
    { OBJ_SPHINX, 3, 0, MUS_ARABIAN }, { OBJ_SPHINX, 4, 0, MUS_ARABIAN },
    { OBJ_ALCHEMIST_TOWER, 0, 0, 0 }, { OBJ_ALCHEMIST_TOWER, 1, ASND_EXPERIENCE, 0 }, { OBJ_ALCHEMIST_TOWER, 2, ASND_GOODLUCK, 0 },
    { OBJ_ALCHEMIST_TOWER, 3, 0, 0 },
    { OBJ_SIRENS, 0, 0, 0 }, { OBJ_SIRENS, 1, 0, 0 }, { OBJ_SIRENS, 2, ASND_EXPERIENCE, 0 },
    { OBJ_JAIL, 0, ASND_EXPERIENCE, 0 }, { OBJ_JAIL, 1, 0, 0 },
    { OBJ_BARRIER, 0, ASND_EXPERIENCE, 0 }, { OBJ_BARRIER, 1, 0, 0 }, { OBJ_TRAVELLER_TENT, 0, ASND_EXPERIENCE, 0 }
};
static int sound_ok, sound_bad;

static void check_sound(const ActMessage *m)
{
    size_t k;
    for (k = 0; k < sizeof sound_table / sizeof sound_table[0]; k++) {
        if (sound_table[k].object != m->object || sound_table[k].variant != m->variant)
            continue;
        if (sound_table[k].sound == m->sound && sound_table[k].theme == m->theme) {
            sound_ok++;
        } else {
            sound_bad++;
            printf("    SOUND MISMATCH %u/%u: got %s/%s, fheroes2 plays %s/%s\n", m->object, m->variant, snd_names[m->sound % ASND_COUNT],
                   mus_names[m->theme % MUS_COUNT], snd_names[sound_table[k].sound], mus_names[sound_table[k].theme]);
        }
        return;
    }
}

/* ActionResult.sound after an object type's step: pickups, fading monsters. */
static void check_step_sound(unsigned type, const ActionResult *r)
{
    int pick = type == OBJ_RESOURCE || type == OBJ_CAMPFIRE || type == OBJ_FLOTSAM || type == OBJ_SHIPWRECK_SURVIVOR
               || type == OBJ_TREASURE_CHEST || type == OBJ_SEA_CHEST || type == OBJ_BOTTLE;
    if (pick && r->object_gone && r->sound != ASND_PICKUP) {
        sound_bad++;
        printf("    SOUND MISMATCH %s removed without the pickup sound (%s)\n", action_object_name(type), snd_names[r->sound % ASND_COUNT]);
    } else if (type == OBJ_MONSTER && r->object_gone && r->sound != ASND_KILLFADE && r->sound != ASND_PICKUP) {
        sound_bad++;
        printf("    SOUND MISMATCH monster stack gone without the fade sound\n");
    } else if (!r->object_gone && r->sound == ASND_PICKUP) {
        sound_bad++;
        printf("    SOUND MISMATCH pickup sound but the object stays\n");
    } else if (pick || type == OBJ_MONSTER) {
        sound_ok++;
    }
}

static void print_rewards(const ActMessage *m)
{
    int k;
    for (k = 0; k < m->nrewards; k++) {
        const ActReward *rw = &m->rewards[k];
        switch (rw->kind) {
        case AR_RESOURCE: printf(" [%ld %s%s]", (long)rw->value, res_names[rw->id % RS_COUNT], rw->per_day ? "/day" : ""); break;
        case AR_ARTIFACT: printf(" [artifact %s]", rw->id < ACTTEXT_ARTIFACTS ? acttext_artifact[rw->id] : "?"); break;
        case AR_EXPERIENCE: printf(" [%ld exp]", (long)rw->value); break;
        case AR_PRIMARY: printf(" [primary %u %+ld]", rw->id, (long)rw->value); break;
        case AR_SECONDARY: printf(" [skill %u level %ld]", rw->id, (long)rw->value); break;
        case AR_SPELL: printf(" [spell %s]", rw->id < ACTTEXT_SPELLS ? acttext_spell[rw->id] : "?"); break;
        case AR_LUCK: printf(" [luck %+ld]", (long)rw->value); break;
        case AR_MORALE: printf(" [morale %+ld]", (long)rw->value); break;
        case AR_MONSTER: printf(" [monster %s]", monster_info(rw->id)->name); break;
        default: break;
        }
    }
}

static void print_msg(const char *what, const ActMessage *m)
{
    char text[ACT_TEXT];
    size_t i;
    snprintf(text, sizeof text, "%s", m->text);
    for (i = 0; text[i]; i++)
        if (text[i] == '\n')
            text[i] = '|';
    printf("    %s %u/%u%s \"%s\": %s", what, m->object, m->variant, m->style == AMS_STATUS ? " (status)" : "", m->title, text);
    print_rewards(m);
    if (m->sound || m->theme)
        printf(" {sound %s, theme %s}", snd_names[m->sound % ASND_COUNT], mus_names[m->theme % MUS_COUNT]);
    printf("\n");
    check_sound(m);
}

static void print_result(const World *w, const ActionResult *r)
{
    int k, rs;
    for (k = 0; k < r->nmsg; k++)
        print_msg("msg", &r->msg[k]);
    if (r->q.kind != AQ_NONE) {
        print_msg(r->q.kind == AQ_YES_NO       ? "ask yes/no"
                  : r->q.kind == AQ_GOLD_OR_EXP ? "ask gold/exp"
                  : r->q.kind == AQ_RECRUIT     ? "ask recruit"
                  : r->q.kind == AQ_TEXT        ? "ask text"
                                                : "ask skill",
                  &r->q.msg);
        if (r->q.kind == AQ_GOLD_OR_EXP)
            printf("      gold %lu or exp %lu\n", (unsigned long)r->q.value_a, (unsigned long)r->q.value_b);
        if (r->q.kind == AQ_RECRUIT)
            printf("      up to %lu %s at %ld gold\n", (unsigned long)r->q.max, monster_info(r->q.monster)->plural, (long)r->q.cost[RS_GOLD]);
    }
    if (r->sound)
        printf("    step sound %s\n", snd_names[r->sound % ASND_COUNT]);
    if (r->hero_lost)
        printf("    the hero dies\n");
    if (r->event == AE_TELEPORT)
        printf("    teleported from %d to (%d,%d)\n", (int)r->event_arg, w->heroes[r->hero].x, w->heroes[r->hero].y);
    if (r->event == AE_PRISONER)
        printf("    prisoner %s freed (hero %d, colour %u)\n", w->heroes[r->event_arg].name, (int)r->event_arg, w->heroes[r->event_arg].color);
    if (r->battle.active) {
        printf("    battle at %d:", (int)r->battle.tile);
        for (k = 0; k < ARMY_SLOTS; k++)
            if (troop_is_valid(&r->battle.army.t[k]))
                printf(" %u %s", r->battle.army.t[k].count, monster_info(r->battle.army.t[k].monster)->plural);
        if (r->battle.castle >= 0)
            printf(" (castle %s)", w->castles[r->battle.castle].name);
        printf("\n");
    }
    if (r->event)
        printf("    event %u arg %ld\n", r->event, (long)r->event_arg);
    for (rs = 0; rs < RS_COUNT; rs++)
        if (r->res_delta[rs])
            printf("    funds %+ld %s\n", (long)r->res_delta[rs], res_names[rs]);
    if (r->nchanged) {
        printf("    changed tiles:");
        for (k = 0; k < r->nchanged; k++)
            printf(" (%d,%d)", (int)(r->changed[k] % w->map.w), (int)(r->changed[k] / w->map.w));
        printf("\n");
    }
}

static int find_tiles(const World *w, unsigned type, int *out, int max)
{
    int i, n = 0, cnt = w->map.w * w->map.h;
    for (i = 0; i < cnt && n < max; i++) {
        unsigned t = w->hero_at[i] ? w->heroes[w->hero_at[i] - 1].under : w->types[i];
        if (t == type)
            out[n++] = i;
    }
    return n;
}

/* Tiles that got flag parts: fheroes2 does not recompute passability for flags (Tile::updateFlag),
 * so a full recomputation may differ next to them. */
static int32_t flagged[512];
static int nflagged;

static void note_flags(const World *w, const ActionResult *r)
{
    int k;
    for (k = 0; k < r->nchanged; k++) {
        const MapTile *t = &w->map.tiles[r->changed[k]];
        int p;
        for (p = 0; p < t->num_parts; p++)
            if (w->map.parts[t->first_part + p].icn_type == ICN_FLAG32 && nflagged < 512) {
                flagged[nflagged++] = r->changed[k];
                break;
            }
    }
}

static int near_flag(const World *w, int i)
{
    int k;
    for (k = 0; k < nflagged; k++) {
        int dx = i % w->map.w - flagged[k] % w->map.w, dy = i / w->map.w - flagged[k] / w->map.w;
        if (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1)
            return 1;
    }
    return 0;
}

static HeroStats snapshot; /* every visit starts with the same hero (army, artifacts, skills) */

static void visit(World *w, int tile)
{
    Hero *h = &w->heroes[0];
    ActionResult *r = malloc(sizeof *r);
    unsigned type = w->hero_at[tile] ? OBJ_HERO : w->types[tile];
    uint16_t pass_before = w->pass[tile];
    int stand, step;
    TileMeta *tm = tilestate_get(w, tile);

    if (w->hero_at[tile] && w->hero_at[tile] != 1) {
        free(r);
        return;
    }
    if (w->hero_at[tile] == 1) /* our hero stands there: step off first */
        type = h->under;
    printf("  %s at (%d,%d)", action_object_name(type), tile % w->map.w, tile / w->map.w);
    if (tm)
        printf(" meta %lu %lu %u owner %u", (unsigned long)tm->m0, (unsigned long)tm->m1, tm->m2, tm->color);
    if (type == OBJ_MONSTER)
        printf(" %s", monster_info(tilestate_monster(w, tile, OBJ_MONSTER))->plural);
    printf("\n");
    if (w->hero_at[tile] != 1) {
        int f = front_tile(w, tile);
        if (f < 0) {
            printf("    (no tile around)\n");
            free(r);
            return;
        }
        move_hero(w, 0, f);
        if (!action_stay_in_front(w, 0, tile))
            move_hero(w, 0, tile);
    }
    h->st = snapshot;
    stand = world_index(w, h->x, h->y);
    if (!action_visit(w, 0, tile, r)) {
        printf("    no action\n");
        free(r);
        return;
    }
    print_result(w, r);
    check_step_sound(type, r);
    note_flags(w, r);
    for (step = 0; step < 6 && action_pending(r); step++) {
        if (r->battle.active) {
            printf("   -> battle won\n");
            action_battle_done(w, r, 1, NULL);
        } else {
            int choice = r->q.kind == AQ_RECRUIT ? (int)r->q.max : r->q.kind == AQ_SKILL ? PS_ATTACK : 1;
            if (r->q.kind == AQ_TEXT) { /* the Sphinx: its first answer, or a wrong one every other time */
                static int wrong;
                unsigned size;
                const uint8_t *b = tilestate_block(w, tile, &size);
                char answer[16];
                snprintf(answer, sizeof answer, "%s", (wrong ^= 1) || !b ? "zzzz" : (const char *)b + 32);
                printf("   -> answer \"%s\"\n", answer);
                action_answer_text(w, r, answer);
            } else {
                printf("   -> answer %d\n", choice);
                action_answer(w, r, choice);
            }
        }
        print_result(w, r);
        check_step_sound(type, r);
        note_flags(w, r);
    }
    printf("    tile type %s -> %s, pass %03x -> %03x%s\n", action_object_name(type),
           action_object_name(w->hero_at[tile] ? w->heroes[w->hero_at[tile] - 1].under : w->types[tile]), PASS_DIRS(pass_before),
           PASS_DIRS(w->pass[tile]), stand == tile ? " (hero on it)" : "");
    free(r);
}

static int check_pass(World *w)
{
    int n = w->map.w * w->map.h, i, bad = 0, flag = 0;
    uint16_t *p = malloc((size_t)n * 2), *t = malloc((size_t)n * 2);
    pass_compute_ex(&w->map, p, t);
    for (i = 0; i < n; i++) {
        unsigned live = w->hero_at[i] ? w->heroes[w->hero_at[i] - 1].under : w->types[i];
        if ((p[i] != w->pass[i] || t[i] != live) && t[i] == live && near_flag(w, i)) {
            flag++;
            continue;
        }
        if (p[i] != w->pass[i] || t[i] != live) {
            if (bad < 8)
                printf("  MISMATCH at (%d,%d): pass %04x/%04x type %u/%u\n", i % w->map.w, i / w->map.w, w->pass[i], p[i], live, t[i]);
            bad++;
        }
    }
    free(p);
    free(t);
    printf("incremental passability: %s (%d mismatches; %d next to new flags, as in fheroes2)\n", bad ? "BAD" : "ok", bad, flag);
    return bad;
}

static int run(const char *path, uint32_t seed, int all)
{
    size_t len;
    uint8_t *d = load_file(path, &len);
    World *w = malloc(sizeof *w);
    uint8_t mines[RS_COUNT];
    size_t k;
    int tiles[2], n, i, bad;
    Kingdom *kd;

    nflagged = 0;
    if (world_load(w, d, len, is_pol(path), seed) != 0 || w->nheroes == 0) {
        fprintf(stderr, "%s: cannot load or no heroes\n", path);
        world_free(w); /* its tile state's registry slot too (world_free of a failed load is safe) */
        free(d);
        free(w);
        return 1;
    }
    {
        /* again, without the random objects' artifact status; the prisoners world_load put in the
         * jails stay */
        static int32_t jail[64], prisoner[64];
        int nj = 0;
        TileState *ts = tilestate_of(w);
        for (i = 0; i < ts->n && nj < 64; i++)
            if (ts->meta[i].type == OBJ_JAIL)
                jail[nj] = ts->meta[i].tile, prisoner[nj++] = (int32_t)ts->meta[i].m0;
        if (!tilestate_init(w, is_pol(path), NULL, d, len)) {
            fprintf(stderr, "%s: tilestate_init failed\n", path);
            return 1;
        }
        for (i = 0; i < nj; i++)
            tilestate_get(w, jail[i])->m0 = (uint32_t)prisoner[i];
    }
    printf("== %s: %dx%d, %d heroes, %d object entries; hero %s (%s colour %u)\n", path, w->map.w, w->map.h, w->nheroes,
           tilestate_of(w)->n, w->heroes[0].name, "", w->heroes[0].color);
    kd = &w->kingdoms[w->heroes[0].color];
    kd->res[RS_GOLD] += 20000; /* enough to buy what is offered */
    for (i = 0; i < RS_GOLD; i++)
        kd->res[i] += 20;
    army_add(&w->heroes[0].st.army, MON_CAVALRY, 5);
    snapshot = w->heroes[0].st;
    if (all) {
        unsigned type;
        for (type = OBJ_ACTION_OBJECT_TYPE + 1; type < 256; type++) {
            n = find_tiles(w, type, tiles, 2);
            for (i = 0; i < n; i++)
                visit(w, tiles[i]);
        }
    } else {
        for (k = 0; k < sizeof test_types / sizeof test_types[0]; k++) {
            n = find_tiles(w, test_types[k], tiles, 2);
            for (i = 0; i < n; i++)
                visit(w, tiles[i]);
        }
    }
    bad = check_pass(w);
    printf("sounds: %d checks ok, %d mismatches\n", sound_ok, sound_bad);
    bad += sound_bad;
    sound_ok = sound_bad = 0;
    action_mines_owned(w, w->heroes[0].color, mines);
    printf("mines owned by colour %u:", w->heroes[0].color);
    for (i = 0; i < RS_COUNT; i++)
        printf(" %s %u", res_names[i], mines[i]);
    printf(", lighthouses %u; luck %+d morale %+d\n", action_lighthouses_owned(w, w->heroes[0].color), action_luck_bonus(w, 0),
           action_morale_bonus(w, 0));
    {
        int mt[2], nm = find_tiles(w, OBJ_MONSTER, mt, 1), nw = find_tiles(w, OBJ_WINDMILL, tiles, 1);
        uint32_t before = nm ? tilestate_get(w, mt[0])->m0 : 0;
        w->day = 8;
        action_new_week(w);
        action_new_day(w);
        if (nm)
            printf("new week: monsters at (%d,%d) %lu -> %lu\n", mt[0] % w->map.w, mt[0] / w->map.w, (unsigned long)before,
                   (unsigned long)tilestate_get(w, mt[0])->m0);
        if (nw)
            printf("new week: windmill at (%d,%d) has %lu %s\n", tiles[0] % w->map.w, tiles[0] / w->map.w,
                   (unsigned long)tilestate_get(w, tiles[0])->m1, res_names[(tilestate_get(w, tiles[0])->m0 + RS_COUNT - 1) % RS_COUNT]);
    }
    tilestate_free(w);
    world_free(w);
    free(w);
    free(d);
    return bad != 0;
}

int main(int argc, char **argv)
{
    uint32_t seed = 12345;
    int i, rc = 0, all = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s") && i + 1 < argc)
            seed = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-a"))
            all = 1;
    }
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-s")) {
            i++;
            continue;
        }
        if (!strcmp(argv[i], "-a"))
            continue;
        rc |= run(argv[i], seed, all);
    }
    return rc;
}
