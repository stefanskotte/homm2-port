/* The campaigns (see campaign.h). The tables are fheroes2's (campaign_data.cpp,
 * campaign_scenariodata.cpp, campaign_savedata.cpp); the video names are those of the files
 * h2conv makes (src/conv/video.c's scenes: a loop and its narration or talking head become one
 * file named after the second). */
#include "campaign.h"

#include <stdio.h>
#include <string.h>

#include "acttext.h"
#include "battle.h"
#include "castle.h"
#include "gameover.h"
#include "heroinfo.h"
#include "kingdom.h"
#include "mapinfo.h"
#include "monster.h"
#include "objinfo.h"
#include "tilestate.h"
#include "townrules.h"

CampaignState campaign;

/* ---------------------------------------------------------------- the tables */

#define N(c, s) { c, s }
#define NONE { -1, -1 }
#define BR(r, n) { CB_RESOURCES, r, n, 0 }
#define BA(a) { CB_ARTIFACT, a, 1, 0 }
#define BT(m, n) { CB_TROOP, m, n, 0 }
#define BS(s) { CB_SPELL, s, 1, 0 }
#define BRACE(r) { CB_STARTING_RACE, r, 1, 0 }
#define BRARMY(r) { CB_STARTING_RACE_AND_ARMY, r, 1, 0 }
#define BP(p, n) { CB_SKILL_PRIMARY, p, n, 0 }
#define BK(k, l) { CB_SKILL_SECONDARY, k, l, 0 }

#define WZSOKN { BRACE(R_WIZARD), BRACE(R_SORCERESS), BRACE(R_KNIGHT) }, 3
#define NEWLBA { BRACE(R_NECROMANCER), BRACE(R_WARLOCK), BRACE(R_BARBARIAN) }, 3

static const CampScenario roland[] = {
    { "Force of Arms",
      "Roland needs you to defeat the lords near his castle to begin his war of rebellion against his brother. They are not allied with each other, so they will spend most of their time fighting with one another. Victory is yours when you have defeated all of their castles and heroes.",
      "CAMPG01.H2C", { N(0, 1), NONE }, 1, CV_STANDARD, CL_STANDARD, { "GOOD01V", NULL }, { NULL, NULL },
      { BR(RS_GOLD, 2000), BA(ART_THUNDER_MACE), BA(ART_ARMORED_GAUNTLETS) }, 3 },
    { "Annexation",
      "The local lords refuse to swear allegiance to Roland, and must be subdued. They are wealthy and powerful, so be prepared for a tough fight. Capture all enemy castles to win.",
      "CAMPG02.H2C", { N(0, 2), N(0, 3) }, 2, CV_STANDARD, CL_STANDARD, { "GOOD02W", NULL }, { "GOOD03QW", NULL }, WZSOKN },
    { "Save the Dwarves",
      "Your task is to defend the Dwarves against Archibald's forces. Capture all of the enemy towns and castles to win, and be sure not to lose all of the dwarf towns at once, or the enemy will have won.",
      "CAMPG03.H2C", { N(0, 3), NONE }, 1, CV_STANDARD, CL_LOSE_ALL_SORCERESS_VILLAGES, { NULL, NULL }, { "GOOD04W", NULL }, WZSOKN },
    { "Carator Mines",
      "You will face four allied enemies in a straightforward fight for resources and treasure. Capture all of the enemy castles for victory.",
      "CAMPG04.H2C", { N(0, 4), N(0, 10) }, 2, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "GOOD05V", NULL }, WZSOKN },
    { "Turning Point",
      "Your enemies are allied against you and start close by, so be ready to come out fighting. You will need to own all four castles in this small valley to win.",
      "CAMPG05.H2C", { N(0, 5), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "GOOD06AV", NULL }, WZSOKN },
    { "Defender",
      "The Sorceress' guild of Noraston has requested Roland's aid against an attack from Archibald's allies. Capture all of the enemy castles to win, and don't lose Noraston, or you'll lose the scenario. (Hint: There is an enemy castle on an island in the ocean.)",
      "CAMPG06.H2C", { N(0, 6), N(0, 7) }, 2, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "GOOD07QW", NULL },
      { BS(SPELL_MIRRORIMAGE), BS(SPELL_SUMMONEELEMENT), BS(SPELL_RESURRECT) }, 3 },
    { "The Gauntlet",
      "Gather as large an army as possible and capture the enemy castle within 8 weeks. You are opposed by only one enemy, but must travel a long way to get to the enemy castle. Any troops you have in your army at the end of this scenario will be with you in the final battle.",
      "CAMPG07.H2C", { N(0, 8), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BA(ART_BLACK_PEARL), BA(ART_DRAGON_SWORD), BA(ART_DIVINE_BREASTPLATE) }, 3 },
    { "The Crown", "Find the Crown before Archibald's heroes find it. Roland will need the Crown for the final battle against Archibald.",
      "CAMPG08.H2C", { N(0, 8), NONE }, 1, CV_OBTAIN_ULTIMATE_CROWN, CL_STANDARD, { NULL, NULL }, { NULL, NULL }, WZSOKN },
    { "Corlagon's Defense",
      "Three allied enemies stand before you and victory, including Lord Corlagon. Roland is in a castle to the northwest, and you will lose if he falls to the enemy. Remember that capturing Lord Corlagon will ensure that he will not fight against you in the final scenario.",
      "CAMPG09.H2C", { N(0, 9), NONE }, 1, CV_STANDARD, CL_STANDARD, { "GOOD09W", NULL }, { NULL, NULL },
      { BR(RS_CRYSTAL, 20), BR(RS_GEMS, 20), BR(RS_MERCURY, 20) }, 3 },
    { "Final Justice", "This is the final battle. Both you and your enemy are armed to the teeth, and all are allied against you. Capture Archibald to end the war!",
      "CAMPG10.H2C", { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { "GOOD10W", NULL }, { "LIBRARYW", NULL },
      { BA(ART_TAX_LIEN), BA(ART_HIDEOUS_MASK), BA(ART_FIZBIN_MISFORTUNE) }, 3 },
    { "Betrayal",
      "Switching sides leaves you with three castles against the enemy's one. This battle will be the easiest one you will face for the rest of the war...traitor.",
      "CAMPG05B.H2C", { N(1, 5), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "EVIL06BW", NULL }, NEWLBA },
};

static const CampScenario archibald[] = {
    { "First Blood",
      "King Archibald requires you to defeat the three enemies in this region. They are not allied with one another, so they will spend most of their energy fighting amongst themselves. You will win when you own all of the enemy castles and there are no more heroes left to fight.",
      "CAMPE01.H2C", { N(1, 1), NONE }, 1, CV_STANDARD, CL_STANDARD, { "EVIL01V", NULL }, { NULL, NULL },
      { BR(RS_GOLD, 2000), BA(ART_MAGE_RING), BA(ART_MINOR_SCROLL) }, 3 },
    { "Barbarian Wars",
      "You must unify the barbarian tribes of the north by conquering them. As in the previous mission, the enemy is not allied against you, but they have more resources at their disposal. You will win when you own all of the enemy castles and there are no more heroes left to fight.",
      "CAMPE02.H2C", { N(1, 2), N(1, 3) }, 2, CV_STANDARD, CL_STANDARD, { "EVIL02W", NULL }, { "EVIL03QW", NULL }, NEWLBA },
    { "Necromancers",
      "Do-gooder wizards have taken the Necromancers' castle. You must retake it to achieve victory. Remember that while you start with a powerful army, you have no castle and must take one within 7 days, or lose this battle. (Hint: The nearest castle is to the southeast.)",
      "CAMPE03.H2C", { N(1, 4), N(1, 11) }, 2, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "EVIL05AV", "RBETRAYV" },
      { BR(RS_GOLD, 2000), BS(SPELL_MASSCURSE), BA(ART_DEFENDER_HELM) }, 3 },
    { "Slay the Dwarves",
      "The dwarves need conquering before they can interfere in King Archibald's plans. Roland's forces have more than one hero and many towns to start with, so be ready for attack from multiple directions. You must capture all of the enemy towns and castles to claim victory.",
      "CAMPE04.H2C", { N(1, 4), N(1, 11) }, 2, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "EVIL05BV", "RBETRAYV" }, NEWLBA },
    { "Turning Point",
      "Your enemies are allied against you and start close by, so be ready to come out fighting. You will need to own all four castles in this small valley to win.",
      "CAMPE05.H2C", { N(1, 5), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "EVIL06AW", NULL }, NEWLBA },
    { "Rebellion",
      "You must put down a peasant revolt led by Roland's forces. All are allied against you, but you have Lord Corlagon, an experienced hero, to help you. Capture all enemy castles to win.",
      "CAMPE06.H2C", { N(1, 6), N(1, 7) }, 2, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "EVIL07W", NULL }, NEWLBA },
    { "Dragon Master",
      "There are two enemies allied against you in this mission. Both are well armed and seek to evict you from their island. Avoid them and capture Dragon City to win.",
      "CAMPE07.H2C", { N(1, 7), NONE }, 1, CV_CAPTURE_DRAGON_CITY, CL_STANDARD, { NULL, NULL }, { "EVIL08", NULL },
      { BRARMY(R_NECROMANCER), BRARMY(R_WARLOCK), BRARMY(R_BARBARIAN) }, 3 },
    { "Country Lords",
      "Your orders are to conquer the country lords that have sworn to serve Roland. All of the enemy castles are unified against you. Since you start without a castle, you must hurry to capture one before the end of the week. Capture all enemy castles for victory.",
      "CAMPE08.H2C", { N(1, 8), N(1, 9) }, 2, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "EVIL09W", NULL },
      { BK(SK_LOGISTICS, SKL_BASIC), BA(ART_POWER_AXE), BA(ART_WHITE_PEARL) }, 3 },
    { "The Crown", "Find the Crown before Roland's heroes find it. Archibald will need the Crown for the final battle against Roland.",
      "CAMPE09.H2C", { N(1, 10), NONE }, 1, CV_OBTAIN_ULTIMATE_CROWN, CL_STANDARD, { NULL, NULL }, { NULL, NULL }, NEWLBA },
    { "Greater Glory",
      "Gather as large an army as possible and capture the enemy castle within 8 weeks. You are opposed by only one enemy, but must travel a long way to get to the enemy castle. Any troops you have in your army at the end of this scenario will be with you in the final battle.",
      "CAMPE10.H2C", { N(1, 10), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BA(ART_BLACK_PEARL), BA(ART_DRAGON_SWORD), BA(ART_DIVINE_BREASTPLATE) }, 3 },
    { "Apocalypse",
      "This is the final battle. Both you and your enemy are armed to the teeth, and all are allied against you. Capture Roland to win the war, and be sure not to lose Archibald in the fight!",
      "CAMPE11.H2C", { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { "EVIL11W", NULL }, { "PRISON", NULL },
      { BA(ART_TAX_LIEN), BA(ART_HIDEOUS_MASK), BA(ART_FIZBIN_MISFORTUNE) }, 3 },
    { "Betrayal",
      "Switching sides leaves you with three castles against the enemy's one. This battle will be the easiest one you will face for the rest of the war...traitor.",
      "CAMPE05B.H2C", { N(0, 5), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "GOOD06BV", NULL }, WZSOKN },
};

static const CampScenario pol[] = {
    { "Uprising", "Subdue the unruly local lords in order to provide the Empire with facilities to operate in this region.", "CAMP1_01.HXC",
      { N(2, 1), NONE }, 1, CV_STANDARD, CL_STANDARD, { "MIXPOL1", NULL }, { NULL, NULL },
      { BA(ART_MEDAL_VALOR), BA(ART_STEALTH_SHIELD), BA(ART_MINOR_SCROLL) }, 3 },
    { "Island of Chaos", "Eliminate all opposition in this area. Then the first piece of the artifact will be yours.", "CAMP1_02.HXC",
      { N(2, 2), N(2, 3) }, 2, CV_STANDARD, CL_STANDARD, { "MIXPOL2", NULL }, { "MIXPOL3", NULL },
      { BA(ART_WHITE_PEARL), BA(ART_BALLISTA), BR(RS_GOLD, 2000) }, 3 },
    { "Arrow's Flight", "The sorceresses to the northeast are rebelling! For the good of the empire you must quash their feeble uprising on your way to the mountains.",
      "CAMP1_03.HXC", { N(2, 4), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BA(ART_MAGE_RING), BA(ART_MAJOR_SCROLL), BK(SK_LOGISTICS, SKL_ADVANCED) }, 3 },
    { "The Abyss",
      "Having prepared for your arrival, Kraeger has arranged for a force of necromancers to thwart your quest. You must capture the castle of Scabsdale before the first day of the third week, or the Necromancers will be too strong for you.",
      "CAMP1_04.HXC", { N(2, 5), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BA(ART_MEDAL_HONOR), BA(ART_CASTER_BRACELET), BA(ART_DEFENDER_HELM) }, 3 },
    { "The Giant's Pass",
      "The barbarian despot in this area is, as yet, ignorant of your presence. Quickly, build up your forces before you are discovered and attacked! Secure the region by subduing all enemy forces.",
      "CAMP1_05.HXC", { N(2, 5), NONE }, 1, CV_STANDARD, CL_STANDARD, { "MIXPOL4", NULL }, { NULL, NULL },
      { BR(RS_GOLD, 2000), BA(ART_POWER_AXE), BP(PS_DEFENSE, 2) }, 3 },
    { "Aurora Borealis",
      "The Empire is weak in this region. You will be unable to completely subdue all forces in this area, so take what you can before reprisal strikes. Remember, your true goal is to claim the Helmet of Anduran.",
      "CAMP1_06.HXC", { N(2, 6), N(2, 7) }, 2, CV_STANDARD, CL_STANDARD, { "MIXPOL5", NULL }, { "MIXPOL6", NULL },
      { BR(RS_GOLD, 2000), BT(MON_CRUSADER, 3), BA(ART_TRAVELER_BOOTS_MOBILITY) }, 3 },
    { "Betrayal's End", "For the good of the Empire, eliminate Kraeger.", "CAMP1_07.HXC", { N(2, 7), NONE }, 1, CV_STANDARD, CL_STANDARD,
      { NULL, NULL }, { "MIXPOL7", NULL },
      { BR(RS_SULFUR, 10), BA(ART_POWER_AXE), { CB_ARTIFACT, ART_SPELL_SCROLL, 1, SPELL_ANIMATEDEAD } }, 3 },
    { "Corruption's Heart",
      "At last, you have the opportunity and the facilities to rid the Empire of the necromancer's evil. Eradicate them completely, and you will be sung as a hero for all time.",
      "CAMP1_08.HXC", { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "MIXPOL8", NULL },
      { BS(SPELL_VIEWHEROES), BT(MON_MAGE, 5), BK(SK_ESTATES, SKL_ADVANCED) }, 3 },
};

static const CampScenario descendants[] = {
    { "Conquer and Unify", "Conquer and unite all the enemy tribes. Don't lose the hero Jarkonas, the forefather of all descendants.",
      "CAMP2_01.HXC", { N(3, 1), NONE }, 1, CV_STANDARD, CL_STANDARD, { "MIXDES9", NULL }, { NULL, NULL },
      { BR(RS_GOLD, 1000), BR(RS_WOOD, 50), BR(RS_CRYSTAL, 10) }, 3 },
    { "Border Towns", "Your rival, the Kingdom of Harondale, is attacking weak towns on your border! Recover from their first strike and crush them completely!",
      "CAMP2_02.HXC", { N(3, 2), N(3, 3) }, 2, CV_STANDARD, CL_STANDARD, { "MIXDES10", NULL }, { "MIXDES11", NULL },
      { BP(PS_ATTACK, 1), BP(PS_DEFENSE, 1), BR(RS_GOLD, 1000) }, 3 },
    { "The Wayward Son",
      "Find your wayward son Joseph who is rumored to be living in the desolate lands. Do it before the first day of the third month or it will be of no help to your family.",
      "CAMP2_03.HXC", { N(3, 4), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BK(SK_LOGISTICS, SKL_BASIC), BS(SPELL_STEELSKIN), BA(ART_MAGE_RING) }, 3 },
    { "Crazy Uncle Ivan", "Rescue your crazy uncle Ivan. Find him before the first day of the fourth month or it will be of no help to your kingdom.",
      "CAMP2_04.HXC", { N(3, 4), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BK(SK_LOGISTICS, SKL_BASIC), BK(SK_SCOUTING, SKL_BASIC), BA(ART_POWER_AXE) }, 3 },
    { "The Southern War",
      "Destroy the barbarians who are attacking the southern border of your kingdom! Recover your fallen towns, and then invade the jungle kingdom. Leave no enemy standing.",
      "CAMP2_05.HXC", { N(3, 5), N(3, 6) }, 2, CV_STANDARD, CL_STANDARD, { "MIXDES12", NULL }, { "MIXDES13", NULL },
      { BK(SK_LUCK, SKL_BASIC), BK(SK_LEADERSHIP, SKL_BASIC), BA(ART_SPIKED_SHIELD) }, 3 },
    { "Ivory Gates", "Retake the castle of Ivory Gates, which has fallen due to treachery.", "CAMP2_06.HXC", { N(3, 7), NONE }, 1,
      CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BR(RS_GOLD, -1000), BR(RS_WOOD, -10), BR(RS_MERCURY, -2) }, 3 },
    { "The Elven Lands",
      "Gain the favor of the elves. They will not allow trees to be chopped down, so we will send you wood every 2 weeks. You must complete your mission before the first day of the seventh month, or the kingdom will surely fall.",
      "CAMP2_07.HXC", { N(3, 7), NONE }, 1, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { NULL, NULL },
      { BR(RS_GOLD, 1000), BK(SK_SCOUTING, SKL_BASIC), BR(RS_WOOD, 20) }, 3 },
    { "The Epic Battle", "This is the final battle against your rival kingdom of Harondale. Eliminate everyone, and don't lose the hero Jarkonas VI.",
      "CAMP2_08.HXC", { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { "MIXDES14", NULL }, { "MIXDES15", NULL },
      { BK(SK_LEADERSHIP, SKL_BASIC), BK(SK_ARCHERY, SKL_BASIC), BP(PS_POWER, 1) }, 3 },
};

static const CampScenario wizards_isle[] = {
    { "The Shrouded Isles",
      "Your mission is to vanquish the warring mages in the magical Shrouded Isles. The completion of this task will give you a fighting chance against your rivals.",
      "CAMP3_01.HXC", { N(4, 1), NONE }, 1, CV_STANDARD, CL_STANDARD, { "MIXWIZ16", NULL }, { NULL, NULL },
      { BR(RS_GOLD, 2000), BA(ART_POWER_AXE), BA(ART_STEALTH_SHIELD) }, 3 },
    { "The Eternal Scrolls", "The location of the great library has been discovered! You must make your way to it, and reclaim the city of Chronos in which it lies.",
      "CAMP3_02.HXC", { N(4, 2), N(4, 3) }, 2, CV_STANDARD, CL_STANDARD, { "MIXWIZ17", NULL }, { "MIXWIZ18", NULL },
      { BA(ART_MAGE_RING), BA(ART_FOREMOST_SCROLL), BS(SPELL_FIREBLAST) }, 3 },
    { "Power's End",
      "Find the Orb of negation, which is said to be buried in this land. There are clues inscribed on stone obelisks which will help lead you to your prize. Find the Orb before the first day of the sixth month, or your rivals will surely have gotten to the fount before you.",
      "CAMP3_03.HXC", { N(4, 3), NONE }, 1, CV_OBTAIN_SPHERE_NEGATION, CL_STANDARD, { NULL, NULL }, { "MIXWIZ19", NULL },
      { BS(SPELL_MASSHASTE), BS(SPELL_SUMMONEELEMENT), BS(SPELL_CHAINLIGHTNING) }, 3 },
    { "Fount of Wizardry", "You must take control of the castle of Magic, where the fount of wizardry lies. Do this and your victory will be supreme.",
      "CAMP3_04.HXC", { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "MIXWIZ20", NULL },
      { BR(RS_WOOD, 5), BR(RS_ORE, 5), BR(RS_GOLD, 1000) }, 3 },
};

static const CampScenario voyage_home[] = {
    { "Stranded", "Capture the town on the island off the southeast shore in order to construct a boat and travel back towards the mainland. Do not lose the hero Gallavant.",
      "CAMP4_01.HXC", { N(5, 1), NONE }, 1, CV_STANDARD, CL_STANDARD, { "MIXVOY21", NULL }, { NULL, NULL },
      { BA(ART_NOMAD_BOOTS_MOBILITY), BR(RS_GOLD, 500), BK(SK_SCOUTING, SKL_BASIC) }, 3 },
    { "Pirate Isles", "Find and defeat Martine, the pirate leader, who resides in Pirates Cove. Do not lose Gallavant or your quest will be over.",
      "CAMP4_02.HXC", { N(5, 2), N(5, 3) }, 2, CV_STANDARD, CL_STANDARD, { "MIXVOY22", NULL }, { "MIXVOY23", NULL },
      { BK(SK_PATHFINDING, SKL_BASIC), BK(SK_NAVIGATION, SKL_BASIC), BR(RS_SULFUR, 15) }, 3 },
    { "King and Country", "Eliminate all the other forces who oppose the rule of Lord Alberon. Gallavant must not die.", "CAMP4_03.HXC",
      { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "MIXVOY24", NULL },
      { BK(SK_ARCHERY, SKL_BASIC), BR(RS_GOLD, 3000), BP(PS_ATTACK, 1) }, 3 },
    { "Blood is Thicker", "Overthrow the entrenched monarchy of Lord Alberon, and claim all the land in your name. Gallavant must not die.", "CAMP4_04.HXC",
      { NONE, NONE }, 0, CV_STANDARD, CL_STANDARD, { NULL, NULL }, { "MIXVOY25", NULL },
      { BK(SK_NECROMANCY, SKL_BASIC), BK(SK_LOGISTICS, SKL_BASIC), BR(RS_GOLD, 2000) }, 3 },
};

static const struct {
    const CampScenario *s;
    int n;
    const char *name;
} campaigns[CAMP_COUNT] = {
    { roland, (int)(sizeof roland / sizeof *roland), "Roland" },
    { archibald, (int)(sizeof archibald / sizeof *archibald), "Archibald" },
    { pol, (int)(sizeof pol / sizeof *pol), "Price of Loyalty" },
    { descendants, (int)(sizeof descendants / sizeof *descendants), "Descendants" },
    { wizards_isle, (int)(sizeof wizards_isle / sizeof *wizards_isle), "Wizard's Isle" },
    { voyage_home, (int)(sizeof voyage_home / sizeof *voyage_home), "Voyage Home" },
};

/* getRolandCampaignAwardData etc.: { campaign, scenario, award } */
static const struct {
    int8_t camp, scen;
    CampAward a;
} award_table[] = {
    { CAMP_ROLAND, 2, { 0, CA_CREATURE_ALLIANCE, MON_DWARF, 1, 0, "Dwarven Alliance" } },
    { CAMP_ROLAND, 5, { 1, CA_HIREABLE_HERO, HERO_ELIZA, 0, 0, "Sorceress Guild" } },
    { CAMP_ROLAND, 6, { 2, CA_CARRY_OVER_FORCES, 0, 0, 9, NULL } },
    { CAMP_ROLAND, 7, { 3, CA_GET_ARTIFACT, ART_ULTIMATE_CROWN, 1, 9, NULL } },
    { CAMP_ROLAND, 8, { 4, CA_DEFEAT_ENEMY_HERO, HERO_CORLAGON, 0, 9, NULL } },
    { CAMP_ARCHIBALD, 2, { 1, CA_HIREABLE_HERO, HERO_BRAX, 0, 0, "Necromancer Guild" } },
    { CAMP_ARCHIBALD, 3, { 2, CA_CREATURE_ALLIANCE, MON_OGRE, 1, 0, "Ogre Alliance" } },
    { CAMP_ARCHIBALD, 3, { 3, CA_CREATURE_CURSE, MON_DWARF, 1, 0, "Dwarfbane" } },
    { CAMP_ARCHIBALD, 6, { 4, CA_CREATURE_ALLIANCE, MON_GREEN_DRAGON, 1, 0, "Dragon Alliance" } },
    { CAMP_ARCHIBALD, 8, { 5, CA_GET_ARTIFACT, ART_ULTIMATE_CROWN, 1, 0, NULL } },
    { CAMP_ARCHIBALD, 9, { 6, CA_CARRY_OVER_FORCES, 0, 1, 0, NULL } },
    { CAMP_POL, 1, { 0, CA_GET_ARTIFACT, ART_BREASTPLATE_ANDURAN, 1, 0, NULL } },
    { CAMP_POL, 2, { 1, CA_CREATURE_ALLIANCE, MON_ELF, 1, 0, "Elven Alliance" } },
    { CAMP_POL, 2, { 2, CA_RESOURCE_BONUS, RS_WOOD, 2, 0, NULL } },
    { CAMP_POL, 5, { 3, CA_GET_ARTIFACT, ART_HELMET_ANDURAN, 1, 0, NULL } },
    { CAMP_POL, 6, { 4, CA_GET_ARTIFACT, ART_SWORD_ANDURAN, 1, 0, NULL } },
    { CAMP_POL, 6, { 5, CA_DEFEAT_ENEMY_HERO, HERO_DAINWIN, 1, 0, "Kraeger defeated" } },
    { CAMP_WIZARDS_ISLE, 1, { 0, CA_GET_SPELL, SPELL_SETEGUARDIAN, 1, 0, NULL } },
    { CAMP_WIZARDS_ISLE, 2, { 1, CA_GET_ARTIFACT, ART_SPHERE_NEGATION, 1, 0, NULL } },
    { CAMP_DESCENDANTS, 2, { 0, CA_HIREABLE_HERO, HERO_JOSEPH, 0, 0, "Wayward Son" } },
    { CAMP_DESCENDANTS, 3, { 1, CA_HIREABLE_HERO, HERO_UNCLEIVAN, 0, 0, "Uncle Ivan" } },
    { CAMP_DESCENDANTS, 5, { 2, CA_GET_ARTIFACT, ART_LEGENDARY_SCEPTER, 1, 0, NULL } },
    { CAMP_DESCENDANTS, 6, { 3, CA_CREATURE_ALLIANCE, MON_ELF, 1, 0, "Elven Alliance" } },
};
/* getExtraCampaignAwardData: the Battle Garb assembled in the Price of Loyalty. */
static const CampAward battle_garb = { 10, CA_GET_ARTIFACT, ART_BATTLE_GARB, 1, 0, NULL };

/* ---------------------------------------------------------------- the campaigns */

const char *campaign_name(int camp)
{
    return camp >= 0 && camp < CAMP_COUNT ? campaigns[camp].name : "???";
}

int campaign_scenario_count(int camp)
{
    return camp >= 0 && camp < CAMP_COUNT ? campaigns[camp].n : 0;
}

const CampScenario *campaign_scenario(CampId id)
{
    if (id.campaign < 0 || id.campaign >= CAMP_COUNT || id.scenario < 0 || id.scenario >= campaigns[id.campaign].n)
        return NULL;
    return &campaigns[id.campaign].s[id.scenario];
}

int campaign_after(CampId id, CampId out[2])
{
    const CampScenario *s = campaign_scenario(id);
    int i;
    if (!s)
        return 0;
    for (i = 0; i < s->nnext; i++)
        out[i] = s->next[i];
    return s->nnext;
}

int campaign_starting(int camp, CampId out[4])
{
    int n = 0, i, j, k;
    for (i = 0; i < campaign_scenario_count(camp); i++) {
        int reached = 0;
        for (j = 0; j < campaigns[camp].n && !reached; j++)
            for (k = 0; k < campaigns[camp].s[j].nnext; k++)
                if (camp_eq(campaigns[camp].s[j].next[k], camp_id(camp, i)))
                    reached = 1;
        if (!reached && n < 4)
            out[n++] = camp_id(camp, i);
    }
    return n;
}

int campaign_is_last(CampId id)
{
    const CampScenario *s = campaign_scenario(id);
    return s && s->nnext == 0;
}

int campaign_is_betrayal(CampId id)
{
    const CampScenario *s = campaign_scenario(id);
    int i;
    for (i = 0; s && i < s->nnext; i++)
        if (s->next[i].campaign != id.campaign)
            return 1;
    return 0;
}

int campaign_maps_present(int camp, int (*exists)(const char *file, void *user), void *user)
{
    int i;
    for (i = 0; i < campaign_scenario_count(camp); i++)
        if (!exists(campaigns[camp].s[i].file, user))
            return 0;
    return campaign_scenario_count(camp) > 0;
}

int campaign_sw_present(int (*exists)(const char *file, void *user), void *user)
{
    return campaign_maps_present(CAMP_ROLAND, exists, user) && campaign_maps_present(CAMP_ARCHIBALD, exists, user);
}

int campaign_pol_present(int (*exists)(const char *file, void *user), void *user)
{
    return campaign_maps_present(CAMP_POL, exists, user) && campaign_maps_present(CAMP_VOYAGE_HOME, exists, user) &&
           campaign_maps_present(CAMP_WIZARDS_ISLE, exists, user) && campaign_maps_present(CAMP_DESCENDANTS, exists, user);
}

/* ---------------------------------------------------------------- names */

static const char *const res_names[RS_COUNT] = { "Wood", "Mercury", "Ore", "Sulfur", "Crystal", "Gems", "Gold" };

static const char *art_name(unsigned a)
{
    return artifact_string(a);
}

static const char *spell_name(unsigned s)
{
    return s < ACTTEXT_SPELLS && acttext_spell[s] ? acttext_spell[s] : "Unknown";
}

/* getSpellCampaignName */
static const char *spell_campaign_name(unsigned s)
{
    switch (s) {
    case SPELL_ANIMATEDEAD: return "Animate Dead";
    case SPELL_CHAINLIGHTNING: return "Chain Lightning";
    case SPELL_FIREBLAST: return "Fireblast";
    case SPELL_MASSCURSE: return "Mass Curse";
    case SPELL_MASSHASTE: return "Mass Haste";
    case SPELL_MIRRORIMAGE: return "Mirror Image";
    case SPELL_RESURRECT: return "Resurrect";
    case SPELL_STEELSKIN: return "Steelskin";
    case SPELL_SUMMONEELEMENT: return "Summon Earth";
    case SPELL_VIEWHEROES: return "View Heroes";
    default: return spell_name(s);
    }
}

/* getArtifactCampaignName */
static const char *art_campaign_name(unsigned a, unsigned spell)
{
    switch (a) {
    case ART_BALLISTA: return "Ballista";
    case ART_BLACK_PEARL: return "Black Pearl";
    case ART_CASTER_BRACELET: return "Caster's Bracelet";
    case ART_DEFENDER_HELM: return "Defender Helm";
    case ART_DIVINE_BREASTPLATE: return "Breastplate";
    case ART_DRAGON_SWORD: return "Dragon Sword";
    case ART_FIZBIN_MISFORTUNE: return "Fizbin Medal";
    case ART_FOREMOST_SCROLL: return "Foremost Scroll";
    case ART_ARMORED_GAUNTLETS: return "Gauntlets";
    case ART_HIDEOUS_MASK: return "Hideous Mask";
    case ART_MAGE_RING: return "Mage's Ring";
    case ART_MAJOR_SCROLL: return "Major Scroll";
    case ART_MEDAL_HONOR: return "Medal of Honor";
    case ART_MEDAL_VALOR: return "Medal of Valor";
    case ART_MINOR_SCROLL: return "Minor Scroll";
    case ART_NOMAD_BOOTS_MOBILITY: return "Nomad Boots";
    case ART_POWER_AXE: return "Power Axe";
    case ART_SPIKED_SHIELD: return "Spiked Shield";
    case ART_STEALTH_SHIELD: return "Stealth Shield";
    case ART_TAX_LIEN: return "Tax Lien";
    case ART_THUNDER_MACE: return "Thunder Mace";
    case ART_TRAVELER_BOOTS_MOBILITY: return "Traveler's Boots";
    case ART_WHITE_PEARL: return "White Pearl";
    case ART_SPELL_SCROLL: return spell_campaign_name(spell);
    default: return art_name(a);
    }
}

void campaign_bonus_name(const CampBonus *b, char *out, size_t n)
{
    char obj[64];
    int use_amount = 0;
    obj[0] = 0;
    switch (b->type) {
    case CB_ARTIFACT:
        snprintf(obj, sizeof obj, "%s", art_campaign_name(b->sub, b->spell));
        use_amount = 1;
        break;
    case CB_RESOURCES:
        snprintf(obj, sizeof obj, "%d %s", (int)b->amount, res_names[b->sub < RS_COUNT ? b->sub : RS_GOLD]);
        break;
    case CB_TROOP:
        snprintf(obj, sizeof obj, "%s", b->amount == 1 ? monster_info(b->sub)->name : monster_info(b->sub)->plural);
        use_amount = 1;
        break;
    case CB_SPELL:
        snprintf(obj, sizeof obj, "%s", spell_campaign_name(b->sub));
        break;
    case CB_STARTING_RACE:
    case CB_STARTING_RACE_AND_ARMY:
        snprintf(obj, sizeof obj, "%s", race_string(b->sub));
        break;
    case CB_SKILL_PRIMARY:
        snprintf(obj, sizeof obj, "%s", primary_string(b->sub));
        use_amount = 1;
        break;
    case CB_SKILL_SECONDARY:
        skill_full_string(b->sub, (unsigned)b->amount, obj, sizeof obj);
        break;
    default:
        break;
    }
    if (use_amount && b->amount > 1)
        snprintf(out, n, "%d %s", (int)b->amount, obj);
    else
        snprintf(out, n, "%s", obj);
}

static void lower_copy(char *out, size_t n, const char *s)
{
    size_t i;
    for (i = 0; s[i] && i + 1 < n; i++)
        out[i] = (char)(s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]);
    if (n)
        out[i] = 0;
}

void campaign_bonus_desc(const CampBonus *b, char *out, size_t n)
{
    char t[64];
    switch (b->type) {
    case CB_ARTIFACT:
        snprintf(out, n, "The main hero will have the \"%s\" artifact at the start of the scenario.", art_name(b->sub));
        break;
    case CB_RESOURCES:
        snprintf(out, n, b->amount > 0 ? "The kingdom will receive %d additional %s at the start of the scenario."
                                       : "The kingdom will have %d less %s at the start of the scenario.",
                 b->amount < 0 ? -b->amount : b->amount, res_names[b->sub < RS_COUNT ? b->sub : RS_GOLD]);
        break;
    case CB_TROOP:
        lower_copy(t, sizeof t, b->amount == 1 ? monster_info(b->sub)->name : monster_info(b->sub)->plural);
        snprintf(out, n, "The main hero will have %d %s at the start of the scenario.", (int)b->amount, t);
        break;
    case CB_SPELL:
        snprintf(out, n, "The main hero will have the \"%s\" spell at the start of the scenario.", spell_name(b->sub));
        break;
    case CB_STARTING_RACE:
    case CB_STARTING_RACE_AND_ARMY:
        snprintf(out, n, "The starting alignment of the scenario will be %s.", race_string(b->sub));
        break;
    case CB_SKILL_PRIMARY:
        snprintf(out, n, "The main hero will receive a +%d to their %s at the start of the scenario.", (int)b->amount, primary_string(b->sub));
        break;
    case CB_SKILL_SECONDARY:
        skill_full_string(b->sub, (unsigned)b->amount, t, sizeof t);
        snprintf(out, n, "The main hero will have %s at the start of the scenario.", t);
        break;
    default:
        if (n)
            out[0] = 0;
        break;
    }
}

void campaign_award_name(const CampAward *a, char *out, size_t n)
{
    if (a->name) {
        snprintf(out, n, "%s", a->name);
        return;
    }
    switch (a->type) {
    case CA_CREATURE_CURSE: snprintf(out, n, "%s bane", monster_info(a->sub)->name); break;
    case CA_CREATURE_ALLIANCE: snprintf(out, n, "%s alliance", monster_info(a->sub)->name); break;
    case CA_GET_ARTIFACT: snprintf(out, n, "%s", art_name(a->sub)); break;
    case CA_CARRY_OVER_FORCES: snprintf(out, n, "Carry-over forces"); break;
    case CA_RESOURCE_BONUS: snprintf(out, n, "%s bonus", res_names[a->sub < RS_COUNT ? a->sub : RS_GOLD]); break;
    case CA_GET_SPELL: snprintf(out, n, "%s", spell_name(a->sub)); break;
    case CA_HIREABLE_HERO: snprintf(out, n, "%s", hero_name(a->sub)); break;
    case CA_DEFEAT_ENEMY_HERO: snprintf(out, n, "%s defeated", hero_name(a->sub)); break;
    default:
        if (n)
            out[0] = 0;
        break;
    }
}

void campaign_award_desc(const CampaignState *s, const CampAward *a, char *out, size_t n)
{
    (void)s;
    switch (a->type) {
    case CA_CREATURE_CURSE:
    case CA_CREATURE_ALLIANCE: {
        /* the monster and its upgrades, in plural */
        unsigned m = a->sub;
        size_t k;
        snprintf(out, n, "%s", monster_info(m)->plural);
        while (monster_info(m)->upgrade != m) {
            m = monster_info(m)->upgrade;
            k = strlen(out);
            snprintf(out + k, n - k, ", %s", monster_info(m)->plural);
        }
        k = strlen(out);
        snprintf(out + k, n - k, "%s", a->type == CA_CREATURE_CURSE ? " will always run away from your army." : " will be willing to join your army.");
        break;
    }
    case CA_GET_ARTIFACT: snprintf(out, n, "\"%s\" artifact will be carried over in the campaign.", art_name(a->sub)); break;
    case CA_CARRY_OVER_FORCES: snprintf(out, n, "The army will be carried over in the campaign."); break;
    case CA_RESOURCE_BONUS:
        snprintf(out, n, "The kingdom will have +%d %s each day.", (int)a->amount, res_names[a->sub < RS_COUNT ? a->sub : RS_GOLD]);
        break;
    case CA_GET_SPELL: snprintf(out, n, "The \"%s\" spell will be carried over in the campaign.", spell_name(a->sub)); break;
    case CA_HIREABLE_HERO: snprintf(out, n, "%s can be hired during scenarios.", hero_name(a->sub)); break;
    case CA_DEFEAT_ENEMY_HERO: snprintf(out, n, "%s has been defeated and will not appear in subsequent scenarios.", hero_name(a->sub)); break;
    default:
        if (n)
            out[0] = 0;
        break;
    }
}

int campaign_scenario_awards(CampId id, CampAward out[3])
{
    int n = 0;
    size_t i;
    for (i = 0; i < sizeof award_table / sizeof *award_table; i++)
        if (award_table[i].camp == id.campaign && award_table[i].scen == id.scenario && n < 3)
            out[n++] = award_table[i].a;
    return n;
}

static int has_award(const CampaignState *s, unsigned id)
{
    int i;
    for (i = 0; i < s->nawards; i++)
        if (s->awards[i] == id)
            return 1;
    return 0;
}

int campaign_obtained_awards(const CampaignState *s, CampAward *out, int max)
{
    int n = 0, i, j, k;
    for (i = 0; i < s->nfinished; i++) {
        CampAward a[3];
        k = campaign_scenario_awards(s->finished[i], a);
        for (j = 0; j < k; j++)
            if (has_award(s, a[j].id) && n < max)
                out[n++] = a[j];
    }
    if (s->current.campaign == CAMP_POL && has_award(s, battle_garb.id) && n < max)
        out[n++] = battle_garb;
    return n;
}

/* ---------------------------------------------------------------- the state */

void campaign_reset(CampaignState *s)
{
    memset(s, 0, sizeof *s);
    s->current = camp_id(-1, -1);
    s->bonus = -1;
    s->difficulty = s->min_difficulty = CDIFF_DEFAULT;
}

void campaign_set_current(CampaignState *s, CampId id, int bonus)
{
    s->current = id;
    s->bonus = (int8_t)bonus;
}

unsigned campaign_days(const CampaignState *s)
{
    unsigned d = 0;
    int i;
    for (i = 0; i < s->nfinished; i++)
        d += s->days[i];
    return d;
}

unsigned campaign_difficulty_percent(const CampaignState *s)
{
    return s->min_difficulty == CDIFF_DECREASED ? 125 : s->min_difficulty == CDIFF_INCREASED ? 75 : 100;
}

const char *campaign_difficulty_name(int d)
{
    return d == CDIFF_DECREASED ? "Decreased" : d == CDIFF_INCREASED ? "Increased" : "Default";
}

const char *campaign_difficulty_desc(int d)
{
    switch (d) {
    case CDIFF_DECREASED:
        return "Choose this difficulty to experience the game's story with decreased challenge. The AI will be weaker than at the default difficulty.";
    case CDIFF_INCREASED:
        return "Choose this difficulty if you want more of a challenge. The AI will be stronger than at the default difficulty.";
    default:
        return "Choose this difficulty to experience the campaign as close to the original design as possible with the fheroes2 AI.";
    }
}

void campaign_set_difficulty(CampaignState *s, int d, int reset_min)
{
    s->difficulty = (int8_t)d;
    s->min_difficulty = (int8_t)(reset_min ? d : d < s->min_difficulty ? d : s->min_difficulty);
}

unsigned campaign_score(const CampaignState *s)
{
    return campaign_days(s) * campaign_difficulty_percent(s) / 100;
}

unsigned campaign_day_monster(unsigned days)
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
    /* from the black dragon down: 300 days, 20 a monster from the titan, 100 from the druid, 200
     * from the battle dwarf, 1 from the peasant */
    unsigned threshold = 0, step = 0, th[66];
    int i;
    for (i = 65; i >= 0; i--) {
        if (ranking[i] == MON_BLACK_DRAGON)
            step = 300;
        else if (ranking[i] == MON_TITAN)
            step = 20;
        else if (ranking[i] == MON_DRUID)
            step = 100;
        else if (ranking[i] == MON_BATTLE_DWARF)
            step = 200;
        else if (ranking[i] == MON_PEASANT)
            step = 1;
        threshold += step;
        th[i] = threshold;
    }
    if (days >= th[0])
        return MON_PEASANT;
    for (i = 65; i >= 0; i--)
        if (days <= th[i])
            return ranking[i];
    return MON_PEASANT;
}

const char *campaign_day_monster_name(unsigned days)
{
    return monster_info(campaign_day_monster(days))->name;
}

/* ---------------------------------------------------------------- playing a scenario */

int campaign_is_active(void)
{
    return campaign.active != 0;
}

const CampScenario *campaign_current(void)
{
    return campaign.active ? campaign_scenario(campaign.current) : NULL;
}

/* getCurrentScenarioDifficultyLevel: -1 if the map's own applies */
static int fixed_difficulty(CampId id)
{
    static const struct {
        int8_t c, s, d;
    } t[] = { { CAMP_ROLAND, 1, DIFF_EASY },        { CAMP_ARCHIBALD, 1, DIFF_EASY }, { CAMP_DESCENDANTS, 0, DIFF_EASY },
              { CAMP_DESCENDANTS, 5, DIFF_HARD },   { CAMP_WIZARDS_ISLE, 3, DIFF_HARD }, { CAMP_VOYAGE_HOME, 0, DIFF_EASY },
              { CAMP_POL, 0, DIFF_EASY },           { CAMP_POL, 5, DIFF_HARD },       { CAMP_POL, 6, DIFF_HARD },
              { CAMP_POL, 7, DIFF_EXPERT } };
    size_t i;
    for (i = 0; i < sizeof t / sizeof *t; i++)
        if (t[i].c == id.campaign && t[i].s == id.scenario)
            return t[i].d;
    return -1;
}

int campaign_game_difficulty(const CampaignState *s, int map_difficulty)
{
    int d = fixed_difficulty(s->current);
    d = (d >= 0 ? d : map_difficulty) + s->difficulty;
    return d < DIFF_EASY ? DIFF_EASY : d > DIFF_IMPOSSIBLE ? DIFF_IMPOSSIBLE : d;
}

void campaign_setup(const CampaignState *s, const uint8_t *info, WorldSetup *st)
{
    const CampScenario *sc = campaign_scenario(s->current);
    unsigned md = (unsigned)(info[4] | info[5] << 8);
    int c;
    memset(st, 0, sizeof *st);
    st->human = C_NONE;
    for (c = 0; c < 6; c++) {
        st->race[c] = R_RANDOM;
        if (st->human == C_NONE && info[14 + c] && info[8 + c])
            st->human = (uint8_t)c;
    }
    st->difficulty = (uint8_t)campaign_game_difficulty(s, md <= DIFF_EXPERT ? (int)md : DIFF_NORMAL);
    /* SetPlayerRace: the bonus's race for the human player, whatever the map says */
    if (sc && s->bonus >= 0 && s->bonus < sc->nbonus && st->human < 6 &&
        (sc->bonus[s->bonus].type == CB_STARTING_RACE || sc->bonus[s->bonus].type == CB_STARTING_RACE_AND_ARMY)) {
        st->race[st->human] = sc->bonus[s->bonus].sub;
        st->force_race = (uint8_t)(1u << st->human);
    }
}

static int strongest(const World *w, int a, int b) /* HeroesStrongestArmy: b stronger than a */
{
    const HeroStats *x = &w->heroes[a].st, *y = &w->heroes[b].st;
    return army_strength_bonus(&y->army, (unsigned)herostats_attack(y), (unsigned)herostats_defense(y)) >
           army_strength_bonus(&x->army, (unsigned)herostats_attack(x), (unsigned)herostats_defense(x));
}

/* getHeroToApplyBonusOrAwards: Roland, Archibald or Gallavant (by portrait) in the final
 * scenarios, a sorceress in three others, else the kingdom's best hero (the strongest army). */
static int bonus_hero(const World *w, CampId id, int color)
{
    static const struct {
        int8_t c, s;
        uint8_t portrait;
    } heroes[] = { { CAMP_ROLAND, 9, HERO_ROLAND }, { CAMP_ARCHIBALD, 10, HERO_ARCHIBALD }, { CAMP_VOYAGE_HOME, 3, HERO_GALLAVANT } };
    static const struct {
        int8_t c, s, race;
    } races[] = { { CAMP_ROLAND, 5, R_SORCERESS }, { CAMP_DESCENDANTS, 2, R_SORCERESS }, { CAMP_DESCENDANTS, 7, R_SORCERESS } };
    size_t k;
    int i, best = -1;
    for (k = 0; k < sizeof heroes / sizeof *heroes; k++)
        if (heroes[k].c == id.campaign && heroes[k].s == id.scenario)
            for (i = 0; i < w->nheroes; i++)
                if (!w->heroes[i].gone && w->heroes[i].color == color && w->heroes[i].st.portrait == heroes[k].portrait)
                    return i;
    for (k = 0; k < sizeof races / sizeof *races; k++)
        if (races[k].c == id.campaign && races[k].s == id.scenario)
            for (i = 0; i < w->nheroes; i++)
                if (!w->heroes[i].gone && w->heroes[i].color == color && w->heroes[i].st.race == races[k].race)
                    return i;
    for (i = 0; i < w->nheroes; i++) /* Kingdom::GetBestHero: max_element, the first of the strongest */
        if (!w->heroes[i].gone && w->heroes[i].color == color && (best < 0 || strongest(w, best, i)))
            best = i;
    return best;
}

static void spell_add(HeroStats *st, unsigned sp) /* AppendSpellToBook( spell, true ) */
{
    if (sp < 32u * HERO_SPELL_WORDS)
        st->spells[sp / 32] |= 1u << (sp % 32);
}

/* replaceArmy: the troops in the army's slots, the rest cleared */
static void replace_army(Army *a, const Troop *t, int n)
{
    int i;
    army_clear(a);
    for (i = 0; i < n && i < ARMY_SLOTS; i++)
        a->t[i] = t[i];
}

/* setHeroAndArmyBonus (Dragon Master's starting army) */
static void race_army(World *w, int hero)
{
    static const Troop necr[3] = { { MON_SKELETON, 50 }, { MON_ROYAL_MUMMY, 18 }, { MON_VAMPIRE_LORD, 8 } };
    static const Troop wrlk[3] = { { MON_CENTAUR, 40 }, { MON_GARGOYLE, 24 }, { MON_GRIFFIN, 18 } };
    static const Troop barb[3] = { { MON_ORC_CHIEF, 12 }, { MON_OGRE, 18 }, { MON_GOBLIN, 40 } };
    HeroStats *st = &w->heroes[hero].st;
    switch (st->race) {
    case R_NECROMANCER: replace_army(&st->army, necr, 3); break;
    case R_WARLOCK: replace_army(&st->army, wrlk, 3); break;
    case R_BARBARIAN: replace_army(&st->army, barb, 3); break;
    default: break;
    }
    if (st->experience < 5000)
        herostats_add_experience(st, 5000 - st->experience, &w->seed);
}

/* SetScenarioBonus for the human player (all but the starting race, set at the setup) */
static int apply_bonus(World *w, CampId id, const CampBonus *b)
{
    int c = w->human, hero;
    HeroStats *st;
    int32_t f[RS_COUNT] = { 0 };
    if (c >= 6)
        return -1;
    if (b->type == CB_RESOURCES) {
        f[b->sub < RS_COUNT ? b->sub : RS_GOLD] = b->amount;
        kingdom_add(&w->kingdoms[c], f);
        return -1;
    }
    if (b->type == CB_STARTING_RACE || (hero = bonus_hero(w, id, c)) < 0)
        return -1;
    st = &w->heroes[hero].st;
    switch (b->type) {
    case CB_ARTIFACT:
        herostats_add_artifact(st, b->sub);
        if (b->sub == ART_SPELL_SCROLL && b->spell)
            spell_add(st, b->spell); /* SIMPLIFIED: a scroll's spell goes into the book */
        break;
    case CB_TROOP:
        army_add(&st->army, b->sub, (unsigned)b->amount); /* JoinTroop */
        break;
    case CB_SPELL:
        spell_add(st, b->sub);
        break;
    case CB_STARTING_RACE_AND_ARMY:
        race_army(w, hero);
        break;
    case CB_SKILL_PRIMARY: {
        int k;
        for (k = 0; k < b->amount; k++) {
            uint8_t *p = b->sub == PS_ATTACK ? &st->attack : b->sub == PS_DEFENSE ? &st->defense : b->sub == PS_POWER ? &st->power : &st->knowledge;
            if (*p < 255)
                ++*p;
        }
        break;
    }
    case CB_SKILL_SECONDARY:
        herostats_add_skill(st, b->sub, (unsigned)b->amount); /* LearnSkill */
        break;
    default:
        break;
    }
    return hero;
}

/* applyObtainedCampaignAwards: artifacts, spells, enemy heroes gone, the carried-over army */
static void apply_awards(CampaignState *s, World *w)
{
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n = campaign_obtained_awards(s, a, CAMP_MAX_AWARDS + 1), i, k, c = w->human, hero;
    if (c >= 6)
        return;
    for (i = 0; i < n; i++) {
        if (s->current.scenario < a[i].start)
            continue;
        switch (a[i].type) {
        case CA_GET_ARTIFACT:
            if ((hero = bonus_hero(w, s->current, c)) >= 0) {
                HeroStats *st = &w->heroes[hero].st;
                unsigned max;
                herostats_add_artifact(st, a[i].sub);
                max = herostats_max_spell_points(st); /* Spell Power artifacts: full spell points */
                if (st->spell_points < max)
                    st->spell_points = (uint16_t)max;
            }
            break;
        case CA_GET_SPELL:
            if ((hero = bonus_hero(w, s->current, c)) >= 0)
                spell_add(&w->heroes[hero].st, a[i].sub);
            break;
        case CA_DEFEAT_ENEMY_HERO:
            for (k = 0; k < w->nheroes; k++)
                if (!w->heroes[k].gone && w->heroes[k].color < 6 && w->heroes[k].st.id == a[i].sub) {
                    world_remove_hero(w, k); /* Dismiss */
                    break;
                }
            break;
        case CA_CARRY_OVER_FORCES:
            if ((hero = bonus_hero(w, s->current, c)) >= 0) {
                Army *army = &w->heroes[hero].st.army;
                int any = 0;
                for (k = 0; k < ARMY_SLOTS; k++)
                    any |= troop_is_valid(&s->carry[k]);
                if (any)
                    replace_army(army, s->carry, ARMY_SLOTS);
                else
                    army_hero_default(army, w->heroes[hero].st.race, &w->seed); /* Army::Reset */
            }
            break;
        default:
            break;
        }
    }
}

int campaign_start_scenario(CampaignState *s, World *w, int restart)
{
    const CampScenario *sc = campaign_scenario(s->current);
    int hero = -1;
    s->active = 1;
    if (!sc)
        return -1;
    if (campaign_is_betrayal(s->current))
        s->nawards = 0; /* removeAllAwards */
    campaign_set_difficulty(s, s->difficulty, campaign_starting_state(s) && !restart);
    if (s->bonus >= 0 && s->bonus < sc->nbonus)
        hero = apply_bonus(w, s->current, &sc->bonus[s->bonus]);
    apply_awards(s, w);
    return hero;
}

static void add_award(CampaignState *s, unsigned id)
{
    if (s->nawards < CAMP_MAX_AWARDS)
        s->awards[s->nawards++] = (uint8_t)id;
}

static void remove_award(CampaignState *s, unsigned id)
{
    int i, n = 0;
    for (i = 0; i < s->nawards; i++)
        if (s->awards[i] != id)
            s->awards[n++] = s->awards[i];
    s->nawards = (uint8_t)n;
}

void campaign_mark_finished(CampaignState *s, const World *w)
{
    int i, done = 0;
    for (i = 0; i < s->nfinished; i++)
        if (camp_eq(s->finished[i], s->current))
            done = 1;
    if (!done && s->nfinished < CAMP_MAX_FINISHED) { /* addCurrentMapToFinished, addDaysPassed */
        s->finished[s->nfinished] = s->current;
        s->finished_bonus[s->nfinished] = s->bonus;
        s->days[s->nfinished] = (uint16_t)(w->day > 65535 ? 65535 : w->day);
        s->nfinished++;
    }
}

int campaign_completed_save(const CampaignState *s)
{
    return s->nfinished && camp_eq(s->finished[s->nfinished - 1], s->current);
}

int campaign_complete(CampaignState *s, const World *w)
{
    campaign_mark_finished(s, w);
    return campaign_complete_awards(s, w);
}

int campaign_complete_awards(CampaignState *s, const World *w)
{
    CampAward a[3];
    CampId next[2];
    int n, i, k;
    n = campaign_scenario_awards(s->current, a);
    for (i = 0; i < n; i++) {
        if (a[i].type == CA_DEFEAT_ENEMY_HERO)
            continue; /* only for a hero defeated in battle */
        if (a[i].type == CA_CARRY_OVER_FORCES) {
            /* the hero hired least recently and still in the kingdom */
            for (k = 0; k < w->nheroes; k++)
                if (!w->heroes[k].gone && w->heroes[k].color == w->human) {
                    memcpy(s->carry, w->heroes[k].st.army.t, sizeof s->carry);
                    break;
                }
        }
        add_award(s, a[i].id);
        if (a[i].type == CA_GET_ARTIFACT) {
            /* the artifacts obtained assembled where they can be (the Battle Garb of Anduran) */
            CampAward got[CAMP_MAX_AWARDS + 1];
            int ng = campaign_obtained_awards(s, got, CAMP_MAX_AWARDS + 1), j, parts = 0;
            for (j = 0; j < ng; j++)
                if (got[j].type == CA_GET_ARTIFACT &&
                    (got[j].sub == ART_HELMET_ANDURAN || got[j].sub == ART_SWORD_ANDURAN || got[j].sub == ART_BREASTPLATE_ANDURAN))
                    parts++;
            if (s->current.campaign == CAMP_POL && parts == 3) {
                for (j = 0; j < ng; j++)
                    if (got[j].type == CA_GET_ARTIFACT &&
                        (got[j].sub == ART_HELMET_ANDURAN || got[j].sub == ART_SWORD_ANDURAN || got[j].sub == ART_BREASTPLATE_ANDURAN))
                        remove_award(s, got[j].id);
                add_award(s, battle_garb.id);
            }
        }
    }
    if (campaign_is_last(s->current))
        return 1;
    if (campaign_after(s->current, next) > 0)
        campaign_set_current(s, next[0], -1);
    return 0;
}

/* ---------------------------------------------------------------- the rules' questions */

unsigned campaign_ultimate_artifact(unsigned def)
{
    const CampScenario *sc = campaign_current();
    if (sc && sc->victory == CV_OBTAIN_ULTIMATE_CROWN)
        return ART_ULTIMATE_CROWN;
    if (sc && sc->victory == CV_OBTAIN_SPHERE_NEGATION)
        return ART_SPHERE_NEGATION;
    return def;
}

void campaign_update_conditions(World *w)
{
    CampId id = campaign.current;
    uint8_t humans = 0, ai = 0;
    int c;
    if (!campaign.active || !((id.campaign == CAMP_ROLAND && id.scenario == 9) ||
                              (id.campaign == CAMP_ARCHIBALD && (id.scenario == 5 || id.scenario == 10))))
        return;
    for (c = 0; c < 6; c++) {
        if (w->map.info[14 + c] && w->map.info[8 + c])
            humans |= (uint8_t)(1u << c);
        if (w->map.info[8 + c])
            ai |= (uint8_t)(1u << c);
    }
    ai &= (uint8_t)~humans;
    if (mapinfo_count(humans) != 1 || !ai)
        return;
    for (c = 0; c < 6; c++)
        if (ai & (1u << c))
            w->cond.friends[c] = ai;
}

int campaign_kingdom_wins(const World *w, int color, uint32_t *cond)
{
    const CampScenario *sc = campaign_current();
    const TileState *ts;
    int i;
    if (!sc || sc->victory != CV_CAPTURE_DRAGON_CITY)
        return 0;
    *cond = GO_NONE;
    ts = tilestate_of(w);
    if (ts && color >= 0 && color < 6) /* Kingdom::isVisited( OBJ_DRAGON_CITY ) */
        for (i = 0; i < ts->kingdom_visits[color].n; i++)
            if (ts->kingdom_visits[color].v[i].type == OBJ_DRAGON_CITY)
                *cond = GO_WINS_SIDE;
    return 1;
}

uint32_t campaign_kingdom_loss(const World *w, int color)
{
    const CampScenario *sc = campaign_current();
    int k;
    if (!sc || sc->loss != CL_LOSE_ALL_SORCERESS_VILLAGES)
        return GO_NONE;
    for (k = 0; k < w->ncastles; k++)
        if (w->castles[k].color == color && !(w->castles[k].buildings & BUILD_CASTLE) && w->castles[k].race == R_SORCERESS)
            return GO_NONE;
    return GO_LOSS_ALL;
}

unsigned campaign_dragon_city_count(void)
{
    const CampScenario *sc = campaign_current();
    return sc && sc->victory == CV_CAPTURE_DRAGON_CITY ? 2 : 1;
}

/* getAllianceJoiningMessage / getAllianceFleeingMessage / getBaneFleeingMessage */
static const char *alliance_text(unsigned m, int flee)
{
    switch (m) {
    case MON_DWARF:
    case MON_BATTLE_DWARF:
        return flee ? "The dwarves hail you, \"Any friend of Roland is a friend of ours. You may pass.\""
                    : "The dwarves recognize their allies and gladly join your forces.";
    case MON_OGRE:
    case MON_OGRE_LORD:
        return flee ? "The ogres give you a grunt of recognition, \"Archibald's allies may pass.\""
                    : "The ogres recognize you as the Dwarfbane and lumber over to join you.";
    case MON_GREEN_DRAGON:
    case MON_RED_DRAGON:
    case MON_BLACK_DRAGON:
        return flee ? "The dragons see you and call out. \"Our alliance with Archibald compels us to join you. Unfortunately you have no room. A pity!\" They quickly scatter."
                    : "The dragons, snarling and growling, agree to join forces with you, their 'Ally'.";
    case MON_ELF:
    case MON_GRAND_ELF:
        return flee ? "The elves stand at attention as you approach. Their leader calls to you and says, \"Let us not impede your progress, ally! Move on, and may victory be yours.\""
                    : "As you approach the group of elves, their leader calls them all to attention. He shouts to them, \"Who of you is brave enough to join this fearless ally of ours?\" The group explodes with cheers as they run to join your ranks.";
    default:
        return "";
    }
}

int campaign_join(const World *w, int hero, unsigned monster, const char **join_text, const char **flee_text)
{
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n, i;
    const Hero *h = &w->heroes[hero];
    if (!campaign.active || h->color >= 6 || w->kingdoms[h->color].control != CONTROL_HUMAN)
        return CJ_NONE;
    n = campaign_obtained_awards(&campaign, a, CAMP_MAX_AWARDS + 1);
    for (i = 0; i < n; i++) {
        unsigned m = a[i].sub;
        if (a[i].type != CA_CREATURE_ALLIANCE && a[i].type != CA_CREATURE_CURSE)
            continue;
        for (;;) {
            if (m == monster) {
                if (a[i].type == CA_CREATURE_ALLIANCE) {
                    *join_text = alliance_text(m, 0);
                    *flee_text = alliance_text(m, 1);
                    return CJ_ALLIANCE;
                }
                *join_text = NULL;
                *flee_text = m == MON_DWARF || m == MON_BATTLE_DWARF ? "\"The Dwarfbane!!!!, run for your lives.\"" : "";
                return CJ_BANE;
            }
            if (monster_info(m)->upgrade == m)
                break;
            m = monster_info(m)->upgrade;
        }
    }
    return CJ_NONE;
}

void campaign_income(const World *w, int color, int32_t income[RS_COUNT])
{
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n, i;
    if (!campaign.active || color < 0 || color >= 6 || w->kingdoms[color].control != CONTROL_HUMAN)
        return;
    n = campaign_obtained_awards(&campaign, a, CAMP_MAX_AWARDS + 1);
    for (i = 0; i < n; i++)
        if (a[i].type == CA_RESOURCE_BONUS && a[i].sub < RS_COUNT)
            income[a[i].sub] += a[i].amount;
}

int campaign_hireable(unsigned hero_id)
{
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n, i;
    if (!campaign.active)
        return 0;
    n = campaign_obtained_awards(&campaign, a, CAMP_MAX_AWARDS + 1);
    for (i = 0; i < n; i++)
        if (a[i].type == CA_HIREABLE_HERO && a[i].sub == hero_id)
            return 1;
    return 0;
}

unsigned campaign_special_recruit(const World *w, int color)
{
    CampAward a[CAMP_MAX_AWARDS + 1];
    int n, i;
    unsigned id = HERO_UNKNOWN;
    if (!campaign.active || color < 0 || color >= 6 || w->kingdoms[color].control != CONTROL_HUMAN || date_week_count(w->day) >= 2)
        return HERO_UNKNOWN;
    n = campaign_obtained_awards(&campaign, a, CAMP_MAX_AWARDS + 1);
    for (i = 0; i < n; i++) /* the last one available wins */
        if (a[i].type == CA_HIREABLE_HERO && a[i].sub < HERO_COUNT && !(w->taken[a[i].sub] & HP_TAKEN))
            id = a[i].sub;
    return id;
}

void campaign_hero_defeated(const World *w, int hero)
{
    CampAward a[3];
    int n, i;
    const Hero *h = &w->heroes[hero];
    if (!campaign.active || h->color >= 6 || w->kingdoms[h->color].control != CONTROL_AI)
        return;
    n = campaign_scenario_awards(campaign.current, a);
    for (i = 0; i < n; i++)
        if (a[i].type == CA_DEFEAT_ENEMY_HERO) {
            if (a[i].sub == h->st.id && !has_award(&campaign, a[i].id))
                add_award(&campaign, a[i].id);
            break;
        }
}

/* ---------------------------------------------------------------- saved games */

int campaign_write(const CampaignState *s, uint8_t *out)
{
    uint8_t *p = out;
    int i;
    *p++ = 1; /* the layout's version */
    *p++ = (uint8_t)s->current.campaign;
    *p++ = (uint8_t)s->current.scenario;
    *p++ = (uint8_t)s->bonus;
    *p++ = s->nfinished;
    for (i = 0; i < s->nfinished; i++) {
        *p++ = (uint8_t)s->finished[i].campaign;
        *p++ = (uint8_t)s->finished[i].scenario;
        *p++ = (uint8_t)s->finished_bonus[i];
        *p++ = (uint8_t)(s->days[i] >> 8);
        *p++ = (uint8_t)s->days[i];
    }
    *p++ = s->nawards;
    for (i = 0; i < s->nawards; i++)
        *p++ = s->awards[i];
    for (i = 0; i < ARMY_SLOTS; i++) {
        *p++ = s->carry[i].monster;
        *p++ = (uint8_t)(s->carry[i].count >> 8);
        *p++ = (uint8_t)s->carry[i].count;
    }
    *p++ = (uint8_t)s->difficulty;
    *p++ = (uint8_t)s->min_difficulty;
    return (int)(p - out);
}

int campaign_read(CampaignState *s, const uint8_t *in, int len)
{
    const uint8_t *p = in, *end = in + len;
    int i;
#define NEED(n)                      \
    do {                             \
        if (end - p < (long)(n))     \
            return -1;               \
    } while (0)
    campaign_reset(s);
    NEED(5);
    if (*p++ != 1)
        return -1;
    s->current.campaign = (int8_t)*p++;
    s->current.scenario = (int8_t)*p++;
    s->bonus = (int8_t)*p++;
    s->nfinished = *p++;
    if (s->nfinished > CAMP_MAX_FINISHED || !campaign_scenario(s->current))
        return -1;
    NEED(5 * s->nfinished + 1);
    for (i = 0; i < s->nfinished; i++) {
        s->finished[i].campaign = (int8_t)*p++;
        s->finished[i].scenario = (int8_t)*p++;
        s->finished_bonus[i] = (int8_t)*p++;
        s->days[i] = (uint16_t)(p[0] << 8 | p[1]);
        p += 2;
        if (!campaign_scenario(s->finished[i]))
            return -1;
    }
    s->nawards = *p++;
    if (s->nawards > CAMP_MAX_AWARDS)
        return -1;
    NEED(s->nawards + 3 * ARMY_SLOTS + 2);
    for (i = 0; i < s->nawards; i++)
        s->awards[i] = *p++;
    for (i = 0; i < ARMY_SLOTS; i++) {
        s->carry[i].monster = p[0];
        s->carry[i].count = (uint16_t)(p[1] << 8 | p[2]);
        p += 3;
    }
    s->difficulty = (int8_t)*p++;
    s->min_difficulty = (int8_t)*p++;
    if (s->difficulty < CDIFF_DECREASED || s->difficulty > CDIFF_INCREASED || s->min_difficulty < CDIFF_DECREASED ||
        s->min_difficulty > CDIFF_INCREASED)
        return -1;
#undef NEED
    return p == end ? 0 : -1;
}
