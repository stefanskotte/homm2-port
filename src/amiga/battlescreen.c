/* The battle screen (see battlescreen.h). Interaction ported from fheroes2 (GPL-2.0-or-later):
 * battle/battle_interface.cpp (HumanBattleTurn, GetBattleCursor, RedrawActionAttackPart2's
 * damage text, RedrawActionMorale / Luck / SkipStatus, ProcessingHeroDialogResult) and
 * battle/battle_dialogs.cpp (GetSummaryParams, DialogBattleSummary's casualties); the sounds as
 * battle_interface.cpp plays them, from monster/monster_info.cpp's monsterSounds and
 * agg/m82.cpp's M82::FromSpell. */
#include "battlescreen.h"

#include <devices/inputevent.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <stdarg.h>
#include <string.h>

#include "../game/monster.h"
#include "assets.h"
#include "audio.h"
#include "battlegfx.h"
#include "bscreen_int.h"
#include "dialog.h"
#include "display.h"
#include "pointer.h"

/* battlegfx.c's allocations (keep in step with bgfx_open) */
#define SCREEN_BYTES (704UL * 480 + 16)
#define NEED_CHIP BGFX_CHIP_BYTES

#define FRAME_MS 40      /* 25 fps: two vertical blanks per frame */
#define MAX_WAIT 1500    /* frames: give up waiting for an animation */
#define QUEUE 32

/* raw key codes */
#define K_Q 0x10
#define K_R 0x13
#define K_O 0x18
#define K_A 0x20
#define K_S 0x21
#define K_C 0x33
#define K_SPACE 0x40
#define K_ENTER 0x43
#define K_RETURN 0x44
#define K_ESC 0x45

BattleScreenCtx *bs_ctx;
Battle *bs_bt;
#define ctx bs_ctx
#define bt bs_bt
static BattleEvents events; /* 3 KB: not on the stack */
static BattleOpts def_opts, *opts; /* ctx->opts, or the defaults */

/* what bgfx shows of each unit */
BsVis bs_vis[BATTLE_MAX_UNITS];
int bs_nvis;
BgfxSiege bs_vsiege;

static void siege_from_rules(void)
{
    int k;
    memset(&bs_vsiege, 0, sizeof bs_vsiege);
    for (k = 0; k < BS_COUNT && k < BGFX_SIEGE_PARTS; k++)
        bs_vsiege.cond[k] = bt->siege.cond[k];
    for (k = 0; k < 3; k++)
        bs_vsiege.tower[k] = bt->siege.tower[k];
    bs_vsiege.bridge = bt->siege.bridge;
    bgfx_siege(&bs_vsiege);
}

void bs_siege_destroyed(int part)
{
    if (part > 0 && part < BGFX_SIEGE_PARTS && part != BS_TOWER1 && part != BS_TOWER2 && part != BS_TOP_BRIDGE_TOWER &&
        part != BS_BOTTOM_BRIDGE_TOWER)
        bs_vsiege.cond[part] = 0;
    if (part == BS_TOWER1 && bs_vsiege.tower[BT_LEFT])
        bs_vsiege.tower[BT_LEFT] = BTS_DESTROYED;
    else if (part == BS_TOWER2 && bs_vsiege.tower[BT_RIGHT])
        bs_vsiege.tower[BT_RIGHT] = BTS_DESTROYED;
    else if (part == BS_CENTRAL_TOWER)
        bs_vsiege.tower[BT_CENTER] = BTS_DESTROYED;
    else if (part == BS_BRIDGE)
        bs_vsiege.bridge = BRIDGE_DESTROYED;
    bgfx_siege(&bs_vsiege);
}
#define vis bs_vis
#define nvis bs_nvis

/* input */
static BsInput queue[QUEUE];
static int q_head, q_tail;
static WORD mx = 320, my = 240;
static BOOL lmb, rmb;
static BOOL auto_mode, quick;
static int phase;

static UWORD *blank_mem;

static char top_text[96], bottom_text[96];

/* ---------------------------------------------------------------- texts */

static void lower_into(char *d, const char *s, int n)
{
    int i;
    for (i = 0; s[i] && i < n - 1; i++)
        d[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    d[i] = 0;
}

/* Troop::GetName / Monster::GetPluralName, lower case as StringReplaceWithLowercase */
#define mname bs_mname
const char *bs_mname(int unit, ULONG count)
{
    static char buf[4][32];
    static int k;
    char *s = buf[k++ & 3];
    const MonsterInfo *m = monster_info(bt->u[unit].monster);
    lower_into(s, count == 1 ? m->name : m->plural, 32);
    return s;
}

static const char *mname_plural(int unit)
{
    static char buf[2][32];
    static int k;
    char *s = buf[k++ & 1];
    lower_into(s, monster_info(bt->u[unit].monster)->plural, 32);
    return s;
}

/* a small sprintf for %s, %ld (ULONG/LONG); the first letter in upper case */
#define fmt bs_fmt
void bs_fmt(char *out, int n, const char *f, ...)
{
    va_list ap;
    int o = 0;
    va_start(ap, f);
    while (*f && o < n - 1) {
        if (f[0] == '%' && f[1] == 's') {
            const char *s = (const char *)va_arg(ap, ULONG);
            while (*s && o < n - 1)
                out[o++] = *s++;
            f += 2;
        } else if (f[0] == '%' && f[1] == 'l' && f[2] == 'd') {
            char num[12];
            int k = 0;
            LONG v = (LONG)va_arg(ap, ULONG);
            ULONG u = v < 0 ? (ULONG)-v : (ULONG)v;
            do
                num[k++] = (char)('0' + u % 10);
            while ((u /= 10) && k < 11);
            if (v < 0 && o < n - 1)
                out[o++] = '-';
            while (k && o < n - 1)
                out[o++] = num[--k];
            f += 3;
        } else
            out[o++] = *f++;
    }
    va_end(ap);
    out[o] = 0;
    if (out[0] >= 'a' && out[0] <= 'z')
        out[0] = (char)(out[0] - 32);
}

/* Interface::setStatus(msg, true): the upper line; clears the lower one. */
#define status_top bs_status_top
#define status_bottom bs_status_bottom
void bs_status_top(const char *s)
{
    strncpy(top_text, s, sizeof top_text - 1);
    top_text[sizeof top_text - 1] = 0;
    bgfx_status(top_text, "");
}

void bs_status_bottom(const char *s)
{
    if (!strcmp(s, bottom_text))
        return;
    strncpy(bottom_text, s, sizeof bottom_text - 1);
    bottom_text[sizeof bottom_text - 1] = 0;
    bgfx_status(NULL, bottom_text);
}

/* ---------------------------------------------------------------- sounds */

/* fheroes2 monsterSounds by MON_* (the same ids): melee attack, death, movement, wince,
 * ranged attack, takeoff, landing, explosion. */
enum { SND_ATTK, SND_KILL, SND_MOVE, SND_WNCE, SND_SHOT, SND_TKOF, SND_LAND, SND_EXPL };
static const short mon_snd[MON_COUNT][8] = {
    { M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Unknown Monster */
    { M82_PSNTATTK, M82_PSNTKILL, M82_PSNTMOVE, M82_PSNTWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Peasant */
    { M82_ARCHATTK, M82_ARCHKILL, M82_ARCHMOVE, M82_ARCHWNCE, M82_ARCHSHOT, M82_NONE, M82_NONE, M82_NONE }, /* Archer */
    { M82_ARCHATTK, M82_ARCHKILL, M82_ARCHMOVE, M82_ARCHWNCE, M82_ARCHSHOT, M82_NONE, M82_NONE, M82_NONE }, /* Ranger */
    { M82_PIKEATTK, M82_PIKEKILL, M82_PIKEMOVE, M82_PIKEWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Pikeman */
    { M82_PIKEATTK, M82_PIKEKILL, M82_PIKEMOVE, M82_PIKEWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Veteran Pikeman */
    { M82_SWDMATTK, M82_SWDMKILL, M82_SWDMMOVE, M82_SWDMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Swordsman */
    { M82_SWDMATTK, M82_SWDMKILL, M82_SWDMMOVE, M82_SWDMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Master Swordsman */
    { M82_CAVLATTK, M82_CAVLKILL, M82_CAVLMOVE, M82_CAVLWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Cavalry */
    { M82_CAVLATTK, M82_CAVLKILL, M82_CAVLMOVE, M82_CAVLWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Champion */
    { M82_PLDNATTK, M82_PLDNKILL, M82_PLDNMOVE, M82_PLDNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Paladin */
    { M82_PLDNATTK, M82_PLDNKILL, M82_PLDNMOVE, M82_PLDNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Crusader */
    { M82_GBLNATTK, M82_GBLNKILL, M82_GBLNMOVE, M82_GBLNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Goblin */
    { M82_ORC_ATTK, M82_ORC_KILL, M82_ORC_MOVE, M82_ORC_WNCE, M82_ORC_SHOT, M82_NONE, M82_NONE, M82_NONE }, /* Orc */
    { M82_ORC_ATTK, M82_ORC_KILL, M82_ORC_MOVE, M82_ORC_WNCE, M82_ORC_SHOT, M82_NONE, M82_NONE, M82_NONE }, /* Orc Chief */
    { M82_WOLFATTK, M82_WOLFKILL, M82_WOLFMOVE, M82_WOLFWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Wolf */
    { M82_OGREATTK, M82_OGREKILL, M82_OGREMOVE, M82_OGREWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Ogre */
    { M82_OGREATTK, M82_OGREKILL, M82_OGREMOVE, M82_OGREWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Ogre Lord */
    { M82_TRLLATTK, M82_TRLLKILL, M82_TRLLMOVE, M82_TRLLWNCE, M82_TRLLSHOT, M82_NONE, M82_NONE, M82_NONE }, /* Troll */
    { M82_TRLLATTK, M82_TRLLKILL, M82_TRLLMOVE, M82_TRLLWNCE, M82_TRLLSHOT, M82_NONE, M82_NONE, M82_NONE }, /* War Troll */
    { M82_CYCLATTK, M82_CYCLKILL, M82_CYCLMOVE, M82_CYCLWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Cyclops */
    { M82_SPRTATTK, M82_SPRTKILL, M82_SPRTMOVE, M82_SPRTWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Sprite */
    { M82_DWRFATTK, M82_DWRFKILL, M82_DWRFMOVE, M82_DWRFWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Dwarf */
    { M82_DWRFATTK, M82_DWRFKILL, M82_DWRFMOVE, M82_DWRFWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Battle Dwarf */
    { M82_ELF_ATTK, M82_ELF_KILL, M82_ELF_MOVE, M82_ELF_WNCE, M82_ELF_SHOT, M82_NONE, M82_NONE, M82_NONE }, /* Elf */
    { M82_ELF_ATTK, M82_ELF_KILL, M82_ELF_MOVE, M82_ELF_WNCE, M82_ELF_SHOT, M82_NONE, M82_NONE, M82_NONE }, /* Grand Elf */
    { M82_DRUIATTK, M82_DRUIKILL, M82_DRUIMOVE, M82_DRUIWNCE, M82_DRUISHOT, M82_NONE, M82_NONE, M82_NONE }, /* Druid */
    { M82_DRUIATTK, M82_DRUIKILL, M82_DRUIMOVE, M82_DRUIWNCE, M82_DRUISHOT, M82_NONE, M82_NONE, M82_NONE }, /* Greater Druid */
    { M82_UNICATTK, M82_UNICKILL, M82_UNICMOVE, M82_UNICWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Unicorn */
    { M82_PHOEATTK, M82_PHOEKILL, M82_PHOEMOVE, M82_PHOEWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Phoenix */
    { M82_CNTRATTK, M82_CNTRKILL, M82_CNTRMOVE, M82_CNTRWNCE, M82_CNTRSHOT, M82_NONE, M82_NONE, M82_NONE }, /* Centaur */
    { M82_GARGATTK, M82_GARGKILL, M82_GARGMOVE, M82_GARGWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Gargoyle */
    { M82_GRIFATTK, M82_GRIFKILL, M82_GRIFMOVE, M82_GRIFWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Griffin */
    { M82_MINOATTK, M82_MINOKILL, M82_MINOMOVE, M82_MINOWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Minotaur */
    { M82_MINOATTK, M82_MINOKILL, M82_MINOMOVE, M82_MINOWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Minotaur King */
    { M82_HYDRATTK, M82_HYDRKILL, M82_HYDRMOVE, M82_HYDRWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Hydra */
    { M82_DRGNATTK, M82_DRGNKILL, M82_DRGNMOVE, M82_DRGNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Green Dragon */
    { M82_DRGNATTK, M82_DRGNKILL, M82_DRGNMOVE, M82_DRGNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Red Dragon */
    { M82_DRGNATTK, M82_DRGNKILL, M82_DRGNMOVE, M82_DRGNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Black Dragon */
    { M82_HALFATTK, M82_HALFKILL, M82_HALFMOVE, M82_HALFWNCE, M82_HALFSHOT, M82_NONE, M82_NONE, M82_NONE }, /* Halfling */
    { M82_BOARATTK, M82_BOARKILL, M82_BOARMOVE, M82_BOARWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Boar */
    { M82_GOLMATTK, M82_GOLMKILL, M82_GOLMMOVE, M82_GOLMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Iron Golem */
    { M82_GOLMATTK, M82_GOLMKILL, M82_GOLMMOVE, M82_GOLMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Steel Golem */
    { M82_ROC_ATTK, M82_ROC_KILL, M82_ROC_MOVE, M82_ROC_WNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Roc */
    { M82_MAGEATTK, M82_MAGEKILL, M82_MAGEMOVE, M82_MAGEWNCE, M82_MAGESHOT, M82_NONE, M82_NONE, M82_NONE }, /* Mage */
    { M82_MAGEATTK, M82_MAGEKILL, M82_MAGEMOVE, M82_MAGEWNCE, M82_MAGESHOT, M82_NONE, M82_NONE, M82_NONE }, /* Archmage */
    { M82_TITNATTK, M82_TITNKILL, M82_TITNMOVE, M82_TITNWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Giant */
    { M82_TITNATTK, M82_TITNKILL, M82_TITNMOVE, M82_TITNWNCE, M82_TITNSHOT, M82_NONE, M82_NONE, M82_NONE }, /* Titan */
    { M82_SKELATTK, M82_SKELKILL, M82_SKELMOVE, M82_SKELWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Skeleton */
    { M82_ZOMBATTK, M82_ZOMBKILL, M82_ZOMBMOVE, M82_ZOMBWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Zombie */
    { M82_ZOMBATTK, M82_ZOMBKILL, M82_ZOMBMOVE, M82_ZOMBWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Mutant Zombie */
    { M82_MUMYATTK, M82_MUMYKILL, M82_MUMYMOVE, M82_MUMYWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Mummy */
    { M82_MUMYATTK, M82_MUMYKILL, M82_MUMYMOVE, M82_MUMYWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Royal Mummy */
    { M82_VAMPATTK, M82_VAMPKILL, M82_VAMPMOVE, M82_VAMPWNCE, M82_NONE, M82_VAMPEXT1, M82_VAMPEXT2, M82_NONE }, /* Vampire */
    { M82_VAMPATTK, M82_VAMPKILL, M82_VAMPMOVE, M82_VAMPWNCE, M82_NONE, M82_VAMPEXT1, M82_VAMPEXT2, M82_NONE }, /* Vampire Lord */
    { M82_LICHATTK, M82_LICHKILL, M82_LICHMOVE, M82_LICHWNCE, M82_LICHSHOT, M82_NONE, M82_NONE, M82_LICHEXPL }, /* Lich */
    { M82_LICHATTK, M82_LICHKILL, M82_LICHMOVE, M82_LICHWNCE, M82_LICHSHOT, M82_NONE, M82_NONE, M82_LICHEXPL }, /* Power Lich */
    { M82_BONEATTK, M82_BONEKILL, M82_BONEMOVE, M82_BONEWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Bone Dragon */
    { M82_ROGUATTK, M82_ROGUKILL, M82_ROGUMOVE, M82_ROGUWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Rogue */
    { M82_NMADATTK, M82_NMADKILL, M82_NMADMOVE, M82_NMADWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Nomad */
    { M82_GHSTATTK, M82_GHSTKILL, M82_GHSTMOVE, M82_GHSTWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Ghost */
    { M82_GENIATTK, M82_GENIKILL, M82_GENIMOVE, M82_GENIWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Genie */
    { M82_MEDSATTK, M82_MEDSKILL, M82_MEDSMOVE, M82_MEDSWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Medusa */
    { M82_EELMATTK, M82_EELMKILL, M82_EELMMOVE, M82_EELMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Earth Elemental */
    { M82_AELMATTK, M82_AELMKILL, M82_AELMMOVE, M82_AELMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Air Elemental */
    { M82_FELMATTK, M82_FELMKILL, M82_FELMMOVE, M82_FELMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Fire Elemental */
    { M82_WELMATTK, M82_WELMKILL, M82_WELMMOVE, M82_WELMWNCE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Water Elemental */
    { M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Random Monster */
    { M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Random Monster 1 */
    { M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Random Monster 2 */
    { M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Random Monster 3 */
    { M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE, M82_NONE }, /* Random Monster 4 */
};

#define mon_sound bs_mon_sound
int bs_mon_sound(int unit, int kind)
{
    unsigned m = unit >= 0 && unit < bt->nunits ? bt->u[unit].monster : 0;
    return m < MON_COUNT ? mon_snd[m][kind] : M82_NONE;
}

/* M82::FromSpell */
#define spell_sound bs_spell_sound
int bs_spell_sound(int spell)
{
    switch (spell) {
    case SPELL_FIREBALL: case SPELL_FIREBLAST: return M82_FIREBALL;
    case SPELL_LIGHTNINGBOLT: return M82_LIGHTBLT;
    case SPELL_CHAINLIGHTNING: return M82_CHAINLTE;
    case SPELL_TELEPORT: return M82_TELEIN;
    case SPELL_CURE: return M82_CURE;
    case SPELL_MASSCURE: return M82_MASSCURE;
    case SPELL_RESURRECT: case SPELL_ANIMATEDEAD: return M82_RESURECT;
    case SPELL_RESURRECTTRUE: return M82_RESURTRU;
    case SPELL_HASTE: return M82_HASTE;
    case SPELL_MASSHASTE: return M82_MASSHAST;
    case SPELL_SLOW: return M82_SLOW;
    case SPELL_MASSSLOW: return M82_MASSSLOW;
    case SPELL_BLIND: return M82_BLIND;
    case SPELL_BLESS: return M82_BLESS;
    case SPELL_MASSBLESS: return M82_MASSBLES;
    case SPELL_STONESKIN: return M82_STONSKIN;
    case SPELL_STEELSKIN: return M82_STELSKIN;
    case SPELL_CURSE: return M82_CURSE;
    case SPELL_MASSCURSE: return M82_MASSCURS;
    case SPELL_ANTIMAGIC: return M82_ANTIMAGK;
    case SPELL_DISPEL: case SPELL_MASSDISPEL: return M82_DIPMAGK;
    case SPELL_ARROW: return M82_MAGCAROW;
    case SPELL_BERSERKER: return M82_BERZERK;
    case SPELL_ARMAGEDDON: return M82_ARMGEDN;
    case SPELL_ELEMENTALSTORM: return M82_STORM;
    case SPELL_METEORSHOWER: return M82_METEOR;
    case SPELL_PARALYZE: case SPELL_PETRIFY: return M82_PARALIZE;
    case SPELL_HYPNOTIZE: return M82_HYPNOTIZ;
    case SPELL_COLDRAY: return M82_COLDRAY;
    case SPELL_COLDRING: return M82_COLDRING;
    case SPELL_DISRUPTINGRAY: return M82_DISRUPTR;
    case SPELL_DEATHRIPPLE: case SPELL_DEATHWAVE: return M82_MNRDEATH;
    case SPELL_DRAGONSLAYER: return M82_DRGNSLAY;
    case SPELL_BLOODLUST: return M82_BLOODLUS;
    case SPELL_MIRRORIMAGE: return M82_MIRRORIM;
    case SPELL_SHIELD: return M82_SHIELD;
    case SPELL_MASSSHIELD: return M82_MASSSHIE;
    case SPELL_SUMMONEELEMENT: case SPELL_SUMMONAELEMENT: case SPELL_SUMMONFELEMENT: case SPELL_SUMMONWELEMENT:
        return M82_SUMNELM;
    case SPELL_EARTHQUAKE: return M82_ERTHQUAK;
    case SPELL_HAUNT: return M82_H2MINE;
    default: return M82_NONE;
    }
}

/* The targets' sounds wait for the blow (RedrawActionAttackPart2: playSoundIfNotPlaying, each
 * sound once); a moving unit's sound is played again whenever it ended (RedrawActionMove at
 * battle speeds over 8: sound by sound); the battle music follows the PREBATTL sound
 * (Interface::Redraw). */
static short blow_snd[8];
static int nblow;
static ULONG blow_mark;
static short move_snd = M82_NONE;
static ULONG move_h, prebattle_h;
static BOOL music_due;

static void snd(int id, int pri)
{
    if (id >= 0)
        sfx_play(id, SFX_ANY, pri);
}

ULONG bs_snd(int id, int pri) { return id >= 0 ? sfx_play(id, SFX_ANY, pri) : 0; }

#define blow_add bs_blow_add
#define blow_play bs_blow_play
void bs_blow_add(int id)
{
    int i;
    if (id < 0)
        return;
    for (i = 0; i < nblow; i++)
        if (blow_snd[i] == id)
            return;
    if (nblow < 8)
        blow_snd[nblow++] = (short)id;
}

void bs_blow_play(void)
{
    int i;
    for (i = 0; i < nblow; i++)
        snd(blow_snd[i], SFX_PRI_HIGH);
    nblow = 0;
}

static void sound_tick(void)
{
    if (nblow && bgfx_blows() != blow_mark)
        blow_play();
    if (move_snd >= 0 && !sfx_playing(move_h))
        move_h = sfx_play(move_snd, SFX_ANY, SFX_PRI_LOW);
    if (music_due && !sfx_playing(prebattle_h)) {
        music_due = FALSE;
        music_restart(MUS_BATTLE1 + (int)((now() >> 3) % 3)); /* MUS::GetBattleRandom (not the battle's seed) */
    }
}

/* ---------------------------------------------------------------- frames and input */

static void push(UBYTE kind, UWORD code, WORD x, WORD y)
{
    int n = (q_head + 1) % QUEUE;
    if (n == q_tail)
        return; /* full: drop */
    queue[q_head].kind = kind;
    queue[q_head].code = code;
    queue[q_head].x = x;
    queue[q_head].y = y;
    q_head = n;
}

static BOOL pop(BsInput *in)
{
    if (q_tail == q_head)
        return FALSE;
    *in = queue[q_tail];
    q_tail = (q_tail + 1) % QUEUE;
    return TRUE;
}

static void set_mouse(WORD x, WORD y)
{
    mx = x < 0 ? 0 : x > 639 ? 639 : x;
    my = y < 0 ? 0 : y > 479 ? 479 : y;
    if (ctx->pointer)
        pointer_move(mx, my);
}

/* Take what Intuition has for us; moves go straight to the pointer. */
static void pump(void)
{
    struct Window *w = display_window();
    struct IntuiMessage *m;
    if (!w)
        return;
    while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
        ULONG cls = m->Class;
        UWORD code = m->Code;
        WORD x = m->MouseX, y = m->MouseY;
        ReplyMsg((struct Message *)m);
        if (cls == IDCMP_MOUSEMOVE || cls == IDCMP_MOUSEBUTTONS)
            set_mouse(x, y);
        if (cls == IDCMP_MOUSEBUTTONS) {
            if (code == SELECTDOWN)
                lmb = TRUE, push(BS_IN_DOWN, 0, mx, my);
            else if (code == SELECTUP)
                lmb = FALSE, push(BS_IN_UP, 0, mx, my);
            else if (code == MENUDOWN)
                rmb = TRUE, push(BS_IN_RIGHT, 0, mx, my);
            else if (code == MENUUP)
                rmb = FALSE, push(BS_IN_RIGHT_UP, 0, mx, my);
        } else if (cls == IDCMP_RAWKEY && !(code & IECODE_UP_PREFIX))
            push(BS_IN_KEY, code, mx, my);
    }
}

/* One displayed frame (25 fps), then input and the test hook. */
static void frame(void)
{
    BsInput in;
    bgfx_frame(FRAME_MS);
    sound_tick();
    display_wait_frame();
    pump();
    if (ctx->hook) {
        memset(&in, 0, sizeof in);
        if (ctx->hook(ctx->hook_user, bt, phase, &in) && in.kind != BS_IN_NONE) {
            if (in.kind != BS_IN_KEY)
                set_mouse(in.x, in.y);
            if (in.kind == BS_IN_DOWN)
                lmb = TRUE;
            else if (in.kind == BS_IN_UP)
                lmb = FALSE;
            else if (in.kind == BS_IN_RIGHT)
                rmb = TRUE;
            else if (in.kind == BS_IN_RIGHT_UP)
                rmb = FALSE;
            if (in.kind != BS_IN_MOVE)
                push(in.kind, in.code, mx, my);
        }
    }
}

/* Input during animations: only A (auto combat off) counts. */
static void anim_input(void)
{
    BsInput in;
    while (pop(&in))
        if (in.kind == BS_IN_KEY && (in.code & 0x7F) == K_A && auto_mode) {
            auto_mode = FALSE;
            status_top("Auto combat is off.");
        }
}

static void wait_idle(void)
{
    int n = 0;
    int was = phase;
    phase = BS_PHASE_ANIM;
    while (bgfx_busy() && n++ < MAX_WAIT) {
        frame();
        anim_input();
    }
    blow_play(); /* the blow never showed: the sounds anyway */
    move_snd = M82_NONE; /* the last step's sound plays out */
    phase = was;
}

static void frames(int n)
{
    int was = phase;
    phase = BS_PHASE_ANIM;
    while (n-- > 0) {
        frame();
        anim_input();
    }
    phase = was;
}

/* ---------------------------------------------------------------- dialogs */

static const char *anim_tag;
static ULONG anim_t0;
void bs_anim_begin(const char *tag)
{
    anim_tag = tag;
    anim_t0 = bgfx_time();
}
void bs_anim_end(void) { anim_tag = NULL; }
const char *battlescreen_anim(ULONG *ms)
{
    if (ms)
        *ms = anim_tag ? bgfx_time() - anim_t0 : 0;
    return anim_tag;
}

void bs_flush(void) { q_tail = q_head; }
void bs_frames(int n) { frames(n); }
void bs_wait_idle(void) { wait_idle(); }
BOOL bs_pop(BsInput *in) { return pop(in); }
void bs_frame(void) { frame(); }
int bs_set_phase(int ph)
{
    int was = phase;
    phase = ph;
    return was;
}
WORD bs_mouse_x(void) { return mx; }
WORD bs_mouse_y(void) { return my; }
BOOL bs_rmb(void) { return rmb; }
void bs_status_reset(void) { bottom_text[0] = 1; }

/* the overlay on screen, so a dialog over it can bring it back */
static struct {
    BOOL on;
    UBYTE *plane[8];
    UWORD bpr, w, h;
    WORD x, y;
} ov;

void bs_overlay(UBYTE *const plane[8], UWORD bpr, WORD x, WORD y, UWORD w, UWORD h)
{
    ov.on = TRUE;
    CopyMem((APTR)plane, ov.plane, sizeof ov.plane);
    ov.bpr = bpr, ov.x = x, ov.y = y, ov.w = w, ov.h = h;
    bgfx_overlay(ov.plane, bpr, x, y, w, h);
}

void bs_overlay_off(void)
{
    ov.on = FALSE;
    bgfx_overlay(NULL, 0, 0, 0, 0, 0);
}

/* A message over the battlefield until a button is clicked (or Return / Esc). */
int bs_dialog(const DlgSpec *spec, int ph, void (*decorate)(Dialog *d, void *user), void *user)
{
    static Dialog dlgs[2]; /* 1.7 KB each: not on the stack; one may open over another */
    static int depth;
    Dialog *dp;
    BsInput in;
    int result = DLG_NONE, was = phase, shown = 0;
    BOOL popup = spec->buttons == DLG_NO_BUTTONS, frozen;
    if (depth >= 2)
        return DLG_BUTTON_OK;
    dp = &dlgs[depth];
    if (!dialog_layout(dp, spec, BGFX_FIELD_H))
        return spec->buttons == DLG_YES_NO ? DLG_BUTTON_NO : DLG_BUTTON_OK;
    depth++;
    frozen = depth == 1;
    if (frozen)
        bgfx_freeze(TRUE);
    bgfx_grab(dp->cv.plane, dp->cv.bpr, dp->x, dp->y, dp->cv.w, dp->cv.h);
    dialog_render(dp);
    if (decorate)
        decorate(dp, user);
    bgfx_overlay(dp->cv.plane, dp->cv.bpr, dp->x, dp->y, dp->cv.w, dp->cv.h);
    bgfx_cursor(-1);
    bgfx_status(NULL, "");
    bottom_text[0] = 1; /* the turn loop writes its text again afterwards */
    phase = ph;
    q_tail = q_head; /* what was clicked before does not count */
    if (popup && !rmb)
        result = DLG_BUTTON_OK; /* the button is up already */
    while (result == DLG_NONE) {
        frame();
        if (ctx->auto_combat && ++shown >= 75)
            result = DLG_BUTTON_OK; /* the test rig: OK after 1.5 s */
        while (result == DLG_NONE && pop(&in)) {
            if (popup) {
                if (in.kind == BS_IN_RIGHT_UP || in.kind == BS_IN_UP || in.kind == BS_IN_KEY)
                    result = DLG_BUTTON_OK;
            } else if (in.kind == BS_IN_DOWN && dialog_hit(dp, in.x, in.y) != DLG_NONE) {
                dialog_press(dp, dialog_hit(dp, in.x, in.y));
                bgfx_overlay(dp->cv.plane, dp->cv.bpr, dp->x, dp->y, dp->cv.w, dp->cv.h);
            } else if (in.kind == BS_IN_UP && dp->pressed != DLG_NONE) {
                if (dialog_hit(dp, in.x, in.y) == dp->pressed)
                    result = dp->pressed;
                else {
                    dialog_press(dp, DLG_NONE);
                    bgfx_overlay(dp->cv.plane, dp->cv.bpr, dp->x, dp->y, dp->cv.w, dp->cv.h);
                }
            } else if (in.kind == BS_IN_KEY) {
                UWORD k = in.code & 0x7F;
                if (k == K_RETURN || k == K_ENTER)
                    result = DLG_BUTTON_OK; /* OK / Yes */
                else if (k == K_ESC)
                    result = spec->buttons == DLG_YES_NO || spec->buttons == DLG_OK_CANCEL ? DLG_BUTTON_NO : DLG_BUTTON_OK;
            }
        }
    }
    if (ov.on)
        bgfx_overlay(ov.plane, ov.bpr, ov.x, ov.y, ov.w, ov.h);
    else
        bgfx_overlay(NULL, 0, 0, 0, 0, 0);
    dialog_free(dp);
    depth--;
    frame(); /* the battlefield comes back before anything else happens */
    if (frozen)
        bgfx_freeze(FALSE);
    phase = was;
    return result;
}

static int run_dialog(const DlgSpec *spec, int ph) { return bs_dialog(spec, ph, NULL, NULL); }

int bs_ask(const char *title, const char *body, int buttons)
{
    DlgSpec s;
    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = buttons;
    return run_dialog(&s, BS_PHASE_DIALOG);
}
#define ask bs_ask

/* ---------------------------------------------------------------- the scene */

static void desc_of(int i, BgfxUnitDesc *d)
{
    const BattleUnit *u = &bt->u[i];
    memset(d, 0, sizeof *d);
    d->monster = u->monster;
    d->head = u->count ? u->head : (u->grave ? u->head : -1);
    d->wide = (UBYTE)(monster_has(u->monster, MF_DOUBLE_HEX_SIZE) != 0);
    d->reflect = u->reflect;
    d->side = u->side;
    d->dead = u->count == 0;
    d->mirror = (u->modes & BU_MIRROR_IMAGE) != 0;
    d->count = u->count;
}

void bs_unit_desc(int i, void *d) { desc_of(i, (BgfxUnitDesc *)d); }

#define vis_set bs_vis_set
void bs_vis_set(int i)
{
    const BattleUnit *u = &bt->u[i];
    vis[i].head = u->head;
    vis[i].reflect = u->reflect;
    vis[i].dead = u->count == 0;
    vis[i].present = u->head >= 0 && (u->count || u->grave);
    vis[i].count = u->count;
}

static BOOL scene_set(void)
{
    static BgfxScene sc;
    static BgfxUnitDesc ud[BATTLE_MAX_UNITS];
    int i, s;
    BOOL ok;
    memset(&sc, 0, sizeof sc);
    sc.terrain = (UBYTE)battle_terrain_of(bt->ground, ctx->trees);
    sc.covr = bt->covr;
    sc.grid = opts->grid;
    for (i = 0; i < BATTLE_CELLS; i++)
        sc.cell_obj[i] = (UBYTE)(bt->obj[i] >= 0x80 ? bt->obj[i] : 0);
    for (s = 0; s < 2; s++) {
        const BattleForce *f = &bt->f[s];
        sc.hero[s].race = (BYTE)(f->has_hero && f->hero.race < 6 ? f->hero.race : -1);
        sc.hero[s].captain = f->captain;
        sc.hero[s].colour = f->color;
    }
    if (bt->siege.active) {
        sc.siege = 1;
        sc.castle_race = (UBYTE)(ctx->castle_race >= 0 && ctx->castle_race < 6 ? ctx->castle_race
                                 : bt->f[1].has_hero && bt->f[1].hero.race < 6 ? bt->f[1].hero.race : 0);
        sc.fortified = bt->siege.wall_max == 3;
        sc.moat = bt->siege.moat;
    }
    nvis = bt->nunits;
    for (i = 0; i < nvis; i++) {
        desc_of(i, &ud[i]);
        vis_set(i);
    }
    ok = bgfx_set_scene(&sc, ud, nvis);
    siege_from_rules();
    return ok;
}

/* Bring the picture in line with the rules state after a command's events. */
static void sync(void)
{
    int i, killing = 0;
    for (i = nvis; i < bt->nunits && i < BATTLE_MAX_UNITS; i++) {
        BgfxUnitDesc d;
        desc_of(i, &d);
        bgfx_unit_add(i, &d);
        vis_set(i);
        nvis = i + 1;
    }
    for (i = 0; i < nvis; i++) {
        const BattleUnit *u = &bt->u[i];
        if (u->count && u->head >= 0) {
            if (vis[i].dead || !vis[i].present || vis[i].head != u->head || vis[i].reflect != u->reflect)
                bgfx_unit_place(i, u->head, u->reflect);
            if (vis[i].count != u->count)
                bgfx_unit_count(i, u->count);
            vis_set(i);
        } else if (vis[i].present && !vis[i].dead) {
            blow_add(mon_sound(i, SND_KILL));
            bgfx_unit_kill(i);
            vis[i].dead = 1;
            killing = 1;
        }
    }
    blow_play();
    if (killing)
        wait_idle();
    if (bt->siege.active)
        siege_from_rules();
    /* no corpse: elementals, mirror images */
    for (i = 0; i < nvis; i++)
        if (vis[i].present && vis[i].dead && !bt->u[i].count && !bt->u[i].grave) {
            bgfx_unit_remove(i);
            vis[i].present = 0;
        }
}

/* ---------------------------------------------------------------- animating events */

#define force_name bs_force_name
const char *bs_force_name(int side)
{
    return bt->f[side].has_hero ? bt->f[side].hero.name : "The enemy";
}

/* RedrawActionAttackPart1/2 for the BE_ATTACK at ev->ev[i] and its BE_DAMAGE events;
 * returns the index of the last event used. */
static int animate_attack(const BattleEvents *ev, int i)
{
    const BattleEvent *a = &ev->ev[i];
    BgfxHit hits[8];
    int nh = 0, j, last = i, ai = a->unit, ranged = (a->flags & BEF_RANGED) != 0;
    ULONG damage = 0, killed = 0, attackers = vis[ai].count ? vis[ai].count : bt->u[ai].count;
    int victim = -1, images = 0;
    char msg[96];

    for (j = i + 1; j < ev->n; j++) {
        const BattleEvent *e = &ev->ev[j];
        if (e->type == BE_HALVING || e->type == BE_DRAIN) {
            last = j;
            continue;
        }
        if (e->type != BE_DAMAGE || e->target != ai)
            break;
        last = j;
        if (nh < 8 && e->unit >= 0) {
            hits[nh].unit = e->unit;
            hits[nh].result = (UBYTE)((e->flags & BEF_DIED) ? BGFX_HIT_KILL : BGFX_HIT_WINCE);
            nh++;
        }
        if (e->unit >= 0)
            blow_add((e->flags & BEF_DIED) ? mon_sound(e->unit, SND_KILL) : e->value ? mon_sound(e->unit, SND_WNCE) : M82_RSBRYFZL);
        if (e->unit >= 0 && (bt->u[e->unit].modes & BU_MIRROR_IMAGE)) {
            images++; /* not in the damage line */
            continue;
        }
        if (victim < 0)
            victim = e->unit;
        damage += e->value;
        killed += e->value2;
    }
    /* Unit::M82Attk: the shot for archers that are not in melee; the Lich's cloud bursts with the hit */
    snd(ranged && mon_sound(ai, SND_SHOT) >= 0 ? mon_sound(ai, SND_SHOT) : mon_sound(ai, SND_ATTK), SFX_PRI_HIGH);
    if (ranged)
        blow_add(mon_sound(ai, SND_EXPL));
    if (a->target >= 0) {
        BOOL breath = !ranged && monster_has(bt->u[ai].monster, MF_TWO_CELL_MELEE_ATTACK);
        blow_mark = bgfx_blows();
        bgfx_attack(ai, a->target, (BOOL)ranged, breath, hits, nh);
        if (ranged && (bt->u[ai].monster == MON_LICH || bt->u[ai].monster == MON_POWER_LICH)) {
            /* the cloud bursts over the target when the shot lands */
            int n = 0;
            phase = BS_PHASE_ANIM;
            while (bgfx_blows() == blow_mark && bgfx_busy() && n++ < MAX_WAIT) {
                frame();
                anim_input();
            }
            if (bgfx_blows() != blow_mark) {
                blow_play();
                bs_lich_cloud(a->target);
            }
        }
        wait_idle();
    }
    blow_play();
    /* counts after the blow, as fheroes2 updates them with the wince */
    for (j = i + 1; j <= last; j++) {
        const BattleEvent *e = &ev->ev[j];
        if (e->type == BE_DAMAGE && e->unit >= 0) {
            int u = e->unit;
            vis[u].count = vis[u].count > e->value2 ? vis[u].count - e->value2 : 0;
            if (e->flags & BEF_DIED) {
                vis[u].count = 0;
                vis[u].dead = 1;
            }
            bgfx_unit_count(u, vis[u].count);
        }
    }
    if (nh && !(nh == 1 && images == 1)) { /* (isMirror: the image's end is the message) */
        /* "%{attacker} do %{damage} damage. %{count} %{defender} perish." */
        if (nh > 1) {
            if (killed)
                fmt(msg, sizeof msg, attackers == 1 ? "%s does %ld damage. %ld creatures perish." : "%s do %ld damage. %ld creatures perish.",
                    (ULONG)mname(ai, attackers), damage, killed);
            else
                fmt(msg, sizeof msg, attackers == 1 ? "%s does %ld damage." : "%s do %ld damage.", (ULONG)mname(ai, attackers), damage);
        } else if (killed)
            fmt(msg, sizeof msg, attackers == 1 ? "%s does %ld damage. %ld %s perish." : "%s do %ld damage. %ld %s perish.",
                (ULONG)mname(ai, attackers), damage, killed, (ULONG)mname(victim, killed));
        else
            fmt(msg, sizeof msg, attackers == 1 ? "%s does %ld damage." : "%s do %ld damage.", (ULONG)mname(ai, attackers), damage);
        if (nh == 1 && killed == 1)
            fmt(msg, sizeof msg, attackers == 1 ? "%s does %ld damage. 1 %s perishes." : "%s do %ld damage. 1 %s perishes.",
                (ULONG)mname(ai, attackers), damage, (ULONG)mname(victim, 1));
        status_top(msg);
    }
    return last;
}

/* Spell damage (BE_DAMAGE without an attacker) from ev->ev[i] on. */
static int animate_spell_damage(const BattleEvents *ev, int i, int spell)
{
    ULONG damage = 0, killed = 0;
    int j, last = i;
    char msg[96];
    for (j = i; j < ev->n; j++) {
        const BattleEvent *e = &ev->ev[j];
        if (e->type != BE_DAMAGE || e->target >= 0 || e->unit < 0)
            break;
        last = j;
        damage += e->value;
        killed += e->value2;
        blow_add((e->flags & BEF_DIED) ? mon_sound(e->unit, SND_KILL) : mon_sound(e->unit, SND_WNCE));
        if (e->flags & BEF_DIED) {
            bgfx_unit_kill(e->unit);
            vis[e->unit].dead = 1;
            vis[e->unit].count = 0;
        } else {
            bgfx_unit_wince(e->unit);
            vis[e->unit].count = vis[e->unit].count > e->value2 ? vis[e->unit].count - e->value2 : 0;
        }
        bgfx_unit_count(e->unit, vis[e->unit].count);
    }
    blow_play();
    wait_idle();
    if (killed)
        fmt(msg, sizeof msg, "The %s does %ld damage, %ld creatures perish.", (ULONG)(spell > 0 ? spell_info((unsigned)spell)->name : "spell"),
            damage, killed);
    else
        fmt(msg, sizeof msg, "The %s does %ld damage.", (ULONG)(spell > 0 ? spell_info((unsigned)spell)->name : "spell"), damage);
    status_top(msg);
    return last;
}

static void animate(const BattleEvents *ev)
{
    int i, spell = -1;
    char msg[96];
    for (i = 0; i < ev->n; i++) {
        const BattleEvent *e = &ev->ev[i];
        int u = e->unit;
        switch (e->type) {
        case BE_MOVE: {
            BYTE path[BATTLE_MAX_PATH];
            int k;
            for (k = 0; k < e->npath && k < BATTLE_MAX_PATH; k++)
                path[k] = e->path[k];
            move_snd = (short)mon_sound(u, SND_MOVE);
            move_h = 0;
            bgfx_unit_move(u, path, e->npath);
            wait_idle();
            vis[u].head = (BYTE)e->a;
            vis[u].reflect = bt->u[u].side; /* bgfx ends facing the unit's side */
            break;
        }
        case BE_FLY:
            /* RedrawActionFly: takeoff (vampires), the flight, landing */
            move_h = mon_sound(u, SND_TKOF) >= 0 ? sfx_play(mon_sound(u, SND_TKOF), SFX_ANY, SFX_PRI_NORMAL) : 0;
            move_snd = (short)mon_sound(u, SND_MOVE);
            bgfx_unit_fly(u, e->a);
            wait_idle();
            snd(mon_sound(u, SND_LAND), SFX_PRI_NORMAL);
            vis[u].head = (BYTE)e->a;
            vis[u].reflect = 0xFF; /* placed again by sync() */
            break;
        case BE_FACE:
            bgfx_unit_place(u, e->b, e->a);
            vis[u].head = (BYTE)e->b;
            vis[u].reflect = (UBYTE)e->a;
            break;
        case BE_ATTACK:
            i = animate_attack(ev, i);
            break;
        case BE_DAMAGE:
            if (e->target < 0)
                i = animate_spell_damage(ev, i, spell);
            break;
        case BE_DIED:
            if (u >= 0 && u < nvis && (bt->u[u].modes & BU_MIRROR_IMAGE)) {
                /* hit (its death sequence fades it), its owner died or the spell ran out */
                if (vis[u].present && !vis[u].dead) {
                    bgfx_unit_vanish(u);
                    vis[u].dead = 1;
                }
                wait_idle();
                status_top("The mirror image is destroyed!");
                break;
            }
            if (u >= 0 && u < nvis && vis[u].present && !vis[u].dead) {
                snd(mon_sound(u, SND_KILL), SFX_PRI_HIGH);
                bgfx_unit_kill(u);
                vis[u].dead = 1;
                wait_idle();
            }
            break;
        case BE_MORALE_GOOD:
        case BE_MORALE_BAD:
            bs_animate_morale(u, e->type == BE_MORALE_GOOD);
            break;
        case BE_LUCK_GOOD:
        case BE_LUCK_BAD:
            bs_animate_luck(u, e->type == BE_LUCK_GOOD);
            break;
        case BE_SKIP:
            fmt(msg, sizeof msg, bt->u[u].count == 1 ? "The %s skips their turn." : "The %s skip their turn.",
                (ULONG)mname(u, bt->u[u].count));
            status_top(msg);
            break;
        case BE_SPELL:
            spell = e->a;
            i = bs_animate_spell(ev, i);
            break;
        case BE_RESIST:
            fmt(msg, sizeof msg, "The %s resist the spell!", (ULONG)mname_plural(u));
            status_top(msg);
            snd(M82_RSBRYFZL, SFX_PRI_HIGH);
            break;
        case BE_SPELL_APPLY:
            if (e->value2 && u >= 0 && u < nvis) {
                bgfx_unit_place(u, bt->u[u].head, bt->u[u].reflect);
                bgfx_unit_count(u, bt->u[u].count);
                vis_set(u);
            }
            break;
        case BE_TELEPORT:
            snd(M82_TELPTOUT, SFX_PRI_HIGH);
            frames(6);
            snd(M82_TELPTIN, SFX_PRI_HIGH);
            bgfx_unit_place(u, e->a, bt->u[u].reflect);
            vis[u].head = (BYTE)e->a;
            vis[u].reflect = bt->u[u].reflect;
            break;
        case BE_SUMMON:
            if (u >= 0 && u < BATTLE_MAX_UNITS) {
                BgfxUnitDesc d;
                desc_of(u, &d);
                bgfx_unit_add(u, &d);
                vis_set(u);
                if (u >= nvis)
                    nvis = u + 1;
                frames(5);
            }
            break;
        case BE_CATAPULT:
            bs_animate_catapult(e);
            break;
        case BE_TOWER:
            bs_animate_tower(e);
            break;
        case BE_BRIDGE:
            bs_animate_bridge(e->a == BRIDGE_DOWN);
            break;
        case BE_DESTROYED:
            bs_siege_destroyed(e->a);
            break;
        case BE_EARTHQUAKE: /* (normally in its spell's group) */
            if (e->a > 0 && e->a < BGFX_SIEGE_PARTS)
                bs_vsiege.cond[e->a] = (UBYTE)e->value2;
            if (e->flags & BEF_DESTROYED)
                bs_siege_destroyed(e->a);
            else
                bgfx_siege(&bs_vsiege);
            break;
        case BE_RETREAT:
            fmt(msg, sizeof msg, "%s retreats.", (ULONG)force_name(e->side));
            status_top(msg);
            frames(10);
            break;
        case BE_SURRENDER:
            fmt(msg, sizeof msg, "%s surrenders.", (ULONG)force_name(e->side));
            status_top(msg);
            frames(10);
            break;
        default: /* BE_ROUND, BE_TURN, BE_EXPIRE, BE_HALVING, BE_DRAIN, BE_OVER */
            break;
        }
    }
}

/* ---------------------------------------------------------------- the human turn */

enum { ACT_NONE, ACT_MOVE, ACT_ATTACK, ACT_SHOOT, ACT_INFO, ACT_BUTTON, ACT_HERO, ACT_CAST };

typedef struct {
    int kind, cell, dir, button, side;
    char msg[96];
} Action;

static UBYTE reach[BATTLE_CELLS];
static int cast_spell = SPELL_NONE; /* humanturn_spell: the spell whose target is chosen */
static int tele_src = -1;           /* _teleportSpellSrcIdx */

/* fheroes2's nearest available attack direction: clockwise, then anticlockwise. */
static unsigned pick_dir(unsigned avail, unsigned d)
{
    unsigned cw = d, acw = d;
    int n;
    if (d == BA_UNKNOWN)
        d = cw = acw = BA_CENTER;
    if (avail & d)
        return d;
    for (n = 0; n < 9; n++) {
        cw = cw == BA_CENTER ? BA_TOP_LEFT : cw << 1;
        if (avail & cw)
            return cw;
        acw = acw == BA_TOP_LEFT ? BA_CENTER : acw >> 1;
        if (avail & acw)
            return acw;
    }
    return 0;
}

/* Interface::GetBattleCursor and the button / hero areas of HumanBattleTurn. */
static void evaluate(WORD x, WORD y, Action *a)
{
    int cur = bt->cur, cell, o, side = bt->u[cur].side;
    UWORD dir;
    memset(a, 0, sizeof *a);
    a->cell = -1;
    if ((a->button = bgfx_button_at(x, y)) >= 0) {
        static const char *const txt[3] = { "Automatic combat modes", "Customize system options", "Skip this unit" };
        a->kind = ACT_BUTTON;
        strcpy(a->msg, txt[a->button]);
        return;
    }
    if (y < BGFX_FIELD_H && (a->side = bgfx_hero_at(x, y)) >= 0) {
        a->kind = ACT_HERO;
        strcpy(a->msg, a->side == side ? "View Hero's options" : "View opposing Hero");
        return;
    }
    cell = y < BGFX_FIELD_H ? bgfx_cell_at(x, y, &dir) : -1;
    if (cell >= 0) {
        o = bt->at[cell];
        a->cell = cell;
        if (o < 0 || o == cur) {
            if (reach[cell] & BRC_SELF) {
                a->kind = ACT_INFO;
                fmt(a->msg, sizeof a->msg, "View %s info", (ULONG)mname_plural(cur));
                return;
            }
            if ((reach[cell] & BRC_MOVE) && battle_move_head(bt, cell) >= 0) {
                a->kind = ACT_MOVE;
                fmt(a->msg, sizeof a->msg, battle_unit_flying(bt, cur) ? "Fly %s here" : "Move %s here",
                    (ULONG)mname(cur, bt->u[cur].count));
                return;
            }
        } else if (bt->u[o].side == side) {
            a->kind = ACT_INFO;
            fmt(a->msg, sizeof a->msg, "View %s info", (ULONG)mname_plural(o));
            return;
        } else if (battle_unit_can_shoot(bt, cur)) {
            a->kind = ACT_SHOOT;
            fmt(a->msg, sizeof a->msg, bt->u[cur].shots == 1 ? "Shoot %s (%ld shot left)" : "Shoot %s (%ld shots left)",
                (ULONG)mname_plural(o), (ULONG)bt->u[cur].shots);
            return;
        } else {
            unsigned avail = battle_attack_dirs(bt, cell);
            if (avail) {
                a->kind = ACT_ATTACK;
                a->dir = (int)pick_dir(avail, dir);
                fmt(a->msg, sizeof a->msg, "Attack %s", (ULONG)mname(o, bt->u[o].count));
                return;
            }
        }
    }
    a->kind = ACT_NONE;
    if (y < BGFX_FIELD_H)
        fmt(a->msg, sizeof a->msg, "Turn %ld", (ULONG)bt->round);
}

/* The last unit of the graveyard on cell that spell could raise (for the status text). */
static int grave_unit(int cell)
{
    int i, best = -1;
    for (i = 0; i < bt->nunits; i++) {
        const BattleUnit *u = &bt->u[i];
        if (!u->count && u->grave && (u->head == cell || u->tail == cell) && (best < 0 || u->grave > bt->u[best].grave))
            best = i;
    }
    return best;
}

/* Cell::isPassableForUnit for the unit to teleport (head there, the tail on either side). */
static BOOL teleport_ok(int cell)
{
    int ui = tele_src >= 0 ? bt->at[tele_src] : -1, x = cell % BATTLE_W;
    BOOL wide;
    if (ui < 0 || bt->at[cell] >= 0 || bt->obj[cell])
        return FALSE;
    wide = monster_has(bt->u[ui].monster, MF_DOUBLE_HEX_SIZE) != 0;
    if (!wide)
        return TRUE;
    return (x > 0 && (bt->at[cell - 1] < 0 || bt->at[cell - 1] == ui) && !bt->obj[cell - 1]) ||
           (x < BATTLE_W - 1 && (bt->at[cell + 1] < 0 || bt->at[cell + 1] == ui) && !bt->obj[cell + 1]);
}

/* Interface::GetBattleSpellCursor */
static void evaluate_spell(WORD x, WORD y, Action *a)
{
    int cell;
    UWORD dir;
    const SpellInfo *si = spell_info((unsigned)cast_spell);
    memset(a, 0, sizeof *a);
    a->cell = -1;
    cell = y < BGFX_FIELD_H ? bgfx_cell_at(x, y, &dir) : -1;
    if (cell >= 0) {
        int o = bt->at[cell];
        a->cell = cell;
        if (tele_src >= 0) {
            if (teleport_ok(cell)) {
                a->kind = ACT_CAST;
                strcpy(a->msg, "Teleport here");
            } else
                strcpy(a->msg, "Invalid teleport destination");
            return;
        }
        if (battle_can_cast(bt, (unsigned)cast_spell, cell)) {
            if (o < 0 && (si->flags & SPF_RESURRECT))
                o = grave_unit(cell);
            a->kind = ACT_CAST;
            if (o >= 0)
                fmt(a->msg, sizeof a->msg, "Cast %s on %s", (ULONG)si->name, (ULONG)mname(o, bt->u[o].count ? bt->u[o].count : 2));
            else
                fmt(a->msg, sizeof a->msg, "Cast %s", (ULONG)si->name);
            return;
        }
    }
    strcpy(a->msg, "Select spell target");
}

/* The cell whose shading follows the mouse: where the unit would stand. */
static int cursor_cell(const Action *a)
{
    if (a->kind == ACT_CAST)
        return a->cell;
    if (a->kind == ACT_MOVE)
        return battle_move_head(bt, a->cell);
    if (a->kind == ACT_ATTACK) {
        BattleCommand c;
        if (battle_attack_command(bt, a->cell, (unsigned)a->dir, &c))
            return c.cell >= 0 ? c.cell : bt->u[bt->cur].head;
    }
    if (a->kind == ACT_SHOOT || a->kind == ACT_INFO)
        return a->cell;
    return -1;
}

static BOOL retreat(BattleCommand *cmd)
{
    if (!battle_can_retreat(bt)) {
        ask(NULL, "Retreat disabled", DLG_OK);
        return FALSE;
    }
    if (ask(NULL, "Are you sure you want to retreat?", DLG_YES_NO) != DLG_BUTTON_YES)
        return FALSE;
    memset(cmd, 0, sizeof *cmd);
    cmd->type = BC_RETREAT;
    return TRUE;
}

static BOOL surrender(BattleCommand *cmd)
{
    ULONG cost = battle_surrender_cost(bt);
    int side = bt->u[bt->cur].side;
    if (!cost || !bt->f[1 - side].has_hero) {
        ask(NULL, "Surrender disabled", DLG_OK);
        return FALSE;
    }
    if (!bs_surrender_dialog(1 - side, cost))
        return FALSE;
    memset(cmd, 0, sizeof *cmd);
    cmd->type = BC_SURRENDER;
    return TRUE;
}

/* ProcessingHeroDialogResult: 1 cast, 2 retreat, 3 surrender. TRUE: cmd is the command. */
static BOOL hero_result(int result, BattleCommand *cmd)
{
    int sp;
    switch (result) {
    case 1:
        if ((sp = bs_choose_spell()) == SPELL_NONE)
            return FALSE;
        if (spell_info((unsigned)sp)->flags & SPF_NOFOCUS) {
            memset(cmd, 0, sizeof *cmd);
            cmd->type = BC_CAST;
            cmd->spell = (uint8_t)sp;
            cmd->cell = -1;
            cmd->dest = -1;
            return TRUE;
        }
        cast_spell = sp;
        tele_src = -1;
        return FALSE;
    case 2:
        return retreat(cmd);
    case 3:
        return surrender(cmd);
    default:
        return FALSE;
    }
}

static BOOL start_auto(void)
{
    if (ask(NULL, "Are you sure you want to enable the auto combat mode?", DLG_YES_NO) != DLG_BUTTON_YES)
        return FALSE;
    auto_mode = TRUE;
    status_top("Auto combat is on (A turns it off).");
    return TRUE;
}

/* Wait for the human player's command for the current unit. FALSE: the AI takes over
 * (auto combat or quick combat was switched on). */
static BOOL human_turn(BattleCommand *cmd)
{
    static UBYTE shade[BATTLE_CELLS];
    int i, cur = bt->cur, last_cursor = -2;
    Action a;
    BsInput in;
    BOOL done = FALSE, ai = FALSE;

    battle_reachable(bt, reach);
    for (i = 0; i < BATTLE_CELLS; i++)
        shade[i] = (UBYTE)((reach[i] & BRC_MOVE) && !(reach[i] & BRC_SELF));
    bgfx_shade(opts->shadow_move ? shade : NULL); /* Settings::BattleShowMoveShadow */
    bgfx_current(cur);
    phase = BS_PHASE_TURN;
    q_tail = q_head; /* clicks made during the animations do not count */
    bottom_text[0] = 1; /* force the first bottom text */
    cast_spell = SPELL_NONE;
    tele_src = -1;
    while (!done) {
        phase = cast_spell != SPELL_NONE ? BS_PHASE_SPELL : BS_PHASE_TURN;
        frame();
        if (cast_spell != SPELL_NONE)
            evaluate_spell(mx, my, &a);
        else
            evaluate(mx, my, &a);
        status_bottom(a.msg);
        i = opts->shadow_cursor ? cursor_cell(&a) : -1; /* BattleShowMouseShadow */
        if (i != last_cursor)
            bgfx_cursor(last_cursor = i);
        bgfx_button_press(lmb && a.kind == ACT_BUTTON ? a.button : -1);
        while (!done && pop(&in)) {
            if (cast_spell != SPELL_NONE) {
                /* HumanCastSpellTurn: right button or Esc cancels; a click on a target casts */
                if (in.kind == BS_IN_RIGHT || (in.kind == BS_IN_KEY && (in.code & 0x7F) == K_ESC)) {
                    cast_spell = SPELL_NONE;
                    tele_src = -1;
                } else if (in.kind == BS_IN_UP) {
                    Action c;
                    evaluate_spell(in.x, in.y, &c);
                    if (c.kind != ACT_CAST)
                        continue;
                    if (cast_spell == SPELL_TELEPORT && tele_src < 0) {
                        tele_src = c.cell;
                        continue;
                    }
                    memset(cmd, 0, sizeof *cmd);
                    cmd->type = BC_CAST;
                    cmd->spell = (uint8_t)cast_spell;
                    cmd->cell = (int8_t)(cast_spell == SPELL_TELEPORT ? tele_src : c.cell);
                    cmd->dest = (int8_t)(cast_spell == SPELL_TELEPORT ? c.cell : -1);
                    cast_spell = SPELL_NONE;
                    tele_src = -1;
                    done = TRUE;
                }
                continue;
            }
            if (in.kind == BS_IN_RIGHT) {
                Action c;
                evaluate(in.x, in.y, &c);
                if (c.kind == ACT_HERO)
                    bs_hero_dialog(c.side, FALSE);
                else if (c.cell >= 0) {
                    /* MouseRightClickBoardAction: the unit there, else the graveyard's last */
                    int u = bt->at[c.cell] >= 0 ? bt->at[c.cell] : grave_unit(c.cell);
                    if (u >= 0) {
                        bs_army_info(u, FALSE);
                        last_cursor = -2;
                    }
                }
                continue;
            }
            if (in.kind == BS_IN_KEY) {
                switch (in.code & 0x7F) {
                case K_SPACE:
                    memset(cmd, 0, sizeof *cmd);
                    cmd->type = BC_SKIP;
                    done = TRUE;
                    break;
                case K_A:
                    if (start_auto())
                        done = ai = TRUE;
                    break;
                case K_Q:
                    if (ask(NULL, "Are you sure you want to resolve the battle in the quick combat mode?", DLG_YES_NO) ==
                        DLG_BUTTON_YES)
                        quick = done = ai = TRUE;
                    break;
                case K_R:
                    done = hero_result(2, cmd);
                    break;
                case K_S:
                    done = hero_result(3, cmd);
                    break;
                case K_C:
                    done = hero_result(1, cmd);
                    break;
                case K_O: /* EventShowOptions */
                    if (bs_options_dialog(opts))
                        ctx->opts_changed = 1;
                    bgfx_shade(opts->shadow_move ? shade : NULL);
                    last_cursor = -2;
                    break;
                }
            } else if (in.kind == BS_IN_UP) {
                Action c;
                evaluate(in.x, in.y, &c);
                switch (c.kind) {
                case ACT_MOVE:
                    memset(cmd, 0, sizeof *cmd);
                    cmd->type = BC_MOVE;
                    cmd->cell = (int8_t)battle_move_head(bt, c.cell);
                    done = cmd->cell >= 0;
                    break;
                case ACT_ATTACK:
                case ACT_SHOOT:
                    done = battle_attack_command(bt, c.cell, (unsigned)c.dir, cmd) != 0;
                    break;
                case ACT_BUTTON:
                    bgfx_button_press(-1);
                    if (c.button == BGFX_BUTTON_SKIP) {
                        memset(cmd, 0, sizeof *cmd);
                        cmd->type = BC_SKIP;
                        done = TRUE;
                    } else if (c.button == BGFX_BUTTON_AUTO) {
                        if (start_auto())
                            done = ai = TRUE;
                    } else { /* the SETTINGS button: DialogBattleSettings */
                        if (bs_options_dialog(opts))
                            ctx->opts_changed = 1;
                        bgfx_shade(opts->shadow_move ? shade : NULL);
                        last_cursor = -2;
                    }
                    break;
                case ACT_HERO:
                    if (c.side == bt->u[cur].side)
                        done = hero_result(bs_hero_dialog(c.side, TRUE), cmd);
                    else
                        bs_hero_dialog(c.side, TRUE); /* the enemy's: to look at */
                    break;
                case ACT_INFO: /* Cursor::WAR_INFO: Dialog::ArmyInfo( unit, BUTTONS ) */
                    bs_army_info(bt->at[c.cell] >= 0 ? bt->at[c.cell] : cur, TRUE);
                    last_cursor = -2;
                    break;
                default:
                    break;
                }
            }
        }
    }
    bgfx_button_press(-1);
    bgfx_shade(NULL);
    bgfx_cursor(-1);
    bgfx_current(-1);
    bgfx_status(NULL, "");
    bottom_text[0] = 0;
    phase = BS_PHASE_ANIM;
    return !ai;
}

/* ---------------------------------------------------------------- the result */

static const BattleResult *result;

/* "3 Peasants, 1 Archer" lost by side (DialogBattleSummary's casualties), appended. */
static void casualties(char *out, int n, int side)
{
    int k, i, o = (int)strlen(out), any = 0;
    for (k = 0; k < ARMY_SLOTS; k++) {
        ULONG lost = result->killed[side][k];
        int mon = -1;
        char part[48];
        const MonsterInfo *m;
        for (i = 0; i < bt->nunits; i++)
            if (bt->u[i].side == side && bt->u[i].slot == k) {
                mon = i;
                break;
            }
        if (mon < 0 || !lost)
            continue;
        m = monster_info(bt->u[mon].monster);
        fmt(part, sizeof part, "%s%ld %s", (ULONG)(any ? ", " : ""), lost, (ULONG)(lost == 1 ? m->name : m->plural));
        if (o + (int)strlen(part) < n - 1) {
            strcpy(out + o, part);
            o += (int)strlen(part);
        }
        any = 1;
    }
    if (!any && o + 5 < n) {
        strcpy(out + o, "None");
        o += 4;
    }
    out[o] = 0;
}

/* Battle::GetSummaryParams and DialogBattleSummary, as a text dialog. */
static void result_dialog(const BattleResult *r)
{
    static char body[640];
    DlgSpec s;
    int hs = bt->f[0].human ? 0 : bt->f[1].human ? 1 : 0, other = 1 - hs;
    unsigned res1 = r->res[hs], res2 = r->res[other];
    const char *title;
    char line[160];

    body[0] = 0;
    if (res1 & BR_WINS) {
        title = "Victory!";
        if (res2 & BR_SURRENDER) {
            fmt(line, sizeof line, "The enemy has surrendered!\nTheir cowardice costs them %ld gold.\n", r->surrender_gold);
        } else if (res2 & BR_RETREAT)
            strcpy(line, "The enemy has fled!\n");
        else
            strcpy(line, "A glorious victory!\n");
        strcat(body, line);
        if (bt->f[hs].has_hero) {
            fmt(line, sizeof line, "For valor in combat, %s receives %ld experience.\n", (ULONG)bt->f[hs].hero.name, r->exp[hs]);
            strcat(body, line);
        }
    } else if (res1 & BR_RETREAT) {
        title = "Retreat";
        fmt(line, sizeof line, "The cowardly %s flees from battle.\n", (ULONG)force_name(hs));
        strcat(body, line);
    } else if (res1 & BR_SURRENDER) {
        title = "Surrender";
        fmt(line, sizeof line, "%s surrenders to the enemy, and departs in shame.\n", (ULONG)force_name(hs));
        strcat(body, line);
    } else {
        title = "Defeat";
        if (bt->f[hs].has_hero)
            fmt(line, sizeof line, "Your forces suffer a bitter defeat, and %s abandons your cause.\n", (ULONG)bt->f[hs].hero.name);
        else
            strcpy(line, "Your forces suffer a bitter defeat.\n");
        strcat(body, line);
    }
    strcat(body, "\nBattlefield Casualties\nAttacker: ");
    casualties(body, sizeof body - 32, 0);
    strcat(body, "\nDefender: ");
    casualties(body, sizeof body - 2, 1);

    memset(&s, 0, sizeof s);
    s.title = title;
    s.body = body;
    s.buttons = DLG_OK;
    music_play_once((res1 & BR_WINS) ? MUS_BATTLEWIN : MUS_BATTLELOSE); /* DialogBattleSummary */
    bgfx_hero_anim(hs, (res1 & BR_WINS) ? BGFX_HERO_JOY : BGFX_HERO_SORROW);
    frames(10);
    run_dialog(&s, BS_PHASE_RESULT);
    if (r->raised && r->winner == hs && bt->f[hs].has_hero) {
        fmt(body, sizeof body,
            "Practicing the dark arts of necromancy, you are able to raise %ld of the enemy's dead to return under your service as skeletons.",
            (ULONG)r->raised);
        s.title = "Necromancy!";
        run_dialog(&s, BS_PHASE_RESULT);
    }
    if (r->winner == hs && bt->f[hs].has_hero) { /* eagleEyeSkillAction */
        unsigned sp;
        for (sp = 0; sp < 32 * 3; sp++)
            if (r->learned[sp / 32] >> (sp % 32) & 1) {
                fmt(body, sizeof body, "Through eagle-eyed observation, %s is able to learn the magic spell %s.",
                    (ULONG)bt->f[hs].hero.name, (ULONG)spell_info(sp)->name);
                s.title = "";
                run_dialog(&s, BS_PHASE_RESULT);
            }
    }
}

/* ---------------------------------------------------------------- the entry */

ULONG battlescreen_need_chip(void) { return NEED_CHIP; }

BOOL battlescreen_chip_ok(void)
{
#ifdef H2_RTG
    return TRUE; /* (the screen is on the card) */
#endif
    return AvailMem(MEMF_CHIP | MEMF_LARGEST) >= SCREEN_BYTES && AvailMem(MEMF_CHIP) >= NEED_CHIP + 4096;
}

static void show_blank(void)
{
#ifdef H2_RTG
    display_blank();
    return;
#endif
    if (!blank_mem && (blank_mem = AllocMem(256, MEMF_CHIP | MEMF_CLEAR))) {
        Cop c;
        int n;
        UWORD *null_spr = blank_mem + 112; /* 16 zero bytes, 8-byte aligned */
        cop_init(&c, blank_mem, 104);
        cop_move(&c, R_FMODE, 0x000F);
        cop_move(&c, R_BPLCON0, 0x0200);
        cop_move(&c, R_BPLCON3, 0x0C00);
        cop_move(&c, R_COLOR, 0x0000);
        for (n = 0; n < 8; n++)
            cop_ptr(&c, R_SPRPT + 4 * n, null_spr);
        cop_end(&c);
    }
    display_show(blank_mem, blank_mem);
}

void battlescreen_free(void)
{
    if (blank_mem)
        FreeMem(blank_mem, 256);
    blank_mem = NULL;
}

int battlescreen_fight(Battle *b, BattleResult *r, void *vctx)
{
    BattleCommand cmd;
    int rc, fails = 0;
    const BgfxStats *st;

    ctx = (BattleScreenCtx *)vctx;
    bt = b;
    result = r;
    ctx->shown = 0;
    ctx->commands = 0;
    ctx->opts_changed = 0;
    ctx->chip_free_before = AvailMem(MEMF_CHIP);
    if (!(opts = ctx->opts)) {
        def_opts.speed = 4;
        def_opts.auto_spells = def_opts.shadow_move = def_opts.shadow_cursor = 1;
        def_opts.grid = ctx->grid;
        opts = &def_opts;
    }
    battle_set_auto_spellcast(opts->auto_spells);
    auto_mode = ctx->auto_combat != 0;
    quick = FALSE;
    q_head = q_tail = 0;
    top_text[0] = bottom_text[0] = 0;
    lmb = FALSE;

    if (!battlescreen_chip_ok() || !bgfx_open(ctx->dir, ctx->palette, ctx->pointer)) {
        bgfx_close();
        Printf("battle: not enough memory for the battle screen (chip %ld KB free, %ld KB needed): quick combat\n",
               AvailMem(MEMF_CHIP) / 1024, NEED_CHIP / 1024);
        battle_auto(b, r, NULL, NULL);
        return 0;
    }
    ctx->chip_free_open = AvailMem(MEMF_CHIP);
    ctx->shown = 1;
    bgfx_set_speed(opts->speed);
    bgfx_set_detail(opts->detail);
    if (!scene_set())
        PutStr("battle: some graphics banks are missing\n");
    bs_book_reset();
    ov.on = FALSE;
    bgfx_stats_reset();
    bgfx_status("", "");
    bgfx_show();
    {
        struct Window *w = display_window();
        if (w) {
            mx = w->MouseX;
            my = w->MouseY;
        }
        set_mouse(mx, my);
    }
    phase = BS_PHASE_ANIM;
    /* Interface: ResetAudio, the PREBATTL sound, then a random battle theme */
    nblow = 0;
    move_snd = M82_NONE;
    music_stop();
    prebattle_h = sfx_play(M82_PREBATTL, SFX_ANY, SFX_PRI_HIGH);
    music_due = TRUE;
    frames(2);

    while (!b->over && b->cur >= 0 && !quick) {
        BOOL by_ai = auto_mode || battle_current_is_ai(b);
        if (!by_ai && !human_turn(&cmd))
            by_ai = TRUE;
        if (quick)
            break;
        if (by_ai && battle_ai_command(b, &cmd) != BATTLE_OK)
            break;
        rc = battle_command(b, &cmd, &events);
        if (rc != BATTLE_OK) {
            if (!by_ai) {
                status_top("That is not possible.");
                continue;
            }
            /* the AI's command was refused: skip the unit instead */
            memset(&cmd, 0, sizeof cmd);
            cmd.type = BC_SKIP;
            if (++fails > 3 || battle_command(b, &cmd, &events) != BATTLE_OK)
                break;
        }
        ctx->commands++;
        animate(&events);
        sync();
        bs_update_magic();
    }
    if (!battle_over(b, r)) {
        /* quick combat, or the battle got stuck: the AI finishes it */
        battle_auto(b, r, NULL, NULL);
        sync(); /* the end state: the dead fall */
    }
    Printf("battle: over after %ld commands%s\n", ctx->commands, (ULONG)(ctx->shown && !ctx->no_result_dialog ? "; the result dialog" : ""));
    log_sync();
    mem_check("the battle's end");
    if (ctx->shown && !ctx->no_result_dialog)
        result_dialog(r);
    mem_check("the result dialog");

    music_due = FALSE;
    move_snd = M82_NONE;
    bs_spell_end();
    st = bgfx_stats();
    ctx->frames = st->frames;
    ctx->late = st->late;
    ctx->draw_us = st->us;
    ctx->worst_us = st->worst_us;
    Printf("battle: %ld frames, %ld late, worst %ld ms; %ld blitter catch-ups, %ld of their copies by the CPU, %ld frames deferred; "
           "graphics %ld KB, fast free %ld KB at the end\n", st->frames, st->late, st->worst_us / 1000, st->catch_ups, st->stolen,
           st->deferred, bgfx_bank_bytes() / 1024, AvailMem(MEMF_FAST) / 1024);
    {
        UWORD wl;
        ULONG lf = display_late_frames(&wl);
        Printf("display: %ld vertical blank servers ran below the picture's top so far, the latest at line %ld\n", lf, (LONG)wl);
    }
    log_sync();

    /* a blank display, the battle's memory freed, then the caller's display (the adventure map
     * takes back the memory it lent the battle) */
    show_blank();
    display_wait_frame();
    display_wait_frame();
    display_wait_frame();
    mem_check("the blank display");
    bgfx_close();
    mem_check("the battle screen's memory freed");
    bs_book_free();
    mem_check("the spell book's memory freed");
    Printf("battle: closed; chip free %ld KB (largest %ld KB), fast free %ld KB (largest %ld KB)\n", AvailMem(MEMF_CHIP) / 1024,
           AvailMem(MEMF_CHIP | MEMF_LARGEST) / 1024, AvailMem(MEMF_FAST) / 1024, AvailMem(MEMF_FAST | MEMF_LARGEST) / 1024);
    log_sync();
    if (ctx->restore)
        ctx->restore(ctx->restore_user);
    mem_check("the map back after the battle");
    /* nothing of the battle's input leaks out */
    {
        int t;
        for (t = 0; t < 100 && lmb; t++) {
            display_wait_frame();
            pump();
        }
        pump();
        q_head = q_tail = 0;
    }
    return 0;
}
