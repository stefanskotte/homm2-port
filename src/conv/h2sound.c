/* h2sound -- the sound for the Amiga version: the original game's sound effects for Paula,
 * and the user's Protracker music pack. Builds on the host and on AmigaOS (an installer step).
 *
 * usage: h2sound [-m <music dir>] [-c <CD> [-f <format>] [-t <first>-<last>]] [-n] <game dir> <out dir>
 *        h2sound -cue <image>
 *   <game dir>  holds DATA/HEROES2.AGG (+ optional DATA/HEROES2X.AGG, which overrides)
 *   -m DIR      the music pack (saimon69's HoMM2 Amiga music pack): DIR/mus/protracker/NN.mod
 *               (also DIR/protracker/NN.mod or DIR/NN.mod)
 *   -c CD       copy the game CD's music (its audio tracks) to <out dir>/cdaudio/NN.h2a (see
 *               src/common/h2ca.h and cdda.c). CD: a raw image of the CD (CD01.img: 2352 bytes
 *               per sector) or a .cue sheet with its .bin; on AmigaOS also the CD in a drive:
 *               its volume ("HEROES2:"), its DOS device ("CD0:") or "scsi.device:1"
 *   -f FORMAT   stereo (8-bit, 22050 Hz, the default: 2.6 MB a minute), mono (1.3 MB),
 *               adpcm (4-bit IMA ADPCM stereo, 1.3 MB) or adpcm-mono (0.7 MB)
 *   -t A-B      only the CD tracks A to B (2..43: fheroes2's MUS ids)
 *   -n          no sound effects (<game dir> is not read)
 *   -cue IMAGE  print the cue sheet of a raw image (its tracks as -c finds them), for an
 *               emulator's CD drive
 *
 * Writes to <out dir>:
 *   sfx.bin     the sound effects (see below)
 *   music/NN.mod      the pack's modules, copied as they are
 *   music/tracks.txt  which module plays for each of the game's music tracks (see its header)
 *
 * The .82M entries are raw 8-bit unsigned PCM, mono, 22050 Hz (fheroes2 audio_manager.cpp
 * LoadWAV gives them a WAV header with exactly that). sfx.bin, all big-endian:
 *   "H2SX", u16 version 1, u16 count (M82_COUNT), u16 rate 22050, u16 0,
 *   count x { u32 offset from the file start, u32 length in bytes (even; 0: missing) }
 *     in fheroes2's M82 order (src/common/m82.h),
 *   count x 12 bytes: the NUL-padded names (for tools and tests),
 *   then the samples: signed 8-bit, each at an even offset, padded to an even length.
 * The engine keeps the index and loads single effects on demand into chip RAM. A sample is
 * at most 131070 bytes (Paula's 16-bit word count); longer ones are cut (none are, in the
 * original data). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __amigaos__
#include <dos/dosextens.h>
#include <proto/dos.h>
#include <proto/exec.h>
#else
#include <sys/stat.h>
#endif

#include "agg.h"
#include "cdda.h"
#include "io.h"
#include "../common/h2ca.h"
#include "../common/m82.h"
#include "../common/mus.h"
#include "../common/version.h"

H2_VERSTAG("h2sound");

#ifdef __amigaos__
unsigned long __stack = 65536;
#endif

#define MAX_SFX 131070UL
#define NAME_LEN 12

static const char *const m82_name[M82_COUNT] = {
#define M82_STR(n) #n,
    M82_LIST(M82_STR)
#undef M82_STR
};

static const char *const mus_name[MUS_COUNT] = {
#define MUS_STR(n) #n,
    MUS_LIST(MUS_STR)
#undef MUS_STR
};

/* dir + name, with a separator only where AmigaDOS and Unix need one ("CD0:" + "DATA"). */
static void join(char *buf, size_t size, const char *dir, const char *name)
{
    size_t n = strlen(dir);
    snprintf(buf, size, "%s%s%s", dir, (n && dir[n - 1] != '/' && dir[n - 1] != ':') ? "/" : "", name);
}

static int file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

static void make_dir(const char *path)
{
#ifdef __amigaos__
    BPTR l = Lock((STRPTR)path, ACCESS_READ);
    if (!l)
        l = CreateDir((STRPTR)path);
    if (l)
        UnLock(l);
#else
    mkdir(path, 0755);
#endif
}

static void put_be16(FILE *f, unsigned v)
{
    fputc((v >> 8) & 0xFF, f);
    fputc(v & 0xFF, f);
}

static void put_be32(FILE *f, unsigned long v)
{
    put_be16(f, (unsigned)(v >> 16));
    put_be16(f, (unsigned)(v & 0xFFFF));
}

/* ---------------------------------------------------------------- the effects */

static int convert_sfx(const char *gamedir, const char *outdir)
{
    static Agg agg_main, agg_x;
    static unsigned long off[M82_COUNT], len[M82_COUNT];
    Agg *aggs[2];
    char path[512];
    FILE *out;
    unsigned long pos, total = 0;
    int i, n = 0, missing = 0;

    join(path, sizeof path, gamedir, "DATA/HEROES2X.AGG");
    aggs[0] = agg_open(&agg_x, path) == 0 ? &agg_x : NULL;
    join(path, sizeof path, gamedir, "DATA/HEROES2.AGG");
    if (agg_open(&agg_main, path) != 0) {
        fprintf(stderr, "h2sound: cannot read %s\n", path);
        return 20;
    }
    aggs[1] = &agg_main;

    join(path, sizeof path, outdir, "sfx.bin");
    out = fopen(path, "wb");
    if (!out) {
        fprintf(stderr, "h2sound: cannot create %s\n", path);
        return 20;
    }
    /* header and a blank index, filled in at the end */
    fwrite("H2SX", 1, 4, out);
    put_be16(out, 1);
    put_be16(out, M82_COUNT);
    put_be16(out, 22050);
    put_be16(out, 0);
    for (i = 0; i < M82_COUNT; i++) {
        put_be32(out, 0);
        put_be32(out, 0);
    }
    for (i = 0; i < M82_COUNT; i++) {
        char nm[NAME_LEN];
        memset(nm, 0, sizeof nm);
        strncpy(nm, m82_name[i], NAME_LEN - 1);
        fwrite(nm, 1, NAME_LEN, out);
    }
    pos = 12 + (unsigned long)M82_COUNT * (8 + NAME_LEN);

    for (i = 0; i < M82_COUNT; i++) {
        char key[20];
        size_t sz = 0, k;
        uint8_t *d;
        if (i == M82_METEOR)
            strcpy(key, "METEOR~1.82M");
        else
            snprintf(key, sizeof key, "%s.82M", m82_name[i]);
        d = agg_load_any(aggs, 2, key, &sz);
        if (!d || !sz) {
            free(d);
            missing++;
            continue;
        }
        if (sz > MAX_SFX) {
            fprintf(stderr, "h2sound: %s is %lu bytes, cut to %lu\n", key, (unsigned long)sz, MAX_SFX);
            sz = MAX_SFX;
        }
        for (k = 0; k < sz; k++)
            d[k] = (uint8_t)(d[k] ^ 0x80); /* unsigned -> signed */
        off[i] = pos;
        len[i] = (unsigned long)((sz + 1) & ~(size_t)1);
        if (fwrite(d, 1, sz, out) != sz) {
            fprintf(stderr, "h2sound: write error on sfx.bin\n");
            fclose(out);
            return 20;
        }
        if (sz & 1)
            fputc(0, out);
        pos += len[i];
        total += len[i];
        free(d);
        n++;
    }
    fseek(out, 12, SEEK_SET);
    for (i = 0; i < M82_COUNT; i++) {
        put_be32(out, off[i]);
        put_be32(out, len[i]);
    }
    if (ferror(out)) {
        fprintf(stderr, "h2sound: write error on sfx.bin\n");
        fclose(out);
        return 20;
    }
    fclose(out);
    agg_close(&agg_main);
    if (aggs[0])
        agg_close(&agg_x);
    printf("h2sound: %d sound effects, %lu KB (%d missing)\n", n, total / 1024, missing);
    return 0;
}

/* ---------------------------------------------------------------- the music */

/* The default mapping for saimon69's pack, whose numbering is only partly the CD's: taken from
 * the module titles (first 20 bytes), their sample texts and the pack's music_readme.txt.
 * The first module of a list that exists is used. */
static const struct {
    int track;
    const char *mods[3];
} defaults[] = {
    { MUS_BATTLE1, { "01", "04" } },              /* readme: 01 combat 1; 04's title "combat 1" */
    { MUS_BATTLE2, { "02" } },                    /* "combat2" */
    { MUS_BATTLE3, { "03" } },                    /* "Combat Song 3" */
    { MUS_SORCERESS_CASTLE, { "05" } },           /* readme: sorceress */
    { MUS_WARLOCK_CASTLE, { "11" } },             /* "city of warlock" */
    { MUS_NECROMANCER_CASTLE, { "07", "15" } },   /* "castle necromancer", 15 "city of necromancer" */
    { MUS_KNIGHT_CASTLE, { "08" } },              /* "city of knight" */
    { MUS_BARBARIAN_CASTLE, { "09" } },           /* readme: barbarian */
    { MUS_WIZARD_CASTLE, { "10" } },              /* "cit o wzrd" */
    { MUS_LAVA, { "20" } },                       /* "mountain of fire" */
    { MUS_WASTELAND, { "17", "06" } },            /* "strangeland" (06 and 17 are the same) */
    { MUS_DESERT, { "99" } },                     /* "Sands Theme" */
    { MUS_SNOW, { "21" } },                       /* "Snowy Plains Theme" */
    { MUS_OCEAN, { "16" } },                      /* readme: sea */
    { MUS_DIRT, { "17", "06" } },                 /* the CD's track 17 */
    { MUS_GRASS, { "18" } },                      /* "Grassland Theme" */
    { MUS_COMPUTER_TURN, { "23" } },              /* "Enemies Lurking" */
    { MUS_MAINMENU, { "42" } },                   /* "main theme" */
};

static int copy_file(const char *from, const char *to, unsigned long *bytes)
{
    static uint8_t buf[16384];
    FILE *in = fopen(from, "rb"), *out;
    size_t n;
    int rc = 0;
    if (!in)
        return -1;
    out = fopen(to, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            rc = -1;
            break;
        }
        *bytes += n;
    }
    fclose(in);
    if (fclose(out) != 0)
        rc = -1;
    return rc;
}

static int printable(char *s, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126)
            s[i] = s[i] ? ' ' : 0;
    s[n] = 0;
    while (n > 0 && (s[n - 1] == ' ' || !s[n - 1]))
        s[--n] = 0;
    return n;
}

/* The module's title (its first 20 bytes); without one the first sample text that names
 * the piece (the pack writes "=== Heroes of" / "Might and Magic 2 ===" / title there). */
static void mod_title(const char *path, char *title)
{
    uint8_t hdr[20 + 31 * 30];
    FILE *f = fopen(path, "rb");
    int i, n = 0;
    title[0] = 0;
    if (!f)
        return;
    n = (int)fread(hdr, 1, sizeof hdr, f);
    fclose(f);
    if (n < 20)
        return;
    memcpy(title, hdr, 20);
    if (printable(title, 20) || n < (int)sizeof hdr)
        return;
    for (i = 0; i < 31; i++) {
        memcpy(title, hdr + 20 + i * 30, 22);
        if (printable(title, 22) && strncmp(title, "===", 3) && strncmp(title, "Might", 5) && strncmp(title, "st-", 3))
            return;
    }
    title[0] = 0;
}

static int copy_music(const char *packdir, const char *outdir)
{
    static const char *const sub[3] = { "mus/protracker", "protracker", "" };
    static char have[100];
    char src[512], dir[512], musdir[512], dst[512], name[16];
    unsigned long bytes = 0;
    FILE *t;
    int i, k, s, n = 0;

    /* where the modules are */
    for (s = 0; s < 3; s++) {
        if (sub[s][0])
            join(dir, sizeof dir, packdir, sub[s]);
        else
            snprintf(dir, sizeof dir, "%s", packdir);
        for (i = 0; i < 100; i++) {
            snprintf(name, sizeof name, "%02d.mod", i);
            join(src, sizeof src, dir, name);
            if (file_exists(src))
                break;
        }
        if (i < 100)
            break;
    }
    if (s == 3) {
        fprintf(stderr, "h2sound: no music modules (NN.mod) in %s\n", packdir);
        return 10;
    }
    join(musdir, sizeof musdir, outdir, "music");
    make_dir(musdir);
    for (i = 0; i < 100; i++) {
        snprintf(name, sizeof name, "%02d.mod", i);
        join(src, sizeof src, dir, name);
        if (!file_exists(src))
            continue;
        join(dst, sizeof dst, musdir, name);
        if (copy_file(src, dst, &bytes) != 0) {
            fprintf(stderr, "h2sound: cannot copy %s to %s\n", src, dst);
            return 20;
        }
        have[i] = 1;
        n++;
    }

    join(dst, sizeof dst, musdir, "tracks.txt");
    t = fopen(dst, "w");
    if (!t) {
        fprintf(stderr, "h2sound: cannot create %s\n", dst);
        return 20;
    }
    fputs("# Heroes of Might and Magic II for the Amiga: the music.\n"
          "#\n"
          "# Which Protracker module plays for each of the game's music tracks. One track per line:\n"
          "#   TRACK = file       a module in this drawer (4 channels, M.K.)\n"
          "#   TRACK = OTHER      play what track OTHER plays\n"
          "# A track without a line is silent, except the terrain themes (LAVA .. GRASS), which\n"
          "# fall back on GRASS. Lines starting with # are comments. The track names are\n"
          "# fheroes2's (MUS::MusicTrack, the original CD's track numbers 2..43):\n"
          "#   BATTLE1..3 (a random one per battle), BATTLEWIN, BATTLELOSE, the castles\n"
          "#   SORCERESS_CASTLE, WARLOCK_CASTLE, NECROMANCER_CASTLE, KNIGHT_CASTLE,\n"
          "#   BARBARIAN_CASTLE, WIZARD_CASTLE, the terrains LAVA, WASTELAND, DESERT, SNOW,\n"
          "#   SWAMP, OCEAN (also the beach), DIRT, GRASS, COMPUTER_TURN (the computer players'\n"
          "#   turns), NEW_WEEK, NEW_MONTH, MAINMENU, LOSTGAME, VICTORY, PUZZLE and the\n"
          "#   object themes DUNGEON .. ULTIMATE_ARTIFACT.\n"
          "# Written by h2sound from the music pack; edit it to taste.\n"
          "#\n",
          t);
    fputs("# The modules found:\n", t);
    for (i = 0; i < 100; i++) {
        char title[28];
        if (!have[i])
            continue;
        snprintf(name, sizeof name, "%02d.mod", i);
        join(src, sizeof src, musdir, name);
        mod_title(src, title);
        fprintf(t, "#   %s  \"%s\"\n", name, title);
    }
    fputs("\n", t);
    for (i = MUS_BATTLE1; i < MUS_COUNT; i++) {
        const char *mod = NULL;
        if (i >= MUS_CARAVANS && i <= MUS_CARAVANS_3)
            continue; /* not in use */
        for (k = 0; k < (int)(sizeof defaults / sizeof defaults[0]); k++)
            if (defaults[k].track == i) {
                int m;
                for (m = 0; m < 3 && defaults[k].mods[m] && !mod; m++)
                    if (have[atoi(defaults[k].mods[m])])
                        mod = defaults[k].mods[m];
            }
        if (mod)
            fprintf(t, "%s = %s.mod\n", mus_name[i], mod);
        else if (i == MUS_SWAMP && (have[18]))
            fprintf(t, "%s = GRASS\n", mus_name[i]);
        else
            fprintf(t, "# %s =\n", mus_name[i]);
    }
    fclose(t);
    printf("h2sound: %d music modules, %lu KB\n", n, bytes / 1024);
    return 0;
}

int main(int argc, char **argv)
{
    const char *music = NULL, *cd = NULL;
    int i, no_sfx = 0, rc = 0;
    CddaOpts co = { H2CA_PCM8, 2, 2, 43, 1 };

    if (argc == 3 && !strcmp(argv[1], "-cue"))
        return cdda_write_cue(argv[2], stdout);
    for (i = 1; i < argc && argv[i][0] == '-' && argv[i][1]; i++) {
        if (!strcmp(argv[i], "-m") && i + 1 < argc)
            music = argv[++i];
        else if (!strcmp(argv[i], "-c") && i + 1 < argc)
            cd = argv[++i];
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) {
            const char *f = argv[++i];
            co.codec = !strncmp(f, "adpcm", 5) ? H2CA_ADPCM : H2CA_PCM8;
            co.channels = strstr(f, "mono") ? 1 : 2;
        } else if (!strcmp(argv[i], "-t") && i + 1 < argc) {
            const char *t = argv[++i], *d = strchr(t, '-');
            co.first = atoi(t);
            co.last = d ? atoi(d + 1) : co.first;
        } else if (!strcmp(argv[i], "-n"))
            no_sfx = 1;
        else
            break;
    }
    if (argc - i != 2 || (no_sfx && !music && !cd)) {
        fprintf(stderr, "usage: h2sound [-m <music dir>] [-c <CD> [-f stereo|mono|adpcm|adpcm-mono] [-t A-B]] [-n] <game dir> <out dir>\n"
                        "       h2sound -cue <image>\n");
        return 20;
    }
    if (!no_sfx)
        rc = convert_sfx(argv[i], argv[i + 1]);
    if (!rc && music)
        rc = copy_music(music, argv[i + 1]);
    if (!rc && cd) {
        char dir[512];
        FILE *probe;
        join(dir, sizeof dir, argv[i + 1], "cdaudio");
        make_dir(dir);
        /* a file is an image, anything else a drive (no "insert volume" requester for those) */
#ifdef __amigaos__
        struct Process *me = (struct Process *)FindTask(NULL);
        APTR win = me->pr_WindowPtr;
        me->pr_WindowPtr = (APTR)-1;
        probe = strstr(cd, ".device:") ? NULL : fopen(cd, "rb");
        me->pr_WindowPtr = win;
#else
        probe = fopen(cd, "rb");
#endif
        if (probe) {
            fclose(probe);
            rc = cdda_from_image(cd, dir, &co);
        } else
            rc = cdda_from_drive(cd, dir, &co);
    }
    return rc;
}
