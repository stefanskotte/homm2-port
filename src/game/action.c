/* Adventure map object actions: see action.h. Function names in comments are the fheroes2
 * originals (heroes/heroes_action.cpp unless noted); the English texts are fheroes2's.
 *
 * Message variants (ActMessage.variant), per object: 0 is the main message; where an object has
 * several outcomes the code below numbers them (AV_*). */
#include "action.h"

#include "campaign.h"

#include <string.h>

#include "../common/mus.h"
#include "acttext.h"
#include "advmap.h"
#include "ground.h"
#include "heroinfo.h"
#include "mageguild.h"
#include "mapedit.h"
#include "monster.h"
#include "objinfo.h"
#include "randtab.h"
#include "rnd.h"
#include "tilestate.h"
#include "townrules.h"

/* Continuations. */
enum {
    P_NONE,
    P_CHEST,          /* gold or experience: pend_a gold, pend_b experience */
    P_ART_BUY,        /* buy the artifact? */
    P_ART_FIGHT,      /* fight the guards? */
    P_ART_BATTLE,     /* after the guards' battle */
    P_ART_ROGUES,     /* the rogues leap out (no question): the battle follows */
    P_MON_FREE,       /* join for free? */
    P_MON_MONEY,      /* join for money? pend_a count, pend_b gold */
    P_MON_FLEE,       /* pursue the fleeing monsters? */
    P_MON_BATTLE,     /* after the battle */
    P_DWELL_JOIN,     /* free dwelling: accept? */
    P_DWELL_ASK,      /* recruit dwelling: recruit? */
    P_RECRUIT,        /* how many? pend_a: remove the object when all are recruited */
    P_DWELL_FIGHT,    /* battle dwelling: fight? */
    P_DWELL_BATTLE,   /* after its battle */
    P_DWELL_VICTORY,  /* recruit after the victory? */
    P_GENIE,          /* rub the lamp? */
    P_ABANDONED,      /* enter the abandoned mine? */
    P_ABANDONED_BATTLE,
    P_GRAVE,          /* search the graveyard / shipwreck / derelict ship? */
    P_GRAVE_BATTLE,
    P_PYRAMID,        /* search the pyramid? */
    P_PYRAMID_BATTLE,
    P_TREE,           /* learn from the Tree of Knowledge? */
    P_ARENA,          /* which skill? */
    P_CASTLE_BATTLE,
    P_HERO_BATTLE,
    P_MINE_BATTLE,    /* the guardians of a mine (isCaptureObjectProtected) */
    P_MAGELLAN,       /* buy the maps? */
    P_DAEMON,         /* enter the Daemon Cave? */
    P_DAEMON_SERVANTS,/* fight the daemon's servants (else the daemon)? */
    P_DAEMON_PAY,     /* buy your life back? */
    P_DAEMON_BATTLE,  /* after the servants' battle */
    P_SPHINX,         /* accept the Sphinx's challenge? */
    P_SPHINX_ANSWER,  /* the answer (AQ_TEXT) */
    P_ALCHEMIST       /* pay to lose the cursed artifacts? */
};

/* ---- text helpers ---- */

static void scopy(char *d, size_t cap, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n >= cap)
        n = cap - 1;
    memcpy(d, s ? s : "", n);
    d[n] = 0;
}

static void sappend(char *d, size_t cap, const char *s)
{
    size_t l = strlen(d);
    if (l < cap)
        scopy(d + l, cap - l, s);
}

static void utoa10(uint32_t v, char out[12])
{
    char tmp[12];
    int n = 0, i;
    do {
        tmp[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    for (i = 0; i < n; i++)
        out[i] = tmp[n - 1 - i];
    out[n] = 0;
}

/* StringReplace: every key in d becomes val. */
static void subst(char *d, size_t cap, const char *key, const char *val)
{
    char tmp[ACT_TEXT];
    size_t kl = strlen(key), o = 0;
    const char *s = d;
    if (cap > sizeof tmp)
        cap = sizeof tmp;
    while (*s && o + 1 < cap) {
        if (!strncmp(s, key, kl)) {
            const char *v = val;
            while (*v && o + 1 < cap)
                tmp[o++] = *v++;
            s += kl;
        } else {
            tmp[o++] = *s++;
        }
    }
    tmp[o] = 0;
    memcpy(d, tmp, o + 1);
}

static void subst_u(char *d, size_t cap, const char *key, uint32_t v)
{
    char b[12];
    utoa10(v, b);
    subst(d, cap, key, b);
}

/* StringReplaceWithLowercase */
static void subst_lower(char *d, size_t cap, const char *key, const char *val)
{
    char low[64];
    size_t i;
    scopy(low, sizeof low, val);
    for (i = 0; low[i]; i++)
        if (low[i] >= 'A' && low[i] <= 'Z')
            low[i] = (char)(low[i] - 'A' + 'a');
    subst(d, cap, key, low);
}

static const char *const res_names[RS_COUNT] = { "Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold" }; /* Resource::String */

static const char *const skill_names[SK_COUNT] = { /* Skill::Secondary::String */
    "Unknown", "Pathfinding", "Archery", "Logistics", "Scouting", "Diplomacy", "Navigation", "Leadership", "Wisdom", "Mysticism",
    "Luck", "Ballistics", "Eagle Eye", "Necromancy", "Estates"
};

const char *action_object_name(unsigned type)
{
    const char *s = type < 256 ? acttext_object[type] : NULL;
    return s ? s : "";
}

static const char *art_name(unsigned art)
{
    return art < ACTTEXT_ARTIFACTS ? acttext_artifact[art] : "";
}

static const char *spell_name(unsigned sp)
{
    return sp < ACTTEXT_SPELLS ? acttext_spell[sp] : "";
}

static unsigned spell_level(unsigned sp)
{
    return sp < ACTTEXT_SPELLS ? acttext_spell_level[sp] : 0;
}

/* ---- result helpers ---- */

static ActMessage *msg(ActionResult *r, unsigned object, unsigned variant, const char *title, const char *text)
{
    ActMessage *m = &r->msg[r->nmsg < ACT_MESSAGES ? r->nmsg++ : ACT_MESSAGES - 1];
    memset(m, 0, sizeof *m);
    m->object = (uint16_t)object;
    m->variant = (uint8_t)variant;
    scopy(m->title, sizeof m->title, title);
    scopy(m->text, sizeof m->text, text);
    return m;
}

/* Sound and musical effect of a dialog (see the sound rule in action.h); returns m. */
static ActMessage *snd(ActMessage *m, unsigned sound, unsigned theme)
{
    m->sound = (uint8_t)sound;
    m->theme = (uint8_t)theme;
    return m;
}

static void reward(ActMessage *m, unsigned kind, unsigned id, int32_t value, int per_day)
{
    if (m->nrewards < ACT_REWARDS) {
        ActReward *rw = &m->rewards[m->nrewards++];
        rw->kind = (uint8_t)kind;
        rw->id = (uint8_t)id;
        rw->value = value;
        rw->per_day = (uint8_t)per_day;
    }
}

static void reward_funds(ActMessage *m, const int32_t f[RS_COUNT])
{
    int rs;
    for (rs = 0; rs < RS_COUNT; rs++)
        if (f[rs])
            reward(m, AR_RESOURCE, (unsigned)rs, f[rs], 0);
}

static ActMessage *ask(ActionResult *r, unsigned kind, unsigned pend, unsigned object, unsigned variant, const char *title,
                       const char *text)
{
    memset(&r->q, 0, sizeof r->q);
    r->q.kind = (uint8_t)kind;
    r->q.msg.object = (uint16_t)object;
    r->q.msg.variant = (uint8_t)variant;
    scopy(r->q.msg.title, sizeof r->q.msg.title, title);
    scopy(r->q.msg.text, sizeof r->q.msg.text, text);
    r->pend = (uint8_t)pend;
    return &r->q.msg;
}

static void start_battle(ActionResult *r, unsigned pend, const Army *a, int tile)
{
    memset(&r->battle, 0, sizeof r->battle);
    r->battle.active = 1;
    r->battle.army = *a;
    r->battle.tile = tile;
    r->battle.castle = -1;
    r->battle.enemy_hero = -1;
    r->pend = (uint8_t)pend;
}

static void note_changed(ActionResult *r, int tile)
{
    int k;
    if (!r)
        return;
    for (k = 0; k < r->nchanged; k++)
        if (r->changed[k] == tile)
            return;
    if (r->nchanged < ACT_CHANGED)
        r->changed[r->nchanged++] = tile;
}

static Hero *hero_of(World *w, const ActionResult *r)
{
    return &w->heroes[r->hero];
}

static Kingdom *kingdom_of(World *w, const Hero *h)
{
    return &w->kingdoms[h->color < 6 ? h->color : 0];
}

static void add_funds(World *w, ActionResult *r, const int32_t f[RS_COUNT])
{
    int rs;
    kingdom_add(kingdom_of(w, hero_of(w, r)), f);
    for (rs = 0; rs < RS_COUNT; rs++)
        r->res_delta[rs] += f[rs];
}

static void add_gold(World *w, ActionResult *r, int32_t gold)
{
    int32_t f[RS_COUNT] = { 0 };
    f[RS_GOLD] = gold;
    add_funds(w, r, f);
}

static void pay(World *w, ActionResult *r, const int32_t f[RS_COUNT])
{
    int rs;
    kingdom_pay(kingdom_of(w, hero_of(w, r)), f);
    for (rs = 0; rs < RS_COUNT; rs++)
        r->res_delta[rs] -= f[rs];
}

static void add_exp(World *w, ActionResult *r, uint32_t exp)
{
    world_hero_add_experience(w, r->hero, exp);
    r->hero_changed = 1;
}

static int bag_full(const Hero *h) /* IsFullBagArtifacts */
{
    int i;
    for (i = 0; i < HERO_ARTIFACTS; i++)
        if (h->st.artifacts[i] == ART_UNKNOWN)
            return 0;
    return 1;
}

static int pickup_artifact(World *w, ActionResult *r, unsigned art) /* Heroes::PickupArtifact (bag part) */
{
    Hero *h = hero_of(w, r);
    if (!herostats_add_artifact(&h->st, art)) {
        msg(r, OBJ_ARTIFACT, 90, art_name(art),
            art == ART_MAGIC_BOOK ? "You cannot have multiple spell books." : "You cannot pick up this artifact, you already have a full load!");
        return 0;
    }
    r->hero_changed = 1;
    return 1;
}

static uint32_t gold_instead_artifact(unsigned type) /* GoldInsteadArtifact */
{
    switch (type) {
    case OBJ_SKELETON:
    case OBJ_TREASURE_CHEST:
    case OBJ_SHIPWRECK_SURVIVOR: return 1000;
    case OBJ_SEA_CHEST: return 1500;
    case OBJ_GRAVEYARD: return 2000;
    case OBJ_SHIPWRECK: return 5000;
    default: return 0;
    }
}

static int sec_skills_full(const HeroStats *s) /* HasMaxSecondarySkill */
{
    int i;
    for (i = 0; i < HERO_SEC_SKILLS; i++)
        if (s->sec_skill[i] == SK_NONE || s->sec_level[i] == SKL_NONE)
            return 0;
    return 1;
}

static void primary_up(HeroStats *s, unsigned ps) /* Heroes::IncreasePrimarySkill */
{
    uint8_t *v = ps == PS_ATTACK ? &s->attack : ps == PS_DEFENSE ? &s->defense : ps == PS_POWER ? &s->power : &s->knowledge;
    if (*v < 255)
        ++*v;
}

static int has_spell(const HeroStats *s, unsigned sp)
{
    return sp < 32 * HERO_SPELL_WORDS && (s->spells[sp / 32] >> (sp % 32) & 1);
}

static void add_spell(HeroStats *s, unsigned sp) /* AppendSpellToBook */
{
    if (sp < 32 * HERO_SPELL_WORDS && herostats_has_spell_book(s))
        s->spells[sp / 32] |= 1ul << (sp % 32);
}

static int army_has(const Army *a, unsigned mon) /* Troops::HasMonster */
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i]) && a->t[i].monster == mon)
            return 1;
    return 0;
}

static int army_can_join(const Army *a, unsigned mon) /* Troops::CanJoinTroop */
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++)
        if (!troop_is_valid(&a->t[i]) || a->t[i].monster == mon)
            return 1;
    return 0;
}

static void monster_cost(unsigned mon, uint32_t count, int32_t out[RS_COUNT])
{
    const MonsterInfo *mi = monster_info(mon);
    memset(out, 0, RS_COUNT * sizeof out[0]);
    out[RS_GOLD] = (int32_t)(mi->gold * count);
    if (mi->res != RES_NONE)
        out[mi->res - 1] = (int32_t)(mi->res_amount * count); /* RES_WOOD.. = RS_WOOD + 1.. */
}

static const char *plural(unsigned mon, uint32_t count) /* GetPluralName / GetMultiName */
{
    const MonsterInfo *mi = monster_info(mon);
    return count == 1 ? mi->name : mi->plural;
}

/* Army::ArrangeForBattle(monster, count, tile, allowUpgrade): archers in five stacks, others in
 * 3..5 by a number fixed per map and tile; with allowUpgrade the middle stack is upgraded in half
 * the cases (also fixed per tile). */
static void arrange(const World *w, Army *a, unsigned mon, uint32_t count, int tile, int upgrade)
{
    uint32_t seed = w->world_seed + (uint32_t)tile, q, rem;
    unsigned stacks_count = monster_is_archer(mon) ? ARMY_SLOTS : rnd_range(&seed, 3, 5), stacks, shift, i;
    army_clear(a);
    if (!count || !monster_is_valid(mon))
        return;
    for (stacks = stacks_count; stacks > 1 && count / stacks == 0; stacks--)
        ;
    q = count / stacks;
    rem = count % stacks;
    shift = (ARMY_SLOTS - stacks_count) / 2;
    for (i = 0; i < stacks; i++) {
        a->t[i + shift].monster = (uint8_t)mon;
        a->t[i + shift].count = (uint16_t)(i < rem ? q + 1 : q);
    }
    if (upgrade) {
        Troop *t = &a->t[ARMY_SLOTS / 2];
        uint32_t s2 = w->world_seed + (uint32_t)tile + mon;
        if (troop_is_valid(t) && monster_info(mon)->upgrade != mon && rnd_range(&s2, 0, 1) == 1)
            t->monster = monster_info(mon)->upgrade;
    }
}

static void army_set(Army *a, const uint8_t mons[ARMY_SLOTS], const uint16_t counts[ARMY_SLOTS])
{
    int i;
    for (i = 0; i < ARMY_SLOTS; i++) {
        a->t[i].monster = mons[i];
        a->t[i].count = counts[i];
    }
}

static uint32_t army_total(const Army *a)
{
    uint32_t n = 0;
    int i;
    for (i = 0; a && i < ARMY_SLOTS; i++)
        if (troop_is_valid(&a->t[i]))
            n += a->t[i].count;
    return n;
}

/* The object's type as the hero sees it: Tile::getMainObjectType(tile != hero's tile). */
static unsigned object_type(const World *w, int hero, int tile)
{
    const Hero *h = &w->heroes[hero];
    if (world_index(w, h->x, h->y) == tile)
        return h->under;
    return w->types[tile];
}

static unsigned type_under(const World *w, int tile)
{
    int h = w->hero_at[tile];
    return h ? w->heroes[h - 1].under : w->types[tile];
}

/* runActionObjectFadeOutAnimation + resetObjectMetadata: the object goes from the map. */
static void remove_object(World *w, ActionResult *r, int tile, unsigned type)
{
    const MapTile *t = &w->map.tiles[tile];
    const MapPart *mp = mp2_main_part(&w->map, t);
    uint32_t uid = 0;
    int32_t ch[ACT_CHANGED];
    int n, k, action = obj_is_ingame_action(type, 0) || obj_is_ingame_action(type, 1);
    TileMeta *tm = tilestate_get(w, tile);

    if (mp) {
        unsigned mt = obj_type_by_icn(mp->icn_type, mp->index);
        if (mt == type || (action && (obj_is_ingame_action(mt, 0) || obj_is_ingame_action(mt, 1))))
            uid = mp->uid;
    }
    for (k = t->num_parts - 1; !uid && k >= 0; k--) { /* the editor can put it on the ground layer */
        const MapPart *p = &w->map.parts[t->first_part + k];
        unsigned pt = obj_type_by_icn(p->icn_type, p->index);
        if (p->layer != L_TOP && (pt == type || (action && (obj_is_ingame_action(pt, 0) || obj_is_ingame_action(pt, 1)))))
            uid = p->uid;
    }
    tilemeta_reset(tm);
    if (!uid)
        return;
    n = map_remove_object(&w->map, uid, tile, ch, ACT_CHANGED);
    map_refresh_tiles(w, ch, n);
    for (k = 0; k < n; k++)
        note_changed(r, ch[k]);
    r->object_gone = 1;
}

/* Game::PlayPickupSound + the object fades: r->sound plays after the messages. */
static void remove_pickup(World *w, ActionResult *r, int tile, unsigned type)
{
    r->sound = ASND_PICKUP;
    remove_object(w, r, tile, type);
}

/* ---- capture ---- */

uint8_t action_owner(const World *w, int tile)
{
    const TileMeta *t = tilestate_get(w, tile);
    return t ? t->color : C_NONE;
}

void action_capture(World *w, int tile, uint8_t color, ActionResult *r)
{
    TileMeta *t = tilestate_get(w, tile);
    unsigned type = type_under(w, tile);
    int32_t ch[8];
    int n = 0, k;
    if (t)
        t->color = color;
    if (color != C_NONE && color >= 6)
        return; /* the grey colour of defeated dwelling guards has no flag */
    if (type == OBJ_CASTLE) {
        int c = castle_find_entrance(w->castles, w->ncastles, type, tile % w->map.w, tile / w->map.w);
        if (c >= 0)
            w->castles[c].color = color;
    }
    map_set_ownership_flag(&w->map, tile, type, color, ch, &n, 8);
    for (k = 0; k < n; k++)
        note_changed(r, ch[k]);
}

void action_mines_owned(const World *w, uint8_t color, uint8_t out[RS_COUNT])
{
    TileState *s = tilestate_of(w);
    int k;
    memset(out, 0, RS_COUNT);
    for (k = 0; s && k < s->n; k++) {
        const TileMeta *t = &s->meta[k];
        unsigned type = type_under(w, t->tile);
        if (t->color != color || !(type == OBJ_MINE || type == OBJ_SAWMILL || type == OBJ_ALCHEMIST_LAB))
            continue;
        if (t->m0 >= 1 && t->m0 <= RS_COUNT && out[t->m0 - 1] < 255)
            out[t->m0 - 1]++;
    }
}

unsigned action_lighthouses_owned(const World *w, uint8_t color)
{
    TileState *s = tilestate_of(w);
    unsigned n = 0;
    int k;
    for (k = 0; s && k < s->nlight; k++) {
        const TileMeta *m = tilestate_get(w, s->light[k]);
        if (m && m->color == color && type_under(w, s->light[k]) == OBJ_LIGHTHOUSE)
            n++;
    }
    return n;
}

/* ---- the objects ---- */

const char *action_sign_text(const World *w, int tile)
{
    static const char *const defaults[4] = { "Next sign 50 miles.", "Burma shave.", "See Rock City.", "This space for rent." };
    unsigned q = w->map.tiles[tile].quantity;
    if (q >= 1 && (int)q <= w->map.num_blocks) {
        const MapBlock *b = &w->map.blocks[q - 1];
        const uint8_t *d = w->map.blob + b->offset;
        if (b->size > 9 && d[0] == 1 && d[9]) {
            size_t k;
            for (k = 9; k < b->size && d[k]; k++)
                ;
            if (k < b->size)
                return (const char *)d + 9;
        }
    }
    return defaults[(unsigned)tile % 4]; /* MapSign::setDefaultMessage picks one at random */
}

/* ActionToPickupResource: OBJ_RESOURCE, OBJ_CAMPFIRE, OBJ_BOTTLE (OBJ_BARREL is not on MP2 maps). */
static void visit_pickup(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    int32_t f[RS_COUNT] = { 0 };
    if (type == OBJ_BOTTLE) {
        msg(r, type, 0, action_object_name(OBJ_SIGN), action_sign_text(w, tile));
    } else {
        ActMessage *m;
        if (t && t->m0 >= 1 && t->m0 <= RS_COUNT)
            f[t->m0 - 1] += (int32_t)t->m1;
        if (t && (type == OBJ_CAMPFIRE || type == OBJ_BARREL))
            f[RS_GOLD] += (int32_t)t->m1 * 100;
        if (type == OBJ_CAMPFIRE) {
            m = msg(r, type, 0, action_object_name(type), "Ransacking an enemy camp, you discover a hidden cache of treasures.");
            reward_funds(m, f);
        } else if (type == OBJ_BARREL) {
            m = msg(r, type, 0, action_object_name(type),
                    "Your ship bumps into a barrel drifting at sea. Inside, you discover a stash of lost treasure.");
            reward_funds(m, f);
        } else {
            m = msg(r, type, 0, "", "");
            m->style = AMS_STATUS;
            reward_funds(m, f);
        }
        add_funds(w, r, f);
    }
    remove_pickup(w, r, tile, type);
}

/* ActionToObjectResource: windmill, water wheel, lean-to, magic garden. AV 0 resources, 1 empty. */
static void visit_object_resource(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    int32_t f[RS_COUNT] = { 0 };
    int valid;
    const char *text = "";
    ActMessage *m;
    if (t && t->m0 >= 1 && t->m0 <= RS_COUNT)
        f[t->m0 - 1] = (int32_t)t->m1;
    valid = t && t->m1 > 0;
    switch (type) {
    case OBJ_WINDMILL:
        text = valid ? "The keeper of the mill announces:\n\"Milord, I have been working very hard to provide you with these resources, come back next week for more.\""
                     : "The keeper of the mill announces:\n\"Milord, I am sorry, there are no resources currently available. Please try again next week.\"";
        break;
    case OBJ_WATER_WHEEL:
        text = valid ? "The keeper of the mill announces:\n\"Milord, I have been working very hard to provide you with this gold, come back next week for more.\""
                     : "The keeper of the mill announces:\n\"Milord, I am sorry, there is no gold currently available. Please try again next week.\"";
        break;
    case OBJ_LEAN_TO:
        text = valid ? "You've found an abandoned lean-to.\nPoking about, you discover some resources hidden nearby."
                     : "The lean-to is long abandoned. There is nothing of value here.";
        break;
    case OBJ_MAGIC_GARDEN:
        text = valid ? "You catch a leprechaun foolishly sleeping amidst a cluster of magic mushrooms.\nIn exchange for his freedom, he guides you to a small pot filled with precious things."
                     : "You've found a magic garden, the kind of place that leprechauns and faeries like to cavort in, but there is no one here today.\nPerhaps you should try again next week.";
        break;
    default:
        break;
    }
    m = msg(r, type, valid ? 0 : 1, action_object_name(type), text);
    if (valid) {
        if (type == OBJ_MAGIC_GARDEN)
            snd(m, ASND_TREASURE, MUS_TREEHOUSE); /* the theme if the music pack has it, else TREASURE */
        else
            snd(m, type == OBJ_LEAN_TO ? ASND_EXPERIENCE : ASND_TREASURE, MUS_UNUSED);
        reward_funds(m, f);
        add_funds(w, r, f);
    }
    tilemeta_reset(t);
    visit_set_allies(w, r->hero, tile, type);
}

/* ActionToSkeleton. AV 0 artifact, 1 gold (full bag), 2 nothing. */
static void visit_skeleton(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    char text[ACT_TEXT] = "You come upon the remains of an unfortunate adventurer.";
    if (t && t->m0) {
        if (bag_full(hero_of(w, r))) {
            ActMessage *m = snd(msg(r, type, 1, action_object_name(type), "Treasure"), ASND_EXPERIENCE, MUS_UNUSED);
            reward(m, AR_RESOURCE, RS_GOLD, (int32_t)gold_instead_artifact(type), 0);
            add_gold(w, r, (int32_t)gold_instead_artifact(type));
        } else {
            ActMessage *m;
            sappend(text, sizeof text, "\nSearching through the tattered clothing, you find the %{artifact}.");
            subst(text, sizeof text, "%{artifact}", art_name(t->m0));
            m = snd(msg(r, type, 0, action_object_name(type), text), ASND_TREASURE, MUS_UNUSED);
            reward(m, AR_ARTIFACT, t->m0, 0, 0);
            pickup_artifact(w, r, t->m0);
        }
        tilemeta_reset(t);
    } else {
        sappend(text, sizeof text, "\nSearching through the tattered clothing, you find nothing.");
        msg(r, type, 2, action_object_name(type), text);
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToWagon. AV 0 artifact, 1 resources, 2 empty / full bag. */
static void visit_wagon(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    char text[ACT_TEXT] = "You come across an old wagon left by a trader who didn't quite make it to safe terrain.";
    if (t && (t->m0 || t->m2)) {
        if (t->m0) {
            if (bag_full(hero_of(w, r))) {
                sappend(text, sizeof text, "\nUnfortunately, others have found it first, and the wagon is empty.");
                msg(r, type, 2, action_object_name(type), text);
            } else {
                ActMessage *m;
                sappend(text, sizeof text, "\nSearching inside, you find the %{artifact}.");
                subst(text, sizeof text, "%{artifact}", art_name(t->m0));
                m = snd(msg(r, type, 0, action_object_name(type), text), ASND_TREASURE, MUS_UNUSED);
                reward(m, AR_ARTIFACT, t->m0, 0, 0);
                pickup_artifact(w, r, t->m0);
            }
        } else {
            int32_t f[RS_COUNT] = { 0 };
            ActMessage *m;
            if (t->m1 >= 1 && t->m1 <= RS_COUNT)
                f[t->m1 - 1] = t->m2;
            sappend(text, sizeof text, "\nInside, you find some of the wagon's cargo still intact.");
            m = snd(msg(r, type, 1, action_object_name(type), text), ASND_EXPERIENCE, MUS_UNUSED);
            reward_funds(m, f);
            add_funds(w, r, f);
        }
        tilemeta_reset(t);
    } else {
        sappend(text, sizeof text, "\nUnfortunately, others have found it first, and the wagon is empty.");
        msg(r, type, 2, action_object_name(type), text);
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToFlotSam. AV 0 found, 1 nothing. */
static void visit_flotsam(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    int32_t f[RS_COUNT] = { 0 };
    if (t) {
        f[RS_WOOD] = (int32_t)t->m0;
        f[RS_GOLD] = (int32_t)t->m1;
    }
    if (f[RS_WOOD] || f[RS_GOLD]) {
        ActMessage *m = msg(r, type, 0, action_object_name(type),
                            f[RS_WOOD] && f[RS_GOLD] ? "You search through the flotsam, and find some wood and some gold."
                                                     : "You search through the flotsam, and find some wood.");
        reward_funds(m, f);
        add_funds(w, r, f);
    } else {
        msg(r, type, 1, action_object_name(type), "You search through the flotsam, but find nothing.");
    }
    remove_pickup(w, r, tile, type);
}

/* ActionToShrine. AV 0 learnt, 1 no wisdom, 2 known, 3 no book. */
static void visit_shrine(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    unsigned sp = t ? t->m0 : 0, level = spell_level(sp);
    char head[48], body[ACT_TEXT];
    switch (level) {
    case 1:
        scopy(head, sizeof head, "Shrine of the 1st Circle");
        scopy(body, sizeof body,
              "You come across a small shrine attended by a group of novice acolytes.\nIn exchange for your protection, they agree to teach you a simple spell - '%{spell}'.");
        break;
    case 2:
        scopy(head, sizeof head, "Shrine of the 2nd Circle");
        scopy(body, sizeof body,
              "You come across an ornate shrine attended by a group of rotund friars.\nIn exchange for your protection, they agree to teach you a spell - '%{spell}'.");
        break;
    case 3:
        scopy(head, sizeof head, "Shrine of the 3rd Circle");
        scopy(body, sizeof body,
              "You come across a lavish shrine attended by a group of high priests.\nIn exchange for your protection, they agree to teach you a sophisticated spell - '%{spell}'.");
        break;
    default:
        return;
    }
    subst(body, sizeof body, "%{spell}", spell_name(sp));
    if (herostats_has_spell_book(&h->st)) {
        if (level == 3 && herostats_skill_level(&h->st, SK_WISDOM) == SKL_NONE) {
            sappend(body, sizeof body, "\nUnfortunately, you do not have the wisdom to understand the spell, and you are unable to learn it.");
            msg(r, type, 1, head, body);
        } else if (has_spell(&h->st, sp)) {
            sappend(body, sizeof body, "\nUnfortunately, you already have knowledge of this spell, so there is nothing more for them to teach you.");
            msg(r, type, 2, head, body);
        } else {
            add_spell(&h->st, sp);
            r->hero_changed = 1;
            reward(snd(msg(r, type, 0, head, body), ASND_TREASURE, MUS_UNUSED), AR_SPELL, sp, 0, 0);
        }
    } else {
        sappend(body, sizeof body, "\nUnfortunately, you have no Magic Book to record the spell with.");
        msg(r, type, 3, head, body);
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToWitchsHut. AV 0 learnt, 1 no room, 2 known. */
static void visit_witchs_hut(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    unsigned sk = t ? t->m0 : 0;
    char text[ACT_TEXT];
    if (sk > SK_NONE && sk < SK_COUNT) {
        scopy(text, sizeof text, "You approach the hut and observe a witch inside studying an ancient tome on %{skill}.\n\n");
        subst(text, sizeof text, "%{skill}", skill_names[sk]);
        if (sec_skills_full(&h->st)) {
            sappend(text, sizeof text,
                    "As you approach, she turns and focuses her one glass eye on you.\n\"You already know everything you deserve to learn!\" the witch screeches. \"NOW GET OUT OF MY HOUSE!\"");
            msg(r, type, 1, action_object_name(type), text);
        } else if (herostats_skill_level(&h->st, sk) != SKL_NONE) {
            sappend(text, sizeof text,
                    "As you approach, she turns and speaks.\n\"You already know that which I would teach you. I can help you no further.\"");
            msg(r, type, 2, action_object_name(type), text);
        } else {
            herostats_add_skill(&h->st, sk, SKL_BASIC); /* (Scouting: the caller scouts after the visit) */
            r->hero_changed = 1;
            sappend(text, sizeof text,
                    "An ancient and immortal witch living in a hut with bird's legs for stilts teaches you %{skill} for her own inscrutable purposes.");
            subst(text, sizeof text, "%{skill}", skill_names[sk]);
            reward(snd(msg(r, type, 0, action_object_name(type), text), ASND_NONE, MUS_EXPERIENCE), AR_SECONDARY, sk, SKL_BASIC, 0);
        }
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToGoodLuckObject: fountain, faerie ring, idol, mermaid. AV 0 luck, 1 visited. */
static void visit_luck(World *w, ActionResult *r, unsigned type, int tile)
{
    int visited = visit_type(w, r->hero, type, 0);
    const char *text = "";
    switch (type) {
    case OBJ_FOUNTAIN:
        text = visited ? "You drink from the enchanted fountain, but nothing happens." : "As you drink the sweet water, you gain luck for your next battle.";
        break;
    case OBJ_FAERIE_RING:
        text = visited ? "You enter the faerie ring, but nothing happens." : "Upon entering the mystical faerie ring, your army gains luck for its next battle.";
        break;
    case OBJ_IDOL:
        text = visited ? "You've found an ancient and weathered stone idol.\nIt is supposed to grant luck to visitors, but since the stars are already smiling upon you, it does nothing."
                       : "You've found an ancient and weathered stone idol.\nKissing it is supposed to be lucky, so you do. The stone is very cold to the touch.";
        break;
    case OBJ_MERMAID:
        text = visited ? "The mermaids silently entice you to return later and be blessed again."
                       : "The magical, soothing beauty of the Mermaids reaches you and your crew.\nJust for a moment, you forget your worries and bask in the beauty of the moment.\nThe mermaids' charms bless you with increased luck for your next combat.";
        break;
    default:
        break;
    }
    if (visited) {
        msg(r, type, 1, action_object_name(type), text);
    } else {
        visit_set(w, r->hero, tile, type, 0);
        reward(snd(msg(r, type, 0, action_object_name(type), text), ASND_GOODLUCK, MUS_UNUSED), AR_LUCK, 0, 1, 0);
        r->hero_changed = 1;
    }
}

/* ActionToGoodMoraleObject: oasis, temple, watering hole, buoy. AV 0 morale, 1 visited. */
static void visit_morale(World *w, ActionResult *r, unsigned type, int tile)
{
    int visited = visit_type(w, r->hero, type, 0);
    const char *text = "";
    uint32_t move = 0;
    switch (type) {
    case OBJ_BUOY:
        text = visited ? "Your men spot a navigational buoy, confirming that you are on course."
                       : "Your men spot a navigational buoy, confirming that you are on course and increasing their morale.";
        break;
    case OBJ_OASIS:
        text = visited ? "The drink at the oasis is refreshing, but offers no further benefit. The oasis might help again if you fought a battle first."
                       : "A drink at the oasis fills your troops with strength and lifts their spirits. You can travel a bit further today.";
        move = 800;
        break;
    case OBJ_WATERING_HOLE:
        text = visited ? "The drink at the watering hole is refreshing, but offers no further benefit. The watering hole might help again if you fought a battle first."
                       : "A drink at the watering hole fills your troops with strength and lifts their spirits. You can travel a bit further today.";
        move = 400;
        break;
    case OBJ_TEMPLE:
        text = visited ? "It doesn't help to pray twice before a battle. Come back after you've fought."
                       : "A visit and a prayer at the temple raises the morale of your troops.";
        break;
    default:
        return;
    }
    if (visited) {
        msg(r, type, 1, action_object_name(type), text);
    } else {
        ActMessage *m;
        visit_set(w, r->hero, tile, type, 0);
        m = snd(msg(r, type, 0, action_object_name(type), text), ASND_GOODMORALE, MUS_UNUSED);
        reward(m, AR_MORALE, 0, 1, 0);
        if (type == OBJ_TEMPLE)
            reward(m, AR_MORALE, 0, 1, 0);
        hero_of(w, r)->move_points += move;
        r->hero_changed = 1;
    }
}

/* ActionToPrimarySkillObject: fort, mercenary camp, witch doctor's hut, standing stones. AV 0 learnt, 1 visited. */
static void visit_primary(World *w, ActionResult *r, unsigned type, int tile)
{
    int visited = visit_is(w, r->hero, tile, type, 0);
    unsigned ps;
    const char *text;
    switch (type) {
    case OBJ_FORT:
        ps = PS_DEFENSE;
        text = visited ? "\"I'm sorry sir,\" The leader of the soldiers says, \"but you already know everything we have to teach.\""
                       : "The soldiers living in the fort teach you a few new defensive tricks.";
        break;
    case OBJ_MERCENARY_CAMP:
        ps = PS_ATTACK;
        text = visited ? "You've come upon a mercenary camp practicing their tactics. \"You're too advanced for us,\" the mercenary captain says. \"We can teach nothing more.\""
                       : "You've come upon a mercenary camp practicing their tactics. The mercenaries welcome you and your troops and invite you to train with them.";
        break;
    case OBJ_WITCH_DOCTORS_HUT:
        ps = PS_KNOWLEDGE;
        text = visited ? "\"Go 'way!\", the witch doctor barks, \"you know all I know.\""
                       : "An Orcish witch doctor living in the hut deepens your knowledge of magic by showing you how to cast stones, read portents, and decipher the intricacies of chicken entrails.";
        break;
    case OBJ_STANDING_STONES:
        ps = PS_POWER;
        text = visited ? "You've found a group of Druids worshipping at one of their strange stone edifices. Silently, the Druids turn you away, indicating they have nothing new to teach you."
                       : "You've found a group of Druids worshipping at one of their strange stone edifices. Silently, they teach you new ways to cast spells.";
        break;
    default:
        return;
    }
    if (visited) {
        msg(r, type, 1, action_object_name(type), text);
    } else {
        primary_up(&hero_of(w, r)->st, ps);
        r->hero_changed = 1;
        reward(snd(msg(r, type, 0, action_object_name(type), text), ASND_NONE, MUS_SKILL), AR_PRIMARY, ps, 1, 0);
        visit_set(w, r->hero, tile, type, 0);
    }
}

/* ActionToExperienceObject: the gazebo. AV 0 experience, 1 visited. */
static void visit_gazebo(World *w, ActionResult *r, unsigned type, int tile)
{
    if (visit_is(w, r->hero, tile, type, 0)) {
        msg(r, type, 1, action_object_name(type),
            "An old Knight appears on the steps of the gazebo. \"I am sorry, my liege, I have taught you all I can.\"");
        return;
    }
    reward(snd(msg(r, type, 0, action_object_name(type),
                   "An old Knight appears on the steps of the gazebo. \"My liege, I will teach you all that I know to aid you in your travels.\""),
               ASND_EXPERIENCE, MUS_EXPERIENCE),
           AR_EXPERIENCE, 0, 1000, 0);
    add_exp(w, r, 1000);
    visit_set(w, r->hero, tile, type, 0);
}

/* ActionToShipwreckSurvivor. AV 0 artifact, 1 gold (full bag). */
static void visit_survivor(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    if (bag_full(hero_of(w, r))) {
        uint32_t gold = gold_instead_artifact(type);
        reward(msg(r, type, 1, action_object_name(type),
                   "You've pulled a shipwreck survivor from certain death in an unforgiving ocean. Grateful, he says, \"I would give you an artifact as a reward, but you're all full.\""),
               AR_RESOURCE, RS_GOLD, (int32_t)gold, 0);
        add_gold(w, r, (int32_t)gold);
    } else {
        char text[ACT_TEXT];
        unsigned art = t ? t->m0 : 0;
        scopy(text, sizeof text,
              "You've pulled a shipwreck survivor from certain death in an unforgiving ocean. Grateful, he rewards you for your act of kindness by giving you the %{art}.");
        subst(text, sizeof text, "%{art}", art_name(art));
        reward(snd(msg(r, type, 0, action_object_name(type), text), ASND_TREASURE, MUS_UNUSED), AR_ARTIFACT, art, 0, 0);
        pickup_artifact(w, r, art);
    }
    remove_pickup(w, r, tile, type);
}

/* The artifact found message (Artifact::getDiscoveryDescription or "You've found the artifact"). */
static void artifact_found(ActionResult *r, unsigned variant, unsigned art)
{
    char text[ACT_TEXT];
    const char *d = art < ACTTEXT_ARTIFACTS ? acttext_artifact_found[art] : NULL;
    if (d) {
        scopy(text, sizeof text, d);
    } else {
        scopy(text, sizeof text, "You've found the artifact: \n");
        sappend(text, sizeof text, art_name(art));
    }
    reward(snd(msg(r, OBJ_ARTIFACT, variant, action_object_name(OBJ_ARTIFACT), text), ASND_TREASURE, MUS_UNUSED), AR_ARTIFACT, art, 0, 0);
}

static void artifact_take(World *w, ActionResult *r, int tile, unsigned art)
{
    if (pickup_artifact(w, r, art))
        remove_pickup(w, r, tile, OBJ_ARTIFACT);
}

/* The guards of an artifact (Army(tile) for OBJ_ARTIFACT). */
static void artifact_guards(const World *w, int tile, unsigned cond, Army *a)
{
    static const uint8_t mon[8] = { MON_ROGUE, MON_GENIE, MON_PALADIN, MON_CYCLOPS, MON_PHOENIX, MON_GREEN_DRAGON, MON_TITAN, MON_BONE_DRAGON };
    army_clear(a);
    if (cond >= ACC_FIGHT_50_ROGUES && cond <= ACC_FIGHT_1_BONE_DRAGON)
        arrange(w, a, mon[cond - ACC_FIGHT_50_ROGUES], cond == ACC_FIGHT_50_ROGUES ? 50 : 1, tile, 0);
}

static void artifact_payment(const TileMeta *t, int32_t f[RS_COUNT]) /* getArtifactResourceRequirement */
{
    memset(f, 0, RS_COUNT * sizeof f[0]);
    if (t->m2 == ACC_PAY_2000_GOLD)
        f[RS_GOLD] = 2000;
    else if (t->m2 == ACC_PAY_2500_GOLD_AND_3_RESOURCES || t->m2 == ACC_PAY_3000_GOLD_AND_5_RESOURCES) {
        f[RS_GOLD] = t->m2 == ACC_PAY_2500_GOLD_AND_3_RESOURCES ? 2500 : 3000;
        if (t->m1 >= 1 && t->m1 <= RS_COUNT)
            f[t->m1 - 1] += t->m2 == ACC_PAY_2500_GOLD_AND_3_RESOURCES ? 3 : 5;
    }
}

/* ActionToArtifact. AV 0 found, 1 multiple books, 2 full, 3 skill missing (wisdom), 4 (leadership),
 * 5 can't afford, 6 refused offer, 7 rogues ambush, 8 victorious, 9 avoided fight, 10 offer
 * (question), 11 fight? (question). */
static void visit_artifact(World *w, ActionResult *r, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    const char *title = action_object_name(OBJ_ARTIFACT);
    unsigned art = t ? t->m0 : 0, cond = t ? t->m2 : 0;
    char text[ACT_TEXT];

    if (!t || !artifact_is_valid(art))
        return;
    if (art == ART_MAGIC_BOOK && herostats_has_spell_book(&h->st)) {
        msg(r, OBJ_ARTIFACT, 1, title, "You cannot have multiple spell books.");
        return;
    }
    if (bag_full(h)) {
        msg(r, OBJ_ARTIFACT, 2, title, "You cannot pick up this artifact, you already have a full load!");
        return;
    }
    if (cond == ACC_PAY_2000_GOLD || cond == ACC_PAY_2500_GOLD_AND_3_RESOURCES || cond == ACC_PAY_3000_GOLD_AND_5_RESOURCES) {
        int32_t f[RS_COUNT];
        int rs;
        artifact_payment(t, f);
        if (cond == ACC_PAY_2000_GOLD) {
            scopy(text, sizeof text, "A leprechaun offers you the %{art} for the small price of %{gold} Gold.");
        } else {
            scopy(text, sizeof text, "A leprechaun offers you the %{art} for the small price of %{gold} Gold and %{count} %{res}.");
            for (rs = 0; rs < RS_GOLD; rs++)
                if (f[rs] > 0) {
                    subst(text, sizeof text, "%{res}", res_names[rs]);
                    subst_u(text, sizeof text, "%{count}", (uint32_t)f[rs]);
                    break;
                }
        }
        subst_u(text, sizeof text, "%{gold}", (uint32_t)f[RS_GOLD]);
        subst(text, sizeof text, "%{art}", art_name(art));
        sappend(text, sizeof text, "\nDo you wish to buy this artifact?");
        reward(snd(ask(r, AQ_YES_NO, P_ART_BUY, OBJ_ARTIFACT, 10, title, text), ASND_EXPERIENCE, MUS_UNUSED), AR_ARTIFACT, art, 0, 0);
        return;
    }
    if (cond == ACC_HAVE_WISDOM || cond == ACC_HAVE_LEADERSHIP) {
        unsigned sk = cond == ACC_HAVE_WISDOM ? SK_WISDOM : SK_LEADERSHIP;
        if (herostats_skill_level(&h->st, sk) != SKL_NONE) {
            artifact_found(r, 0, art);
            artifact_take(w, r, tile, art);
        } else {
            scopy(text, sizeof text,
                  sk == SK_WISDOM ? "You've found the humble dwelling of a withered hermit. The hermit tells you that he is willing to give the %{art} to the first wise person he meets."
                                  : "You've come across the spartan quarters of a retired soldier. The soldier tells you that he is willing to pass on the %{art} to the first true leader he meets.");
            subst(text, sizeof text, "%{art}", art_name(art));
            msg(r, OBJ_ARTIFACT, sk == SK_WISDOM ? 3 : 4, title, text);
        }
        return;
    }
    if (cond >= ACC_FIGHT_50_ROGUES && cond <= ACC_FIGHT_1_BONE_DRAGON) {
        Army a;
        int k;
        artifact_guards(w, tile, cond, &a);
        if (cond == ACC_FIGHT_50_ROGUES) {
            msg(r, OBJ_ARTIFACT, 7, title,
                "You come upon an ancient artifact. As you reach for it, a pack of Rogues leap out of the brush to guard their stolen loot.");
            start_battle(r, P_ART_BATTLE, &a, tile);
        } else {
            unsigned mon = MON_UNKNOWN; /* Troops::GetFirstValid */
            for (k = 0; k < ARMY_SLOTS && mon == MON_UNKNOWN; k++)
                if (troop_is_valid(&a.t[k]))
                    mon = a.t[k].monster;
            scopy(text, sizeof text,
                  "Through a clearing you observe an ancient artifact. Unfortunately, it's guarded by a nearby %{monster}. Do you want to fight the %{monster} for the artifact?");
            subst_lower(text, sizeof text, "%{monster}", monster_info(mon)->name);
            ask(r, AQ_YES_NO, P_ART_FIGHT, OBJ_ARTIFACT, 11, title, text);
        }
        return;
    }
    artifact_found(r, 0, art);
    artifact_take(w, r, tile, art);
}

/* ActionToTreasureChest (land and sea). AV 0 artifact (land), 1 gold or experience (question),
 * 2 sea: empty, 3 sea: gold and artifact, 4 sea: gold. */
static void visit_chest(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    unsigned art = t ? t->m0 : 0;
    uint32_t gold = t ? t->m1 : 0;
    int full = bag_full(h);
    const char *hdr = action_object_name(type);
    char text[ACT_TEXT];

    if (tile_is_water(&w->map, tile)) {
        if (!gold) {
            msg(r, type, 2, hdr, "After spending hours trying to fish the chest out of the sea, you open it, only to find it empty.");
        } else if (art && !full) {
            ActMessage *m;
            scopy(text, sizeof text, "After spending hours trying to fish the chest out of the sea, you open it and find %{gold} gold and the %{art}.");
            subst_u(text, sizeof text, "%{gold}", gold);
            subst(text, sizeof text, "%{art}", art_name(art));
            m = msg(r, type, 3, hdr, text); /* no sound on the sea chest */
            reward(m, AR_ARTIFACT, art, 0, 0);
            reward(m, AR_RESOURCE, RS_GOLD, (int32_t)gold, 0);
            add_gold(w, r, (int32_t)gold);
            pickup_artifact(w, r, art);
        } else {
            if (art && full)
                gold = gold_instead_artifact(OBJ_SEA_CHEST);
            scopy(text, sizeof text, "After spending hours trying to fish the chest out of the sea, you open it and find %{gold} gold pieces.");
            subst_u(text, sizeof text, "%{gold}", gold);
            reward(msg(r, type, 4, hdr, text), AR_RESOURCE, RS_GOLD, (int32_t)gold, 0);
            add_gold(w, r, (int32_t)gold);
        }
        remove_pickup(w, r, tile, type);
        return;
    }
    if (gold > 0 || (art && full)) {
        ActMessage *m;
        if (art && full)
            gold = gold_instead_artifact(type);
        m = ask(r, AQ_GOLD_OR_EXP, P_CHEST, type, 1, hdr,
                "After scouring the area, you fall upon a hidden treasure cache. You may take the gold or distribute the gold to the peasants for experience. Do you wish to keep the gold?");
        r->q.value_a = gold;
        r->q.value_b = gold > 500 ? gold - 500 : 500;
        r->pend_a = r->q.value_a;
        r->pend_b = r->q.value_b;
        reward(m, AR_RESOURCE, RS_GOLD, (int32_t)r->q.value_a, 0);
        reward(m, AR_EXPERIENCE, 0, (int32_t)r->q.value_b, 0);
        return;
    }
    if (art) {
        scopy(text, sizeof text, "After scouring the area, you fall upon a hidden chest, containing the ancient artifact %{art}.");
        subst(text, sizeof text, "%{art}", art_name(art));
        reward(snd(msg(r, type, 0, hdr, text), ASND_TREASURE, MUS_UNUSED), AR_ARTIFACT, art, 0, 0);
        pickup_artifact(w, r, art);
    }
    remove_pickup(w, r, tile, type);
}

/* RecruitMonsterFromTile: the recruit dialog (or "ranks are full"). */
static void recruit_from_tile(World *w, ActionResult *r, unsigned type, int tile, const char *title, unsigned mon, uint32_t count,
                              int remove)
{
    if (!army_can_join(&hero_of(w, r)->st.army, mon)) {
        msg(r, type, 20, title, "You are unable to recruit at this time, your ranks are full.");
        return;
    }
    {
        char text[ACT_TEXT];
        scopy(text, sizeof text, "Recruit %{monster}");
        subst(text, sizeof text, "%{monster}", monster_info(mon)->plural);
        ask(r, AQ_RECRUIT, P_RECRUIT, type, 21, title, text);
        r->q.monster = (uint8_t)mon;
        r->q.max = count;
        monster_cost(mon, 1, r->q.cost);
        r->pend_a = (uint32_t)remove;
        r->pend_type = (uint16_t)type;
        r->tile = tile;
    }
}

static void finish_recruit(World *w, ActionResult *r, unsigned mon, uint32_t n)
{
    TileMeta *t = tilestate_get(w, r->tile);
    Hero *h = hero_of(w, r);
    Kingdom *k = kingdom_of(w, h);
    int32_t cost[RS_COUNT], one[RS_COUNT];
    uint32_t have = t ? t->m0 : 0, afford;
    monster_cost(mon, 1, one);
    afford = (uint32_t)funds_quotient(k->res, one);
    if (n > have)
        n = have;
    if (n > afford)
        n = afford;
    if (!n || !army_can_join(&h->st.army, mon))
        return;
    if (r->pend_a && n == have) {
        remove_pickup(w, r, r->tile, r->pend_type);
    } else if (t) {
        t->m0 = have - n;
    }
    monster_cost(mon, n, cost);
    pay(w, r, cost);
    army_add(&h->st.army, mon, n);
    r->hero_changed = 1;
}

/* ActionToGenieLamp */
static void visit_genie(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    (void)tile;
    if (!t || !t->m0)
        return;
    snd(ask(r, AQ_YES_NO, P_GENIE, type, 0, action_object_name(type),
            "You stumble upon a dented and tarnished lamp lodged deep in the earth. Do you wish to rub the lamp?"),
        ASND_NONE, MUS_ARABIAN);
}

/* ActionToCaptureObject: mines, sawmill, alchemist lab, lighthouse. AV 0 captured. */
static void capture_object(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    char head[48], text[ACT_TEXT];
    int rs = -1;
    ActMessage *m;

    if (type == OBJ_MINE)
        advmap_clear_guard(w, tile); /* removeObjectProtection */
    action_capture(w, tile, h->color, r);
    scopy(head, sizeof head, action_object_name(type));
    switch (type) {
    case OBJ_ALCHEMIST_LAB:
        rs = RS_MERCURY;
        scopy(text, sizeof text, "You have taken control of the local Alchemist shop. It will provide you with %{count} unit of Mercury per day.");
        break;
    case OBJ_SAWMILL:
        rs = RS_WOOD;
        scopy(text, sizeof text, "You gain control of a sawmill. It will provide you with %{count} units of wood per day.");
        break;
    case OBJ_MINE: {
        static const char *const names[RS_COUNT] = { "Mine", "Mine", "Ore Mine", "Sulfur Mine", "Crystal Mine", "Gems Mine", "Gold Mine" };
        rs = t && t->m0 >= 1 && t->m0 <= RS_COUNT ? (int)t->m0 - 1 : RS_ORE;
        scopy(head, sizeof head, names[rs]); /* Maps::GetMineName */
        switch (rs) {
        case RS_ORE: scopy(text, sizeof text, "You gain control of an ore mine. It will provide you with %{count} units of ore per day."); break;
        case RS_SULFUR: scopy(text, sizeof text, "You gain control of a sulfur mine. It will provide you with %{count} unit of sulfur per day."); break;
        case RS_CRYSTAL: scopy(text, sizeof text, "You gain control of a crystal mine. It will provide you with %{count} unit of crystal per day."); break;
        case RS_GEMS: scopy(text, sizeof text, "You gain control of a gem mine. It will provide you with %{count} unit of gems per day."); break;
        case RS_GOLD: scopy(text, sizeof text, "You gain control of a gold mine. It will provide you with %{count} gold per day."); break;
        default: text[0] = 0; break;
        }
        break;
    }
    case OBJ_LIGHTHOUSE:
        scopy(text, sizeof text, "The lighthouse is now under your control, and all of your ships will now move further each day.");
        break;
    default:
        scopy(text, sizeof text, "You gain control of a %{name}.");
        subst(text, sizeof text, "%{name}", action_object_name(type));
        break;
    }
    if (rs >= 0) { /* DialogCaptureResourceObject */
        int32_t n = mine_income(rs);
        if (n == 1)
            subst(text, sizeof text, "%{count}", "one");
        else if (n == 2)
            subst(text, sizeof text, "%{count}", "two");
        else
            subst_u(text, sizeof text, "%{count}", (uint32_t)n);
        m = msg(r, type, 0, head, text);
        reward(m, AR_RESOURCE, (unsigned)rs, n, 1);
    } else {
        snd(msg(r, type, 0, head, text), ASND_NONE, type == OBJ_LIGHTHOUSE ? MUS_XANADU : MUS_UNUSED);
    }
}

static void visit_capture(World *w, ActionResult *r, unsigned type, int tile)
{
    const AdvGuard *g;
    if (world_friends(w, hero_of(w, r)->color, action_owner(w, tile)))
        return; /* isFriends: ours or an ally's */
    /* isCaptureObjectProtected: on MP2 maps only the Haunt and Set Guardian spells put guards on
     * mines. The battle comes at once, the capture after it. */
    if (type == OBJ_MINE && (g = advmap_guard(w, tile)) != NULL && g->count) {
        Army a; /* Army( tile ): the captured object's troop, ArrangeForBattle without upgrades */
        arrange(w, &a, advmap_guard_monster(g->spell), g->count, tile, 0);
        start_battle(r, P_MINE_BATTLE, &a, tile);
        return;
    }
    capture_object(w, r, type, tile);
}

/* ActionToAbandonedMine */
static void visit_abandoned_mine(World *w, ActionResult *r, unsigned type, int tile)
{
    (void)w;
    (void)tile;
    snd(ask(r, AQ_YES_NO, P_ABANDONED, type, 0, action_object_name(type),
            "You come upon an abandoned gold mine. The mine appears to be haunted. Do you wish to enter?"),
        ASND_NONE, MUS_WATCHTOWER);
}

/* Maps::restoreAbandonedMine(tile, GOLD): the sprites become a gold mine's, the types too. */
static void restore_abandoned_mine(World *w, ActionResult *r, int tile)
{
    enum { ICN_MTNDIRT = 26, ICN_MTNGRAS = 32, ICN_OBJNGRAS = 51, ICN_OBJNDIRT = 56 };
    Map *m = &w->map;
    const MapPart *mp = mp2_main_part(m, &m->tiles[tile]);
    uint32_t uid = mp ? mp->uid : 0;
    TileMeta *t = tilestate_get(w, tile);
    int x = tile % m->w, y = tile / m->w, k;
    int32_t ch[8];
    int n = 0;
    static const int8_t around[5][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { -1, -1 }, { 1, -1 } };

    if (t) {
        t->type = OBJ_MINE;
        t->m0 = RS_GOLD + 1;
        t->m1 = (uint32_t)mine_income(RS_GOLD);
    }
    if (!uid)
        return;
    /* restoreLeftSprite on the tile's parts of the mine */
    for (k = 0; k < m->tiles[tile].num_parts; k++) {
        MapPart *p = &m->parts[m->tiles[tile].first_part + k];
        if (p->uid != uid || p->layer == L_TOP)
            continue;
        if (p->icn_type == ICN_OBJNGRAS && p->index == 6)
            p->icn_type = ICN_MTNGRAS, p->index = 82;
        else if (p->icn_type == ICN_OBJNDIRT && p->index == 8)
            p->icn_type = ICN_MTNDIRT, p->index = 112;
        else if (p->icn_type == ICN_EXTRAOVR && p->index == 5)
            p->index = 4; /* gold */
    }
    m->tiles[tile].object_type = OBJ_MINE;
    ch[n++] = tile;
    /* restoreRightSprite */
    if (x < m->w - 1) {
        for (k = 0; k < m->tiles[tile + 1].num_parts; k++) {
            MapPart *p = &m->parts[m->tiles[tile + 1].first_part + k];
            if (p->uid != uid || p->layer == L_TOP)
                continue;
            if (p->icn_type == ICN_OBJNDIRT && p->index == 9)
                p->icn_type = ICN_MTNDIRT, p->index = 113;
            else if (p->icn_type == ICN_OBJNGRAS && p->index == 7)
                p->icn_type = ICN_MTNGRAS, p->index = 83;
        }
        ch[n++] = tile + 1;
    }
    /* restoreMineObjectType */
    for (k = 0; k < 5; k++) {
        int xx = x + around[k][0], yy = y + around[k][1], j;
        if (xx < 0 || yy < 0 || xx >= m->w)
            continue;
        j = yy * m->w + xx;
        if (type_under(w, j) == OBJ_NON_ACTION_ABANDONED_MINE) {
            int q, has = 0;
            for (q = 0; q < m->tiles[j].num_parts; q++)
                if (m->parts[m->tiles[j].first_part + q].uid == uid)
                    has = 1;
            if (has) {
                m->tiles[j].object_type = OBJ_NON_ACTION_MINE;
                if (n < 8)
                    ch[n++] = j;
            }
        }
    }
    map_refresh_tiles(w, ch, n);
    for (k = 0; k < n; k++)
        note_changed(r, ch[k]);
}

/* ActionToDwellingJoinMonster. AV 0 join? (question), 1 nobody here. */
static void visit_dwelling_join(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    unsigned mon = tilestate_monster(w, tile, type);
    if (t && t->m0) {
        char text[ACT_TEXT];
        scopy(text, sizeof text, "A group of %{monster} with a desire for greater glory wish to join you. Do you accept?");
        subst_lower(text, sizeof text, "%{monster}", plural(mon, t->m0));
        snd(ask(r, AQ_YES_NO, P_DWELL_JOIN, type, 0, action_object_name(type), text), ASND_EXPERIENCE,
            type == OBJ_TREE_HOUSE ? MUS_TREEHOUSE : MUS_UNUSED);
    } else {
        msg(r, type, 1, action_object_name(type), "As you approach the dwelling, you notice that there is no one here.");
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToDwellingRecruitMonster. AV 0 recruit? (question), 1 empty. */
static void visit_dwelling_recruit(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    const char *full, *empty;
    switch (type) {
    case OBJ_RUINS:
        empty = "You search the ruins, but the Medusas that used to live here are gone. Perhaps there will be more next week.";
        full = "You've found some Medusas living in the ruins. They are willing to join your army for a price. Do you want to recruit Medusas?";
        break;
    case OBJ_TREE_CITY:
        empty = "You've found a Sprite Tree City. Unfortunately, none of the Sprites living there wish to join an army. Maybe next week.";
        full = "Some of the Sprites living in the tree city are willing to join your army for a price. Do you want to recruit Sprites?";
        break;
    case OBJ_WAGON_CAMP:
        empty = "A colorful Rogues' wagon stands empty here. Perhaps more Rogues will be here later.";
        full = "Distant sounds of music and laughter draw you to a colorful wagon housing Rogues. Do you wish to have any Rogues join your army?";
        break;
    case OBJ_DESERT_TENT:
        empty = "A group of tattered tents, billowing in the sandy wind, beckons you. The tents are unoccupied. Perhaps more Nomads will be here later.";
        full = "A group of tattered tents, billowing in the sandy wind, beckons you. Do you wish to have any Nomads join you during your travels?";
        break;
    case OBJ_EARTH_ALTAR:
        empty = "The pit of mud bubbles for a minute and then lies still.";
        full = "As you approach the bubbling pit of mud, creatures begin to climb out and position themselves around it. In unison they say: \"Mother Earth would like to offer you a few of her troops. Do you want to recruit Earth Elementals?\"";
        break;
    case OBJ_AIR_ALTAR:
        empty = "You enter the structure of white stone pillars, and find nothing.";
        full = "White stone pillars support a roof that rises up to the sky. As you enter the structure, the dead air of the outside gives way to a whirling gust that almost pushes you back out. The air current materializes into a barely visible form. The creature asks, in what can only be described as a loud whisper: \"Why have you come? Are you here to call upon the forces of the air?\"";
        break;
    case OBJ_FIRE_ALTAR:
        empty = "No Fire Elementals approach you from the lava pool.";
        full = "Beneath a structure that serves to hold in heat, Fire Elementals move about in a fiery pool of molten lava. A group of them approach you and offer their services. Would you like to recruit Fire Elementals?";
        break;
    case OBJ_WATER_ALTAR:
        empty = "A face forms in the water for a moment, and then is gone.";
        full = "Crystalline structures cast shadows over a small reflective pool of water. You peer into the pool, and a face that is not your own peers back. It asks: \"Would you like to call upon the powers of water?\"";
        break;
    case OBJ_BARROW_MOUNDS:
        empty = "This burial site is deathly still.";
        full = "Restless spirits of long dead warriors seeking their final resting place offer to join you in hopes of finding peace. Do you wish to recruit ghosts?";
        break;
    default:
        return;
    }
    if (!t || !t->m0)
        msg(r, type, 1, action_object_name(type), empty);
    else
        snd(ask(r, AQ_YES_NO, P_DWELL_ASK, type, 0, action_object_name(type), full), ASND_EXPERIENCE,
            type == OBJ_TREE_CITY || type == OBJ_WAGON_CAMP ? MUS_TREEHOUSE : type == OBJ_DESERT_TENT ? MUS_ARABIAN : MUS_UNUSED);
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToDwellingBattleMonster texts: empty, recruit?, fight?, after the victory. */
static const char *battle_dwelling_text(unsigned type, int which)
{
    static const char *const texts[3][4] = {
        { "The City of the Dead is empty of life, and empty of unlife as well. Perhaps some undead will move in next week.",
          "Some Liches living here are willing to join your army for a price. Do you want to recruit Liches?",
          "You've found the ruins of an ancient city, now inhabited solely by the undead. Will you search?",
          "Some of the surviving Liches are impressed by your victory over their fellows, and offer to join you for a price. Do you want to recruit Liches?" },
        { "You've found one of those bridges that Trolls are so fond of living under, but there are none here. Perhaps there will be some next week.",
          "Some Trolls living under a bridge are willing to join your army, but for a price. Do you want to recruit Trolls?",
          "Trolls living under the bridge challenge you. Will you fight them?",
          "A few Trolls remain, cowering under the bridge. They approach you and offer to join your forces as mercenaries. Do you want to buy any Trolls?" },
        { "The Dragon city has no Dragons willing to join you this week. Perhaps a Dragon will become available next week.",
          "The Dragon city is willing to offer some Dragons for your army for a price. Do you wish to recruit Dragons?",
          "You stand before the Dragon City, a place off-limits to mere humans. Do you wish to violate this rule and challenge the Dragons to a fight?",
          "Having defeated the Dragon champions, the city's leaders agree to supply some Dragons to your army for a price. Do you wish to recruit Dragons?" }
    };
    return texts[type == OBJ_CITY_OF_DEAD ? 0 : type == OBJ_TROLL_BRIDGE ? 1 : 2][which];
}

/* ActionToDwellingBattleMonster. AV 0 empty, 1 recruit? (question), 2 fight? (question), 3 victory recruit? (question). */
static void visit_dwelling_battle(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    if (t && t->color != C_NONE) {
        if (!t->m0) {
            msg(r, type, 0, action_object_name(type), battle_dwelling_text(type, 0));
            visit_set(w, r->hero, tile, type, 1);
            return;
        }
        snd(ask(r, AQ_YES_NO, P_DWELL_ASK, type, 1, action_object_name(type), battle_dwelling_text(type, 1)), ASND_NONE, MUS_DUNGEON);
        visit_set(w, r->hero, tile, type, 1);
        return;
    }
    snd(ask(r, AQ_YES_NO, P_DWELL_FIGHT, type, 2, action_object_name(type), battle_dwelling_text(type, 2)), ASND_NONE, MUS_DUNGEON);
}

static void dwelling_guards(unsigned type, Army *a) /* Army(tile) */
{
    static const uint8_t dead_m[5] = { MON_ZOMBIE, MON_VAMPIRE_LORD, MON_POWER_LICH, MON_VAMPIRE_LORD, MON_ZOMBIE };
    static const uint16_t dead_c[5] = { 20, 5, 5, 5, 20 };
    static const uint8_t troll_m[5] = { MON_TROLL, MON_WAR_TROLL, MON_TROLL, MON_WAR_TROLL, MON_TROLL };
    static const uint16_t troll_c[5] = { 4, 4, 4, 4, 4 };
    static const uint8_t dragon_m[5] = { MON_GREEN_DRAGON, MON_GREEN_DRAGON, MON_GREEN_DRAGON, MON_RED_DRAGON, MON_BLACK_DRAGON };
    uint16_t dragon_c[5];
    int i;
    for (i = 0; i < 5; i++) /* 2 each in the campaign's "capture the Dragon City" */
        dragon_c[i] = (uint16_t)campaign_dragon_city_count();
    if (type == OBJ_CITY_OF_DEAD)
        army_set(a, dead_m, dead_c);
    else if (type == OBJ_TROLL_BRIDGE)
        army_set(a, troll_m, troll_c);
    else
        army_set(a, dragon_m, dragon_c);
}

/* ActionToPoorMoraleObject: graveyard, shipwreck, derelict ship. AV 0 search? (question), 1 nothing
 * found (morale), 2 victory. */
static void visit_grave(World *w, ActionResult *r, unsigned type, int tile)
{
    const char *ask_text;
    (void)w;
    (void)tile;
    switch (type) {
    case OBJ_GRAVEYARD:
        ask_text = "You tentatively approach the burial ground of ancient warriors. Do you want to search the graves?";
        break;
    case OBJ_SHIPWRECK:
        ask_text = "The rotting hulk of a great pirate ship creaks eerily as it is pushed against the rocks. Do you wish to search the shipwreck?";
        break;
    case OBJ_DERELICT_SHIP:
        ask_text = "The rotting hulk of a great pirate ship creaks eerily as it is pushed against the rocks. Do you wish to search the ship?";
        break;
    default:
        return;
    }
    snd(ask(r, AQ_YES_NO, P_GRAVE, type, 0, action_object_name(type), ask_text), ASND_NONE, MUS_WATCHTOWER);
}

static void grave_guards(const World *w, unsigned type, int tile, const TileMeta *t, Army *a)
{
    army_clear(a);
    if (type == OBJ_GRAVEYARD) {
        static const uint8_t m[5] = { MON_MUTANT_ZOMBIE, MON_MUTANT_ZOMBIE, MON_MUTANT_ZOMBIE, MON_MUTANT_ZOMBIE, MON_MUTANT_ZOMBIE };
        static const uint16_t c[5] = { 20, 20, 20, 20, 20 };
        army_set(a, m, c);
    } else if (type == OBJ_SHIPWRECK) {
        static const uint8_t counts[5] = { 0, 10, 15, 25, 50 };
        if (t && t->m2 >= 1 && t->m2 <= 4)
            arrange(w, a, MON_GHOST, counts[t->m2], tile, 0);
    } else {
        arrange(w, a, MON_SKELETON, 200, tile, 0);
    }
}

/* ActionToPyramid. AV 0 search? (question), 1 victory: spell learnt, 2 victory: no book, 3 victory: no wisdom, 4 empty. */
static void visit_pyramid(World *w, ActionResult *r, unsigned type, int tile)
{
    (void)w;
    (void)tile;
    snd(ask(r, AQ_YES_NO, P_PYRAMID, type, 0, action_object_name(type),
            "You come upon the pyramid of a great and ancient king.\nYou are tempted to search it for treasure, but all the old stories warn of fearful curses and undead guardians.\nWill you search?"),
        ASND_NONE, MUS_DUNGEON);
}

/* ActionToMagicWell. AV 0 restored, 1 at maximum, 2 second drink. */
static void visit_magic_well(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    unsigned max = herostats_max_spell_points(&h->st);
    if (h->st.spell_points >= max) {
        msg(r, type, 1, action_object_name(type), "A drink at the well is supposed to restore your spell points, but you are already at maximum.");
    } else if (visit_type(w, r->hero, type, 0)) {
        snd(msg(r, type, 2, action_object_name(type), "A second drink at the well in one day will not help you."), ASND_NONE, MUS_WATERSPRING);
    } else {
        h->st.spell_points = (uint16_t)max;
        r->hero_changed = 1;
        snd(msg(r, type, 0, action_object_name(type), "A drink from the well has restored your spell points to maximum."), ASND_NONE,
            MUS_WATERSPRING);
        visit_set(w, r->hero, tile, type, 0);
    }
}

/* ActionToArtesianSpring. AV 0 doubled, 1 already at that level, 2 someone was here this week. */
static void visit_artesian(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    if (visit_any_kingdom(w, tile, type)) {
        msg(r, type, 2, action_object_name(type), "The spring only refills once a week, and someone's already been here this week.");
    } else {
        unsigned max = herostats_max_spell_points(&h->st);
        if (h->st.spell_points >= max * 2) {
            snd(msg(r, type, 1, action_object_name(type),
                    "A drink at the spring is supposed to give you twice your normal spell points, but you are already at that level."),
                ASND_NONE, MUS_WATERSPRING);
        } else {
            h->st.spell_points = (uint16_t)(max * 2);
            r->hero_changed = 1;
            snd(msg(r, type, 0, action_object_name(type),
                    "A drink from the spring fills your blood with magic! You have twice your normal spell points in reserve."),
                ASND_NONE, MUS_WATERSPRING);
        }
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToXanadu. AV 0 trained, 1 visited, 2 not worthy. */
static void visit_xanadu(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    unsigned level = hero_level_for_exp(h->st.experience), dip = herostats_skill_level(&h->st, SK_DIPLOMACY);
    int worthy = level > 9 || (dip == SKL_BASIC && level > 7) || (dip == SKL_ADVANCED && level > 5) || (dip == SKL_EXPERT && level > 3);
    if (visit_is(w, r->hero, tile, type, 0)) {
        msg(r, type, 1, action_object_name(type),
            "Recognizing you, the butler refuses to admit you. \"The master,\" he says, \"will not see the same student twice.\"");
    } else if (worthy) {
        ActMessage *m = snd(msg(r, type, 0, action_object_name(type),
                                "The butler admits you to see the master of the house. He trains you in the four skills a hero should know."),
                            ASND_NONE, MUS_XANADU);
        reward(m, AR_PRIMARY, PS_ATTACK, 1, 0);
        reward(m, AR_PRIMARY, PS_DEFENSE, 1, 0);
        reward(m, AR_PRIMARY, PS_POWER, 1, 0);
        reward(m, AR_PRIMARY, PS_KNOWLEDGE, 1, 0);
        primary_up(&h->st, PS_ATTACK);
        primary_up(&h->st, PS_DEFENSE);
        primary_up(&h->st, PS_KNOWLEDGE);
        primary_up(&h->st, PS_POWER);
        r->hero_changed = 1;
        visit_set(w, r->hero, tile, type, 0);
    } else {
        msg(r, type, 2, action_object_name(type),
            "The butler opens the door and looks you up and down. \"You are neither famous nor diplomatic enough to be admitted to see my master,\" he sniffs. \"Come back when you think yourself worthy.\"");
    }
}

/* ActionToUpgradeArmyObject: hill fort, freeman's foundry, stables (with its own text). AV 0
 * upgraded, 1 nothing to upgrade. */
static void visit_upgrade(World *w, ActionResult *r, unsigned type, const char *stables_text)
{
    Army *a = &hero_of(w, r)->st.army;
    uint8_t mons[3];
    int nm = 0, done[3], nd = 0, i, j;
    char names[160] = "", upgraded[160] = "", text[ACT_TEXT];
    const char *msg1, *msg2;
    ActMessage *m;
    switch (type) {
    case OBJ_HILL_FORT:
        mons[0] = MON_OGRE, mons[1] = MON_ORC, mons[2] = MON_DWARF, nm = 3;
        msg1 = "All of the %{monsters} you have in your army have been trained by the battle masters of the fort. Your army now contains %{monsters2}.";
        msg2 = "An unusual alliance of Ogres, Orcs, and Dwarves offer to train (upgrade) any such troops brought to them. Unfortunately, you have none with you.";
        break;
    case OBJ_FREEMANS_FOUNDRY:
        mons[0] = MON_SWORDSMAN, mons[1] = MON_PIKEMAN, mons[2] = MON_IRON_GOLEM, nm = 3;
        msg1 = "All of your %{monsters} have been upgraded into %{monsters2}.";
        msg2 = "A blacksmith working at the foundry offers to convert all Pikemen and Swordsmen's weapons brought to him from iron to steel. He also says that he knows a process that will convert Iron Golems into Steel Golems. Unfortunately, you have none of these troops in your army, so he can't help you.";
        break;
    default:
        mons[0] = MON_CAVALRY, nm = 1;
        msg1 = msg2 = stables_text;
        break;
    }
    for (i = 0; i < nm; i++) {
        unsigned up = monster_info(mons[i])->upgrade;
        const char *sep = (i == nm - 1 && nd > 0) ? " and " : ", ";
        if (!army_has(a, mons[i]))
            continue;
        for (j = 0; j < ARMY_SLOTS; j++) /* Army::UpgradeMonsters */
            if (troop_is_valid(&a->t[j]) && a->t[j].monster == mons[i])
                a->t[j].monster = (uint8_t)up;
        if (names[0])
            sappend(names, sizeof names, sep);
        sappend(names, sizeof names, monster_info(mons[i])->plural);
        if (upgraded[0])
            sappend(upgraded, sizeof upgraded, sep);
        sappend(upgraded, sizeof upgraded, monster_info(up)->plural);
        done[nd++] = mons[i];
    }
    if (nd) {
        scopy(text, sizeof text, msg1);
        subst(text, sizeof text, "%{monsters}", names);
        subst(text, sizeof text, "%{monsters2}", upgraded);
        m = snd(msg(r, type, 0, action_object_name(type), text), ASND_NONE, type == OBJ_HILL_FORT ? MUS_HILLFORT : MUS_UNUSED);
        for (i = 0; i < nd; i++)
            reward(m, AR_MONSTER, monster_info((unsigned)done[i])->upgrade, 0, 0);
        r->hero_changed = 1;
    } else {
        msg(r, type, 1, action_object_name(type), msg2);
    }
}

/* ActionToStables. AV as visit_upgrade. */
static void visit_stables(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    int cavalry = army_has(&h->st.army, MON_CAVALRY), visited = visit_type(w, r->hero, type, 0);
    const char *body;
    if (cavalry && visited)
        body = "The head groom speaks to you, \"That is a fine looking horse you have. I am afraid we can give you no better, but the horses your cavalry are riding look to be of poor breeding stock. We have many trained war horses which would aid your riders greatly. I insist you take them.\"";
    else if (cavalry)
        body = "As you approach the stables, the head groom appears, leading a fine looking war horse. \"This steed will help speed you in your travels. Alas, he will grow tired in a week. You must also let me give better horses to your mounted soldiers, their horses look shoddy and weak.\"";
    else if (visited)
        body = "The head groom approaches you and speaks, \"You already have a fine horse, and have no inexperienced cavalry which might make use of our trained war horses.\"";
    else
        body = "As you approach the stables, the head groom appears, leading a fine looking war horse. \"This steed will help speed you in your travels. Alas, his endurance will wane with a lot of heavy riding, and you must return for a fresh mount in a week. We also have many fine war horses which could benefit mounted soldiers, but you have none we can help.\"";
    if (!visited) {
        visit_set(w, r->hero, tile, type, 0);
        h->st.visited_stables = 1;
        h->move_points += 400;
        r->hero_changed = 1;
    }
    if (cavalry)
        visit_upgrade(w, r, type, body);
    else
        msg(r, type, 1, action_object_name(type), body);
    if (!visited && r->nmsg)
        r->msg[0].sound = ASND_EXPERIENCE; /* played before the dialog */
}

/* ActionToTreeKnowledge. AV 0 free (question), 1 for a price (question), 2 can't pay, 3 visited. */
static void visit_tree(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    unsigned level = hero_level_for_exp(h->st.experience);
    uint32_t exp = hero_exp_for_level(level) - (level > 1 ? hero_exp_for_level(level - 1) : 0);
    int32_t f[RS_COUNT] = { 0 };
    int rs = t && t->m0 >= 1 && t->m0 <= RS_COUNT ? (int)t->m0 - 1 : -1;
    char text[ACT_TEXT];
    if (visit_is(w, r->hero, tile, type, 0)) {
        msg(r, type, 3, action_object_name(type),
            "Upon your approach, the tree opens its eyes in delight. \"It is good to see you, my student. I hope my teachings have helped you.\"");
        return;
    }
    if (rs >= 0)
        f[rs] = (int32_t)t->m1;
    r->pend_b = exp;
    if (rs < 0 || !t->m1) {
        reward(snd(ask(r, AQ_YES_NO, P_TREE, type, 0, action_object_name(type),
                       "Upon your approach, the tree opens its eyes in delight. \"Ahh, an adventurer! Allow me to teach you a little of what I have learned over the ages.\""),
                   ASND_NONE, MUS_EXPERIENCE),
               AR_EXPERIENCE, 0, (int32_t)exp, 0);
    } else if (kingdom_can_pay(kingdom_of(w, h), f)) {
        scopy(text, sizeof text, "Upon your approach, the tree opens its eyes in delight.\n\"Ahh, an adventurer! I will be happy to teach you a little of what I have learned over the ages for a mere %{count} %{res}.\"\n(Just bury it around my roots.)");
        subst(text, sizeof text, "%{res}", res_names[rs]);
        subst_u(text, sizeof text, "%{count}", t->m1);
        reward(snd(ask(r, AQ_YES_NO, P_TREE, type, 1, action_object_name(type), text), ASND_NONE, MUS_EXPERIENCE), AR_EXPERIENCE, 0,
               (int32_t)exp, 0);
    } else {
        scopy(text, sizeof text, "Tears brim in the eyes of the tree.\n\"I need %{count} %{res}.\"\nit whispers. (sniff) \"Well, come back when you can pay me.\"");
        subst(text, sizeof text, "%{res}", res_names[rs]);
        subst_u(text, sizeof text, "%{count}", t->m1);
        snd(msg(r, type, 2, action_object_name(type), text), ASND_NONE, MUS_EXPERIENCE);
    }
    visit_set(w, r->hero, tile, type, 1);
}

/* ActionToArena. AV 0 choose a skill (question), 1 turned away. */
static void visit_arena(World *w, ActionResult *r, unsigned type, int tile)
{
    if (visit_type(w, r->hero, type, 0)) {
        msg(r, type, 1, action_object_name(type), "The Arena guards turn you away.");
        return;
    }
    visit_set(w, r->hero, tile, type, 0);
    snd(ask(r, AQ_SKILL, P_ARENA, type, 0, "Arena",
            "You enter the arena and face a pack of vicious lions. You handily defeat them, to the wild cheers of the crowd. Impressed by your skill, the aged trainer of gladiators agrees to train you in a skill of your choice."),
        ASND_EXPERIENCE, MUS_UNUSED);
}

/* ActionToObelisk. AV 0 new piece, 1 visited. */
static void visit_obelisk(World *w, ActionResult *r, unsigned type, int tile)
{
    if (!visit_is(w, r->hero, tile, type, 1)) {
        visit_set(w, r->hero, tile, type, 1);
        advmap_puzzle_update(w, hero_of(w, r)->color);
        snd(msg(r, type, 0, action_object_name(type),
                "You come upon an obelisk made from a type of stone you have never seen before. Staring at it intensely, the smooth surface suddenly changes to an inscription. The inscription is a piece of a lost ancient map. Quickly you copy down the piece and the inscription vanishes as abruptly as it appeared."),
            ASND_EXPERIENCE, MUS_UNUSED);
        r->event = AE_PUZZLE;
    } else {
        msg(r, type, 1, action_object_name(type), "You have already been to this obelisk.");
    }
}

/* ActionToHutMagi: the Eyes of the Magi see for the kingdom (the first visit of its heroes). */
static void visit_hut_magi(World *w, ActionResult *r, unsigned type, int tile)
{
    snd(msg(r, type, 0, action_object_name(type),
            "You enter a rickety hut and talk to the magician who lives there. He tells you of places near and far which may aid you in your journeys."),
        ASND_EXPERIENCE, MUS_UNUSED);
    if (!visit_type(w, r->hero, type, 1)) {
        int32_t eyes[1];
        visit_set(w, r->hero, tile, type, 1);
        if (advmap_eyes_of_magi(w, eyes, 1))
            r->event = AE_MAGI_EYES; /* Maps::ClearFog( eye, MAGI_EYES ) for each: the caller's fog */
    }
}

/* ActionToMagellanMaps. AV 0 offer (question), 1 visited, 2 cannot pay. */
static void visit_magellan(World *w, ActionResult *r, unsigned type, int tile)
{
    int32_t f[RS_COUNT] = { 0 };
    const char *title = action_object_name(type);
    (void)tile;
    f[RS_GOLD] = MAGELLAN_GOLD;
    if (visit_type(w, r->hero, type, 1))
        msg(r, type, 1, title, "The captain looks at you with surprise and says:\n\"You already have all the maps I know about. Let me fish in peace now.\"");
    else if (kingdom_can_pay(kingdom_of(w, hero_of(w, r)), f))
        snd(ask(r, AQ_YES_NO, P_MAGELLAN, type, 0, title,
                "A retired captain living on this refurbished fishing platform offers to sell you maps of the sea he made in his younger days for 1,000 gold. Do you wish to buy the maps?"),
            ASND_NONE, MUS_WATCHTOWER);
    else
        snd(msg(r, type, 2, title, "The captain sighs. \"You don't have enough money, eh? You can't expect me to give my maps away for free!\""),
            ASND_NONE, MUS_WATCHTOWER);
}

/* ActionToEvent: an event's resources, artifact and message, for the colours it names (computer
 * players only when it says so: AIToEvent). Returns 0 if nothing happens for this hero (it walks
 * on). AV 0 the event's message. */
static int visit_event(World *w, ActionResult *r, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Hero *h = hero_of(w, r);
    Kingdom *k = kingdom_of(w, h);
    unsigned size, art;
    const uint8_t *b = tilestate_block(w, tile, &size);
    ActMessage *m;
    int32_t f[RS_COUNT];
    int rs;
    if (!t || !b || size < EVENT_BLOCK_MIN || b[0] != 1 || h->color >= 6 || !(t->m0 & 1u << h->color))
        return 0;
    if (k->control != CONTROL_HUMAN && !t->m1)
        return 0;
    for (rs = 0; rs < RS_COUNT; rs++) { /* Resource::CalculateEventResourceUpdate: never below 0 */
        int32_t v = (int32_t)((uint32_t)b[1 + 4 * rs] | (uint32_t)b[2 + 4 * rs] << 8 | (uint32_t)b[3 + 4 * rs] << 16 |
                              (uint32_t)b[4 + 4 * rs] << 24);
        int32_t now = k->res[rs], then = now + v;
        f[rs] = (then < 0 ? 0 : then) - now;
    }
    add_funds(w, r, f);
    m = msg(r, OBJ_EVENT, 0, "", memchr(b + 49, 0, size - 49) ? (const char *)b + 49 : "");
    reward_funds(m, f);
    art = (b[29] | (unsigned)b[30] << 8) + 1u;
    if (artifact_is_valid(art)) {
        reward(snd(m, ASND_TREASURE, MUS_UNUSED), AR_ARTIFACT, art, 0, 0);
        pickup_artifact(w, r, art);
    }
    if (t->m2) { /* SetVisited of a single time event, then RemoveMapObject and setObjectTypeUnderHero */
        int32_t one = tile;
        t->m0 = 0;
        w->map.tiles[tile].object_type = OBJ_NONE;
        map_update_object_type(&w->map, tile);
        map_refresh_tiles(w, &one, 1);
    }
    return 1;
}

/* ActionToTeleports / ActionToWhirlpools: the hero comes out of another of them, chosen at
 * random (World::NextTeleport); a whirlpool may take part of the weakest troop
 * (WhirlpoolTroopLoseEffect). AV 0 troops lost. */
static void visit_teleport(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    int32_t ends[64];
    int n = advmap_teleport_ends(w, tile, type, ends, 64);
    if (!n) {
        r->sound = ASND_TELEPORT; /* nowhere to go */
        return;
    }
    advmap_move_hero(w, r->hero, ends[n > 1 ? rnd_range(&w->seed, 0, (uint32_t)n - 1) : 0]);
    h->path.len = h->path.done = 0;
    h->path.dest = -1;
    r->event = AE_TELEPORT;
    r->event_arg = tile;
    r->hero_changed = 1;
    if (type == OBJ_WHIRLPOOL) {
        Army *a = &h->st.army;
        int k, weak = -1;
        uint32_t ws = 0;
        for (k = 0; k < ARMY_SLOTS; k++) { /* Troops::GetWeakestTroop: the first of the weakest */
            uint32_t sk;
            if (!troop_is_valid(&a->t[k]))
                continue;
            sk = (uint32_t)a->t[k].count * monster_info(a->t[k].monster)->strength100;
            if (weak < 0 || sk < ws)
                weak = k, ws = sk;
        }
        if (weak < 0 || (army_troop_count(a) == 1 && a->t[weak].count == 1))
            return;
        if (rnd_range(&w->seed, 1, 3) == 1) {
            Troop *tr = &a->t[weak];
            msg(r, OBJ_WHIRLPOOL, 0, action_object_name(OBJ_WHIRLPOOL), "A whirlpool engulfs your ship. Some of your army has fallen overboard.");
            if (tr->count == 1) {
                tr->count = 0;
            } else { /* Monster::GetCountFromHitPoints of half the troop's hit points (GetLostOnWhirlpoolPercent) */
                uint32_t hp = monster_info(tr->monster)->hp, total = (uint32_t)tr->count * hp, left = total - total * 50 / 100;
                tr->count = (uint16_t)((left + hp - 1) / hp);
            }
        }
    }
}

/* ActionToDaemonCave. AV 0 enter? (question), 1 empty, 2 fight the servants? (question), 3 the
 * daemon slain: experience, 4 experience and gold, 5 experience and an artifact, 6 your life for
 * gold? (question), 7 no gold: death, 8 the servants beaten: the cache, 9 refused to pay: death. */
#define DAEMON_EXP 1000

static void visit_daemon_cave(World *w, ActionResult *r, unsigned type, int tile)
{
    (void)w;
    (void)tile;
    snd(ask(r, AQ_YES_NO, P_DAEMON, type, 0, action_object_name(type),
            "The entrance to the cave is dark, and a foul, sulfurous smell issues from the cave mouth. Will you enter?"),
        ASND_NONE, MUS_DEMONCAVE);
}

/* The end of a visit that went in: the cave is emptied (resetObjectMetadata) and the kingdom
 * knows it (Kingdom::SetVisited). */
static void daemon_done(World *w, ActionResult *r, int tile, unsigned type)
{
    tilemeta_reset(tilestate_get(w, tile));
    visit_set(w, r->hero, tile, type, 1);
}

static void hero_dies(ActionResult *r) /* BattleLose without a battle */
{
    r->hero_lost = 1;
    r->sound = ASND_KILLFADE;
}

static void daemon_bonus(World *w, ActionResult *r, unsigned type, int tile, TileMeta *t)
{
    const char *title = action_object_name(type);
    char text[ACT_TEXT];
    unsigned bonus = t->m2;
    ActMessage *m;
    int32_t pay[RS_COUNT] = { 0 };
    if (bonus == 3 && bag_full(hero_of(w, r)))
        bonus = 2; /* a full bag: the gold instead (the tile has none: 0) */
    switch (bonus) {
    case 1:
        scopy(text, sizeof text, "The Demon screams its challenge and attacks! After a short, desperate battle, you slay the monster and receive %{exp} experience points.");
        subst_u(text, sizeof text, "%{exp}", DAEMON_EXP);
        reward(snd(msg(r, type, 3, title, text), ASND_NONE, MUS_DEMONCAVE), AR_EXPERIENCE, 0, DAEMON_EXP, 0);
        add_exp(w, r, DAEMON_EXP);
        break;
    case 2:
        scopy(text, sizeof text, "The Demon screams its challenge and attacks! After a short, desperate battle, you slay the monster and receive %{exp} experience points and %{count} gold.");
        subst_u(text, sizeof text, "%{exp}", DAEMON_EXP);
        subst_u(text, sizeof text, "%{count}", t->m1);
        m = snd(msg(r, type, 4, title, text), ASND_NONE, MUS_DEMONCAVE);
        reward(m, AR_EXPERIENCE, 0, DAEMON_EXP, 0);
        reward(m, AR_RESOURCE, RS_GOLD, (int32_t)t->m1, 0);
        add_exp(w, r, DAEMON_EXP);
        add_gold(w, r, (int32_t)t->m1);
        break;
    case 3:
        if (!artifact_is_valid(t->m0))
            return; /* Outcome::Invalid */
        scopy(text, sizeof text, "The Demon screams its challenge and attacks! After a short, desperate battle, you slay the monster and find the %{art} in the back of the cave.");
        subst(text, sizeof text, "%{art}", art_name(t->m0));
        m = snd(msg(r, type, 5, title, text), ASND_NONE, MUS_DEMONCAVE);
        reward(m, AR_EXPERIENCE, 0, DAEMON_EXP, 0);
        reward(m, AR_ARTIFACT, t->m0, 0, 0);
        add_exp(w, r, DAEMON_EXP);
        pickup_artifact(w, r, t->m0);
        break;
    case 4:
        pay[RS_GOLD] = (int32_t)t->m1;
        if (!kingdom_can_pay(kingdom_of(w, hero_of(w, r)), pay)) {
            scopy(text, sizeof text, "Seeing that you do not have %{count} gold, the demon slashes you with its claws, and the last thing you see is a red haze.");
            subst_u(text, sizeof text, "%{count}", t->m1);
            snd(msg(r, type, 7, title, text), ASND_NONE, MUS_DEMONCAVE);
            hero_dies(r);
            break;
        }
        scopy(text, sizeof text, "The Demon leaps upon you and has its claws at your throat before you can even draw your sword. \"Your life is mine,\" it says. \"I will sell it back to you for %{count} gold.\"");
        subst_u(text, sizeof text, "%{count}", t->m1);
        snd(ask(r, AQ_YES_NO, P_DAEMON_PAY, type, 6, title, text), ASND_NONE, MUS_DEMONCAVE);
        return; /* the cave is done after the answer */
    default:
        return;
    }
    daemon_done(w, r, tile, type);
}

/* ActionToSphinx. AV 0 quiet (no riddle), 1 the challenge (question), 2 the riddle (AQ_TEXT),
 * 3 wrong: death, 4 right: the reward. */
static void visit_sphinx(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    const char *title = action_object_name(type);
    if (!t || !t->m0) {
        snd(msg(r, type, 0, title, "You come across a giant Sphinx. The Sphinx remains strangely quiet."), ASND_NONE, MUS_ARABIAN);
        visit_set(w, r->hero, tile, type, 1);
        return;
    }
    snd(ask(r, AQ_YES_NO, P_SPHINX, type, 1, title,
            "\"I have a riddle for you,\" the Sphinx says. \"Answer correctly, and you shall be rewarded. Answer incorrectly, and you shall be eaten. Do you accept the challenge?\""),
        ASND_NONE, MUS_ARABIAN);
}

/* MapSphinx::isCorrectAnswer: the first 4 letters of one of its answers, any case (the original
 * game's truncation). */
static int sphinx_correct(const uint8_t *b, const char *answer)
{
    int k, i;
    for (k = 0; k < b[31] && k < 8; k++) {
        const uint8_t *a = b + 32 + 13 * k;
        if (!a[0])
            continue;
        for (i = 0; i < 4; i++) {
            int x = a[i], y = (unsigned char)answer[i];
            if (x >= 'A' && x <= 'Z')
                x += 'a' - 'A';
            if (y >= 'A' && y <= 'Z')
                y += 'a' - 'A';
            if (x != y)
                break;
            if (!x)
                return 1; /* both shorter than 4 */
        }
        if (i == 4)
            return 1;
    }
    return 0;
}

/* ActionToAlchemistTower: the cursed artifacts (Artifact::containsCurses) taken away for 750
 * gold (PaymentConditions::ForAlchemist). AV 0 nothing cursed, 1 the offer (question), 2 done,
 * 3 no gold. */
#define ALCHEMIST_GOLD 750

static int cursed(unsigned art)
{
    switch (art) {
    case ART_FIZBIN_MISFORTUNE: case ART_TAX_LIEN: case ART_HIDEOUS_MASK: case ART_ARM_MARTYR:
    case ART_BROACH_SHIELDING: case ART_HEART_FIRE: case ART_HEART_ICE:
        return 1;
    default:
        return 0;
    }
}

unsigned action_cursed_artifacts(const HeroStats *s)
{
    unsigned n = 0;
    int i;
    for (i = 0; i < HERO_ARTIFACTS; i++)
        n += (unsigned)cursed(s->artifacts[i]);
    return n;
}

static void visit_alchemist(World *w, ActionResult *r, unsigned type)
{
    const char *title = action_object_name(type);
    unsigned n = action_cursed_artifacts(&hero_of(w, r)->st);
    char text[ACT_TEXT];
    if (!n) {
        msg(r, type, 0, title, "You hear a voice from high above in the tower, \"Go away! I can't help you!\"");
        return;
    }
    scopy(text, sizeof text, "As you enter the Alchemist's Tower, a hobbled, graying man in a brown cloak makes his way towards you.\n");
    sappend(text, sizeof text, n == 1 ? "He checks your pack, and sees that you have 1 cursed item.\n"
                                      : "He checks your pack, and sees that you have %{count} cursed items.\n");
    sappend(text, sizeof text, n == 1 ? "For %{gold} gold, the alchemist will remove it for you. Do you pay?"
                                      : "For %{gold} gold, the alchemist will remove them for you. Do you pay?");
    subst_u(text, sizeof text, "%{count}", n);
    subst_u(text, sizeof text, "%{gold}", ALCHEMIST_GOLD);
    r->pend_a = n;
    snd(ask(r, AQ_YES_NO, P_ALCHEMIST, type, 1, title, text), ASND_EXPERIENCE, MUS_UNUSED);
}

/* ActionToSirens: 30% of each stack of more than one (at least one) drowns for experience (Army::
 * ActionToSirens), once per hero. AV 0 visited, 1 nobody lost, 2 experience. */
static void visit_sirens(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    const char *title = action_object_name(type);
    uint32_t exp = 0;
    int k;
    if (visit_type(w, r->hero, type, 0)) {
        msg(r, type, 0, title, "You have your crew stop up their ears with wax before the sirens' eerie song has any chance of luring them to a watery grave.");
        return;
    }
    for (k = 0; k < ARMY_SLOTS; k++) {
        Troop *tr = &h->st.army.t[k];
        uint32_t gone;
        if (!troop_is_valid(tr) || tr->count == 1)
            continue;
        gone = tr->count * 3u / 10;
        if (!gone)
            gone = 1;
        tr->count = (uint16_t)(tr->count - gone);
        exp += gone * monster_info(tr->monster)->hp;
    }
    if (!exp) {
        msg(r, type, 1, title, "As the sirens sing their eerie song, your small, determined army manages to overcome the urge to dive headlong into the sea.");
    } else {
        char text[ACT_TEXT];
        scopy(text, sizeof text, "An eerie wailing song emanates from the sirens perched upon the rocks. Many of your crew fall under its spell, and dive into the water where they drown. You are now wiser for the visit, and gain %{exp} experience.");
        subst_u(text, sizeof text, "%{exp}", exp);
        reward(snd(msg(r, type, 2, title, text), ASND_EXPERIENCE, MUS_UNUSED), AR_EXPERIENCE, 0, (int32_t)exp, 0);
        add_exp(w, r, exp);
        r->hero_changed = 1;
    }
    visit_set(w, r->hero, tile, type, 0);
}

/* ActionToJail: the prisoner (tilestate: hero id + 1, picked at load) joins the kingdom if it
 * has room for another hero; the jail goes and he stands where it was (Heroes::Recruit). AV 0
 * freed, 1 too many heroes. */
static void visit_jail(World *w, ActionResult *r, unsigned type, int tile)
{
    Hero *h = hero_of(w, r);
    TileMeta *t = tilestate_get(w, tile);
    const char *title = action_object_name(type);
    unsigned size;
    const uint8_t *b = tilestate_block(w, tile, &size);
    HeroStats st;
    int id, i;
    if (kingdom_hero_count(w, h->color) >= KINGDOM_HEROES_MAX) {
        char text[ACT_TEXT];
        scopy(text, sizeof text, "You already have %{count} heroes, and regretfully must leave the prisoner in this jail to languish in agony for untold days.");
        subst_u(text, sizeof text, "%{count}", KINGDOM_HEROES_MAX);
        msg(r, type, 1, title, text);
        return;
    }
    snd(msg(r, type, 0, title,
            "In a dazzling display of daring, you break into the local jail and free the hero imprisoned there, who, in return, pledges loyalty to your cause."),
        ASND_EXPERIENCE, MUS_UNUSED);
    id = t && t->m0 ? (int)t->m0 - 1 : -1;
    remove_object(w, r, tile, type);
    if (id < 0 || !b || size != 76)
        return;
    for (i = 0; i < w->nheroes; i++) /* a save of before jails: the hero may be on the map */
        if (!w->heroes[i].gone && w->heroes[i].st.id == (unsigned)id)
            return;
    herostats_new(&st, (unsigned)id, &w->seed);
    herostats_from_mp2(&st, b, hero_mp2_jail_race(b), 1, &w->seed);
    st.modes &= (uint8_t)~HM_JAIL;
    if (st.modes & HM_CUSTOM)
        w->taken[st.portrait] |= HP_PORTRAIT_SHOWN;
    if (army_is_empty(&st.army))
        army_hero_minimal(&st.army, st.race);
    if ((i = world_place_hero(w, &st, h->color, tile)) >= 0) {
        r->event = AE_PRISONER;
        r->event_arg = i;
        note_changed(r, tile);
    }
}

/* ActionToBarrier: a barrier whose tent the kingdom visited dissolves. AV 0 dissolves, 1 stays. */
static void visit_barrier(World *w, ActionResult *r, unsigned type, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    const Kingdom *k = kingdom_of(w, hero_of(w, r));
    const char *title = action_object_name(type);
    if (t && (k->visited_tents & 1u << t->m0)) {
        snd(msg(r, type, 0, title,
                "A magical barrier stands tall before you, blocking your way. Runes on the arch read,\n\"Speak the key and you may pass.\"\nAs you speak the magic word, the glowing barrier dissolves into nothingness."),
            ASND_EXPERIENCE, MUS_UNUSED);
        r->sound = ASND_KILLFADE;
        remove_object(w, r, tile, type);
    } else {
        msg(r, type, 1, title,
            "A magical barrier stands tall before you, blocking your way. Runes on the arch read,\n\"Speak the key and you may pass.\"\nYou speak, and nothing happens.");
    }
}

/* ActionToTravellersTent: the kingdom learns the word of the barriers of the tent's colour. */
static void visit_tent(World *w, ActionResult *r, unsigned type, int tile)
{
    static const char *const names[9] = { "None", "Aqua", "Blue", "Brown", "Gold", "Green", "Orange", "Purple", "Red" };
    TileMeta *t = tilestate_get(w, tile);
    unsigned c = t && t->m0 < 9 ? t->m0 : 0;
    char title[48];
    scopy(title, sizeof title, action_object_name(type));
    sappend(title, sizeof title, " (");
    sappend(title, sizeof title, names[c]);
    sappend(title, sizeof title, ")");
    snd(msg(r, type, 0, title,
            "You enter the tent and see an old woman gazing into a magic gem. She looks up and says,\n\"In my travels, I have learned much in the way of arcane magic. A great oracle taught me his skill. I have the answer you seek.\""),
        ASND_EXPERIENCE, MUS_UNUSED);
    kingdom_of(w, hero_of(w, r))->visited_tents |= (uint16_t)(1u << c);
}

/* ---- monsters ---- */

static void destroy_monster(World *w, ActionResult *r, int tile)
{
    r->sound = ASND_KILLFADE; /* joined, fled or defeated */
    remove_object(w, r, tile, OBJ_MONSTER);
}

static void monster_battle(World *w, ActionResult *r, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    Army a;
    unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
    arrange(w, &a, mon, t ? t->m0 : 0, tile, 1);
    start_battle(r, P_MON_BATTLE, &a, tile);
}

/* Army::GetJoinSolution, with the campaign alliances and banes of a human player's hero. */
int action_join_solution(const World *w, int hero, int tile, uint32_t *count, uint32_t *gold)
{
    const TileMeta *t = tilestate_get(w, tile);
    const Hero *h = &w->heroes[hero];
    unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
    uint32_t n = t ? t->m0 : 0, hs, ts;
    const char *jt, *ft;
    Army single;
    *count = n;
    *gold = 0;
    if (!monster_is_valid(mon) || !n)
        return AJ_FIGHT;
    switch (campaign_join(w, hero, mon, &jt, &ft)) {
    case CJ_ALLIANCE: return AJ_ALLIANCE;
    case CJ_BANE: return AJ_BANE;
    default: break;
    }
    army_clear(&single);
    army_add(&single, mon, n);
    /* Neutral monsters ignore the hero's skills: plain troop strengths. */
    hs = army_strength(&h->st.army);
    ts = army_strength(&single);
    if ((uint64_t)hs > 2u * (uint64_t)ts && army_can_join(&h->st.army, mon) && !herostats_has_artifact(&h->st, ART_HIDEOUS_MASK)
        && t->m2 != JOIN_SKIP) {
        if (t->m2 == JOIN_FREE)
            return AJ_FREE;
        if (herostats_skill_level(&h->st, SK_DIPLOMACY) != SKL_NONE) {
            uint32_t hp = monster_info(mon)->hp, total = hp * n, part = total * herostats_skill_value(&h->st, SK_DIPLOMACY) / 100;
            uint32_t join = part ? (part + hp - 1) / hp : 0, cost = monster_info(mon)->gold * n;
            int32_t f[RS_COUNT] = { 0 };
            f[RS_GOLD] = (int32_t)cost;
            if (join > 0 && kingdom_can_pay(&w->kingdoms[h->color < 6 ? h->color : 0], f)) {
                *count = join;
                *gold = cost;
                return AJ_MONEY;
            }
        }
    }
    if ((uint64_t)hs > 5u * (uint64_t)ts) /* "... will surely flee before us" (human players) */
        return AJ_FLEE;
    return AJ_FIGHT;
}

/* ActionToMonster with action_join_solution. AV 0 join for free (question), 1 join for money
 * (question), 2 run away (question), 3 insulted. */
static void visit_monster(World *w, ActionResult *r, int tile)
{
    TileMeta *t = tilestate_get(w, tile);
    unsigned mon = tilestate_monster(w, tile, OBJ_MONSTER);
    uint32_t count = t ? t->m0 : 0, join, gold;
    char text[ACT_TEXT];

    if (!monster_is_valid(mon) || !count) {
        remove_object(w, r, tile, OBJ_MONSTER); /* an empty stack */
        return;
    }
    switch (action_join_solution(w, r->hero, tile, &join, &gold)) {
    case AJ_ALLIANCE: /* the campaign's allies join, or let the hero pass when there is no room */
    case AJ_BANE: {
        const char *jt = "", *ft = "";
        Hero *h = hero_of(w, r);
        campaign_join(w, r->hero, mon, &jt, &ft);
        if (army_can_join(&h->st.army, mon) && jt) {
            msg(r, OBJ_MONSTER, 4, "", jt);
            army_add(&h->st.army, mon, count);
            r->hero_changed = 1;
        } else
            msg(r, OBJ_MONSTER, 5, "", ft);
        destroy_monster(w, r, tile);
        return;
    }
    case AJ_FREE:
        scopy(text, sizeof text, "A group of %{monster} with a desire for greater glory wish to join you.\nDo you accept?");
        subst_lower(text, sizeof text, "%{monster}", monster_info(mon)->plural);
        ask(r, AQ_YES_NO, P_MON_FREE, OBJ_MONSTER, 0, "Followers", text);
        return;
    case AJ_MONEY: /* Dialog::ArmyJoinWithCost */
        if (count == 1) {
            scopy(text, sizeof text, "The %{monster} is swayed by your diplomatic tongue, and offers to join your army for the sum of %{gold} gold.\nDo you accept?");
        } else {
            scopy(text, sizeof text, "The creatures are swayed by your diplomatic\ntongue, and make you an offer:\n\n");
            sappend(text, sizeof text,
                    join != count ? "%{offer} of the %{total} %{monster} will join your army, and the rest will leave you alone, for the sum of %{gold} gold.\nDo you accept?"
                                  : "All %{offer} of the %{monster} will join your army for the sum of %{gold} gold.\nDo you accept?");
        }
        subst_u(text, sizeof text, "%{offer}", join);
        subst_u(text, sizeof text, "%{total}", count);
        subst_lower(text, sizeof text, "%{monster}", plural(mon, join));
        subst_u(text, sizeof text, "%{gold}", gold);
        reward(ask(r, AQ_YES_NO, P_MON_MONEY, OBJ_MONSTER, 1, "", text), AR_RESOURCE, RS_GOLD, (int32_t)gold, 0);
        r->pend_a = join;
        r->pend_b = gold;
        return;
    case AJ_FLEE:
        scopy(text, sizeof text, "The %{monster}, awed by the power of your forces, begin to scatter.\nDo you wish to pursue and engage them?");
        subst_lower(text, sizeof text, "%{monster}", monster_info(mon)->plural);
        ask(r, AQ_YES_NO, P_MON_FLEE, OBJ_MONSTER, 2, "", text);
        return;
    default:
        monster_battle(w, r, tile);
        return;
    }
}

/* ---- castles and heroes ---- */

static int castle_hero(const World *w, const Castle *c) /* Castle::GetHero: a hero standing at the entrance */
{
    int i = world_index(w, c->x, c->y);
    return w->hero_at[i] - 1;
}

/* ActionToCastle */
static void visit_castle(World *w, ActionResult *r, int tile)
{
    Hero *h = hero_of(w, r);
    int c = castle_find_entrance(w->castles, w->ncastles, OBJ_CASTLE, tile % w->map.w, tile / w->map.w), guest;
    Castle *cs;
    if (c < 0)
        return;
    cs = &w->castles[c];
    if (cs->color == h->color) {
        if (castle_train_hero(cs, &h->st)) /* trainHeroInMageGuild, then the castle dialog */
            r->hero_changed = 1;
        r->event = AE_OPEN_CASTLE;
        r->event_arg = c;
        return;
    }
    guest = castle_hero(w, cs);
    if (world_index(w, h->x, h->y) != tile) { /* in front: the defenders fight */
        if (guest >= 0 && guest != r->hero) {
            start_battle(r, P_CASTLE_BATTLE, &w->heroes[guest].st.army, tile);
            r->battle.enemy_hero = (int16_t)guest;
        } else {
            start_battle(r, P_CASTLE_BATTLE, &cs->army, tile);
        }
        r->battle.castle = (int16_t)c;
        return;
    }
    /* No defenders: the castle is taken. */
    action_capture(w, tile, h->color, r);
    if (castle_train_hero(cs, &h->st))
        r->hero_changed = 1;
    r->event = AE_OPEN_CASTLE;
    r->event_arg = c;
}

/* ActionToHeroes */
static void visit_hero(World *w, ActionResult *r, int tile)
{
    Hero *h = hero_of(w, r);
    int other = w->hero_at[tile] - 1;
    if (other < 0 || other == r->hero)
        return;
    if (w->heroes[other].color == h->color) {
        r->event = AE_MEET_HERO;
        r->event_arg = other;
        return;
    }
    if (w->heroes[other].under == OBJ_CASTLE) { /* inCastle */
        visit_castle(w, r, tile);
        return;
    }
    start_battle(r, P_HERO_BATTLE, &w->heroes[other].st.army, tile);
    r->battle.enemy_hero = (int16_t)other;
}

/* ---- dispatch ---- */

static void clear_output(ActionResult *r)
{
    r->nmsg = 0;
    r->nchanged = 0;
    memset(&r->q, 0, sizeof r->q);
    memset(&r->battle, 0, sizeof r->battle);
    r->event = AE_NONE;
    r->event_arg = 0;
    memset(r->res_delta, 0, sizeof r->res_delta);
    r->hero_changed = 0;
    r->object_gone = 0;
    r->hero_lost = 0;
    r->sound = ASND_NONE;
}

int action_visit(World *w, int hero, int tile, ActionResult *r)
{
    unsigned type;
    memset(r, 0, sizeof *r);
    if (hero < 0 || hero >= w->nheroes || tile < 0 || tile >= w->map.w * w->map.h)
        return 0;
    r->hero = (int16_t)hero;
    r->tile = tile;
    type = object_type(w, hero, tile);
    r->pend_type = (uint16_t)type;
    if (advmap_can_disembark(w, hero, tile)) { /* isHeroDisembarking: ActionToCoast */
        advmap_disembark(w, hero, tile, r);
        return 1;
    }
    if (type == OBJ_HERO || type == OBJ_CASTLE) { /* "not allowed to meet / visit the allied ..." */
        uint8_t hc = w->heroes[hero].color, oc = C_NONE;
        if (type == OBJ_HERO && w->hero_at[tile])
            oc = w->heroes[w->hero_at[tile] - 1].color;
        else if (type == OBJ_CASTLE) {
            int k = castle_find_entrance(w->castles, w->ncastles, OBJ_CASTLE, tile % w->map.w, tile / w->map.w);
            oc = k >= 0 ? w->castles[k].color : (uint8_t)C_NONE;
        }
        if (oc != hc && world_friends(w, hc, oc))
            return 0;
    }
    switch (type) {
    case OBJ_MONSTER: visit_monster(w, r, tile); break;
    case OBJ_CASTLE: visit_castle(w, r, tile); break;
    case OBJ_HERO: visit_hero(w, r, tile); break;
    case OBJ_WINDMILL:
    case OBJ_WATER_WHEEL:
    case OBJ_MAGIC_GARDEN:
    case OBJ_LEAN_TO: visit_object_resource(w, r, type, tile); break;
    case OBJ_WAGON: visit_wagon(w, r, type, tile); break;
    case OBJ_SKELETON: visit_skeleton(w, r, type, tile); break;
    case OBJ_BARREL:
    case OBJ_BOTTLE:
    case OBJ_CAMPFIRE:
    case OBJ_RESOURCE: visit_pickup(w, r, type, tile); break;
    case OBJ_SEA_CHEST:
    case OBJ_TREASURE_CHEST: visit_chest(w, r, type, tile); break;
    case OBJ_GENIE_LAMP: visit_genie(w, r, type, tile); break;
    case OBJ_FLOTSAM: visit_flotsam(w, r, type, tile); break;
    case OBJ_SHIPWRECK_SURVIVOR: visit_survivor(w, r, type, tile); break;
    case OBJ_ARTIFACT: visit_artifact(w, r, tile); break;
    case OBJ_SHRINE_FIRST_CIRCLE:
    case OBJ_SHRINE_SECOND_CIRCLE:
    case OBJ_SHRINE_THIRD_CIRCLE: visit_shrine(w, r, type, tile); break;
    case OBJ_WITCHS_HUT: visit_witchs_hut(w, r, type, tile); break;
    case OBJ_SIGN: msg(r, type, 0, action_object_name(OBJ_SIGN), action_sign_text(w, tile)); break;
    case OBJ_FOUNTAIN:
    case OBJ_FAERIE_RING:
    case OBJ_IDOL:
    case OBJ_MERMAID: visit_luck(w, r, type, tile); break;
    case OBJ_PYRAMID: visit_pyramid(w, r, type, tile); break;
    case OBJ_MAGIC_WELL: visit_magic_well(w, r, type, tile); break;
    case OBJ_TRADING_POST: r->event = AE_MARKETPLACE; break;
    case OBJ_FORT:
    case OBJ_MERCENARY_CAMP:
    case OBJ_WITCH_DOCTORS_HUT:
    case OBJ_STANDING_STONES: visit_primary(w, r, type, tile); break;
    case OBJ_OASIS:
    case OBJ_TEMPLE:
    case OBJ_WATERING_HOLE:
    case OBJ_BUOY: visit_morale(w, r, type, tile); break;
    case OBJ_SHIPWRECK:
    case OBJ_GRAVEYARD:
    case OBJ_DERELICT_SHIP: visit_grave(w, r, type, tile); break;
    case OBJ_GAZEBO: visit_gazebo(w, r, type, tile); break;
    case OBJ_OBSERVATION_TOWER:
        snd(msg(r, type, 0, action_object_name(type), "From the observation tower, you are able to see distant lands."), ASND_NONE,
            MUS_WATCHTOWER);
        r->event = AE_CLEAR_FOG;
        r->event_arg = tile;
        break;
    case OBJ_ALCHEMIST_LAB:
    case OBJ_MINE:
    case OBJ_SAWMILL:
    case OBJ_LIGHTHOUSE: visit_capture(w, r, type, tile); break;
    case OBJ_ABANDONED_MINE: visit_abandoned_mine(w, r, type, tile); break;
    case OBJ_WATCH_TOWER:
    case OBJ_EXCAVATION:
    case OBJ_CAVE:
    case OBJ_TREE_HOUSE:
    case OBJ_ARCHER_HOUSE:
    case OBJ_GOBLIN_HUT:
    case OBJ_DWARF_COTTAGE:
    case OBJ_HALFLING_HOLE:
    case OBJ_PEASANT_HUT: visit_dwelling_join(w, r, type, tile); break;
    case OBJ_RUINS:
    case OBJ_TREE_CITY:
    case OBJ_WAGON_CAMP:
    case OBJ_DESERT_TENT:
    case OBJ_WATER_ALTAR:
    case OBJ_AIR_ALTAR:
    case OBJ_FIRE_ALTAR:
    case OBJ_EARTH_ALTAR:
    case OBJ_BARROW_MOUNDS: visit_dwelling_recruit(w, r, type, tile); break;
    case OBJ_DRAGON_CITY:
    case OBJ_CITY_OF_DEAD:
    case OBJ_TROLL_BRIDGE: visit_dwelling_battle(w, r, type, tile); break;
    case OBJ_ARTESIAN_SPRING: visit_artesian(w, r, type, tile); break;
    case OBJ_XANADU: visit_xanadu(w, r, type, tile); break;
    case OBJ_HILL_FORT:
    case OBJ_FREEMANS_FOUNDRY: visit_upgrade(w, r, type, ""); break;
    case OBJ_OBELISK: visit_obelisk(w, r, type, tile); break;
    case OBJ_TREE_OF_KNOWLEDGE: visit_tree(w, r, type, tile); break;
    case OBJ_ORACLE:
        snd(msg(r, type, 0, action_object_name(type),
                "Nestled among the trees sits a blind seer. After you explain the intent of your journey, the seer activates his crystal ball, allowing you to see the strengths and weaknesses of your opponents."),
            ASND_NONE, MUS_WATERSPRING);
        r->event = AE_THIEVES_GUILD;
        break;
    case OBJ_STABLES: visit_stables(w, r, type, tile); break;
    case OBJ_ARENA: visit_arena(w, r, type, tile); break;
    case OBJ_BOAT:
        if (hero_on_boat(w, hero_of(w, r)))
            return 0;
        advmap_board(w, hero, tile, r);
        break;
    case OBJ_HUT_OF_MAGI: visit_hut_magi(w, r, type, tile); break;
    case OBJ_EYE_OF_MAGI: msg(r, type, 0, action_object_name(type), "This eye seems to be intently studying its surroundings."); break;
    case OBJ_MAGELLANS_MAPS: visit_magellan(w, r, type, tile); break;
    case OBJ_EVENT:
        if (!visit_event(w, r, tile))
            return 0;
        break;
    case OBJ_STONE_LITHS:
    case OBJ_WHIRLPOOL: visit_teleport(w, r, type, tile); break;
    case OBJ_DAEMON_CAVE: visit_daemon_cave(w, r, type, tile); break;
    case OBJ_SPHINX: visit_sphinx(w, r, type, tile); break;
    case OBJ_ALCHEMIST_TOWER: visit_alchemist(w, r, type); break;
    case OBJ_SIRENS: visit_sirens(w, r, type, tile); break;
    case OBJ_JAIL: visit_jail(w, r, type, tile); break;
    case OBJ_BARRIER: visit_barrier(w, r, type, tile); break;
    case OBJ_TRAVELLER_TENT: visit_tent(w, r, type, tile); break;
    default:
        return 0;
    }
    return 1;
}

int action_answer(World *w, ActionResult *r, int choice)
{
    unsigned pend = r->pend, type = r->pend_type, qkind = r->q.kind, qmon = r->q.monster;
    int tile = r->tile;
    TileMeta *t = tilestate_get(w, tile);
    Hero *h;
    const char *title = action_object_name(type);

    if (!pend || qkind == AQ_NONE)
        return 0;
    h = hero_of(w, r);
    clear_output(r);
    r->pend = P_NONE;
    switch (pend) {
    case P_CHEST:
        if (choice)
            add_gold(w, r, (int32_t)r->pend_a);
        else
            add_exp(w, r, r->pend_b);
        remove_pickup(w, r, tile, type);
        break;
    case P_ART_BUY: {
        int32_t f[RS_COUNT];
        if (!t)
            break;
        artifact_payment(t, f);
        if (!choice) {
            msg(r, OBJ_ARTIFACT, 6, title, "Insulted by your refusal of his generous offer, the leprechaun stamps his foot and ignores you.");
        } else if (kingdom_can_pay(kingdom_of(w, h), f)) {
            unsigned art = t->m0;
            pay(w, r, f);
            artifact_take(w, r, tile, art);
        } else {
            msg(r, OBJ_ARTIFACT, 5, title, "You try to pay the leprechaun, but realize that you can't afford it. The leprechaun stamps his foot and ignores you.");
        }
        break;
    }
    case P_ART_FIGHT:
        if (!choice || !t) {
            msg(r, OBJ_ARTIFACT, 9, title, "Discretion is the better part of valor, and you decide to avoid this fight for today.");
        } else {
            Army a;
            artifact_guards(w, tile, t->m2, &a);
            start_battle(r, P_ART_BATTLE, &a, tile);
        }
        break;
    case P_MON_FREE:
        if (choice) {
            if (t)
                army_add(&h->st.army, tilestate_monster(w, tile, OBJ_MONSTER), t->m0);
            r->hero_changed = 1;
            destroy_monster(w, r, tile);
        } else {
            msg(r, OBJ_MONSTER, 3, "", "Insulted by your refusal of their offer, the monsters attack!");
            monster_battle(w, r, tile);
        }
        break;
    case P_MON_MONEY:
        if (choice) {
            int32_t f[RS_COUNT] = { 0 };
            f[RS_GOLD] = (int32_t)r->pend_b;
            army_add(&h->st.army, tilestate_monster(w, tile, OBJ_MONSTER), r->pend_a);
            pay(w, r, f);
            r->hero_changed = 1;
            destroy_monster(w, r, tile);
        } else {
            msg(r, OBJ_MONSTER, 3, "", "Insulted by your refusal of their offer, the monsters attack!");
            monster_battle(w, r, tile);
        }
        break;
    case P_MON_FLEE:
        if (choice)
            monster_battle(w, r, tile);
        else
            destroy_monster(w, r, tile);
        break;
    case P_DWELL_JOIN:
        if (choice && t && t->m0) {
            unsigned mon = tilestate_monster(w, tile, type);
            if (!army_can_join(&h->st.army, mon)) {
                msg(r, type, 20, monster_info(mon)->name, "You are unable to recruit at this time, your ranks are full.");
            } else {
                army_add(&h->st.army, mon, t->m0);
                t->m0 = 0;
                r->hero_changed = 1;
            }
        }
        break;
    case P_DWELL_ASK:
    case P_DWELL_VICTORY:
        if (choice && t && t->m0)
            recruit_from_tile(w, r, type, tile, title, tilestate_monster(w, tile, type), t->m0, 0);
        if (pend == P_DWELL_VICTORY)
            visit_set(w, r->hero, tile, type, 1);
        break;
    case P_RECRUIT:
        if (choice > 0)
            finish_recruit(w, r, qmon, (uint32_t)choice);
        break;
    case P_DWELL_FIGHT:
        if (choice) {
            Army a;
            dwelling_guards(type, &a);
            start_battle(r, P_DWELL_BATTLE, &a, tile);
        }
        break;
    case P_GENIE:
        if (choice && t && t->m0)
            recruit_from_tile(w, r, type, tile, title, MON_GENIE, t->m0, 1);
        break;
    case P_ABANDONED:
        if (choice && t) {
            Army a;
            arrange(w, &a, MON_GHOST, t->m0, tile, 1);
            start_battle(r, P_ABANDONED_BATTLE, &a, tile);
        }
        break;
    case P_GRAVE:
        if (!choice)
            break;
        if (t && t->m1) {
            Army a;
            grave_guards(w, type, tile, t, &a);
            start_battle(r, P_GRAVE_BATTLE, &a, tile);
        } else {
            static const char *const nothing[3] = {
                "You spend several hours searching the graves and find nothing. Such a despicable act reduces your army's morale.",
                "You spend several hours sifting through the debris and find nothing. Such a despicable act reduces your army's morale.",
                "You spend several hours sifting through the debris and find nothing. Such a despicable act reduces your army's morale."
            };
            visit_set(w, r->hero, tile, type, 0);
            visit_set(w, r->hero, tile, type, 1);
            reward(snd(msg(r, type, 1, title, nothing[type == OBJ_GRAVEYARD ? 0 : type == OBJ_SHIPWRECK ? 1 : 2]), ASND_BADMORALE, MUS_UNUSED),
                   AR_MORALE, 0, -1, 0);
        }
        break;
    case P_PYRAMID:
        if (!choice)
            break;
        if (t && t->m0) {
            static const uint8_t m[5] = { MON_VAMPIRE_LORD, MON_ROYAL_MUMMY, MON_ROYAL_MUMMY, MON_ROYAL_MUMMY, MON_VAMPIRE_LORD };
            static const uint16_t c[5] = { 10, 10, 10, 10, 10 };
            Army a;
            army_set(&a, m, c);
            start_battle(r, P_PYRAMID_BATTLE, &a, tile);
        } else {
            ActMessage *mm = snd(msg(r, type, 4, title,
                                     "You come upon the pyramid of a great and ancient king.\nRoutine exploration reveals that the pyramid is completely empty."),
                                 ASND_BADLUCK, MUS_UNUSED);
            reward(mm, AR_LUCK, 0, -1, 0);
            reward(mm, AR_LUCK, 0, -1, 0);
            visit_set(w, r->hero, tile, type, 0);
            visit_set(w, r->hero, tile, type, 1);
        }
        break;
    case P_TREE:
        if (choice && t) {
            int32_t f[RS_COUNT] = { 0 };
            if (t->m0 >= 1 && t->m0 <= RS_COUNT)
                f[t->m0 - 1] = (int32_t)t->m1;
            pay(w, r, f);
            visit_set(w, r->hero, tile, type, 0);
            add_exp(w, r, r->pend_b);
        }
        break;
    case P_ARENA:
        primary_up(&h->st, choice == PS_DEFENSE ? PS_DEFENSE : choice == PS_POWER ? PS_POWER : PS_ATTACK);
        r->hero_changed = 1;
        break;
    case P_MAGELLAN:
        if (choice) { /* World::ActionForMagellanMaps: the caller's fog for the water */
            int32_t f[RS_COUNT] = { 0 };
            f[RS_GOLD] = MAGELLAN_GOLD;
            pay(w, r, f);
            visit_set_allies(w, r->hero, tile, type);
            r->event = AE_MAGELLAN;
        }
        break;
    case P_DAEMON:
        if (!choice || !t)
            break; /* Outcome::Ignore */
        if (!t->m2) { /* nothing valuable left */
            snd(msg(r, type, 1, title, "Except for evidence of a terrible battle, the cave is empty."), ASND_NONE, MUS_DEMONCAVE);
            visit_set(w, r->hero, tile, type, 1);
            break;
        }
        snd(ask(r, AQ_YES_NO, P_DAEMON_SERVANTS, type, 2, title,
                "You find a powerful and grotesque Demon in the cave. \"Today,\" it rasps, \"you will fight and surely die. But I will give you a choice of deaths. You may fight me, or you may fight my servants. Do you prefer to fight my servants?\""),
            ASND_NONE, MUS_DEMONCAVE);
        break;
    case P_DAEMON_SERVANTS:
        if (!t)
            break;
        if (choice) { /* Army( tile ): 4 x 2 Earth Elementals */
            static const uint8_t m[5] = { MON_EARTH_ELEMENT, MON_EARTH_ELEMENT, MON_EARTH_ELEMENT, MON_EARTH_ELEMENT, 0 };
            static const uint16_t c[5] = { 2, 2, 2, 2, 0 };
            Army a;
            army_set(&a, m, c);
            visit_set(w, r->hero, tile, type, 1); /* now: a hero who loses is gone (his kingdom knows it all the same) */
            start_battle(r, P_DAEMON_BATTLE, &a, tile);
        } else {
            daemon_bonus(w, r, type, tile, t);
        }
        break;
    case P_DAEMON_PAY:
        if (choice && t) {
            int32_t f[RS_COUNT] = { 0 };
            f[RS_GOLD] = (int32_t)t->m1;
            pay(w, r, f);
        } else {
            hero_dies(r);
        }
        daemon_done(w, r, tile, type);
        break;
    case P_SPHINX:
        if (choice && t && t->m0) {
            unsigned size;
            const uint8_t *b = tilestate_block(w, tile, &size);
            char text[ACT_TEXT];
            if (!b || size < SPHINX_BLOCK_MIN)
                break;
            scopy(text, sizeof text, "The Sphinx asks you the following riddle:\n\n'");
            if (memchr(b + SPHINX_RIDDLE, 0, size - SPHINX_RIDDLE))
                sappend(text, sizeof text, (const char *)b + SPHINX_RIDDLE);
            sappend(text, sizeof text, "'\n\nYour answer?");
            snd(ask(r, AQ_TEXT, P_SPHINX_ANSWER, type, 2, title, text), ASND_NONE, MUS_ARABIAN);
        }
        break;
    case P_ALCHEMIST:
        if (choice) {
            int32_t f[RS_COUNT] = { 0 };
            f[RS_GOLD] = ALCHEMIST_GOLD;
            if (kingdom_can_pay(kingdom_of(w, h), f)) {
                int i;
                pay(w, r, f);
                for (i = 0; i < HERO_ARTIFACTS; i++)
                    if (cursed(h->st.artifacts[i]))
                        h->st.artifacts[i] = ART_UNKNOWN;
                r->hero_changed = 1;
                snd(msg(r, type, 2, title,
                        r->pend_a == 1 ? "After you consent to pay the requested amount of gold, the alchemist grabs the cursed artifact and throws it into his magical cauldron."
                                       : "After you consent to pay the requested amount of gold, the alchemist grabs all cursed artifacts and throws them into his magical cauldron."),
                    ASND_GOODLUCK, MUS_UNUSED);
            } else {
                msg(r, type, 3, title, "You hear a voice from behind the locked door, \"You don't have enough gold to pay for my services.\"");
            }
        }
        break;
    default:
        break;
    }
    return 1;
}

int action_answer_text(World *w, ActionResult *r, const char *text)
{
    unsigned type = r->pend_type, size;
    int tile = r->tile;
    TileMeta *t = tilestate_get(w, tile);
    const uint8_t *b = tilestate_block(w, tile, &size);
    const char *title = action_object_name(type);

    if (r->pend != P_SPHINX_ANSWER || r->q.kind != AQ_TEXT)
        return 0;
    clear_output(r);
    r->pend = P_NONE;
    if (!t || !t->m0 || !b || size < SPHINX_BLOCK_MIN)
        return 1;
    if (!sphinx_correct(b, text ? text : "")) {
        snd(msg(r, type, 3, title,
                "\"You guessed incorrectly,\" the Sphinx says, smiling. The Sphinx swipes at you with a paw, knocking you to the ground. Another blow makes the world go black, and you know no more."),
            ASND_NONE, MUS_ARABIAN);
        hero_dies(r);
    } else {
        ActMessage *m = snd(msg(r, type, 4, title,
                                "Looking somewhat disappointed, the Sphinx sighs. \"You've answered my riddle so here's your reward. Now begone.\""),
                            ASND_NONE, MUS_ARABIAN);
        int32_t f[RS_COUNT];
        unsigned art = (b[29] | (unsigned)b[30] << 8) + 1u;
        int rs;
        for (rs = 0; rs < RS_COUNT; rs++)
            f[rs] = (int32_t)((uint32_t)b[1 + 4 * rs] | (uint32_t)b[2 + 4 * rs] << 8 | (uint32_t)b[3 + 4 * rs] << 16 |
                              (uint32_t)b[4 + 4 * rs] << 24);
        reward_funds(m, f);
        add_funds(w, r, f);
        if (artifact_is_valid(art)) {
            reward(m, AR_ARTIFACT, art, 0, 0);
            pickup_artifact(w, r, art);
        }
        t->m0 = 0; /* MapSphinx::reset */
        visit_set(w, r->hero, tile, type, 1);
    }
    return 1;
}

int action_battle_done(World *w, ActionResult *r, int won, const Army *left)
{
    unsigned pend = r->pend, type = r->pend_type;
    int tile = r->tile, other = r->battle.enemy_hero, castle = r->battle.castle;
    TileMeta *t = tilestate_get(w, tile);
    Hero *h;
    const char *title = action_object_name(type);
    char text[ACT_TEXT];

    if (!pend || !r->battle.active)
        return 0;
    h = hero_of(w, r);
    clear_output(r);
    r->pend = P_NONE;
    visit_after_battle(w, r->hero); /* Heroes::ActionAfterBattle */
    r->hero_changed = 1;
    if (!won || other >= 0)
        r->sound = ASND_KILLFADE; /* BattleLose: the attacker lost, or the defending hero did (fades) */
    switch (pend) {
    case P_MON_BATTLE:
        if (won) {
            destroy_monster(w, r, tile);
        } else {
            uint32_t n = army_total(left);
            if (n > 0 && t) {
                t->m0 = n;
                if (t->m2 == JOIN_FREE)
                    t->m2 = JOIN_MONEY;
            } else {
                destroy_monster(w, r, tile);
            }
        }
        break;
    case P_ART_BATTLE:
        if (won && t) {
            unsigned art = t->m0;
            scopy(text, sizeof text, "Victorious, you take your prize, the %{art}.");
            subst(text, sizeof text, "%{art}", art_name(art));
            reward(snd(msg(r, OBJ_ARTIFACT, 8, action_object_name(OBJ_ARTIFACT), text), ASND_TREASURE, MUS_UNUSED), AR_ARTIFACT, art, 0, 0);
            artifact_take(w, r, tile, art);
        }
        break;
    case P_DWELL_BATTLE:
        if (won) {
            action_capture(w, tile, TS_COLOR_UNUSED, r); /* grey: anyone may recruit without a fight */
            if (t && t->m0)
                ask(r, AQ_YES_NO, P_DWELL_VICTORY, type, 3, title, battle_dwelling_text(type, 3));
            else
                visit_set(w, r->hero, tile, type, 1);
        }
        break;
    case P_ABANDONED_BATTLE:
        if (won) {
            restore_abandoned_mine(w, r, tile);
            if (world_index(w, h->x, h->y) == tile)
                h->under = OBJ_MINE; /* setObjectTypeUnderHero */
            action_capture(w, tile, h->color, r);
            msg(r, OBJ_ABANDONED_MINE, 1, action_object_name(OBJ_ABANDONED_MINE), "You beat the Ghosts and are able to restore the mine to production.");
        }
        break;
    case P_GRAVE_BATTLE:
        if (won && t) {
            static const char *const wins[3] = { "Upon defeating the Zombies you search the graves and find something!",
                                                 "Upon defeating the Ghosts you sift through the debris and find something!",
                                                 "Upon defeating the Skeletons you sift through the debris and find something!" };
            const char *win = wins[type == OBJ_GRAVEYARD ? 0 : type == OBJ_SHIPWRECK ? 1 : 2];
            uint32_t gold = t->m1;
            unsigned art = type != OBJ_DERELICT_SHIP ? t->m0 : 0;
            ActMessage *m;
            if (art && bag_full(h)) {
                gold = gold_instead_artifact(type);
                m = msg(r, type, 2, title, win);
            } else {
                m = msg(r, type, 2, title, win);
                if (art) {
                    reward(m, AR_ARTIFACT, art, 0, 0);
                    pickup_artifact(w, r, art);
                }
            }
            reward(m, AR_RESOURCE, RS_GOLD, (int32_t)gold, 0);
            add_gold(w, r, (int32_t)gold);
            tilemeta_reset(t);
            visit_set(w, r->hero, tile, type, 1);
        }
        break;
    case P_PYRAMID_BATTLE:
        if (won && t) {
            unsigned sp = t->m0, variant = 1;
            ActMessage *m;
            scopy(text, sizeof text, "Upon defeating the monsters, you decipher an ancient glyph on the wall, telling the secret of the spell - '");
            sappend(text, sizeof text, spell_name(sp));
            sappend(text, sizeof text, "'.");
            if (!herostats_has_spell_book(&h->st)) {
                sappend(text, sizeof text, "\nUnfortunately, you have no Magic Book to record the spell with.");
                variant = 2;
            } else if (herostats_skill_level(&h->st, SK_WISDOM) < SKL_EXPERT) {
                sappend(text, sizeof text, "\nUnfortunately, you do not have the wisdom to understand the spell, and you are unable to learn it.");
                variant = 3;
            }
            m = msg(r, type, variant, title, text);
            if (variant == 1) {
                reward(m, AR_SPELL, sp, 0, 0);
                add_spell(&h->st, sp);
            }
            tilemeta_reset(t);
            visit_set(w, r->hero, tile, type, 1);
        }
        break;
    case P_MINE_BATTLE:
        if (won) {
            capture_object(w, r, type, tile);
        } else {
            uint32_t n = army_total(left);
            const AdvGuard *g = advmap_guard(w, tile);
            if (n && g)
                advmap_set_guard(w, tile, g->spell, n);
            else
                advmap_clear_guard(w, tile); /* all the guards fell: the protection goes */
        }
        break;
    case P_CASTLE_BATTLE:
        if (won && castle >= 0) /* captureCastle */
            action_capture(w, world_index(w, w->castles[castle].x, w->castles[castle].y), h->color, r);
        break;
    case P_DAEMON_BATTLE:
        if (won) { /* the cache: always 2500 gold */
            reward(msg(r, type, 8, title, "Upon defeating the daemon's servants, you find a hidden cache with 2500 gold."), AR_RESOURCE, RS_GOLD, 2500, 0);
            add_gold(w, r, 2500);
        }
        tilemeta_reset(t);
        break;
    case P_HERO_BATTLE:
    default:
        break;
    }
    (void)other;
    return 1;
}

/* ---- queries ---- */

int action_stay_in_front(const World *w, int hero, int tile)
{
    const Hero *h = &w->heroes[hero];
    unsigned type = w->types[tile];
    if (type == OBJ_CASTLE) {
        int c = castle_find_entrance(w->castles, w->ncastles, type, tile % w->map.w, tile / w->map.w), guest;
        if (c < 0)
            return 0;
        if (w->castles[c].color == h->color)
            return 0;
        guest = castle_hero(w, &w->castles[c]);
        return guest >= 0 ? !army_is_empty(&w->heroes[guest].st.army) : !army_is_empty(&w->castles[c].army);
    }
    if (advmap_can_disembark(w, hero, tile))
        return 1;
    return obj_need_stay_front(type);
}

static int luck_effect(unsigned type) /* GameStatic::getObjectLuckEffect */
{
    switch (type) {
    case OBJ_FAERIE_RING: case OBJ_FOUNTAIN: case OBJ_IDOL: case OBJ_MERMAID: return 1;
    case OBJ_BLACK_CAT: case OBJ_PYRAMID: return -2;
    default: return 0;
    }
}

static int morale_effect(unsigned type) /* GameStatic::getObjectMoraleEffect */
{
    switch (type) {
    case OBJ_BUOY: case OBJ_OASIS: case OBJ_WATERING_HOLE: return 1;
    case OBJ_TEMPLE: return 2;
    case OBJ_BLACK_CAT: return 3;
    case OBJ_DERELICT_SHIP: case OBJ_GRAVEYARD: case OBJ_SHIPWRECK: return -1;
    default: return 0;
    }
}

/* Sum of effect(type) over the distinct object types the hero visited. */
static int visited_effect(const World *w, int hero, int (*effect)(unsigned))
{
    TileState *s = tilestate_of(w);
    const VisitList *l;
    int i, j, sum = 0;
    if (!s || hero < 0 || hero >= w->nheroes || w->heroes[hero].st.id >= HERO_COUNT)
        return 0;
    l = &s->hero_visits[w->heroes[hero].st.id];
    for (i = 0; i < l->n; i++) {
        for (j = 0; j < i && l->v[j].type != l->v[i].type; j++)
            ;
        if (j == i)
            sum += effect(l->v[i].type);
    }
    return sum;
}

int action_luck_bonus(const World *w, int hero)
{
    return visited_effect(w, hero, luck_effect);
}

int action_morale_bonus(const World *w, int hero)
{
    return visited_effect(w, hero, morale_effect);
}

/* visited_effect's terms one by one: the distinct object types with an effect. */
static int visited_terms(const World *w, int hero, int (*effect)(unsigned), unsigned *types, int *effects, int max)
{
    TileState *s = tilestate_of(w);
    const VisitList *l;
    int i, j, n = 0;
    if (!s || hero < 0 || hero >= w->nheroes || w->heroes[hero].st.id >= HERO_COUNT)
        return 0;
    l = &s->hero_visits[w->heroes[hero].st.id];
    for (i = 0; i < l->n && n < max; i++) {
        for (j = 0; j < i && l->v[j].type != l->v[i].type; j++)
            ;
        if (j == i && effect(l->v[i].type)) {
            types[n] = l->v[i].type;
            effects[n++] = effect(l->v[i].type);
        }
    }
    return n;
}

int action_luck_terms(const World *w, int hero, unsigned *types, int *effects, int max)
{
    return visited_terms(w, hero, luck_effect, types, effects, max);
}

int action_morale_terms(const World *w, int hero, unsigned *types, int *effects, int max)
{
    return visited_terms(w, hero, morale_effect, types, effects, max);
}

void action_new_day(World *w)
{
    tilestate_new_day(w);
}

void action_new_week(World *w)
{
    int i;
    tilestate_new_week(w, date_week_count(w->day));
    for (i = 0; i < w->nheroes; i++)
        w->heroes[i].st.visited_stables = 0;
}
