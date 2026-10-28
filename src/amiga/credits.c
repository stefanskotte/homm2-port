/* The credits (see credits.h). Coordinates are fheroes2's for its 640 x 443 pages; the header
 * (fheroes2 generateHeader) is the TOP rows above them. Each page is drawn while the screen is
 * black, then the palette fades it in and out (fheroes2 blends the page with alpha steps of 5
 * every 50 ms: the same times here). SIMPLIFIED: the header fades with the pages (fheroes2
 * fades it in once and keeps it). */
#include "credits.h"

#include <exec/memory.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <string.h>

#include "../common/layout.h"
#include "../common/version.h"
#include "audio.h"
#include "chunky.h"
#include "gamefiles.h"
#include "text.h"

#define TOP 37         /* 480 - the pages' 443 rows */
#define PAGE_H 443
#define FADE_STEP 2    /* palette level (0..256) per frame: 2.6 s, fheroes2's 51 steps of 50 ms */
#define HOLD 250       /* frames a page is held: NO_ACTION_COUNTER_LIMIT, 100 x 50 ms */
#define SCREEN_FADE 16 /* frames of the fade before and after the credits (fadeOutDisplay) */
#define LINE_NORMAL 17 /* fheroes2 getFontHeight: 13 + 3 + 1 */
#define LINE_SMALL 11  /* 8 + 2 + 1 */
/* Shift, Caps Lock, Ctrl, Alt, Amiga: not a key press of their own here (the host's keys of an
 * emulator come through as these too) */
#define QUALIFIER_KEY(code) (((code) & 0x7F) >= 0x60 && ((code) & 0x7F) <= 0x67)

/* draw()'s ways */
#define D_MIRROR 1 /* flipped horizontally */
#define D_DARK 2   /* ApplyPalette 2: the image darkened */
#define D_BLACK 4  /* transformToBlack: the image black, the shadow kept */

static FsSurf *C;
static const char *data_dir;
static int page = -1, npages;

static UBYTE *mon_file;   /* the .mon file of the creature asked for last */
static SpriteRec mon_rec; /* its image */
static char obj_bank[10]; /* the .obj bank asked for last */

static inline UWORD be16(const UBYTE *p) { return (UWORD)((p[0] << 8) | p[1]); }
static inline ULONG be32(const UBYTE *p) { return ((ULONG)be16(p) << 16) | be16(p + 2); }

/* ---------------------------------------------------------------- sprites */

static void sprite_free(void)
{
    file_put(mon_file);
    mon_file = NULL;
    if (obj_bank[0])
        fs_bank_drop(obj_bank);
    obj_bank[0] = 0;
}

/* Image k of an ICN (Assets::getImage): from its bank <icn>.obj, or (mon) from the bank in its
 * battle sprites <icn>.mon (battledef.h), loaded for it; valid until the next call. NULL if the
 * installed data do not have it. */
static const SpriteRec *sprite(const char *icn, unsigned k, BOOL mon)
{
    char fn[20];
    ULONG len, ob, n;
    const UBYTE *b, *r;
    sprite_free();
    if (!mon) {
        strncpy(obj_bank, icn, sizeof obj_bank - 1);
        return fs_sprite(icn, k);
    }
    strcpy(fn, icn);
    strcat(fn, ".mon");
    if (!(mon_file = file_get(data_dir, fn, &len)))
        return NULL;
    if (len < 16 || memcmp(mon_file, "H2MN", 4) || (ob = be32(mon_file + 8)) + 8 > len)
        return NULL;
    b = mon_file + ob;
    if (memcmp(b, "H2OB", 4) || k >= (n = be16(b + 4)) || ob + 8 + n * 24 + 4 > len)
        return NULL;
    r = b + 8 + k * 24;
    memset(&mon_rec, 0, sizeof mon_rec);
    sprite_rec(&mon_rec, r, (UBYTE *)b + 8 + n * 24 + 4);
    return mon_rec.w && mon_rec.img != NO_DATA ? &mon_rec : NULL;
}

/* Sprite r with its top left at (x, y) of the page (fheroes2::Blit: no offsets), how: D_*. */
static void draw(const SpriteRec *r, WORD x, WORD y, int how)
{
    SpriteRec m, t;
    UBYTE *mem = NULL, *black;
    ULONG plane;
    if (!r)
        return;
    y = (WORD)(y + TOP);
    if ((how & D_MIRROR) && fs_mirror(r, &m, &mem))
        r = &m;
#ifdef H2_RTG
    {
        Chunky k;
        k.base = C->base, k.pitch = (ULONG)C->prow * 8, k.w = (WORD)C->w, k.h = (WORD)C->h;
        (void)t, (void)black, (void)plane;
        if (how & D_BLACK) { /* the shadow, then the image all black */
            ck_sprite_part(&k, NULL, r, x, y, r->flip, CK_XFORM);
            ck_sprite_colour(&k, NULL, r, x, y, r->flip, 0);
        } else {
            ck_sprite(&k, NULL, r, x, y, r->flip);
            if (how & D_DARK) /* the original's darkening under the image */
                ck_sprite_shade(&k, NULL, r, x, y, r->flip, 2);
        }
    }
#else
    if (how & D_BLACK) {
        /* the shadow as it is, then the image through its mask from a black copy */
        t = *r, t.img = NO_DATA;
        fs_put(C, &t, x, y, FALSE);
        plane = (ULONG)r->srow * r->h;
        if ((black = AllocVec(plane * 9, MEMF_ANY | MEMF_CLEAR))) {
            CopyMem(r->fast + r->mask, black + plane * 8, plane);
            t = *r, t.fast = black, t.img = 0, t.mask = plane * 8, t.shadow = NO_DATA;
            fs_put(C, &t, x, y, FALSE);
            FreeVec(black);
        }
    } else {
        fs_put(C, r, x, y, FALSE);
        if (how & D_DARK) { /* the shadow half of the palette under the mask */
            t = *r, t.img = NO_DATA, t.shadow = r->mask;
            fs_put(C, &t, x, y, FALSE);
        }
    }
#endif
    FreeVec(mem);
}

static WORD sw(const SpriteRec *r) { return r ? (WORD)r->w : 0; }
static WORD sh(const SpriteRec *r) { return r ? (WORD)r->h : 0; }

/* ---------------------------------------------------------------- text */

/* t in lines of at most w pixels ('\n' ends one, words wrap) centred in (x, w) at page row y
 * (fheroes2::Text::draw with a width); returns the height (getFontHeight per line). */
static WORD lines(WORD x, WORD y, WORD w, const char *t, int font, int colour)
{
    WORD h = 0, pitch = font == UI_FONT_SMALL ? LINE_SMALL : LINE_NORMAL;
    char line[96];
    for (;;) {
        int len = 0, cut = -1;
        while (t[len] && t[len] != '\n' && len < (int)sizeof line - 1) {
            line[len] = t[len];
            line[len + 1] = 0;
            if ((WORD)text_width(line, font) > w) {
                len = cut > 0 ? cut : len ? len : 1; /* at the last space, or the word broken */
                break;
            }
            if (t[len] == ' ')
                cut = len;
            len++;
        }
        memcpy(line, t, (size_t)len);
        line[len] = 0;
        fs_text_centre(C, x, w, (WORD)(TOP + y + h), line, font, colour);
        h = (WORD)(h + pitch);
        t += len;
        if (*t == '\n')
            t++;
        else if (!*t)
            break;
        else
            while (*t == ' ')
                t++;
    }
    return h;
}

/* fheroes2 renderText: a title in yellow, the names in white below it. */
static WORD render(WORD x, WORD y, WORD w, const char *title, const char *body)
{
    WORD h = lines(x, y, w, title, UI_FONT_NORMAL, UI_TEXT_YELLOW);
    return (WORD)(h + lines(x, (WORD)(y + h), w, body, UI_FONT_NORMAL, UI_TEXT_WHITE));
}

/* A line of text centred on the page. */
static void centre(WORD y, const char *t, int font, int colour)
{
    fs_text_centre(C, 0, FS_W, (WORD)(TOP + y), t, font, colour);
}

/* ---------------------------------------------------------------- the pages */

/* The page's background (sprite 0 of icn) under the header, darkened (PAL::DARKENING: the
 * shadow half of the palette) if dark. */
static void background(const char *icn, BOOL dark)
{
    WORD y;
    fs_fill(C, 0, 0, FS_W, FS_H, 0);
    fs_blit_opaque(C, fs_sprite(icn, 0), 0, TOP);
    fs_bank_drop(icn);
    if (dark)
#ifdef H2_RTG
        for (y = 0; y < 1; y++)
            fs_darken(C, 0, TOP, FS_W, PAGE_H);
#else
        for (y = TOP; y < TOP + PAGE_H; y++)
            memset(C->base + (ULONG)y * C->prow * 8 + 7 * C->prow, 0xFF, FS_W / 8);
#endif
    /* generateHeader */
    fs_text_centre(C, 0, FS_W, 17, "fheroes2 game rules (1.1.17) on a native Amiga engine", UI_FONT_NORMAL, UI_TEXT_YELLOW);
}

/* Not in fheroes2: this port. */
static void page_amiga(void)
{
    WORD y = 60, x = 60, w = 520;
    background("CBKGLAVA", TRUE);
    centre(y, "Heroes of Might and Magic II for the Amiga", UI_FONT_NORMAL, UI_TEXT_YELLOW);
    y += LINE_NORMAL + 10;
    y += lines(x, y, w, "A native Amiga engine built on the game rules of fheroes2 (GPL), using the player's own original game data.",
               UI_FONT_NORMAL, UI_TEXT_WHITE);
    y += 40;
    y += render(x, y, w, "Engine", "Planar AGA graphics for a 68030 and AmigaOS 3.2") + 14;
    y += render(x, y, w, "Game data", "The graphics, sounds, music, maps and videos of your own copy of the game, converted by the installer") + 14;
    y += render(x, y, w, "Music playback", "ptplayer by Frank Wille") + 14;
    y += render(x, y, w, "Licence", "GNU General Public License, version 2 or later") + 14;
    render(x, y, w, "Version", H2_VERSION " (" H2_DATE ")");
}

/* generateResurrectionCreditsFirstPage */
static void page_team1(void)
{
    const SpriteRec *r;
    WORD step = 210, w = 200, y = 42, x = 0, second, iw, ww, wx;
    background("CBKGLAVA", FALSE);
    y += render(x, y, w, "Project Coordination and Core Development", "Ihar Hubchyk") + 10;
    r = sprite("DRAGBLAK", 5, TRUE);
    draw(r, (WORD)((step - sw(r)) / 2), y, 0);
    y += sh(r) + 50;
    second = y;
    y += render(x, y, w, "Development", "Sergei Ivanov") + 10;
    r = sprite("MINOTAUR", 14, TRUE);
    draw(r, (WORD)((step - sw(r)) / 2), y, 0);
    y += sh(r) + 40;
    /* "Visit us at" and the address, between two arrows */
    iw = (WORD)text_width("Visit us at ", UI_FONT_NORMAL);
    ww = (WORD)text_width("https://github.com/ihhub/fheroes2", UI_FONT_NORMAL);
    wx = (WORD)((FS_W - iw - ww) / 2);
    fs_text(C, wx, (WORD)(TOP + y), "Visit us at", UI_FONT_NORMAL, UI_TEXT_WHITE);
    fs_text(C, (WORD)(wx + iw), (WORD)(TOP + y), "https://github.com/ihhub/fheroes2", UI_FONT_NORMAL, UI_TEXT_YELLOW);
    r = sprite("ARCH_MSL", 4, FALSE);
    draw(r, (WORD)(wx - 10 - sw(r)), (WORD)(y + LINE_NORMAL / 2 - sh(r) / 2), 0);
    draw(r, (WORD)(wx + iw + ww + 10), (WORD)(y + LINE_NORMAL / 2 - sh(r) / 2), D_MIRROR);

    y = 42, x += step;
    y += render(x, y, w, "QA and Support", "Igor Tsivilko") + 10;
    r = sprite("CYCLOPS", 38, TRUE);
    draw(r, (WORD)(x + (step - sw(r)) / 2), y, 0);
    y = second;
    y += render(x, y, w, "Development", "Ivan Shibanov") + 10;
    r = sprite("PALADIN2", 23, TRUE);
    draw(r, (WORD)(x + (step - sw(r)) / 2), y, 0);

    y = 42, x += step;
    y += render(x, y, w, "Development", "Oleg Derevenetz") + 10;
    r = sprite("MAGE1", 24, TRUE);
    draw(r, (WORD)(x + (step - sw(r)) / 2), y, 0);
    y = second;
    y += render(x, y, w, "Dev and Support", "Zense") + 10;
    r = sprite("PHOENIX", 4, TRUE);
    draw(r, (WORD)(x + (step - sw(r)) / 2), (WORD)(y - 10), 0);

    r = sprite("GOBLIN", 27, TRUE);
    draw(r, (WORD)(FS_W - sw(r) * 2), (WORD)(PAGE_H - sh(r) - 10), D_MIRROR);
}

/* generateResurrectionCreditsSecondPage */
static void page_team2(void)
{
    const SpriteRec *r;
    WORD step = 210, w = 300, y = 60, h;
    background("CBKGLAVA", FALSE);
    centre(y, "Special Thanks to", UI_FONT_NORMAL, UI_TEXT_YELLOW);
    y += LINE_NORMAL + 5;
    h = lines((WORD)((step - w) / 2), y, w,
              "LeHerosInconnu\nundef21\nPavel Sereda\nArkadiy Illarionov\na1exsh\nvincent-grosbois\neos428\nMr-Bajs\nArthusppp\n"
              "felix642\nVasilenko Alexey\nAndrii Kurdiumov\nStisen1\ndimag0g\nEffektus\nLaserlicht\nMauri Mustonen\ntau3\n",
              UI_FONT_NORMAL, UI_TEXT_WHITE);
    lines((WORD)(step + (step - w) / 2), y, w,
          "Aimi Lindschouw\nAleksei Mazur\nAlex Perry\nAndrei Dyldin\nAndrew Lasinskiy\nAndrew Szucs\nBenjamin Hughes\nBolsch\n"
          "Brandon Wright\nConnor Townsend\nChristophe Didion\nChristopher Elliott",
          UI_FONT_NORMAL, UI_TEXT_WHITE);
    lines((WORD)(step * 2 + (step - w) / 2), y, w,
          "David C Jernberg\ndomoyega\nGrigoris Papadourakis\nHajler\nHakon\nhommaddict\nKiril Lipatov\nKresimir Condic\nKuza\n"
          "Matt Taylor\nMatthew Pfluger\nMichael Van Wambeke\nReximus\nSiarzuk Piatrouski\nslvclw\nTechnoCore\nWilliam Hoskinson\n",
          UI_FONT_NORMAL, UI_TEXT_WHITE);
    y += h;
    centre(y, "and all the people who have helped make the project possible!", UI_FONT_NORMAL, UI_TEXT_WHITE);
    r = sprite("HYDRA", 11, TRUE);
    draw(r, (WORD)(FS_W / 2 - sw(r) / 2), (WORD)(PAGE_H - sh(r) - 40), 0);
}

/* generateResurrectionCreditsThirdPage */
static void page_team3(void)
{
    const SpriteRec *r;
    WORD half = FS_W / 2, w = 300, x = (half - w) / 2, y = 80, mx = half * 3 / 2, cy = PAGE_H - 95;
    background("CBKGSWMP", FALSE);
    y += render(x, y, w, "Support us at", "https://www.patreon.com/fheroes2") + 30;
    r = sprite("CMBTCAPZ", 4, FALSE);
    draw(r, (WORD)((half - sw(r)) / 2), y, 0);
    y += sh(r) + 20;
    y += render(x, y, (WORD)(w - 10), "Connect with us at", "https://www.facebook.com/groups/fheroes2") + 20;
    r = sprite("VAMPIRE2", 22, TRUE);
    draw(r, (WORD)((half - sw(r)) / 2), y, 0);

    y = 80, x += half;
    y += render(x, y, (WORD)(w - 10), "Need help with the game?", "https://discord.com/servers/fheroes2-733093692860137523") + 10;
    r = sprite("TWNWUP_3", 0, FALSE); /* the labyrinth */
    draw(r, (WORD)(half + (half - sw(r)) / 2), y, D_DARK);
    y += sh(r) + 50;
    y += lines(x, y, (WORD)(w - 10), "Original project before 0.7", UI_FONT_SMALL, UI_TEXT_YELLOW);
    lines(x, y, (WORD)(w - 10), "Andrey Afletdinov\nhttps://sourceforge.net/\nprojects/fheroes2/", UI_FONT_SMALL, UI_TEXT_WHITE);
    r = sprite("MAGE2", 4, TRUE);
    draw(r, (WORD)(mx - sw(r) / 2), cy, D_BLACK);
    fs_text(C, (WORD)(mx - (WORD)text_width("?", UI_FONT_NORMAL) / 2), (WORD)(TOP + cy + sh(r) / 2 - 5), "?", UI_FONT_NORMAL,
            UI_TEXT_YELLOW);
}

/* The Gold edition's maps by the community (not in fheroes2): the 30 files, their titles, their
 * authors. */
static const char *const gold_files[30] = {
    "Alteris.mp2", "Alteris2.mp2", "Betrayal.mp2", "BlackFor.mp2", "ClouXeen.MX2", "ColosCav.MX2", "DdDragon.mp2", "Dungeonb.mx2",
    "FamReun.MX2", "GateHell.mp2", "GhostPlt.MX2", "GoAskAli.mp2", "GrimReap.MP2", "GRWar2.MX2", "LastHope.mx2", "Leopoldv.mx2",
    "Ludicrou.mx2", "MerryMen.mp2", "MireStra.MX2", "PlainAek.MX2", "Quadrup.mx2", "RdHome.mp2", "RiddleMe.mp2", "RocRound.MX2",
    "SlayerLeg.mp2", "SuddenSe.mp2", "Threedom.mx2", "Thunk.mx2", "WIZLAND2.MX2", "WIZLAND3.MX2",
};
static const char *const gold_maps[30][2] = {
    { "Alteris", "Jonathan" }, { "Alteris 2", "Jonathan" }, { "Betrayal", "Grayson Towler" }, { "Black Forest", "Rich West" },
    { "Clouds of Xeen", "Aleksei Andrievski" }, { "Colossal Cavern", "Charley Watkins" }, { "Dead Dragons", "Greg Schneider" },
    { "Dungeon Below", "Phil McCrum" }, { "Family Reunion", "Wong Sui Jau" }, { "Gates Of Hell", "Grayson Towler" },
    { "Ghost Planet v1.1", "Charley Watkins" }, { "Go Ask Alice", "Phil McCrum" }, { "Grim Reaper", "Greg Schneider" },
    { "Great War II", "Aleksei Andrievski" }, { "Last Hope", "Timothy Duncan" }, { "Leopoldville", "Lance Wood" },
    { "Ludicrosity", "Timothy Duncan" }, { "Merry Men", "Peter Mayewski" }, { "Mire Straits", "Phil McCrum" },
    { "Plains Of Aekon", "Grayson Towler" }, { "Quadruplets", "Timothy Duncan" }, { "The Road Home", "Grayson Towler" },
    { "Riddle Me This...!", "Phil McCrum" }, { "Roc 'Round the Clock", "Julia Skipper" }, { "Slayer Legacy", "Grayson Towler" },
    { "Sudden Siege", "Phil McCrum" }, { "Threedom", "Timothy Duncan" }, { "THUNK (Sequel To Last Hope)", "Timothy Duncan" },
    { "Wizards Land 2", "Aleksei Andrievski" }, { "Wizards Land 3", "Aleksei Andrievski" },
};

/* Two columns of 15: the title in yellow, its author in small white below. */
static void page_gold(void)
{
    int i;
    background("CBKGSWMP", TRUE);
    centre(10, "Heroes of Might and Magic II Gold: Community Maps", UI_FONT_NORMAL, UI_TEXT_WHITE);
    for (i = 0; i < 30; i++) {
        WORD x = (WORD)(i / 15 * 320), y = (WORD)(34 + i % 15 * 26); /* even: keep the small font on one field */
        lines(x, y, 320, gold_maps[i][0], UI_FONT_NORMAL, UI_TEXT_YELLOW);
        lines(x, (WORD)(y + LINE_NORMAL), 320, gold_maps[i][1], UI_FONT_SMALL, UI_TEXT_WHITE);
    }
}

/* The Price of Loyalty pages' title and studio (generatePriceOfLoyaltyCredits*Page). */
static void pol_head(const char *studio)
{
    background("CBKGGRAV", TRUE);
    centre(10, "Heroes of Might and Magic II: The Price of Loyalty team", UI_FONT_NORMAL, UI_TEXT_WHITE);
    centre(10 + LINE_NORMAL * 2, studio, UI_FONT_NORMAL, UI_TEXT_YELLOW);
}

#define POL_Y (35 + LINE_NORMAL * 4)

static void page_pol1(void)
{
    WORD w = 320, x = 0, y = POL_Y;
    pol_head("Cyberlore Studios");
    y += 7 + render(x, y, w, "Executive Producer", "Lester Humphreys");
    y += 7 + render(x, y, w, "Producer", "Joe Minton");
    y += 7 + render(x, y, w, "Design Lead", "Jim DuBois");
    y += 7 + render(x, y, w, "Designers", "Jesse King\nKris Greenia");
    y += 7 + render(x, y, w, "Programming Lead", "Mike White");
    render(x, y, w, "Art Director", "Seth Spaulding");
    y = POL_Y, x += w;
    y += 7 + render(x, y, w, "Art Lead", "Thomas Gale");
    y += 7 + render(x, y, w, "Artists", "Michael Clarke\nMichael Baker\nJulie Airoldi");
    render(x, y, w, "Playtesters", "Bart Simon\nFred Fredette\nRendall Koski\nT.J. Andrzejczyk\nJoanne Delphia");
}

static void page_pol2(void)
{
    WORD w = 320, x = 0, y = POL_Y;
    pol_head("New World Computing");
    y += 7 + render(x, y, w, "Designer", "Jon Van Caneghem");
    y += 7 + render(x, y, w, "Executive Producer", "Mark Caldwell");
    y += 7 + render(x, y, w, "Producers", "Peter Ryu\nDeane Rettig");
    y += 7 + render(x, y, w, "Musical Production", "Rob King");
    y += 7 + render(x, y, w, "QA Managers", "Brian Gilmer\nPeter Ryu");
    render(x, y, w, "Music", "Rob King\nPaul Romero\nSteve Baca");
    y = POL_Y, x += w;
    y += 7 + render(x, y, w, "Sound Design", "Rob King\nSteve Baca");
    y += 7 + render(x, y, w, "Town Themes", "Paul Romero");
    y += 7 + render(x, y, w, "Alto Sax", "Brock \"Saxman\" Summers");
    y += 7 + render(x, y, w, "Harpsichord and Piano", "Paul Romero");
    y += 7 + render(x, y, w, "Basso Vocal", "Reid Bruton");
    y += 7 + render(x, y, w, "Soprano Vocal", "Karin Meshagin");
    lines(x, y, w, "Recorded at Green Street Studios", UI_FONT_NORMAL, UI_TEXT_YELLOW);
}

static void page_pol3(void)
{
    WORD w = 320, x = 0, y = POL_Y;
    pol_head("New World Computing");
    y += 7 + render(x, y, w, "Manual", "Bryan Farina");
    y += 7 + render(x, y, w, "German Consultant", "Dr. Brock H. Summers");
    render(x, y, w, "Map Designers", "Christian Vanover\nBen Bent\nTracy Iwata\nClay Ratzner\nWalter Hochbrueckner\nPaul Ratner");
    y = POL_Y, x += w;
    y += 7 + render(x, y, w, "Package Design", "Rozita Tolouey");
    render(x, y, w, "Playtesters",
           "Mikeael Herauf\nWalter Johnson\nDavid Botan\nDavid Fernandez\nKate McClelland\nWilliam Nesemeier\nTim Lang\n"
           "Pavel Vesely\nJohn Lencioni\nJason Wildblood");
}

/* generateSuccessionWarsCredits*Page */
static void sw_head(void)
{
    background("CBKGWATR", TRUE);
    centre(10, "Heroes of Might and Magic II: The Succession Wars team", UI_FONT_NORMAL, UI_TEXT_WHITE);
}

static void page_sw1(void)
{
    WORD w = 320, x = 0, y = 35;
    sw_head();
    y += 7 + render(x, y, w, "Designed and Directed", "Jon Van Caneghem");
    y += 7 + render(x, y, w, "Programming and Design", "Phil Steinmeyer");
    y += 7 + render(x, y, w, "Executive Producer", "Mark Caldwell");
    y += 7 + render(x, y, w, "Producer", "Walt Hochbrueckner");
    y += 7 + render(x, y, w, "Additional Design", "Paul Rattner\nDebbie Van Caneghem");
    y += 7 + render(x, y, w, "Additional Programming", "George Ruof\nTodd Hendrix\nMark Caldwell");
    y += 7 + render(x, y, w, "Musical Production", "Rob King");
    render(x, y, w, "Music and Sound Design", "Rob King\nSteve Baca\nPaul Romero");
    y = 35, x += w;
    y += 7 + render(x, y, w, "Vocalists", "Grant Youngblood\nKareen Meshagan");
    y += 7 + render(x, y, w, "Art Director", "Julia Ulano");
    y += 7 + render(x, y, w, "Assistant Art Director", "Bonita Long-Hemsath");
    render(x, y, w, "Artists",
           "Julie Bateman\nRebecca Christel\nShelly Garcia\nSam Hasson\nLouis Henderson\nTracy Iwata\nSteve Jasper\nApril Lee\n"
           "Lieu Pham\nPhelan Sykes\nSteve Wasaff\nScott White");
}

static void page_sw2(void)
{
    WORD w = 320, x = 0, y = 35;
    sw_head();
    y += 7 + render(x, y, w, "QA Manager", "Peter Ryu");
    y += 7 + render(x, y, w, "QA",
                    "David Botan\nDavid Fernandez\nBill Nesemeier\nWalter Johnson\nKate McClelland\nTimothy Lang\nBryan Farina");
    y += 7 + render(x, y, w, "Writing", "Paul Rattner");
    render(x, y, w, "Manual and Helpfile", "Bryan Farina\nRozita Tolouey\nBruce Schlickbernd");
    y = 35, x += w;
    y += 7 + render(x, y, w, "Scenarios",
                    "Jon Van Caneghem\nDebbie Van Caneghem\nClayton Retzer\nChristian Vanover\nPaul Rattner\nBenjamin Bent\n"
                    "Bryan Farina\nEric Heffron\nMark Palczynski\nWalt Hochbrueckner\nBruce Schlickbernd\nCraig Konas");
    render(x, y, w, "Special Thanks to", "Scott McDaniel\nDean Rettig\nTed Chapman\nDean Frost");
}

/* ---------------------------------------------------------------- the slideshow */

int credits_page(void) { return page; }
int credits_pages(void) { return npages; }

void credits_show(const char *dir, const char *maps_dir, BOOL expansion)
{
    void (*pages[12])(void);
    enum { FADE_IN, HOLD_PAGE, FADE_OUT } state = FADE_IN;
    int level = 0, held = 0;
    BOOL pointer = fs_pointer(), done = FALSE;
    FsInput in;
    data_dir = dir;
    C = fs_comp();
    npages = 0;
    pages[npages++] = page_amiga;
    pages[npages++] = page_team1;
    pages[npages++] = page_team2;
    pages[npages++] = page_team3;
    if (gf_count_files(maps_dir, gold_files, 30))
        pages[npages++] = page_gold;
    if (expansion) /* Settings::isPriceOfLoyaltySupported */
        pages[npages++] = page_pol1, pages[npages++] = page_pol2, pages[npages++] = page_pol3;
    pages[npages++] = page_sw1;
    pages[npages++] = page_sw2;
    page = -1;
    fs_set_phase(CR_PHASE_FADE);
    fs_fade_to(0, SCREEN_FADE); /* fadeOutDisplay of the main menu */
    fs_set_pointer(FALSE);      /* CursorRestorer( false ) */
    music_restart(MUS_VICTORY);
    while (!done) {
        if (state == FADE_IN && !level) { /* the next page, drawn while the screen is black */
            page = (page + 1) % npages;
            pages[page]();
            sprite_free();
            fs_mark_all();
        }
        fs_frame();
        while (fs_pop(&in))
            if ((in.kind == FS_IN_KEY && !QUALIFIER_KEY(in.code)) || in.kind == FS_IN_UP || in.kind == FS_IN_RIGHT)
                done = TRUE; /* isAnyKeyPressed, MouseClickLeft, MouseClickRight */
        if (done)
            break;
        if (state == FADE_IN && (level += FADE_STEP) >= 256)
            level = 256, state = HOLD_PAGE, held = 0;
        else if (state == HOLD_PAGE && ++held > HOLD)
            state = FADE_OUT;
        else if (state == FADE_OUT && (level -= FADE_STEP) <= 0)
            level = 0, state = FADE_IN;
        fs_set_phase(state == HOLD_PAGE ? CR_PHASE_PAGE : CR_PHASE_FADE);
        if (level != fs_fade_level())
            fs_fade(level);
    }
    fs_set_phase(CR_PHASE_FADE);
    fs_fade_to(0, SCREEN_FADE);
    fs_set_pointer(pointer);
    fs_set_phase(0);
    fs_flush_input();
}
